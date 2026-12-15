#pragma once

#include <Arduino.h>

#include <functional>
#include <vector>

namespace net {

/**
 * @brief What an accepted /iam issues for MQTT: a new channel, and the broker login
 *        that goes with it.
 */
struct MqttLogin {
	/** @brief The channel: the board's client id and the topic it subscribes to. */
	String channel;

	/** @brief The broker username. */
	String username;

	/** @brief The broker password. The broker accepts it only with `channel` as the client id. */
	String password;
};

/**
 * @brief Introduces the board to the server: POST SERVER_URL/iam with
 *        device_manager.to_json(), on every Wi-Fi connect and reconnect.
 *
 * Configured in env.h.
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
	/**
	 * @brief Listens for Wi-Fi connects, each of which makes /iam due at once.
	 *
	 * Call once. Network::begin() calls it in Wi-Fi mode.
	 */
	void begin();

	/**
	 * @brief Sends /iam while it is due and its wait is over, or reports alive once
	 *        IAM_ALIVE_MS have passed since the server last heard from the board.
	 *
	 * Called by Network::loop() in the network task. Does nothing while Wi-Fi is not
	 * connected.
	 */
	void loop();

	/**
	 * @brief Registers a callback for every accepted /iam.
	 * @param callback Called in the network task, after the server's state is applied to
	 *                 the devices, with the MQTT channel and broker login the server issued.
	 */
	void on_accepted(std::function<void(const MqttLogin& login)> callback);

	private:
	/**
	 * @brief Reports alive over MQTT and restarts the interval, whether or not it was sent.
	 */
	void send_alive();

	/**
	 * @brief Runs the on_accepted() callbacks.
	 *
	 * Each callback runs from a copy, as it may register more.
	 * @param login The MQTT channel and broker login the server issued.
	 */
	void fire_accepted(const MqttLogin& login);

	/** @brief The on_accepted() callbacks. */
	std::vector<std::function<void(const MqttLogin&)>> accepted_callbacks;

	/** @brief The server has not yet accepted /iam for this connection. */
	bool pending = false;

	/** @brief When the last /iam failed, in ms since boot. */
	unsigned long last_try_ms = 0;

	/** @brief The wait before the next try, in ms; 0 = at once. */
	unsigned long wait_ms = 0;

	/** @brief When the server last heard from the board, in ms since boot: an accepted /iam or an alive sent. */
	unsigned long alive_ms = 0;
};

}
