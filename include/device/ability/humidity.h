#pragma once

#include "device/ability.h"

/**
 * @brief The relative humidity a sensor measures, in whole % (0-100).
 */
class Humidity : public Ability<AbilityType::HUMIDITY, uint8_t> {
	public:
	/**
	 * @brief Creates the ability, named "humidity", at 0 %, and registers it with its device.
	 * @param device The device it belongs to.
	 */
	explicit Humidity(IDevice* device) : Ability(device, 0, "humidity") {}

	/**
	 * @brief Sets the humidity.
	 * @param percent The relative humidity, in %: above 100 counts as 100.
	 */
	void set_humidity(uint8_t percent) {
		set_state(percent > 100 ? 100 : percent);
	}
};
