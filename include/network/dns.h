#pragma once

#include <Arduino.h>

#include <DNSServer.h>
#include <IPAddress.h>

namespace net {

/**
 * @brief Tiny wrapper around DNSServer. In captive mode it answers every query
 *        with the device IP, which makes phones pop the setup page.
 */
class Dns {
	public:
	/**
	 * @brief Starts answering every hostname with an address; does nothing while running.
	 * @param ip The address every hostname resolves to, e.g. the setup access point's.
	 * @param port The UDP port to listen on; 53 by default.
	 */
	void start(const IPAddress& ip, uint16_t port = 53);

	/**
	 * @brief Stops answering; does nothing while stopped.
	 */
	void stop();

	/**
	 * @brief Answers the next pending query, while running. Call from loop().
	 */
	void loop();

	/**
	 * @brief Tells whether it answers queries.
	 * @return true between start() and stop().
	 */
	bool is_running() const;

	private:
	/** @brief The DNS server that answers. */
	DNSServer server;

	/** @brief Whether start() was called and stop() was not since. */
	bool running = false;
};

}
