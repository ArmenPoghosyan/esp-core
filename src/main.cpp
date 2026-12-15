#include "includes.h"

#include "device/type/light.h"
#include "device/type/sensor.h"
#include "led_strip/led_strip.h"
#include "dht/dht11_sensor.h"

LEDStrip<WS2812B> led_strip;
ColorDimmableModesLight light("Light");
TemperatureHumiditySensor climate("Climate");
DHT11Sensor dht;

void setup()
{
	light.attach_to_led_strip(led_strip);
	led_strip.begin();

	climate.attach_to_dht(dht).report_every(30);

	dht.begin();
	network.begin();
}

void loop()
{
	//
}
