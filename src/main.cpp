#include "includes.h"

#include "device/type/light.h"
#include "led/led.h"

LED led(21);
ColorDimmableLight light("Light 1");

void setup()
{
	Serial.setDebugOutput(true);   // log_x() output reaches the USB port only with this; otherwise it goes to the UART0 pins

	light.attach_to_led(led);
	network.begin();
}

void loop()
{
	//
}
