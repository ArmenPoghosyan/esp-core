#include "includes.h"

#include "device/type/light.h"
#include "device/type/sensor.h"
#include "led_strip/led_strip.h"
#include "dht/dht11_sensor.h"

/** @brief The WS2812B LED strip; its pin and LED count are set in the setup portal. */
LEDStrip<WS2812B> led_strip;

/** @brief The light device, "Light", that the server controls and the strip shows. */
ColorDimmableModesLight light("Light");

/** @brief The temperature and humidity sensor device, "Climate", that reports the DHT11's readings to the server. */
TemperatureHumiditySensor climate("Climate");

/** @brief The DHT11 sensor; its data pin is set in the setup portal. */
DHT11Sensor dht;

/**
 * @brief Runs once at boot: attaches the light to the strip and starts the strip, attaches the
 *        sensor device to the DHT11 and has it report to the server every 30 s, then starts
 *        the DHT11 and the network.
 */
void setup()
{
	light.attach_to_led_strip(led_strip);
	led_strip.begin();

	climate.attach_to_dht(dht).report_every(30);

	dht.begin();
	network.begin();
}

/**
 * @brief Runs over and over in the Arduino loop task; empty, as the strip, the DHT11 and the network run in tasks of their own.
 */
void loop()
{
	//
}
