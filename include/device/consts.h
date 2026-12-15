#pragma once

#include <cstdint>
#include <variant>

/**
 * @brief The kind of a device.
 *
 * Its number goes to the server as the device's "type".
 */
enum class DeviceType : uint8_t {
	LIGHT = 1,
	SWITCH,
	SENSOR,
};

/**
 * @brief The kind of an ability.
 *
 * Its number goes to the server in the device's "abilities" list.
 */
enum class AbilityType : uint8_t {
	ON_OFF = 1,
	BRIGHTNESS,
	COLOR,
	SPEED_MODE,
	EFFECT_MODE,
	TEMPERATURE,
	HUMIDITY,
};

/**
 * @brief The parts IDevice::to_json() and DeviceManager::to_json() write, combined with |.
 */
enum JsonDeviceFlags : uint8_t {
	/** @brief Each device's "name", "type", and whether it is "passive" and "reportable". */
	JSON_DEVICE_INFO = 1 << 0,

	/** @brief Each device's ability types, as "abilities", and their attributes, such as a mode's "modes". */
	JSON_DEVICE_ABILITIES = 1 << 1,

	/** @brief Each device's "state": the state of each ability, by the ability's name. */
	JSON_DEVICE_STATE = 1 << 2,

	/** @brief The board's name, model, hardware and software versions and MAC address, as "board". DeviceManager only. */
	JSON_BOARD_INFO = 1 << 3,

	/** @brief The devices, as "devices", by id. DeviceManager only. */
	JSON_DEVICE_LIST = 1 << 4,

	/** @brief Every part. */
	JSON_DEVICE_ALL = JSON_DEVICE_INFO | JSON_DEVICE_ABILITIES | JSON_DEVICE_STATE | JSON_BOARD_INFO | JSON_DEVICE_LIST,
};

/**
 * @brief An ability's state, whatever its type.
 *
 * std::monostate means no value, and is written to JSON as null.
 */
using StateValue = std::variant<std::monostate, bool, uint8_t, uint16_t, uint32_t, int32_t, float>;

/**
 * @brief Reads a state as the type it holds.
 * @tparam T The type the state holds, e.g. bool for an OnOff state.
 * @param state The state.
 * @return The value it holds.
 */
template <typename T>
T convert_state(const StateValue& state) {
	return std::get<T>(state);
}
