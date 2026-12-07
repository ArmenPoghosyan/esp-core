#include "includes.h"

#include "device/type/sensor.h"

TemperatureHumiditySensor climate("Climate Sensor");

void setup()
{
	climate.set_temperature(25);
	climate.set_humidity(50);

	network.begin();
}

void loop()
{
	//
}
