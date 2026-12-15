#pragma once

#include "store/store.h"

#include <vector>

/**
 * @brief A Wi-Fi network's name and password.
 */
struct Credentials {
	/** @brief The network's SSID. */
	String ssid;

	/** @brief The network's password; empty for an open network. */
	String password;
};

/**
 * @brief Stores the Wi-Fi credentials in NVS: the primary network and its backups.
 *
 * The credentials are an ordered list: index 0 is the primary network and later
 * entries are backups, tried in order. Removing one keeps the order of the rest.
 *
 * It also remembers which network connected last, so Wi-Fi can try that one first
 * instead of walking the whole list.
 */
class CredentialsStore : public Store {
	public:
	/**
	 * @brief Opens the "wifi" namespace.
	 */
	CredentialsStore();

	/**
	 * @brief Counts the stored networks.
	 * @return The number of networks.
	 */
	size_t count() const;

	/**
	 * @brief Reads every stored network.
	 * @return The networks, the primary first.
	 */
	std::vector<Credentials> get_credentials() const;

	/**
	 * @brief Reads one stored network.
	 * @param index Its place in the list, from 0: 0 is the primary network.
	 * @param out Receives it; left as it is when index is out of range.
	 * @return false when index is out of range.
	 */
	bool get_credentials(size_t index, Credentials& out) const;

	/**
	 * @brief Adds a network at the end of the list, as the last backup.
	 * @param ssid The network's SSID.
	 * @param password Its password; empty for an open network.
	 */
	void add_credentials(const String& ssid, const String& password);

	/**
	 * @brief Removes a stored network; the ones after it move up one place.
	 * @param index Its place in the list, from 0.
	 * @return false when index is out of range.
	 */
	bool remove_credentials(size_t index);

	/**
	 * @brief Removes every stored network, and the one that connected last.
	 */
	void clear_credentials();

	/**
	 * @brief Reads the network that connected most recently.
	 * @return Its SSID, or empty when none has connected yet.
	 */
	String get_last_connected() const;

	/**
	 * @brief Records the network that connected most recently.
	 *
	 * Writes NVS only when it changed, to spare the flash.
	 * @param ssid Its SSID.
	 */
	void set_last_connected(const String& ssid);
};
