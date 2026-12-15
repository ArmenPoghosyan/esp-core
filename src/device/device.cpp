#include "device/device.h"

#include <Arduino.h>

#include "device/ability.h"
#include "device/manager.h"
#include "env.h"

#include <type_traits>
#include <utility>

namespace {
	/**
	 * @brief Computes a power of ten, at compile time.
	 * @param exponent The power, from 0.
	 * @return 10 to the power of `exponent`.
	 */
	constexpr uint64_t power_of_ten(unsigned exponent) {
		return exponent == 0 ? 1 : 10 * power_of_ten(exponent - 1);
	}

	static_assert(DEVICE_ID_LENGTH >= 1 && DEVICE_ID_LENGTH <= 19, "DEVICE_ID_LENGTH must be 1 to 19 digits to fit a uint64_t");

	/** @brief The smallest id: the smallest number of DEVICE_ID_LENGTH digits. */
	constexpr uint64_t ID_MIN = power_of_ten(DEVICE_ID_LENGTH - 1);

	/** @brief How many distinct ids exist: the numbers of DEVICE_ID_LENGTH digits. */
	constexpr uint64_t ID_COUNT = 9 * ID_MIN;
}

IDevice::IDevice(DeviceType type, const char* name) : type(type), name(name) {
	id = generate_id();
	DeviceManager::instance().register_device(this);
}

IDevice::~IDevice() {
	DeviceManager::instance().unregister_device(this);
}

DeviceType IDevice::get_type() const {
	return type;
}

const char* IDevice::get_name() const {
	return name;
}

uint64_t IDevice::get_id() const {
	return id;
}

IDevice& IDevice::make_passive() {
	passive = true;
	return *this;
}

IDevice& IDevice::make_reportable() {
	reportable = true;
	return *this;
}

IDevice& IDevice::report_every(uint32_t seconds) {
	report_interval = seconds;
	return *this;
}

bool IDevice::is_passive() const {
	return passive;
}

bool IDevice::is_reportable() const {
	return reportable;
}

uint32_t IDevice::get_report_interval() const {
	return report_interval;
}

uint64_t IDevice::generate_id() const {
	const uint64_t mac = ESP.getEfuseMac();
	uint64_t hash = 14695981039346656037ULL;
	const auto mix = [&hash](uint8_t byte) { hash = (hash ^ byte) * 1099511628211ULL; };

	for (int i = 0; i < 6; i++) {
		mix(static_cast<uint8_t>(mac >> (8 * i)));
	}

	for (const char* c = name; c && *c; c++) {
		mix(static_cast<uint8_t>(*c));
	}

	return ID_MIN + hash % ID_COUNT;
}

void IDevice::register_ability(AbilityBase* ability) {
	if (!ability) {
		return;
	}

	abilities.push_back(ability);
}

const std::vector<AbilityBase*>& IDevice::get_abilities() const {
	return abilities;
}

std::vector<AbilityState> IDevice::get_ability_states() const {
	std::vector<AbilityState> result;
	result.reserve(abilities.size());

	for (const AbilityBase* ability : abilities) {
		result.push_back(AbilityState{ ability->get_type(), ability->get_state_value() });
	}

	return result;
}

void IDevice::on_state_updated(std::function<void(AbilityType, const StateValue&)> callback) {
	state_update_listeners.push_back(std::move(callback));
}

void IDevice::notify_state_updated(AbilityType type, const StateValue& value) {
	for (const auto& callback : state_update_listeners) {
		callback(type, value);
	}
}

namespace {
	/**
	 * @brief Writes a state into a JSON value.
	 * @param json The JSON value to write into.
	 * @param value The state: std::monostate, no value, is written as null.
	 */
	void state_to_json(JsonVariant json, const StateValue& value) {
		std::visit([&json](const auto& v) {
			if constexpr (std::is_same_v<std::decay_t<decltype(v)>, std::monostate>) {
				json.clear();
			} else {
				json.set(v);
			}
			}, value);
	}
}

void IDevice::to_json(JsonObject json, uint8_t flags) const {
	if (flags & JSON_DEVICE_INFO) {
		json["name"] = name;
		json["type"] = static_cast<uint8_t>(type);
		json["passive"] = passive;
		json["reportable"] = reportable;
	}

	if (flags & JSON_DEVICE_ABILITIES) {
		JsonArray list = json["abilities"].to<JsonArray>();
		for (const AbilityBase* ability : abilities) {
			list.add(static_cast<uint8_t>(ability->get_type()));
			ability->attributes_to_json(json);
		}
	}

	if (flags & JSON_DEVICE_STATE) {
		JsonObject state = json["state"].to<JsonObject>();
		for (const AbilityBase* ability : abilities) {
			state_to_json(state[ability->get_name()].to<JsonVariant>(), ability->get_state_value());
		}
	}
}

String IDevice::to_json(uint8_t flags) const {
	JsonDocument doc;
	to_json(doc.to<JsonObject>(), flags);

	String text;
	serializeJson(doc, text);
	return text;
}

bool IDevice::from_json(JsonObjectConst state) {
	bool all_applied = true;

	for (JsonPairConst item : state) {
		AbilityBase* target = nullptr;
		for (AbilityBase* ability : abilities) {
			if (strcmp(ability->get_name(), item.key().c_str()) == 0) {
				target = ability;
				break;
			}
		}

		if (!target) {
			log_w("'%s' has no ability '%s'", name, item.key().c_str());
			all_applied = false;
		} else if (!target->set_state_from_json(item.value())) {
			log_w("'%s': bad value for '%s'", name, item.key().c_str());
			all_applied = false;
		}
	}

	return all_applied;
}

bool IDevice::from_json(const String& state) {
	JsonDocument doc;
	if (deserializeJson(doc, state) != DeserializationError::Ok || !doc.is<JsonObjectConst>()) {
		log_w("'%s': state is not a JSON object", name);
		return false;
	}

	return from_json(doc.as<JsonObjectConst>());
}

