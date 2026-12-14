#pragma once

#include "device/device.h"
#include "device/ability/on_off.h"

/**
 * @brief A class representing a switch device.
 * This class is a specialization of GenericDevice for devices of type SWITCH.
 */
template<typename... Abilities>
class Switch : public GenericDevice<Abilities...> {
	public:
	Switch(const char* name) : GenericDevice<Abilities...>(DeviceType::SWITCH, name) {}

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

typedef Switch<OnOff> SimpleSwitch;
