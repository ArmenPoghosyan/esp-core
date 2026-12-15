#pragma once

#include "device/consts.h"
#include "device/manager.h"

#include <Arduino.h>
#include <ArduinoJson.h>

#include <functional>
#include <vector>

class AbilityBase;

/**
 * @brief An ability's type and state, as IDevice::get_ability_states() lists them.
 */
struct AbilityState {
	/** @brief The ability's type. */
	AbilityType type;

	/** @brief The ability's state. */
	StateValue value;
};

/**
 * @brief The base of every device: a thing on the board, such as a light or a sensor,
 *        with abilities whose state the server reads and sets.
 *
 * A device registers itself with device_manager when constructed and unregisters when
 * destroyed. Its id is derived from the board's MAC and the device's name, so it is the
 * same on every boot; two devices of a board need different names. Devices are built
 * on GenericDevice, through its types: Light, Switch and Sensor.
 */
class IDevice {
	private:
	friend class AbilityBase;

	/** @brief The device's type. */
	DeviceType type;

	/** @brief The device's name, which its id is derived from. */
	const char* name;

	/** @brief The device's id: DEVICE_ID_LENGTH digits, from generate_id(). */
	uint64_t id;

	/** @brief Whether the device only sends data and is never commanded: see make_passive(). */
	bool passive = false;

	/** @brief Whether the device reports its own changes to the server: see make_reportable(). */
	bool reportable = false;

	/** @brief How often the state is sent to the server, in s; 0 = no periodic report. */
	uint32_t report_interval = 0;

	/** @brief The device's abilities, in the order they registered. */
	std::vector<AbilityBase*> abilities;

	/** @brief The on_state_updated() callbacks. */
	std::vector<std::function<void(AbilityType, const StateValue&)>> state_update_listeners;

	/**
	 * @brief Derives the device's id from the board's MAC and the device's name.
	 *
	 * Hashes (FNV-1a) the MAC's bytes and then the name. The MAC is the factory one
	 * (eFuse), so it never changes and no two chips share it.
	 * @return The id: DEVICE_ID_LENGTH digits.
	 */
	uint64_t generate_id() const;

	public:
	/**
	 * @brief Creates the device and registers it with device_manager.
	 * @param type The device's type.
	 * @param name The device's name, unique on the board: its id is derived from it.
	 */
	IDevice(DeviceType type, const char* name);

	/**
	 * @brief Unregisters the device from device_manager.
	 */
	virtual ~IDevice();

	/**
	 * @brief Gets the device's type.
	 * @return Its type.
	 */
	DeviceType get_type() const;

	/**
	 * @brief Gets the device's name.
	 * @return Its name.
	 */
	const char* get_name() const;

	/**
	 * @brief Gets the device's id.
	 * @return Its id: DEVICE_ID_LENGTH digits, the same on every boot.
	 */
	uint64_t get_id() const;

	/**
	 * @brief Marks the device as passive (a sensor, a camera): it only sends data
	 *        and is never commanded. Actionable (the default) devices are commanded.
	 * @return The device, to chain calls.
	 */
	IDevice& make_passive();

	/**
	 * @brief Makes an actionable device report its own changes (a wall button, a remote)
	 *        to the server, which is otherwise the only one to change it.
	 * @return The device, to chain calls.
	 */
	IDevice& make_reportable();

	/**
	 * @brief Sends the device's state (a sensor's readings) to the server periodically
	 *        while the board is connected over MQTT.
	 *
	 * The server keeps it for a passive or reportable device only.
	 * @param seconds The interval, in s; 0 = never.
	 * @return The device, to chain calls.
	 */
	IDevice& report_every(uint32_t seconds);

	/**
	 * @brief Checks whether the device is passive: see make_passive().
	 * @return true when it is passive.
	 */
	bool is_passive() const;

	/**
	 * @brief Checks whether the device reports its own changes: see make_reportable().
	 * @return true when it is reportable.
	 */
	bool is_reportable() const;

	/**
	 * @brief Gets how often the device's state is sent to the server: see report_every().
	 * @return The interval, in s; 0 = no periodic report.
	 */
	uint32_t get_report_interval() const;

	/**
	 * @brief Adds an ability to the device. AbilityBase() calls it.
	 * @param ability The ability; nullptr is ignored.
	 */
	void register_ability(AbilityBase* ability);

	/**
	 * @brief Lists the device's abilities.
	 * @return The abilities, in the order they registered.
	 */
	const std::vector<AbilityBase*>& get_abilities() const;

	/**
	 * @brief Gets the current state of each of the device's abilities.
	 * @return Each ability's type and state, in the order they registered.
	 */
	std::vector<AbilityState> get_ability_states() const;

	/**
	 * @brief Registers a callback for every change of an ability's state.
	 * @param callback Called with the ability's type and its new state.
	 */
	void on_state_updated(std::function<void(AbilityType, const StateValue&)> callback);

	/**
	 * @brief Writes the device into `json`, e.g. an object inside a larger document.
	 * @param json The object to write into.
	 * @param flags Which parts to write: JSON_DEVICE_INFO, JSON_DEVICE_ABILITIES
	 *              and JSON_DEVICE_STATE, combined with |.
	 */
	void to_json(JsonObject json, uint8_t flags = JSON_DEVICE_ALL) const;

	/**
	 * @brief Writes the device as JSON text, as to_json(JsonObject, uint8_t).
	 * @param flags Which parts to write: JSON_DEVICE_INFO, JSON_DEVICE_ABILITIES
	 *              and JSON_DEVICE_STATE, combined with |.
	 * @return The JSON text.
	 */
	String to_json(uint8_t flags = JSON_DEVICE_ALL) const;

	/**
	 * @brief Applies a state object as written by to_json(JSON_DEVICE_STATE),
	 *        e.g. {"on_off": true, "brightness": 50}.
	 *
	 * Only abilities the device has are changed: an unknown name, or a value
	 * of the wrong type for the ability, is skipped and logged.
	 * @param state The state object: each ability's new state, by the ability's name.
	 * @return true when every item was applied.
	 */
	bool from_json(JsonObjectConst state);

	/**
	 * @brief Applies a state object from JSON text, as from_json(JsonObjectConst).
	 * @param state The JSON text.
	 * @return false when the text is not a JSON object or an item was not applied.
	 */
	bool from_json(const String& state);

	protected:
	/**
	 * @brief Runs the on_state_updated() callbacks. An ability calls it on each change
	 *        of its state.
	 * @param type The ability's type.
	 * @param value Its new state.
	 */
	void notify_state_updated(AbilityType type, const StateValue& value);
};

/**
 * @brief A device with the given abilities: it inherits each of them, and each
 *        registers itself with the device.
 *
 * The base of Light, Switch and Sensor.
 * @tparam Abilities The device's abilities, e.g. OnOff, Brightness.
 */
template<typename... Abilities>
class GenericDevice : public IDevice, public Abilities... {
	public:
	/**
	 * @brief Creates the device and its abilities, and registers the device with device_manager.
	 * @param type The device's type.
	 * @param name The device's name, unique on the board: its id is derived from it.
	 */
	GenericDevice(DeviceType type, const char* name) : IDevice(type, name), Abilities(this)... {
		//
	}

	/**
	 * @brief Registers the device with the device manager.
	 *
	 * IDevice() already does: a second registration passes each state change on twice.
	 */
	void register_device() {
		device_manager.register_device(this);
	}
};
