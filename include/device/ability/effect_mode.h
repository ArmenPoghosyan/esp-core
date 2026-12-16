#pragma once

#include "device/ability/mode.h"
#include "device/modes.h"

/**
 * @brief The effect a light shows (LIGHT_EFFECT_*).
 *
 * The effects it can show depend on what drives it, which declares them with
 * set_settings(): Light::attach_to_led_strip() does, with every effect of the strip.
 */
class EffectMode : public Mode<AbilityType::EFFECT_MODE> {
	public:
	/**
	 * @brief Creates the mode, named "effect", and registers it with its device.
	 *        It supports no effect until set_settings().
	 * @param device The device it belongs to.
	 */
	explicit EffectMode(IDevice* device) : Mode(device, "effect") {}

	/**
	 * @brief Gets the effect.
	 * @return A LIGHT_EFFECT_*, or 0 before set_settings().
	 */
	uint16_t get_effect() const {
		return get_state();
	}

	/**
	 * @brief Sets the effect, unless the light cannot show it.
	 * @param effect A LIGHT_EFFECT_*.
	 */
	void set_effect(uint16_t effect) {
		set_state_value(StateValue(effect));
	}
};
