#pragma once

#include "store/store.h"

/**
 * @brief Stores each DHT11 sensor's data pin in NVS, as set in the setup portal.
 *
 * Sensors are numbered from 0, in the order they are declared.
 */
class DHTStore : public Store {
	public:
	/** @brief The pin of a sensor that has none set yet. */
	static constexpr uint8_t NO_PIN = 0xFF;

	/**
	 * @brief Opens the "dht" namespace.
	 */
	DHTStore();

	/**
	 * @brief Reads a sensor's data pin.
	 * @param sensor The sensor's number, from 0.
	 * @return Its pin, or NO_PIN when none is set.
	 */
	uint8_t get_pin(uint8_t sensor) const;

	/**
	 * @brief Saves a sensor's data pin.
	 * @param sensor The sensor's number, from 0.
	 * @param pin Its pin.
	 */
	void set_pin(uint8_t sensor, uint8_t pin);
};
