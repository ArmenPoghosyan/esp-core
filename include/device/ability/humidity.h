#pragma once

#include "device/ability.h"

/**
 * @brief The relative humidity a sensor measures, in whole percent.
 */
class Humidity : public Ability<AbilityType::HUMIDITY, uint8_t> {
	public:
	explicit Humidity(IDevice* device) : Ability(device, 0, "humidity") {}

	void set_humidity(uint8_t percent) {
		set_state(percent > 100 ? 100 : percent);
	}
};
