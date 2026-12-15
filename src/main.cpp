#include "includes.h"

// #include "device/type/light.h"
// #include "device/type/sensor.h"
// #include "dht/dht11_sensor.h"
#include "led_strip/led_strip.h"

/**
 * @brief Runs once at boot: starts the network task, which joins Wi-Fi and reports to the server.
 */
void setup()
{
	network.begin();
}

/**
 * @brief Runs over and over in the Arduino loop task; empty, as the network runs in a task of its own.
 */
void loop()
{
	//
}
