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
		network.iam().on_accepted([this](const String& channel) { connect(channel); });   // a new channel with every /iam
	}

	void Mqtt::loop() {
		if (channel.isEmpty()) {
			return;
		}

		if (client.connected()) {
			client.loop();   // delivers messages to on_message() and keeps the connection alive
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

	void Mqtt::connect(const String& new_channel) {
		close();   // the server no longer publishes to the previous channel
		channel = new_channel;
		wait_ms = 0;
	}

	bool Mqtt::publish_alive() {
		return subscribed && client.publish(("alive/" + channel).c_str(), "");
	}

	void Mqtt::open() {
		const String topic = channel + "/+";
		const String will = "offline/" + channel;   // the broker publishes it when the connection is lost

		if (client.connect(device_manager.get_mac_address().c_str(), MQTT_USERNAME, MQTT_PASSWORD, will.c_str(), 0, false, "")
			&& client.subscribe(topic.c_str())) {
			log_i("MQTT subscribed to %s", topic.c_str());
			wait_ms = 0;   // a later drop is retried at once
			subscribed = true;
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

		if (subscribed) {
			subscribed = false;
			fire_disconnected();
		}
	}

	void Mqtt::on_message(char* topic, uint8_t* payload, unsigned int length) {
		// The topic is "<channel>/<device id>".
		const char* id = strrchr(topic, '/');
		IDevice* device = id ? device_manager.get_device(strtoull(id + 1, nullptr, 10)) : nullptr;
		if (!device) {
			log_w("MQTT %s: no such device", topic);
			return;
		}

		JsonDocument doc;
		if (deserializeJson(doc, payload, length) != DeserializationError::Ok) {
			log_w("MQTT %s: not JSON", topic);
			return;
		}

		device->from_json(doc["state"].as<JsonObjectConst>());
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
