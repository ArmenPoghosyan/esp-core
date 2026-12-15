#pragma once

#include "device/ability.h"

/**
 * @brief The temperature a sensor measures, in °C.
 */
class Temperature : public Ability<AbilityType::TEMPERATURE, float> {
	public:
	/**
	 * @brief Creates the ability, named "temperature", at 0 °C, and registers it with its device.
	 * @param device The device it belongs to.
	 */
	explicit Temperature(IDevice* device) : Ability(device, 0.0f, "temperature") {}

	/**
	 * @brief Sets the temperature.
	 * @param celsius The temperature, in °C.
	 */
	void set_temperature(float celsius) {
		set_state(celsius);
	}
};
