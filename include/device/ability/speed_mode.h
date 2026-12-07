#pragma once

#include "device/ability/mode.h"
#include "device/modes.h"

/**
 * @brief How fast the device goes, e.g. a light's effect: slow, medium or fast (SPEED_*).
 *        It starts at medium.
 */
class SpeedMode : public Mode<AbilityType::SPEED_MODE> {
	public:
	explicit SpeedMode(IDevice* device) : Mode(device, "speed") {
		set_settings({SPEED_SLOW, SPEED_MEDIUM, SPEED_FAST}, SPEED_MEDIUM);
	}

	uint8_t get_speed() const {
		return get_state();
	}

	/**
	 * @brief A SPEED_*; ignored when it is not one.
	 */
	void set_speed(uint8_t speed) {
		set_state_value(StateValue(speed));
	}
};
