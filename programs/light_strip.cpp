#include "includes.h"

#include "device/type/light.h"
#include "led_strip/led_strip.h"

/** @brief The WS2812B LED strip; its pin and LED count are set in the setup portal. */
LEDStrip<WS2812B> led_strip;

/** @brief The light device, "Light Decoration", that the server controls and the strip shows. */
ColorDimmableModesLight light("Light Decoration");

/**
 * @brief Runs once at boot: attaches the light to the strip, then starts the strip and the network.
 */
void setup()
{
	light.attach_to_led_strip(led_strip);
	led_strip.begin();
	network.begin();
}

/**
 * @brief Runs over and over in the Arduino loop task; empty, as the strip and the network run in tasks of their own.
 */
void loop()
{
	//
}
