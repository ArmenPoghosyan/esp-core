#pragma once

#include "device/device.h"

/**
 * @brief The base of every ability: one part of a device's state, such as on/off or
 *        brightness, that the server reads and sets by the ability's name.
 *
 * An ability registers itself with its device when constructed, and tells the device
 * of each change of its state, which passes it on to its on_state_updated() callbacks.
 * Abilities are built on Ability.
 */
class AbilityBase {
	private:
	/** @brief The device the ability belongs to, or nullptr. */
	IDevice* device;

	/** @brief The ability's type. */
	AbilityType type;

	public:
	/**
	 * @brief Creates the ability and registers it with its device.
	 * @param device The device it belongs to, or nullptr for none.
	 * @param type The ability's type.
	 */
	AbilityBase(IDevice* device, AbilityType type);

	/**
	 * @brief Destroys the ability.
	 */
	virtual ~AbilityBase() = default;

	/**
	 * @brief Gets the ability's type.
	 * @return Its type.
	 */
	AbilityType get_type() const;

	/**
	 * @brief Gets the ability's name: its key in the device's JSON state.
	 * @return Its name, e.g. "on_off".
	 */
	virtual const char* get_name() const = 0;

	/**
	 * @brief Gets the state, whatever its type.
	 * @return The state.
	 */
	virtual StateValue get_state_value() const = 0;

	/**
	 * @brief Sets the state, unless the ability refuses the value.
	 * @param value The new state.
	 * @return false when the value is refused, e.g. as not of the ability's type.
	 */
	virtual bool set_state_value(const StateValue& value) = 0;

	/**
	 * @brief Sets the state from a JSON value.
	 * @param value The value, e.g. true for OnOff.
	 * @return false when the value is not of this ability's type.
	 */
	virtual bool set_state_from_json(JsonVariantConst value) = 0;

	/**
	 * @brief Adds the ability's attributes to the device's JSON representation.
	 *
	 * Adds none by default; a mode adds the settings it supports.
	 * @param device The device's JSON object.
	 */
	virtual void attributes_to_json(JsonObject device) const {}

	protected:
	/**
	 * @brief Gets the device the ability belongs to.
	 * @return The device, or nullptr.
	 */
	IDevice* get_device() const;

	/**
	 * @brief Tells the device that the state changed: it passes the change on to its
	 *        on_state_updated() callbacks. Does nothing without a device.
	 * @param value The new state.
	 */
	void notify_state_changed(const StateValue& value);
};

/**
 * @brief An ability whose state is of one type.
 *
 * Setting the state to the value it already has changes nothing and notifies no one.
 * @tparam T The ability's type.
 * @tparam TState The type of its state: one of StateValue's types.
 */
template<AbilityType T, typename TState>
class Ability : public AbilityBase {
	protected:
	/** @brief The current state. */
	TState state;

	/** @brief The ability's name: its key in the device's JSON state. */
	const char* name;

	public:
	/**
	 * @brief Creates the ability and registers it with its device.
	 * @param device The device it belongs to, or nullptr for none.
	 * @param initial_state The state it starts in. Notifies no one.
	 * @param ability_name The ability's name: its key in the device's JSON state, e.g. "on_off".
	 */
	Ability(IDevice* device, const TState& initial_state = TState(), const char* ability_name = "") : AbilityBase(device, T), state(initial_state), name(ability_name) {}

	/**
	 * @brief Gets the state.
	 * @return The state.
	 */
	TState get_state() const {
		return state;
	}

	/**
	 * @brief Gets the ability's name: its key in the device's JSON state.
	 * @return Its name, e.g. "on_off".
	 */
	const char* get_name() const override {
		return name;
	}

	/**
	 * @brief Sets the state and tells the device, unless the state already has that value.
	 * @param value The new state.
	 */
	void set_state(const TState& value) {
		if (state == value) {
			return;
		}

		state = value;
		notify_state_changed(StateValue(state));
	}

	/**
	 * @brief Gets the state as a StateValue.
	 * @return The state.
	 */
	StateValue get_state_value() const override {
		return StateValue(state);
	}

	/**
	 * @brief Sets the state, as set_state(), unless the value is not a TState.
	 * @param value The new state.
	 * @return false when the value is not a TState.
	 */
	bool set_state_value(const StateValue& value) override {
		const TState* typed_value = std::get_if<TState>(&value);
		if (!typed_value) {
			return false;
		}

		set_state(*typed_value);
		return true;
	}

	/**
	 * @brief Sets the state from a JSON value, as set_state_value().
	 * @param value The value, e.g. true for OnOff.
	 * @return false when the value is of the wrong JSON type, an integer outside
	 *         TState's range, or refused by set_state_value().
	 */
	bool set_state_from_json(JsonVariantConst value) override {
		if (!value.is<TState>()) {
			return false;
		}

		return set_state_value(StateValue(value.as<TState>()));
	}
};
