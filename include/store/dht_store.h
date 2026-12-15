#pragma once

#include "store/store.h"

/**
 * @brief Stores each DHT11 sensor's data pin in NVS, set in the captive portal.
 *        Sensors are numbered from 0, in the order they are declared.
 */
class DHTStore : public Store {
	public:
	static constexpr uint8_t NO_PIN = 0xFF;   // until one is set

	DHTStore();

	uint8_t get_pin(uint8_t sensor) const;
	void set_pin(uint8_t sensor, uint8_t pin);
};
