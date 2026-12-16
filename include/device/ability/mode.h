#pragma once

#include "device/ability.h"

#include <algorithm>
#include <vector>

/**
 * @brief The base of every mode ability (SpeedMode, EffectMode, ...): a variable,
 *        e.g. "speed", set to one of the settings the device supports.
 *
 * Settings are 16-bit numbers from device/modes.h, which the server shares and names for
 * Google. The supported settings go to the server with the device's abilities, as
 * "modes": {"<variable>": [<setting>, ...]}. A setting the device does not support
 * is refused; until set_settings() it supports none.
 * @tparam T The ability's type.
 */
template<AbilityType T>
class Mode : public Ability<T, uint16_t> {
	public:
	/**
	 * @brief Creates the mode, at setting 0, and registers it with its device.
	 * @param device The device it belongs to.
	 * @param variable The mode's name, e.g. "speed": its key in the device's JSON state and in "modes".
	 */
	Mode(IDevice* device, const char* variable) : Ability<T, uint16_t>(device, 0, variable) {}

	/**
	 * @brief Sets the settings the device supports.
	 *
	 * Unless the current setting is among them, the mode moves to `initial`, or to the
	 * first of them when `initial` is not among them either. An empty list moves nothing.
	 * @param list The supported settings, from device/modes.h.
	 * @param initial The setting to move to; by default the first of `list`.
	 */
	void set_settings(const std::vector<uint16_t>& list, uint16_t initial = 0) {
		settings = list;
		if (!settings.empty() && !supports(this->get_state())) {
			this->set_state(supports(initial) ? initial : settings.front());
		}
	}

	/**
	 * @brief Gets the settings the device supports.
	 * @return The settings, as given to set_settings().
	 */
	const std::vector<uint16_t>& get_settings() const {
		return settings;
	}

	/**
	 * @brief Sets the setting, unless the device does not support it.
	 * @param value The new setting, as a uint16_t.
	 * @return false when the value is not a uint16_t or not a supported setting.
	 */
	bool set_state_value(const StateValue& value) override {
		const uint16_t* setting = std::get_if<uint16_t>(&value);
		if (!setting || !supports(*setting)) {
			return false;
		}

		this->set_state(*setting);
		return true;
	}

	/**
	 * @brief Adds the supported settings to the device's JSON, as "modes": {"<variable>": [<setting>, ...]}.
	 * @param device The device's JSON object.
	 */
	void attributes_to_json(JsonObject device) const override {
		const char* variable = this->get_name();
		JsonArray list = device["modes"][variable].to<JsonArray>();
		for (const uint16_t setting : settings) {
			list.add(setting);
		}
	}

	protected:
	/**
	 * @brief Checks whether the device supports a setting.
	 * @param setting The setting.
	 * @return true when it is among the supported settings.
	 */
	bool supports(uint16_t setting) const {
		return std::find(settings.begin(), settings.end(), setting) != settings.end();
	}

	private:
	/** @brief The settings the device supports: see set_settings(). */
	std::vector<uint16_t> settings;
};
