#pragma once

#include "device/device.h"
#include "device/ability/on_off.h"
#include "device/ability/brightness.h"
#include "device/ability/color.h"
#include "device/ability/effect_mode.h"
#include "device/ability/speed_mode.h"
#include "device/modes.h"

#include "led/led.h"
#include "led_strip/led_strip.h"

#include <type_traits>

/**
 * @brief A class representing a light device.
 * This class is a specialization of GenericDevice for devices of type LIGHT.
 */
template<typename... Abilities>
class Light : public GenericDevice<Abilities...> {
	public:
	Light(const char* name) : GenericDevice<Abilities...>(DeviceType::LIGHT, name) {}

	/**
	 * @brief Attaches the light device to a physical LED.
	 * This allows the light device to control the LED based on its state updates.
	 */
	Light& attach_to_led(LED& led) {
		this->led = &led;

		const auto apply_to_led = [this](AbilityType type, const StateValue& value)
			{
				if (!this->led || from_led) return;   // a change that came from the LED is not echoed back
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
	 * @brief Attaches the light device to an addressable LED strip.
	 * On/off, brightness and color follow the device's state; turning the strip
	 * on or off directly updates the device. A light with EffectMode gets every
	 * effect of the strip; its SpeedMode sets the strip's speed.
	 */
	Light& attach_to_led_strip(ILEDStrip& strip) {
		this->led_strip = &strip;

		if constexpr (std::is_base_of_v<EffectMode, Light>) {
			this->EffectMode::set_settings(ILEDStrip::modes());
		}

		const auto apply_to_strip = [this](AbilityType type, const StateValue& value)
			{
				if (!this->led_strip || from_led_strip) return;   // a change that came from the strip is not echoed back
				switch (type) {
					case AbilityType::ON_OFF:
						this->led_strip->set(convert_state<bool>(value));
						break;

					case AbilityType::BRIGHTNESS:
						this->led_strip->set_brightness_percentage(convert_state<int>(value));
						break;

					case AbilityType::COLOR:
						this->led_strip->set_color(convert_state<uint32_t>(value));
						break;

					case AbilityType::EFFECT_MODE:
						this->led_strip->set_mode(convert_state<uint8_t>(value));
						break;

					case AbilityType::SPEED_MODE: {
						// Half, normal and double pace: every 43 steps doubles it.
						const uint8_t speed = convert_state<uint8_t>(value);
						this->led_strip->set_speed(speed == SPEED_SLOW ? 85 : speed == SPEED_FAST ? 171 : 128);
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

		this->led_strip->on_change([this](bool on)
			{
				from_led_strip = true;
				this->OnOff::set_state(on);
				from_led_strip = false;
			}
		);

		return *this;
	}

	private:
	LED* led = nullptr;
	bool from_led = false;
	ILEDStrip* led_strip = nullptr;
	bool from_led_strip = false;
};

typedef Light<OnOff> SimpleLight;
typedef Light<OnOff, Brightness> DimmableLight;
typedef Light<OnOff, Brightness, Color> ColorDimmableLight;
typedef Light<OnOff, Color> ColorLight;
typedef Light<OnOff, Brightness, Color, EffectMode, SpeedMode> ColorDimmableModesLight;   // e.g. on an LED strip
