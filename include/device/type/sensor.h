#pragma once

#include "device/device.h"
#include "device/ability/humidity.h"
#include "device/ability/temperature.h"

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
};

typedef Sensor<Temperature, Humidity> TemperatureHumiditySensor;
