#include "network/wifi.h"

#include <WiFi.h>

#include <algorithm>

#include "device/manager.h"
#include "env.h"
#include "network/captive_portal.h"
#include "network/network.h"
#include "store/certificate_store.h"

namespace net {

	Wifi::Wifi() : led(WIFI_LED_PIN), button(WIFI_BUTTON_PIN) {}

	Wifi::~Wifi() {
		if (event_id) {
			WiFi.removeEvent(event_id);
		}
	}

	void Wifi::begin() {
		if (event_id) {
			return;
		}

		WiFi.persistent(false);
		WiFi.setSleep(false);
		WiFi.setAutoReconnect(false);

		// Runs in the Wi-Fi event task, so it only notes why the join failed and
		// leaves the rest to loop(). ASSOC_LEAVE means the board left on purpose, to
		// switch networks, so it is not a failure.
		const auto note_failure = [this](arduino_event_id_t, arduino_event_info_t info) {
			const uint8_t reason = info.wifi_sta_disconnected.reason;
			if (reason != WIFI_REASON_ASSOC_LEAVE) {
				join_failure = reason ? reason : static_cast<uint8_t>(WIFI_REASON_UNSPECIFIED);
			}
		};
		event_id = WiFi.onEvent(note_failure, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);

		button.onLongPress(WIFI_BUTTON_HOLD_MS, [this]() { toggle_requested = true; });

		connect();
	}

	void Wifi::loop() {
		if (toggle_requested.exchange(false)) {
			toggle_captive();
		}

		switch (state) {
			case State::CONNECTING:
				// The SSID check rejects a WL_CONNECTED left over from the previous
				// network while the driver is still switching.
				if (WiFi.status() == WL_CONNECTED && WiFi.SSID() == networks[index].ssid) {
					on_joined();
				} else if (const uint8_t reason = join_failure.exchange(0)) {
					on_join_failed(reason);
				} else if (millis() - timer_ms >= WIFI_CONNECT_TIMEOUT_MS) {
					next_network();
				}
				break;

			case State::CONNECTED:
				if (WiFi.status() != WL_CONNECTED) {
					log_i("lost '%s'", networks[index].ssid.c_str());
					start_pass(networks[index].ssid);
					fire_disconnected();
				}
				break;

			case State::DISCONNECTED:
				if (millis() - timer_ms >= WIFI_RETRY_MS) {
					connect();
				}
				break;

			case State::CAPTIVE:
				break;
		}
	}

	void Wifi::connect() {
		start_pass(WIFI_PREFER_LAST_GOOD ? credentials.get_last_connected() : String());
	}

	void Wifi::start_pass(String preferred) {
		networks = credentials.get_credentials();
		index = 0;

		if (networks.empty()) {
			set_state(State::DISCONNECTED);
			timer_ms = millis();
			return;
		}

		const auto it = std::find_if(networks.begin(), networks.end(), [&preferred](const Credentials& c) { return c.ssid == preferred; });
		if (it != networks.end()) {
			std::rotate(networks.begin(), it, it + 1);
		}

		WiFi.setHostname(device_manager.get_ap_name().c_str());
		WiFi.mode(WIFI_STA);
		start_network();
	}

	void Wifi::start_network() {
		set_state(State::CONNECTING);
		attempts = 0;
		timer_ms = millis();

		log_i("trying '%s' (%u of %u)", networks[index].ssid.c_str(), static_cast<unsigned>(index + 1), static_cast<unsigned>(networks.size()));
		join();
	}

	void Wifi::join() {
		join_failure = 0;
		WiFi.begin(networks[index].ssid.c_str(), networks[index].password.c_str());
	}

	void Wifi::next_network() {
		index++;
		if (index < networks.size()) {
			start_network();
			return;
		}

		WiFi.disconnect();
		set_state(State::DISCONNECTED);
		timer_ms = millis();
	}

	void Wifi::on_join_failed(uint8_t reason) {
		log_i("'%s' failed after %lu ms: %s", networks[index].ssid.c_str(), millis() - timer_ms,
			WiFi.disconnectReasonName(static_cast<wifi_err_reason_t>(reason)));

		const bool missing = reason == WIFI_REASON_NO_AP_FOUND;
		if (!missing && ++attempts < WIFI_CONNECT_ATTEMPTS) {
			join();
		} else {
			next_network();
		}
	}

	void Wifi::on_joined() {
		log_i("connected to '%s' after %lu ms", networks[index].ssid.c_str(), millis() - timer_ms);
		set_state(State::CONNECTED);

		if (WIFI_PREFER_LAST_GOOD) {
			credentials.set_last_connected(networks[index].ssid);
		}

		fire_connected();
	}

	void Wifi::disconnect() {
		const bool was_connected = state == State::CONNECTED;

		WiFi.disconnect(true);
		set_state(State::DISCONNECTED);
		timer_ms = millis();

		if (was_connected) {
			fire_disconnected();
		}
	}

	void Wifi::start_captive() {
		const bool was_connected = state == State::CONNECTED;

		if (state == State::CONNECTING) {
			WiFi.disconnect();
		}

		WiFi.mode(WIFI_AP_STA);
		WiFi.softAP(device_manager.get_ap_name().c_str());
		set_state(State::CAPTIVE);

		network.captive_portal().begin();

		if (was_connected) {
			fire_disconnected();
		}
	}

	void Wifi::stop_captive() {
		network.captive_portal().stop();
		WiFi.softAPdisconnect(true);
		WiFi.mode(WIFI_STA);
		connect();
	}

	void Wifi::toggle_captive() {
		if (state == State::CAPTIVE) {
			stop_captive();
		} else {
			start_captive();
		}
	}

	bool Wifi::is_connected() const {
		return state == State::CONNECTED;
	}

	bool Wifi::is_captive() const {
		return state == State::CAPTIVE;
	}

	String Wifi::ssid() const {
		return WiFi.SSID();
	}

	String Wifi::ip() const {
		return WiFi.localIP().toString();
	}

	void Wifi::on_connected(std::function<void()> callback) {
		connected_callbacks.push_back(std::move(callback));
	}

	void Wifi::on_disconnected(std::function<void()> callback) {
		disconnected_callbacks.push_back(std::move(callback));
	}

	void Wifi::fire_connected() {
		for (size_t i = 0; i < connected_callbacks.size(); i++) {
			const std::function<void()> callback = connected_callbacks[i];
			callback();
		}
	}

	void Wifi::fire_disconnected() {
		for (size_t i = 0; i < disconnected_callbacks.size(); i++) {
			const std::function<void()> callback = disconnected_callbacks[i];
			callback();
		}
	}

	void Wifi::set_state(State next) {
		state = next;

		if (state != State::CAPTIVE && !CertificateStore().has_certificate()) {
			if (!code_shown) {
				led.blink_code(WIFI_CODE_NO_CERTIFICATE, WIFI_BLINK_CODE_MS, WIFI_BLINK_CODE_PAUSE_MS);
				code_shown = true;
				blink_ms = 0;
			}
			return;
		}
		code_shown = false;

		if (state == State::CONNECTED) {
			led.stop_blink();
			led.on();
			blink_ms = 0;
			return;
		}

		const unsigned long wanted = (state == State::CAPTIVE) ? WIFI_BLINK_CAPTIVE_MS : WIFI_BLINK_IDLE_MS;
		if (wanted != blink_ms) {
			led.blink(wanted);
			blink_ms = wanted;
		}
	}

}
