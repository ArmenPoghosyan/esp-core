#pragma once

#include <Arduino.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h>

#include <functional>
#include <map>
#include <vector>

#include "network/iam.h"

class IDevice;

namespace net {

/**
 * @brief Receives state changes from the server over MQTT (TLS). Configured in env.h.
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
 * The board logs in with the username and password /iam issued with the channel,
 * and the channel as its client id. The broker (Mosquitto's dynamic security
 * plugin) accepts that login only with that client id, and lets it subscribe
 * only to "<client id>" and publish only to "alive|online|offline|report/<client id>":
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
	Mqtt();

	void begin();   // call once; Network::begin() does in Wi-Fi mode
	void loop();

	void connect(const MqttLogin& login);   // replaces any previous channel and login; loop() connects
	bool publish_alive();                  // publish to "alive/<channel>"; false while not connected and subscribed

	void on_connected(std::function<void()> callback);      // connected to the broker and subscribed
	void on_disconnected(std::function<void()> callback);   // that connection was lost or closed

	private:
	void open();    // connect to the broker and subscribe; on failure, schedule the next try
	void close();   // disconnect and forget the channel and login
	void on_message(char* topic, uint8_t* payload, unsigned int length);
	void send_reports();   // publish the state of every device whose report is due

	void fire_connected();      // runs the on_connected callbacks
	void fire_disconnected();   // runs the on_disconnected callbacks

	WiFiClientSecure secure;
	PubSubClient client;

	String channel;                 // empty = none: wait for the next /iam
	String username;                // the broker login issued with the channel
	String password;
	bool subscribed = false;        // connected and subscribed: on_connected has fired
	unsigned long last_try_ms = 0;
	unsigned long wait_ms = 0;      // before the next try, 0 = at once
	std::map<const IDevice*, unsigned long> reported_ms;   // each reporting device's last report, or this connection's start

	std::vector<std::function<void()>> connected_callbacks;
	std::vector<std::function<void()>> disconnected_callbacks;
};

}
