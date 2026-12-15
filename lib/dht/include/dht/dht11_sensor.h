#pragma once

#include <Arduino.h>

#include <functional>
#include <vector>

/**
 * @brief A DHT11 temperature and humidity sensor.
 *
 * It reads the data pin set for its number in the setup portal every READ_MS,
 * in a task of its own, and passes each good reading to the on_read() callbacks.
 * It reads with interrupts on, so other drivers' interrupts (Wi-Fi, an LED
 * strip's output) keep running: only task switches wait, for the ~5 ms of a reply.
 * Attach a Sensor device to it (Sensor::attach_to_dht()) before begin().
 */
class DHT11Sensor {
	public:
	/** @brief How often it reads, in ms. The DHT11 takes at most one reading a second. */
	static constexpr uint32_t READ_MS = 5000;

	/**
	 * @brief Declares the sensor, numbered after the ones declared before it, and
	 *        adds the sensors' pins to the setup portal.
	 */
	DHT11Sensor();

	/**
	 * @brief Stops reading and removes the sensor from the setup portal.
	 */
	~DHT11Sensor();

	/** @brief Not copyable: the copy would delete the same task twice. */
	DHT11Sensor(const DHT11Sensor&) = delete;

	/** @brief Not copyable: the copy would delete the same task twice. */
	DHT11Sensor& operator=(const DHT11Sensor&) = delete;

	/**
	 * @brief Starts reading, on the pin set for the sensor in the setup portal.
	 *
	 * Call once from setup(). Without a pin it does not start and never reads.
	 */
	void begin();

	/**
	 * @brief How many sensors are declared, numbered from 0 in the order of their
	 *        declaration. The setup portal offers a pin for each.
	 * @return The number of sensors.
	 */
	static uint8_t total();

	/**
	 * @brief Registers a callback for every good reading.
	 * @param callback Called with the temperature in °C and the relative humidity in %.
	 */
	void on_read(std::function<void(float celsius, uint8_t humidity)> callback);

	private:
	/** @brief The reading task's stack, in bytes. */
	static constexpr uint32_t TASK_STACK = 3072;

	/** @brief The reading task's priority. */
	static constexpr UBaseType_t TASK_PRIORITY = 1;

	/**
	 * @brief The reading task: reads every READ_MS, the first time too, as the
	 *        DHT11 needs a second after power-up.
	 * @param sensor The DHT11Sensor it reads.
	 */
	static void run(void* sensor);

	/**
	 * @brief Takes a reading and passes it to the on_read() callbacks, or logs why
	 *        there is none: no answer, or a garbled one.
	 */
	void read();

	/**
	 * @brief Receives a reply: the start signal (the line held low START_MS), then
	 *        the sensor's 80 µs low and 80 µs high, then 40 bits, each a ~50 µs low
	 *        and a high of ~27 µs for a 0 or ~70 µs for a 1.
	 * @param data Receives the reply's 5 bytes: the humidity and its tenths, the
	 *             temperature and its tenths (bit 7 set below zero), and their checksum.
	 * @return false when the sensor did not answer in time.
	 */
	bool receive(uint8_t (&data)[5]);

	/**
	 * @brief Runs the on_read() callbacks.
	 * @param celsius The temperature, in °C.
	 * @param humidity The relative humidity, in %.
	 */
	void fire_read(float celsius, uint8_t humidity);

	/** @brief The data pin, set by begin(). */
	uint8_t pin = 0;

	/** @brief The reading task, once begun. */
	TaskHandle_t task = nullptr;

	/** @brief The on_read() callbacks. */
	std::vector<std::function<void(float, uint8_t)>> read_callbacks;
};
