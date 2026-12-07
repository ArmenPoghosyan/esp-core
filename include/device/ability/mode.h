#pragma once

#include "device/ability.h"

#include <algorithm>
#include <vector>

/**
 * @brief The base of every mode ability (SpeedMode, EffectMode, ...): a variable,
 *        e.g. "speed", set to one of the settings the device supports. Settings
 *        are numbers from device/modes.h, which the server shares and names for Google.
 *
 * The supported settings go to the server with the device's abilities, as
 * "modes": {"<variable>": [<setting>, ...]}. A setting the device does not support
 * is refused; until set_settings() it supports none.
 */
template<AbilityType T>
class Mode : public Ability<T, uint8_t> {
	public:
	Mode(IDevice* device, const char* variable) : Ability<T, uint8_t>(device, 0, variable) {}

	/**
	 * @brief Sets the settings the device supports. Unless the current setting is among
	 *        them, the mode moves to `initial`, or to the first of them when that is not.
	 */
	void set_settings(const std::vector<uint8_t>& list, uint8_t initial = 0) {
		settings = list;
		if (!settings.empty() && !supports(this->get_state())) {
			this->set_state(supports(initial) ? initial : settings.front());
		}
	}

	const std::vector<uint8_t>& get_settings() const {
		return settings;
	}

	bool set_state_value(const StateValue& value) override {
		const uint8_t* setting = std::get_if<uint8_t>(&value);
		if (!setting || !supports(*setting)) {
			return false;
		}

		this->set_state(*setting);
		return true;
	}

	void attributes_to_json(JsonObject device) const override {
		const char* variable = this->get_name();
		JsonArray list = device["modes"][variable].to<JsonArray>();
		for (const uint8_t setting : settings) {
			list.add(setting);
		}
	}

	protected:
	bool supports(uint8_t setting) const {
		return std::find(settings.begin(), settings.end(), setting) != settings.end();
	}

	private:
	std::vector<uint8_t> settings;
};
