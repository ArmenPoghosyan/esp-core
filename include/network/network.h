#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <memory>

namespace net {
	class Wifi;
	class Dns;
	class CaptivePortal;
	class Http;
	class EspNow;
	class Iam;
	class Mqtt;
	class DeepSleep;
}

/**
 * @brief Project-wide network hub with lazily-created modules.
 *
 * A module (wifi, dns, captive_portal, ...) is constructed the first time it is
 * requested, so unused modules cost nothing. Use the global `network` object,
 * e.g. `network.wifi().connect();`. begin() starts the network task, which
 * drives every created module.
 */
class Network {
	public:
	/**
	 * @brief Builds the hub with no modules.
	 */
	Network();

	/**
	 * @brief Destroys the modules that were created.
	 *
	 * Defined in network.cpp, where the modules' types are complete, as std::unique_ptr needs.
	 */
	~Network();

	/**
	 * @brief Gives the Wi-Fi module, creating it on first use.
	 * @return The Wi-Fi station with its captive mode, status LED and mode button.
	 */
	net::Wifi& wifi();

	/**
	 * @brief Gives the DNS module, creating it on first use.
	 * @return The DNS server that answers every query in captive mode.
	 */
	net::Dns& dns();

	/**
	 * @brief Gives the setup portal, creating it on first use.
	 * @return The setup portal.
	 */
	net::CaptivePortal& captive_portal();

	/**
	 * @brief Gives the HTTP client, creating it on first use.
	 *
	 * On creation it presents the device certificate set in the setup portal, the board's
	 * identity: without it the server refuses /iam. It logs a warning when there is none.
	 * @return The HTTP client.
	 */
	net::Http& http();

	/**
	 * @brief Gives the ESP-NOW module, creating it on first use.
	 * @return The ESP-NOW module.
	 */
	net::EspNow& now();

	/**
	 * @brief Gives the /iam module, creating it on first use.
	 * @return The /iam module.
	 */
	net::Iam& iam();

	/**
	 * @brief Gives the MQTT module, creating it on first use.
	 * @return The MQTT module.
	 */
	net::Mqtt& mqtt();

	/**
	 * @brief Gives the deep sleep (battery mode) module, creating it on first use.
	 * @return The deep sleep module.
	 */
	net::DeepSleep& deep_sleep();

	/**
	 * @brief Starts the configured modules and the network task that drives them.
	 *
	 * Call once from setup(); a second call does nothing. In Wi-Fi mode it begins Wi-Fi
	 * and /iam, then deep sleep when it is enabled, else MQTT.
	 */
	void begin();

	/**
	 * @brief Drives every module that has been created.
	 *
	 * Called by the network task every NETWORK_LOOP_MS. Deep sleep comes last, as it
	 * may not return.
	 */
	void loop();

	private:
	/**
	 * @brief The network task: runs loop() every NETWORK_LOOP_MS, forever.
	 * @param self The Network it drives.
	 */
	static void run(void* self);

	/** @brief The network task, once begun. */
	TaskHandle_t task = nullptr;

	/** @brief The Wi-Fi module, once requested. */
	std::unique_ptr<net::Wifi> wifi_;

	/** @brief The DNS module, once requested. */
	std::unique_ptr<net::Dns> dns_;

	/** @brief The setup portal, once requested. */
	std::unique_ptr<net::CaptivePortal> captive_portal_;

	/** @brief The HTTP client, once requested. */
	std::unique_ptr<net::Http> http_;

	/** @brief The ESP-NOW module, once requested. */
	std::unique_ptr<net::EspNow> now_;

	/** @brief The /iam module, once requested. */
	std::unique_ptr<net::Iam> iam_;

	/** @brief The MQTT module, once requested. */
	std::unique_ptr<net::Mqtt> mqtt_;

	/** @brief The deep sleep module, once requested. */
	std::unique_ptr<net::DeepSleep> deep_sleep_;
};

/** @brief The single, globally-available network hub. */
inline Network network;
