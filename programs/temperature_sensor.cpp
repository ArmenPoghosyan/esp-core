#include "includes.h"

#include "device/type/sensor.h"
#include "dht/dht11_sensor.h"

/** @brief The temperature and humidity sensor device, "Climate", that reports the DHT11's readings to the server. */
TemperatureHumiditySensor climate("Climate");

/** @brief The DHT11 sensor; its data pin is set in the setup portal. */
DHT11Sensor dht;

/**
 * @brief Runs once at boot: attaches the sensor device to the DHT11 and has it report
 *        to the server every 30 s, then starts the DHT11 and the network.
 */
void setup()
{
	climate.attach_to_dht(dht).report_every(30);

	dht.begin();
	network.begin();
}

/**
 * @brief Runs over and over in the Arduino loop task; empty, as the DHT11 and the network run in tasks of their own.
 */
void loop()
{
	//
}
