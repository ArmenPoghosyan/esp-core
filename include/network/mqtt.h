#pragma once

#include <Arduino.h>
#include <PubSubClient.h>
#include <WiFiClientSecure.h>

#include <functional>
#include <vector>

namespace net {

/**
 * @brief Receives state changes from the server over MQTT (TLS). Configured in env.h.
 *
 * Iam hands over the channel from every accepted /iam with connect(). The module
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
 * publish_alive() sends "alive/<channel>". These topics differ from "<channel>",
 * so the board does not receive its own messages.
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

	void connect(const String& channel);   // replaces any previous channel; loop() connects
	bool publish_alive();                  // publish to "alive/<channel>"; false while not connected and subscribed

	void on_connected(std::function<void()> callback);      // connected to the broker and subscribed
	void on_disconnected(std::function<void()> callback);   // that connection was lost or closed

	private:
	void open();    // connect to the broker and subscribe; on failure, schedule the next try
	void close();   // disconnect and forget the channel
	void on_message(char* topic, uint8_t* payload, unsigned int length);

	void fire_connected();      // runs the on_connected callbacks
	void fire_disconnected();   // runs the on_disconnected callbacks

	WiFiClientSecure secure;
	PubSubClient client;

	String channel;                 // empty = none: wait for the next /iam
	bool subscribed = false;        // connected and subscribed: on_connected has fired
	unsigned long last_try_ms = 0;
	unsigned long wait_ms = 0;      // before the next try, 0 = at once

	std::vector<std::function<void()>> connected_callbacks;
	std::vector<std::function<void()>> disconnected_callbacks;
};

}
