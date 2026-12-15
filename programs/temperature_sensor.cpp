#include "includes.h"

#include "device/type/sensor.h"
#include "network/deep_sleep.h"

/** @brief The temperature and humidity sensor device, "Climate Sensor". */
TemperatureHumiditySensor climate("Climate Sensor");

/**
 * @brief Runs once at boot: sets a random reading, 18.0-30.0 °C and 30-70 %, lets the
 *        board deep sleep between reports, waking every 30 s, then starts the network.
 */
void setup()
{
	climate.set_temperature(random(180, 301) / 10.0f);
	climate.set_humidity(random(30, 71));

	network.deep_sleep().every(30);
	network.begin();
}

/**
 * @brief Runs over and over in the Arduino loop task; empty, as the network runs in a task of its own.
 */
void loop()
{
	//
}
