#pragma once

#include "device/device.h"
#include "device/ability/humidity.h"
#include "device/ability/temperature.h"

#include "dht/dht11_sensor.h"

#include <type_traits>

/**
 * @brief A class representing a sensor device.
 * A sensor is passive: it only reports what it measures and is never commanded.
 */
template<typename... Abilities>
class Sensor : public GenericDevice<Abilities...> {
	public:
	Sensor(const char* name) : GenericDevice<Abilities...>(DeviceType::SENSOR, name) {
		this->make_passive();
	}

	/**
	 * @brief Takes the sensor's readings from a DHT11: each one sets its
	 *        temperature and humidity, whichever of the two it has.
	 *        Attach before dht.begin().
	 */
	Sensor& attach_to_dht(DHT11Sensor& dht) {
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

typedef Sensor<Temperature, Humidity> TemperatureHumiditySensor;
