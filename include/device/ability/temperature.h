#pragma once

#include "device/ability.h"

/**
 * @brief The temperature a sensor measures, in °C.
 */
class Temperature : public Ability<AbilityType::TEMPERATURE, float> {
	public:
	explicit Temperature(IDevice* device) : Ability(device, 0.0f, "temperature") {}

	void set_temperature(float celsius) {
		set_state(celsius);
	}
};
