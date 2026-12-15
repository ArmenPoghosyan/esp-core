#include "network/mqtt.h"

#include <WiFi.h>
#include <esp_timer.h>
#include <soc/soc_caps.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "device/device.h"
#include "device/manager.h"
#include "env.h"
#include "network/iam.h"
#include "network/network.h"
#include "network/wifi.h"

/** @brief The Mozilla root-CA bundle, as in http.cpp: the broker's certificate is checked like any HTTPS server's. */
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
		network.iam().on_accepted([this](const MqttLogin& login) { connect(login); });
	}

	void Mqtt::loop() {
		if (channel.isEmpty()) {
			return;
		}

		if (client.connected()) {
			client.loop();
			send_reports();
			return;
		}

		if (subscribed) {
			log_w("MQTT connection lost (state %d)", client.state());
			subscribed = false;
			fire_disconnected();
			// A callback may have changed the channel: look again next time.
			return;
		}

		if (millis() - last_try_ms >= wait_ms) {
			open();
		}
	}

	void Mqtt::connect(const MqttLogin& login) {
		close();
		channel = login.channel;
		username = login.username;
		password = login.password;
		wait_ms = 0;
	}

	bool Mqtt::publish_alive() {
		return subscribed && client.publish(("alive/" + channel).c_str(), "");
	}

	void Mqtt::open() {
		const String will = "offline/" + channel;

		if (client.connect(channel.c_str(), username.c_str(), password.c_str(), will.c_str(), 0, false, "")
			&& client.subscribe(channel.c_str())) {
			log_i("MQTT subscribed to %s", channel.c_str());
			wait_ms = 0;
			subscribed = true;
			reported_ms.clear();
			client.publish(("online/" + channel).c_str(), "");
			fire_connected();
			return;
		}

		const int state = client.state();
		client.disconnect();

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

		const char* command = doc["command"];
		if (command) {
			run_command(command, doc["id"] | "");
			return;
		}

		device_manager.apply_state(doc["state"].as<JsonObjectConst>());
	}

	void Mqtt::run_command(const char* command, const char* id) {
		log_i("MQTT command %s", command);

		if (strcmp(command, "ping") == 0) {
			answer_ping(id);
		} else if (strcmp(command, "status") == 0) {
			answer_status(id);
		} else if (strcmp(command, "restart") == 0) {
			restart(id);
		} else {
			log_w("MQTT: unknown command %s", command);
		}
	}

	void Mqtt::answer_ping(const char* id) {
		JsonDocument answer;
		answer["id"] = id;
		publish_answer("alive", answer);
	}

	void Mqtt::answer_status(const char* id) {
		JsonDocument answer;
		answer["id"] = id;

		JsonObject status = answer["status"].to<JsonObject>();
		status["ssid"] = WiFi.SSID();
		status["rssi"] = WiFi.RSSI();
		#if SOC_TEMP_SENSOR_SUPPORTED
		status["temperature"] = std::round(temperatureRead() * 10) / 10;
		#endif
		status["uptime"] = static_cast<uint32_t>(esp_timer_get_time() / 1000000);

		publish_answer("status", answer);
	}

	void Mqtt::restart(const char* id) {
		JsonDocument answer;
		answer["id"] = id;
		publish_answer("offline", answer);

		client.disconnect();
		delay(RESTART_DELAY_MS);
		ESP.restart();
	}

	void Mqtt::publish_answer(const char* topic, const JsonDocument& answer) {
		String payload;
		serializeJson(answer, payload);

		if (!client.publish((String(topic) + "/" + channel).c_str(), payload.c_str())) {
			log_e("answer on %s not sent", topic);
		}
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
				reported_ms[&device] = millis();
				continue;
			}
			if (millis() - last->second < interval_s * 1000UL) {
				continue;
			}
			last->second = millis();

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

	void Mqtt::on_connected(std::function<void()> callback) {
		connected_callbacks.push_back(std::move(callback));
	}

	void Mqtt::on_disconnected(std::function<void()> callback) {
		disconnected_callbacks.push_back(std::move(callback));
	}

	void Mqtt::fire_connected() {
		for (size_t i = 0; i < connected_callbacks.size(); i++) {
			const std::function<void()> callback = connected_callbacks[i];
			callback();
		}
	}

	void Mqtt::fire_disconnected() {
		for (size_t i = 0; i < disconnected_callbacks.size(); i++) {
			const std::function<void()> callback = disconnected_callbacks[i];
			callback();
		}
	}

}
