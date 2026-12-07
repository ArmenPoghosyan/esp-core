#pragma once

#include "store/store.h"

/**
 * @brief Stores each LED strip's settings in NVS, set in the captive portal:
 *        its pin and LED count. Strips are numbered from 0, in the order they are declared.
 */
class LEDStripStore : public Store {
	public:
	static constexpr uint16_t DEFAULT_COUNT = 30;   // until one is set
	// Every LED takes about 16 bytes of internal RAM, which the TLS sessions need too.
	static constexpr uint16_t MAX_COUNT = 500;
	static constexpr uint8_t NO_PIN = 0xFF;          // until one is set

	LEDStripStore();

	uint16_t get_count(uint8_t strip) const;
	void set_count(uint8_t strip, uint16_t count);

	uint8_t get_pin(uint8_t strip) const;
	void set_pin(uint8_t strip, uint8_t pin);
};
