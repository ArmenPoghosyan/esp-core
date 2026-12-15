#include "dht_store.h"

namespace {
	/**
	 * @brief Builds a sensor's key for a setting.
	 * @param name The setting, e.g. "pin".
	 * @param sensor The sensor's number, from 0.
	 * @return The key, e.g. "pin0".
	 */
	String key(const char* name, uint8_t sensor) {
		return name + String(sensor);
	}
}

DHTStore::DHTStore() : Store("dht") {}

uint8_t DHTStore::get_pin(uint8_t sensor) const {
	return get_uint(key("pin", sensor).c_str(), NO_PIN);
}

void DHTStore::set_pin(uint8_t sensor, uint8_t pin) {
	put_uint(key("pin", sensor).c_str(), pin);
}
