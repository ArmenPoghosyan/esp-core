#pragma once

#include "device/ability/mode.h"
#include "device/modes.h"

/**
 * @brief How fast the device goes, e.g. a light's effect: slow, medium or fast (SPEED_*).
 *
 * It supports all three and starts at medium.
 */
class SpeedMode : public Mode<AbilityType::SPEED_MODE> {
	public:
	/**
	 * @brief Creates the mode, named "speed", at SPEED_MEDIUM, and registers it with its device.
	 * @param device The device it belongs to.
	 */
	explicit SpeedMode(IDevice* device) : Mode(device, "speed") {
		set_settings({SPEED_SLOW, SPEED_MEDIUM, SPEED_FAST}, SPEED_MEDIUM);
	}

	/**
	 * @brief Gets the speed.
	 * @return A SPEED_*.
	 */
	uint16_t get_speed() const {
		return get_state();
	}

	/**
	 * @brief Sets the speed, unless it is not a SPEED_*.
	 * @param speed A SPEED_*.
	 */
	void set_speed(uint16_t speed) {
		set_state_value(StateValue(speed));
	}
};
