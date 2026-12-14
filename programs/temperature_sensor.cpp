#include "includes.h"

#include "device/type/sensor.h"
#include "network/deep_sleep.h"

TemperatureHumiditySensor climate("Climate Sensor");

void setup()
{
	climate.set_temperature(random(180, 301) / 10.0f);
	climate.set_humidity(random(30, 71));

	network.deep_sleep().every(30);
	network.begin();
}

void loop()
{
	//
}
