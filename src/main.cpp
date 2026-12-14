#include "includes.h"

#include "device/type/switch.h"

SimpleSwitch switch1("Switch 1");
SimpleSwitch switch2("Switch 2");
SimpleSwitch switch3("Switch 3");
SimpleSwitch switch4("Switch 4");

void setup()
{
	switch1.attach_to_relay(32);
	switch2.attach_to_relay(33);
	switch3.attach_to_relay(25);
	switch4.attach_to_relay(26);

	network.begin();
}

void loop()
{
	//
}
