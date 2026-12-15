#include "led_strip_store.h"

namespace {
	/**
	 * @brief Builds a strip's key for a setting.
	 * @param name The setting, e.g. "count".
	 * @param strip The strip's number, from 0.
	 * @return The key, e.g. "count0".
	 */
	String key(const char* name, uint8_t strip) {
		return name + String(strip);
	}
}

LEDStripStore::LEDStripStore() : Store("led_strip") {}

uint16_t LEDStripStore::get_count(uint8_t strip) const {
	return get_uint(key("count", strip).c_str(), DEFAULT_COUNT);
}

void LEDStripStore::set_count(uint8_t strip, uint16_t count) {
	put_uint(key("count", strip).c_str(), count);
}

uint8_t LEDStripStore::get_pin(uint8_t strip) const {
	return get_uint(key("pin", strip).c_str(), NO_PIN);
}

void LEDStripStore::set_pin(uint8_t strip, uint8_t pin) {
	put_uint(key("pin", strip).c_str(), pin);
}
