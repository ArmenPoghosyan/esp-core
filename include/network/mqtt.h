#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h>

#include <functional>
#include <map>
#include <vector>

#include "network/iam.h"

class IDevice;

namespace net {

/**
 * @brief Receives state changes from the server over MQTT (TLS), and sends the board's
 *        reports and alive messages. Configured in env.h.
 *
 * Iam hands over the channel and its login from every accepted /iam with connect(). The module
 * then subscribes to "<channel>": the server publishes {"state": {"<device id>": {"brightness": 20, ...}, ...}}
 * there, one message for all the devices it changes at once, and each object is applied
 * to its device with DeviceManager::apply_state(), so they all change together.
 *
 * A lost or failed broker connection is retried with the same channel after
 * MQTT_RETRY_MS, the wait doubling on each further failure up to MQTT_RETRY_MAX_MS.
 * When Wi-Fi drops, the channel is dropped with it: the server issues a new one
 * with the next /iam.
 *
 * The server follows the connection through empty messages: "online/<channel>"
 * once subscribed, and "offline/<channel>" when the connection is closed. When it
 * is lost instead, the broker publishes that same "offline/<channel>" as the
 * board's last will, once 1.5 x MQTT_KEEPALIVE (15 s) pass without a word from it.
 * publish_alive() sends "alive/<channel>". A device given IDevice::report_every()
 * sends its state to "report/<channel>" at that interval, in the shape the server
 * uses: {"state": {"<device id>": {"temperature": 21.5, ...}}}. The first report
 * comes one interval after connecting, since /iam has just sent the state. These
 * topics differ from "<channel>", so the board does not receive its own messages.
 *
 * The server also sends commands on "<channel>": {"command": "ping|status|restart", "id": "<id>"}.
 * Each is answered with the id, which tells the answer apart from the board's other
 * messages on that topic: ping on "alive/<channel>" with {"id": "<id>"}; status on
 * "status/<channel>" with {"id": "<id>", "status": {"ssid": "...", "rssi": -60,
 * "temperature": 41.5, "uptime": 3600}}; restart on "offline/<channel>" with {"id": "<id>"},
 * after which the board disconnects and restarts.
 *
 * The board logs in with the username and password /iam issued with the channel,
 * and the channel as its client id. The broker (Mosquitto's dynamic security
 * plugin) accepts that login only with that client id, and lets it subscribe
 * only to "<client id>" and publish only to "alive|online|offline|report|status/<client id>":
 * a board reaches its own channel and no other. Nothing in the firmware is a
 * broker secret: the login comes over the certificate-checked /iam.
 *
 * on_connected fires once the broker connection is up and subscribed. on_disconnected
 * fires when that connection is lost, or is closed because Wi-Fi dropped or a new
 * channel arrived. Both run in the network task: register them before
 * Network::begin(), or from the network task itself.
 *
 * Runs in the network task, which it blocks while connecting.
 */
class Mqtt {
	public:
	/**
	 * @brief Builds the MQTT client on the module's TLS connection.
	 */
	Mqtt();

	/**
	 * @brief Sets up TLS and the broker, and listens for Wi-Fi drops and accepted /iam.
	 *
	 * Call once. Network::begin() calls it in Wi-Fi mode, unless deep sleep is enabled.
	 * Every accepted /iam brings a new channel and login, passed to connect(); a Wi-Fi
	 * drop closes the connection and forgets them.
	 */
	void begin();

	/**
	 * @brief Keeps the broker connection: delivers messages to on_message(), keeps the
	 *        connection alive, sends due reports, and reconnects once the wait is over.
	 *
	 * Called by Network::loop() in the network task. Does nothing while there is no
	 * channel. Blocks for up to MQTT_TIMEOUT_S for the TCP connect and again for the
	 * TLS handshake while connecting.
	 */
	void loop();

	/**
	 * @brief Takes a new channel and login, closing the connection to the previous
	 *        channel, which the server no longer publishes to. loop() connects at once.
	 * @param login The channel and broker login an accepted /iam issued.
	 */
	void connect(const MqttLogin& login);

	/**
	 * @brief Publishes an empty message to "alive/<channel>".
	 * @return false while not connected and subscribed, or when the publish fails.
	 */
	bool publish_alive();

	/**
	 * @brief Registers a callback for when the broker connection is up and subscribed.
	 * @param callback Called in the network task.
	 */
	void on_connected(std::function<void()> callback);

	/**
	 * @brief Registers a callback for when that connection is lost, or is closed because
	 *        Wi-Fi dropped or a new channel arrived.
	 * @param callback Called in the network task.
	 */
	void on_disconnected(std::function<void()> callback);

	private:
	/**
	 * @brief Connects to the broker, subscribes to "<channel>" and publishes "online/<channel>".
	 *
	 * The channel is the client id: the broker accepts the login only with it, and only
	 * for the topics named after it. "offline/<channel>" is the last will, which the broker
	 * publishes when the connection is lost. On success the wait is reset, so a later drop
	 * is retried at once, and the reports' intervals start over. On failure, being connected
	 * but not subscribed included, it disconnects and waits MQTT_RETRY_MS before the next try,
	 * doubling on each further failure up to MQTT_RETRY_MAX_MS.
	 */
	void open();

	/**
	 * @brief Publishes "offline/<channel>" when subscribed, disconnects, and forgets the
	 *        channel and login.
	 */
	void close();

	/**
	 * @brief Takes a message from "<channel>": runs a command, or applies a state change
	 *        with DeviceManager::apply_state().
	 *
	 * A command is {"command": "...", "id": "<id>"}: see run_command(). A state change is
	 * {"state": {"<device id>": {...}, ...}}: every device the server changed at once, applied together.
	 * @param topic The topic it came on.
	 * @param payload The message, JSON.
	 * @param length The message's length, in bytes.
	 */
	void on_message(char* topic, uint8_t* payload, unsigned int length);

	/**
	 * @brief Runs a command from the server: ping, status or restart.
	 * @param command The command's name; an unknown one is logged and ignored.
	 * @param id The command's id, sent back with the answer.
	 */
	void run_command(const char* command, const char* id);

	/**
	 * @brief Answers a ping: publishes {"id": "<id>"} to "alive/<channel>".
	 * @param id The command's id.
	 */
	void answer_ping(const char* id);

	/**
	 * @brief Answers a status request: publishes the board's Wi-Fi network, signal strength,
	 *        chip temperature and uptime to "status/<channel>".
	 *
	 * The answer is {"id": "<id>", "status": {"ssid": "...", "rssi": -60, "temperature": 41.5, "uptime": 3600}}:
	 * rssi in dBm, temperature in °C to one decimal, uptime in s. A chip without a temperature
	 * sensor (the ESP32's was dropped from the chip) sends no temperature.
	 * @param id The command's id.
	 */
	void answer_status(const char* id);

	/**
	 * @brief Answers a restart: publishes {"id": "<id>"} to "offline/<channel>", disconnects
	 *        and restarts the board. Does not return.
	 *
	 * The clean disconnect makes the broker drop the last will, so the answer is the board's
	 * only "offline/<channel>". It waits RESTART_DELAY_MS for the messages to leave first.
	 * @param id The command's id.
	 */
	void restart(const char* id);

	/**
	 * @brief Publishes a command's answer to "<topic>/<channel>".
	 * @param topic The topic before "/<channel>": alive, status or offline.
	 * @param answer The answer, with the command's id.
	 */
	void publish_answer(const char* topic, const JsonDocument& answer);

	/**
	 * @brief Publishes the state of every device whose report is due to "report/<channel>".
	 *
	 * Each report is {"state": {"<device id>": {...}}}: the state as the device writes it,
	 * under its id. A device's first interval starts when this connection first sees it,
	 * as /iam has just sent the state. A failed report is not retried early: the next one
	 * is due anyway.
	 */
	void send_reports();

	/**
	 * @brief Runs the on_connected() callbacks.
	 *
	 * Called once the state change is complete, so a callback sees the new state. Each
	 * callback runs from a copy, as it may register more.
	 */
	void fire_connected();

	/**
	 * @brief Runs the on_disconnected() callbacks.
	 *
	 * Called once the state change is complete, so a callback sees the new state. Each
	 * callback runs from a copy, as it may register more.
	 */
	void fire_disconnected();

	/** @brief How long restart() waits for its answer and the disconnect to leave before restarting, in ms. */
	static constexpr uint32_t RESTART_DELAY_MS = 500;

	/** @brief The TLS connection to the broker, checked against the Mozilla root-CA bundle. */
	WiFiClientSecure secure;

	/** @brief The MQTT client, over `secure`. */
	PubSubClient client;

	/** @brief The channel: the client id and the topic subscribed to. Empty while there is none: wait for the next /iam. */
	String channel;

	/** @brief The broker username issued with the channel. */
	String username;

	/** @brief The broker password issued with the channel. */
	String password;

	/** @brief Connected and subscribed: on_connected has fired. */
	bool subscribed = false;

	/** @brief When the last connect failed, in ms since boot. */
	unsigned long last_try_ms = 0;

	/** @brief The wait before the next try, in ms; 0 = at once. */
	unsigned long wait_ms = 0;

	/** @brief Each reporting device's last report, or when this connection first saw it, in ms since boot. */
	std::map<const IDevice*, unsigned long> reported_ms;

	/** @brief The on_connected() callbacks. */
	std::vector<std::function<void()>> connected_callbacks;

	/** @brief The on_disconnected() callbacks. */
	std::vector<std::function<void()>> disconnected_callbacks;
};

}
