#pragma once

#include <Arduino.h>

#include <functional>
#include <vector>

namespace net {

/** What an accepted /iam issues for MQTT: a new channel, and the broker login that goes with it. */
struct MqttLogin {
	String channel;
	String username;
	String password;   // the broker accepts it only with `channel` as the client id
};

/**
 * @brief Introduces the device to the server: POST SERVER_URL/iam with
 *        device_manager.to_json(), on every Wi-Fi connect and reconnect.
 *        Configured in env.h.
 *
 * The server answers {"status": true, "state": {"<device id>": {...}, ...}, "channel": "...",
 * "mqtt": {"username": "...", "password": "..."}}. The state is applied with
 * DeviceManager::apply_state(), and the channel with its broker login is handed
 * to the on_accepted callbacks (Mqtt connects with it); the server issues a new
 * channel and password with every answer.
 *
 * A failed request (an HTTP error, or "status" not true) is retried after
 * IAM_RETRY_MS, the wait doubling on each further failure up to IAM_RETRY_MAX_MS.
 * A new connection cancels the wait and is announced at once.
 *
 * Once /iam is accepted, the board reports it is alive every IAM_ALIVE_MS while
 * Wi-Fi stays connected, so the server can keep the board's last_active current
 * (it sets it on /iam too). The report goes over MQTT (Mqtt::publish_alive()),
 * not HTTPS: without PSRAM, internal RAM has no room for a second TLS session
 * next to MQTT's. A report missed while MQTT reconnects is not retried
 * early: the next one is due in IAM_ALIVE_MS anyway.
 *
 * Runs in the network task, which it blocks for the length of the /iam request.
 */
class Iam {
	public:
	void begin();   // call once; Network::begin() does in Wi-Fi mode
	void loop();

	/** The server accepted /iam: the devices' state is sent, and `login` is the MQTT channel and login it issued. */
	void on_accepted(std::function<void(const MqttLogin& login)> callback);

	private:
	void send_alive();   // report alive over MQTT and restart the interval
	void fire_accepted(const MqttLogin& login);   // runs the on_accepted callbacks

	std::vector<std::function<void(const MqttLogin&)>> accepted_callbacks;
	bool pending = false;           // the server has not yet accepted /iam for this connection
	unsigned long last_try_ms = 0;
	unsigned long wait_ms = 0;      // before the next try, 0 = at once
	unsigned long alive_ms = 0;     // when the server last heard from us: accepted /iam or alive sent
};

}
