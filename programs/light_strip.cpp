#include "includes.h"

#include "device/type/light.h"
#include "led_strip/led_strip.h"

LEDStrip<WS2812B> led_strip;
ColorDimmableModesLight light("Light Decoration");

void setup()
{
	light.attach_to_led_strip(led_strip);
	led_strip.begin();
	network.begin();
}

void loop()
{
	//
}
