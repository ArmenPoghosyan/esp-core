#include "network/mqtt.h"

#include <ArduinoJson.h>

#include <algorithm>

#include "device/device.h"
#include "device/manager.h"
#include "env.h"
#include "network/iam.h"
#include "network/network.h"
#include "network/wifi.h"

// The Mozilla root-CA bundle, as in http.cpp: the broker's certificate is verified like any HTTPS server's.
extern const uint8_t ca_cert_bundle[] asm("x509_crt_bundle");

namespace net {

	Mqtt::Mqtt() : client(secure) {}

	void Mqtt::begin() {
		secure.setCACertBundle(ca_cert_bundle);
		secure.setTimeout(MQTT_TIMEOUT_S);
		secure.setHandshakeTimeout(MQTT_TIMEOUT_S);

		client.setServer(MQTT_HOST, MQTT_PORT);
		client.setBufferSize(MQTT_BUFFER_SIZE);
		client.setCallback([this](char* topic, uint8_t* payload, unsigned int length) {
			on_message(topic, payload, length);
		});

		// Both fire in the network task, like loop(), so no locking is needed.
		network.wifi().on_disconnected([this]() { close(); });
		network.iam().on_accepted([this](const MqttLogin& login) { connect(login); });   // a new channel and login with every /iam
	}

	void Mqtt::loop() {
		if (channel.isEmpty()) {
			return;
		}

		if (client.connected()) {
			client.loop();   // delivers messages to on_message() and keeps the connection alive
			send_reports();
			return;
		}

		if (subscribed) {
			log_w("MQTT connection lost (state %d)", client.state());
			subscribed = false;
			fire_disconnected();
			return;   // a callback may have changed the channel: look again next time
		}

		if (millis() - last_try_ms >= wait_ms) {
			open();
		}
	}

	void Mqtt::connect(const MqttLogin& login) {
		close();   // the server no longer publishes to the previous channel
		channel = login.channel;
		username = login.username;
		password = login.password;
		wait_ms = 0;
	}

	bool Mqtt::publish_alive() {
		return subscribed && client.publish(("alive/" + channel).c_str(), "");
	}

	void Mqtt::open() {
		const String will = "offline/" + channel;   // the broker publishes it when the connection is lost

		// The channel is the client id: the broker accepts the login only with it, and only for the topics named after it
		if (client.connect(channel.c_str(), username.c_str(), password.c_str(), will.c_str(), 0, false, "")
			&& client.subscribe(channel.c_str())) {
			log_i("MQTT subscribed to %s", channel.c_str());
			wait_ms = 0;   // a later drop is retried at once
			subscribed = true;
			reported_ms.clear();   // the reports' intervals start over with the connection
			client.publish(("online/" + channel).c_str(), "");
			fire_connected();
			return;
		}

		const int state = client.state();
		client.disconnect();   // connected but not subscribed is no use: start over next time

		last_try_ms = millis();
		wait_ms = wait_ms ? std::min<unsigned long>(wait_ms * 2, MQTT_RETRY_MAX_MS) : MQTT_RETRY_MS;
		log_e("MQTT connect failed (state %d), retry in %lu ms", state, wait_ms);
	}

	void Mqtt::close() {
		if (subscribed) {
			// A clean disconnect makes the broker drop the last will, so say it ourselves.
			// If Wi-Fi is already gone this goes nowhere, and the will is published after all.
			client.publish(("offline/" + channel).c_str(), "");
		}

		if (client.connected()) {
			client.disconnect();
		}
		channel = "";
		username = "";
		password = "";

		if (subscribed) {
			subscribed = false;
			fire_disconnected();
		}
	}

	void Mqtt::on_message(char* topic, uint8_t* payload, unsigned int length) {
		JsonDocument doc;
		if (deserializeJson(doc, payload, length) != DeserializationError::Ok) {
			log_w("MQTT %s: not JSON", topic);
			return;
		}

		// {"state": {"<device id>": {...}, ...}}: every device the server changed at once, applied together
		device_manager.apply_state(doc["state"].as<JsonObjectConst>());
	}

	void Mqtt::send_reports() {
		if (!subscribed) {
			return;
		}

		for (const auto& entry : device_manager.get_devices()) {
			const IDevice& device = *entry.second;
			const uint32_t interval_s = device.get_report_interval();
			if (!interval_s) {
				continue;
			}

			const auto last = reported_ms.find(&device);
			if (last == reported_ms.end()) {
				reported_ms[&device] = millis();   // the first interval starts now: /iam has just sent the state
				continue;
			}
			if (millis() - last->second < interval_s * 1000UL) {
				continue;
			}
			last->second = millis();   // a failed report is not retried early: the next one is due anyway

			// {"state": {...}} as the device writes it, moved under its id
			JsonDocument written;
			device.to_json(written.to<JsonObject>(), JSON_DEVICE_STATE);

			char key[DEVICE_ID_LENGTH + 1];
			snprintf(key, sizeof(key), "%llu", static_cast<unsigned long long>(entry.first));

			JsonDocument report;
			report["state"][key] = written["state"];

			String payload;
			serializeJson(report, payload);
			if (!client.publish(("report/" + channel).c_str(), payload.c_str())) {
				log_e("report of %s not sent", device.get_name());
			}
		}
	}

	// ---------------------------------------------------------------- callbacks

	void Mqtt::on_connected(std::function<void()> callback) {
		connected_callbacks.push_back(std::move(callback));
	}

	void Mqtt::on_disconnected(std::function<void()> callback) {
		disconnected_callbacks.push_back(std::move(callback));
	}

	// Both are called after the state change is complete, so a callback sees the new state.
	void Mqtt::fire_connected() {
		for (size_t i = 0; i < connected_callbacks.size(); i++) {
			const std::function<void()> callback = connected_callbacks[i];   // a copy: it may register more
			callback();
		}
	}

	void Mqtt::fire_disconnected() {
		for (size_t i = 0; i < disconnected_callbacks.size(); i++) {
			const std::function<void()> callback = disconnected_callbacks[i];   // a copy: it may register more
			callback();
		}
	}

}
