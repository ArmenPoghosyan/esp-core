#pragma once

#include "device/device.h"
#include "device/ability/on_off.h"
#include "device/ability/brightness.h"
#include "device/ability/color.h"
#include "device/ability/effect_mode.h"
#include "device/ability/speed_mode.h"
#include "device/modes.h"

#include "led/led.h"

#include <type_traits>

/**
 * @brief A light: a device of type LIGHT with the given abilities.
 *
 * It can drive an LED (attach_to_led()) or an addressable LED strip
 * (attach_to_led_strip()). The typedefs below name the usual sets of abilities.
 * @tparam Abilities The light's abilities, e.g. OnOff, Brightness. attach_to_led() and
 *                   attach_to_led_strip() need OnOff among them.
 */
template<typename... Abilities>
class Light : public GenericDevice<Abilities...> {
	public:
	/**
	 * @brief Creates the light and its abilities, and registers it with device_manager.
	 * @param name The light's name, unique on the board: its id is derived from it.
	 */
	Light(const char* name) : GenericDevice<Abilities...>(DeviceType::LIGHT, name) {}

	/**
	 * @brief Attaches the light to a physical LED, which then follows its on/off and
	 *        brightness, starting from the current state.
	 *
	 * Turning the LED on or off directly updates the light.
	 * @param led The LED.
	 * @return The light, to chain calls.
	 */
	Light& attach_to_led(LED& led) {
		this->led = &led;

		const auto apply_to_led = [this](AbilityType type, const StateValue& value)
			{
				// A change that came from the LED is not echoed back.
				if (!this->led || from_led) return;
				switch (type) {
					case AbilityType::ON_OFF:
						this->led->set(convert_state<bool>(value));
						break;

					case AbilityType::BRIGHTNESS:
						this->led->set_brightness_percentage(convert_state<int>(value));
						break;

					default: break;
				}
			}
			//
		;

		for (const AbilityState& state : this->get_ability_states()) {
			apply_to_led(state.type, state.value);
		}

		this->on_state_updated(apply_to_led);

		this->led->on_change([this](bool on)
			{
				from_led = true;
				this->OnOff::set_state(on);
				from_led = false;
			}
		);

		return *this;
	}

	/**
	 * @brief Attaches the light to an addressable LED strip (an LEDStrip<> of the
	 *        led_strip library), which then follows its state, starting from the
	 *        current one.
	 *
	 * On/off, brightness and color follow the device's state; turning the strip
	 * on or off directly updates the device. A light with EffectMode gets every
	 * effect of the strip; its SpeedMode sets the strip's speed.
	 *
	 * A template, so this header does not include the strip's: a program that
	 * attaches no strip builds without the led_strip library and FastLED.
	 * @tparam Strip The strip's type, an LEDStrip<>.
	 * @param strip The strip.
	 * @return The light, to chain calls.
	 */
	template<typename Strip>
	Light& attach_to_led_strip(Strip& strip) {
		if constexpr (std::is_base_of_v<EffectMode, Light>) {
			this->EffectMode::set_settings(Strip::modes());
		}

		const auto apply_to_strip = [this, &strip](AbilityType type, const StateValue& value)
			{
				// A change that came from the strip is not echoed back.
				if (from_led_strip) return;
				switch (type) {
					case AbilityType::ON_OFF:
						strip.set(convert_state<bool>(value));
						break;

					case AbilityType::BRIGHTNESS:
						strip.set_brightness_percentage(convert_state<int>(value));
						break;

					case AbilityType::COLOR:
						strip.set_color(convert_state<uint32_t>(value));
						break;

					case AbilityType::EFFECT_MODE:
						strip.set_mode(convert_state<uint16_t>(value));
						break;

					case AbilityType::SPEED_MODE: {
						// Half, normal and double pace: every 43 steps doubles it.
						const uint16_t speed = convert_state<uint16_t>(value);
						strip.set_speed(speed == SPEED_SLOW ? 85 : speed == SPEED_FAST ? 171 : 128);
						break;
					}

					default: break;
				}
			}
			//
		;

		for (const AbilityState& state : this->get_ability_states()) {
			apply_to_strip(state.type, state.value);
		}

		this->on_state_updated(apply_to_strip);

		strip.on_change([this](bool on)
			{
				from_led_strip = true;
				this->OnOff::set_state(on);
				from_led_strip = false;
			}
		);

		return *this;
	}

	private:
	/** @brief The LED set by attach_to_led(), or nullptr. */
	LED* led = nullptr;

	/** @brief True while a change that came from the LED is applied, so it is not echoed back. */
	bool from_led = false;

	/** @brief True while a change that came from the LED strip is applied, so it is not echoed back. */
	bool from_led_strip = false;
};

/** @brief A light that turns on and off. */
typedef Light<OnOff> SimpleLight;

/** @brief A light that turns on and off and dims. */
typedef Light<OnOff, Brightness> DimmableLight;

/** @brief A light that turns on and off, dims and changes color. */
typedef Light<OnOff, Brightness, Color> ColorDimmableLight;

/** @brief A light that turns on and off and changes color. */
typedef Light<OnOff, Color> ColorLight;

/** @brief A light that turns on and off, dims, changes color and shows effects at a speed, e.g. on an LED strip. */
typedef Light<OnOff, Brightness, Color, EffectMode, SpeedMode> ColorDimmableModesLight;
