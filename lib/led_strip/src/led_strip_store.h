#pragma once

#include "store/store.h"

/**
 * @brief Stores each LED strip's pin and LED count in NVS, as set in the setup portal.
 *
 * Strips are numbered from 0, in the order they are declared.
 */
class LEDStripStore : public Store {
	public:
	/** @brief The LED count of a strip that has none set yet. */
	static constexpr uint16_t DEFAULT_COUNT = 30;

	/**
	 * @brief The most LEDs a strip may have. Every LED takes about 16 bytes of
	 *        internal RAM, which the TLS sessions need too.
	 */
	static constexpr uint16_t MAX_COUNT = 500;

	/** @brief The pin of a strip that has none set yet. */
	static constexpr uint8_t NO_PIN = 0xFF;

	/**
	 * @brief Opens the "led_strip" namespace.
	 */
	LEDStripStore();

	/**
	 * @brief Reads a strip's LED count.
	 * @param strip The strip's number, from 0.
	 * @return Its LED count, or DEFAULT_COUNT when none is set.
	 */
	uint16_t get_count(uint8_t strip) const;

	/**
	 * @brief Saves a strip's LED count.
	 * @param strip The strip's number, from 0.
	 * @param count Its LED count.
	 */
	void set_count(uint8_t strip, uint16_t count);

	/**
	 * @brief Reads a strip's data pin.
	 * @param strip The strip's number, from 0.
	 * @return Its pin, or NO_PIN when none is set.
	 */
	uint8_t get_pin(uint8_t strip) const;

	/**
	 * @brief Saves a strip's data pin.
	 * @param strip The strip's number, from 0.
	 * @param pin Its pin.
	 */
	void set_pin(uint8_t strip, uint8_t pin);
};
