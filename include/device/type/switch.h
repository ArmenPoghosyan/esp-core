#pragma once

#include "device/device.h"
#include "device/ability/on_off.h"

/**
 * @brief A switch: a device of type SWITCH with the given abilities, e.g. one that drives a relay.
 * @tparam Abilities The switch's abilities, e.g. OnOff.
 */
template<typename... Abilities>
class Switch : public GenericDevice<Abilities...> {
	public:
	/**
	 * @brief Creates the switch and its abilities, and registers it with device_manager.
	 * @param name The switch's name, unique on the board: its id is derived from it.
	 */
	Switch(const char* name) : GenericDevice<Abilities...>(DeviceType::SWITCH, name) {}

	/**
	 * @brief Drives a relay from the switch's on/off state: HIGH when on, LOW when off.
	 *
	 * The pin starts LOW, whatever the switch's state, and follows it from its next change.
	 * @param pin The relay's pin.
	 */
	void attach_to_relay(uint8_t pin) {
		pinMode(pin, OUTPUT);
		digitalWrite(pin, LOW);

		this->on_state_updated([pin](AbilityType type, const StateValue& value) {
			if (type == AbilityType::ON_OFF) {
				const bool* on_off = std::get_if<bool>(&value);
				if (on_off) {
					digitalWrite(pin, *on_off ? HIGH : LOW);
				}
			}
			}
		);
	}
};

/** @brief A switch that turns on and off. */
typedef Switch<OnOff> SimpleSwitch;
