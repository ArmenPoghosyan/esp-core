#pragma once

#include "device/ability.h"

/**
 * @brief How bright a light is, in % (0-100). It starts at 0.
 */
class Brightness : public Ability<AbilityType::BRIGHTNESS, int> {
	public:
	/**
	 * @brief Creates the ability, named "brightness", at 0 %, and registers it with its device.
	 * @param device The device it belongs to.
	 */
	explicit Brightness(IDevice* device) : Ability(device, 0, "brightness") {
		//
	}

	/**
	 * @brief Gets the brightness.
	 * @return The brightness, in % (0-100).
	 */
	int get_brightness() const {
		return get_state();
	}

	/**
	 * @brief Sets the brightness.
	 * @param value The brightness, in %: below 0 counts as 0, above 100 as 100.
	 */
	void set_brightness(int value) {
		if (value < 0) {
			value = 0;
		}

		if (value > 100) {
			value = 100;
		}

		set_state(value);
	}
};
