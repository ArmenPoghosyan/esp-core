#pragma once

#include <Arduino.h>

/**
 * @brief The base of every store: keys and values kept under a namespace of their own.
 *
 * The backend is chosen at build time by MEMORY_TYPE in env.h: NVS through
 * Preferences (the default), EEPROM, or a LittleFS file. With EEPROM and LittleFS
 * every namespace shares one blob, which each call reads, and each change rewrites,
 * in full. Subclasses use the protected methods and never see the backend.
 */
class Store {
	public:
	/**
	 * @brief Opens a namespace.
	 * @param ns The namespace, at most 15 characters. Only the pointer is kept, so it
	 *           must outlive the store.
	 */
	explicit Store(const char* ns);

	/**
	 * @brief Closes the store; what it saved stays saved.
	 */
	virtual ~Store() = default;

	/**
	 * @brief Erases every key of this namespace; other namespaces are kept.
	 */
	void clear();

	protected:
	/**
	 * @brief Tells whether a key is stored.
	 * @param key The key, at most 15 characters.
	 * @return true when it is stored.
	 */
	bool has_key(const char* key) const;

	/**
	 * @brief Erases a key; a key that is not stored is ignored.
	 * @param key The key, at most 15 characters.
	 */
	void remove_key(const char* key);

	/**
	 * @brief Reads a text value.
	 * @param key The key, at most 15 characters.
	 * @param fallback What to return when the key is not stored.
	 * @return The value, or fallback.
	 */
	String get_string(const char* key, const String& fallback = String()) const;

	/**
	 * @brief Saves a text value, replacing any stored under the key.
	 * @param key The key, at most 15 characters.
	 * @param value The value.
	 */
	void put_string(const char* key, const String& value);

	/**
	 * @brief Reads a number.
	 * @param key The key, at most 15 characters.
	 * @param fallback What to return when the key is not stored.
	 * @return The value, or fallback.
	 */
	uint32_t get_uint(const char* key, uint32_t fallback = 0) const;

	/**
	 * @brief Saves a number, replacing any stored under the key.
	 * @param key The key, at most 15 characters.
	 * @param value The value.
	 */
	void put_uint(const char* key, uint32_t value);

	private:
	/** @brief The namespace, as passed to the constructor. */
	const char* ns;
};
