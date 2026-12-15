#pragma once

#include "device/device.h"
#include "device/ability/humidity.h"
#include "device/ability/temperature.h"

#include <type_traits>

/**
 * @brief A sensor: a passive device of type SENSOR with the given abilities.
 *
 * It only reports what it measures and is never commanded.
 * @tparam Abilities The sensor's abilities, e.g. Temperature, Humidity.
 */
template<typename... Abilities>
class Sensor : public GenericDevice<Abilities...> {
	public:
	/**
	 * @brief Creates the sensor, passive, and its abilities, and registers it with device_manager.
	 * @param name The sensor's name, unique on the board: its id is derived from it.
	 */
	Sensor(const char* name) : GenericDevice<Abilities...>(DeviceType::SENSOR, name) {
		this->make_passive();
	}

	/**
	 * @brief Takes the sensor's readings from a DHT11 (a DHT11Sensor of the dht
	 *        library): each one sets its temperature and humidity, whichever of
	 *        the two it has. Attach before dht.begin().
	 *
	 * A template, so this header does not include the DHT's: a program that
	 * attaches no DHT builds without the dht library.
	 * @tparam DHT The DHT11's type, a DHT11Sensor.
	 * @param dht The DHT11.
	 * @return The sensor, to chain calls.
	 */
	template<typename DHT>
	Sensor& attach_to_dht(DHT& dht) {
		dht.on_read([this](float celsius, uint8_t humidity)
			{
				if constexpr (std::is_base_of_v<Temperature, Sensor>) {
					this->set_temperature(celsius);
				}
				if constexpr (std::is_base_of_v<Humidity, Sensor>) {
					this->set_humidity(humidity);
				}
			}
		);
		return *this;
	}
};

/** @brief A sensor that measures temperature and relative humidity, e.g. a DHT11. */
typedef Sensor<Temperature, Humidity> TemperatureHumiditySensor;
