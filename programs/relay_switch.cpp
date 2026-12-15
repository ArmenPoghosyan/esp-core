#include "includes.h"

#include "device/type/switch.h"

/** @brief The first switch device, on the relay at pin 32. */
SimpleSwitch switch1("Switch 1");

/** @brief The second switch device, on the relay at pin 33. */
SimpleSwitch switch2("Switch 2");

/** @brief The third switch device, on the relay at pin 25. */
SimpleSwitch switch3("Switch 3");

/** @brief The fourth switch device, on the relay at pin 26. */
SimpleSwitch switch4("Switch 4");

/**
 * @brief Runs once at boot: attaches each switch to its relay, then starts the network.
 */
void setup()
{
	switch1.attach_to_relay(32);
	switch2.attach_to_relay(33);
	switch3.attach_to_relay(25);
	switch4.attach_to_relay(26);

	network.begin();
}

/**
 * @brief Runs over and over in the Arduino loop task; empty, as the network runs in a task of its own.
 */
void loop()
{
	//
}
