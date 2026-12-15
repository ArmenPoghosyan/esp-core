#pragma once

#include <Arduino.h>

#include <functional>
#include <vector>

/**
 * @brief A DHT11 temperature and humidity sensor on the data pin set for its
 *        number in the captive portal. Once begun it reads every READ_MS in a
 *        task of its own and passes each good reading to the on_read callbacks.
 *
 * It reads with interrupts on, so other drivers' interrupts (Wi-Fi, an LED
 * strip's output) keep running: only task switches wait, for the ~5 ms of a reply.
 *
 * Attach a Sensor device to it (Sensor::attach_to_dht) before begin().
 */
class DHT11Sensor {
	public:
	static constexpr uint32_t READ_MS = 5000;   // the DHT11 takes at most one reading a second

	DHT11Sensor();
	~DHT11Sensor();

	// DHT11Sensor owns its task; copying would delete it twice.
	DHT11Sensor(const DHT11Sensor&) = delete;
	DHT11Sensor& operator=(const DHT11Sensor&) = delete;

	/**
	 * Call once from setup(). The sensor takes the pin set for its number in the
	 * captive portal; without a pin it does not begin and never reads.
	 */
	void begin();

	/** How many sensors are declared, numbered from 0 in the order of their declaration: the captive portal offers a pin for each. */
	static uint8_t total();

	void on_read(std::function<void(float celsius, uint8_t humidity)> callback);   // a reading succeeded

	private:
	static constexpr uint32_t TASK_STACK = 3072;   // bytes
	static constexpr UBaseType_t TASK_PRIORITY = 1;

	static void run(void* sensor);   // the task: reads every READ_MS
	void read();                     // passes a good reading on, or logs why there is none
	bool receive(uint8_t (&data)[5]);   // the sensor's reply; false when it did not answer in time

	void fire_read(float celsius, uint8_t humidity);   // runs the on_read callbacks

	uint8_t pin = 0;   // set by begin()
	TaskHandle_t task = nullptr;
	std::vector<std::function<void(float, uint8_t)>> read_callbacks;
};
