#pragma once

#include "device/ability.h"

/**
 * @brief Whether a device is on. It starts off.
 */
class OnOff : public Ability<AbilityType::ON_OFF, bool> {
	public:
	/**
	 * @brief Creates the ability, named "on_off", off, and registers it with its device.
	 * @param device The device it belongs to.
	 */
	explicit OnOff(IDevice* device) : Ability(device, false, "on_off") {
		//
	}

	/**
	 * @brief Turns the device on.
	 */
	void turn_on() {
		set_state(true);
	}

	/**
	 * @brief Turns the device off.
	 */
	void turn_off() {
		set_state(false);
	}

	/**
	 * @brief Checks whether the device is on.
	 * @return true when it is on.
	 */
	bool is_on() const {
		return get_state();
	}

	/**
	 * @brief Turns the device off when it is on, and on when it is off.
	 */
	void toggle_on_off() {
		set_state(!get_state());
	}
};
