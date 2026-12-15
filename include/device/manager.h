#pragma once

#include "device/consts.h"

#include <Arduino.h>
#include <ArduinoJson.h>

#include <functional>
#include <map>
#include <vector>

class IDevice;

/**
 * @brief Keeps every device of the board, by id, and the latest state of their
 *        abilities, and writes the board and its devices as JSON for the server.
 *
 * There is one, device_manager. Every IDevice registers itself with it when constructed.
 */
class DeviceManager {
	private:
	/** @brief Every registered device, by id. */
	std::map<uint64_t, IDevice*> devices;

	/** @brief The state each ability of a device last changed to, by device and then by ability type. */
	std::map<const IDevice*, std::map<AbilityType, StateValue>> states;

	/** @brief The on_device_state_updated() callbacks. */
	std::vector<std::function<void(const IDevice&, AbilityType, const StateValue&)>> device_state_update_listeners;

	public:
	/**
	 * @brief Gets the one device manager.
	 *
	 * Built on first use, so devices that are global objects of other files can
	 * register before this file's globals are constructed.
	 * @return The device manager.
	 */
	static DeviceManager& instance();

	/**
	 * @brief Adds a device, by its id, and passes each change of its abilities' state
	 *        to notify_device_state_updated(). IDevice() calls it.
	 *
	 * A device with the id of one already registered replaces it.
	 * @param device The device; nullptr is ignored.
	 */
	void register_device(IDevice* device);

	/**
	 * @brief Removes a device and the states kept for it. ~IDevice() calls it.
	 * @param device The device; nullptr is ignored.
	 */
	void unregister_device(IDevice* device);

	/**
	 * @brief Finds a device by id.
	 * @param id The device's id.
	 * @return The device, or nullptr when none has that id.
	 */
	IDevice* get_device(uint64_t id) const;

	/**
	 * @brief Lists every registered device.
	 * @return The devices, by id.
	 */
	const std::map<uint64_t, IDevice*>& get_devices() const;

	/**
	 * @brief Gets the state each ability of a device last changed to.
	 * @param device The device.
	 * @return The states, by ability type, or nullptr when no ability of the device has
	 *         changed since it registered.
	 */
	const std::map<AbilityType, StateValue>* get_device_states(const IDevice* device) const;

	/**
	 * @brief Registers a callback for every change of any device's ability state.
	 * @param callback Called with the device, the ability's type and its new state.
	 */
	void on_device_state_updated(std::function<void(const IDevice&, AbilityType, const StateValue&)> callback);

	/**
	 * @brief Keeps a device's new ability state and runs the on_device_state_updated() callbacks.
	 * @param device The device.
	 * @param type The ability's type.
	 * @param value Its new state.
	 */
	void notify_device_state_updated(const IDevice& device, AbilityType type, const StateValue& value);

	/**
	 * @brief Formats the board's factory (eFuse) MAC address.
	 * @return The address, e.g. "A1:B2:C3:D4:E5:F6".
	 */
	String get_mac_address() const;

	/**
	 * @brief Builds the board's name for its setup access point and its Wi-Fi hostname.
	 * @return WIFI_AP_PREFIX, a "-" and the MAC's last two bytes in hex, e.g. "<prefix>-E5F6".
	 */
	String get_ap_name() const;

	/**
	 * @brief Gets the board's model, as the Arduino core names it.
	 * @return ARDUINO_BOARD, or "unknown" when the core does not define it.
	 */
	const char* get_board_name() const;

	/**
	 * @brief Gets the chip family the firmware is built for.
	 * @return "ESP32", "ESP8266" or "unknown".
	 */
	const char* get_platform() const;

	/**
	 * @brief Writes the board and its devices as a JSON document.
	 * @param flags Which parts to write, combined with |: JSON_BOARD_INFO writes "board",
	 *              JSON_DEVICE_LIST writes "devices", and the other JsonDeviceFlags choose
	 *              what each device in it includes.
	 * @return The document, e.g. {"board": {...}, "devices": {"<device id>": {...}, ...}}.
	 */
	JsonDocument to_json_document(uint8_t flags = JSON_DEVICE_ALL) const;

	/**
	 * @brief Writes the board and its devices as JSON text, as to_json_document().
	 * @param flags Which parts to write: see to_json_document().
	 * @return The JSON text.
	 */
	String to_json(uint8_t flags = JSON_DEVICE_ALL) const;

	/**
	 * @brief Applies {"<device id>": {"on_off": true, ...}, ...}: each object to
	 *        the device with that id, as IDevice::from_json(). Unknown ids are skipped.
	 * @param state The new states, by device id.
	 */
	void apply_state(JsonObjectConst state);
};

/** @brief The device manager: DeviceManager::instance(). */
extern DeviceManager& device_manager;
