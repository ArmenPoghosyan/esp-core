#pragma once

#include "device/ability.h"

/**
 * @brief A light's color, as 0xRRGGBB. It starts at 0, black.
 */
class Color : public Ability<AbilityType::COLOR, uint32_t> {
	public:
	/**
	 * @brief Creates the ability, named "color", black, and registers it with its device.
	 * @param device The device it belongs to.
	 */
	explicit Color(IDevice* device) : Ability(device, 0, "color") {
		//
	}

	/**
	 * @brief Gets the color.
	 * @return The color, as 0xRRGGBB.
	 */
	uint32_t get_color() const {
		return get_state();
	}

	/**
	 * @brief Sets the color.
	 * @param color The color, as 0xRRGGBB.
	 */
	void set_color(uint32_t color) {
		set_state(color);
	}
};
