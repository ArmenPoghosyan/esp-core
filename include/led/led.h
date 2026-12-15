#pragma once

#include <Arduino.h>

#include <freertos/timers.h>

#include <functional>
#include <vector>

/**
 * @brief A single LED on a PWM pin, such as the status LED: on, off, dimmed or blinking.
 *
 * Blinking runs on a FreeRTOS software timer, so the on_change() callbacks of
 * the changes it makes run in the FreeRTOS timer task.
 */
class LED {
	private:
	/** @brief The LED's pin. */
	int pin;

	/** @brief The blink timer, while blink() or blink_code() runs. */
	TimerHandle_t timer = nullptr;

	/** @brief Whether the LED is on. */
	bool state = false;

	/** @brief The PWM duty while on, 0-255 (255 = full on). */
	uint8_t brightness = 255;

	/** @brief The on_change() callbacks. */
	std::vector<std::function<void(bool)>> change_callbacks;

	/** @brief blink_code(): how many blinks the code has. */
	uint8_t code_count = 0;

	/** @brief blink_code(): the step it is at, from 0: even steps are on, odd steps off. */
	uint8_t code_step = 0;

	/** @brief blink_code(): how long each blink is on, and off between blinks, in ms. */
	unsigned long code_interval = 0;

	/** @brief blink_code(): how long the LED stays off before the code repeats, in ms. */
	unsigned long code_pause = 0;

	/**
	 * @brief Runs the on_change() callbacks with the current state.
	 *
	 * Called after the state has changed, so a callback sees the new state.
	 */
	void fire_change();

	public:
	/**
	 * @brief Sets the pin's mode; the LED counts as off until on() or set().
	 * @param pin The LED's pin.
	 * @param MODE The pin mode, as passed to pinMode().
	 */
	LED(int pin = LED_BUILTIN, int MODE = OUTPUT);

	/**
	 * @brief Stops any blinking and deletes its timer.
	 */
	~LED();

	/** @brief Not copyable: the LED owns a FreeRTOS timer, which the copy would delete twice. */
	LED(const LED&) = delete;

	/** @brief Not copyable: the LED owns a FreeRTOS timer, which the copy would delete twice. */
	LED& operator=(const LED&) = delete;

	/**
	 * @brief Turns the LED on, at its brightness, and runs the on_change() callbacks
	 *        when it was off.
	 */
	void on();

	/**
	 * @brief Turns the LED off, and runs the on_change() callbacks when it was on.
	 */
	void off();

	/**
	 * @brief Turns the LED off when it is on, and on when it is off.
	 */
	void toggle();

	/**
	 * @brief Turns the LED on or off, as on() and off() do.
	 * @param state true for on, false for off.
	 */
	void set(bool state);

	/**
	 * @brief Tells whether the LED is on.
	 * @return true when it is on.
	 */
	bool isOn();

	/**
	 * @brief Blinks the LED until stop_blink(), replacing any blink running.
	 * @param interval How long each on and each off lasts, in ms.
	 */
	void blink(unsigned long interval = 500);

	/**
	 * @brief Blinks a code until stop_blink(), replacing any blink running: count
	 *        blinks, then a pause, over and over.
	 *
	 * The first blink starts at once.
	 * @param count How many blinks the code has, at least 1.
	 * @param interval How long each blink is on, and off between blinks, in ms.
	 * @param pause How long the LED stays off before the code repeats, in ms.
	 */
	void blink_code(uint8_t count, unsigned long interval, unsigned long pause);

	/**
	 * @brief Ends blink() and blink_code(), leaving the LED as it is.
	 */
	void stop_blink();

	/**
	 * @brief Sets the brightness; while the LED is on it changes at once.
	 * @param brightness The PWM duty, 0-255.
	 */
	void set_brightness(uint8_t brightness);

	/**
	 * @brief Sets the brightness as a percentage, as set_brightness() does.
	 * @param brightness The brightness, in % (0-100).
	 */
	void set_brightness_percentage(uint8_t brightness);

	/**
	 * @brief Reads the brightness.
	 * @return The PWM duty, 0-255.
	 */
	uint8_t get_brightness() const;

	/**
	 * @brief Reads the brightness as a percentage.
	 * @return The brightness, in % (0-100).
	 */
	uint8_t get_brightness_percentage() const;

	/**
	 * @brief Registers a callback for when the LED turns on or off.
	 * @param callback Called with the new state: true for on.
	 */
	void on_change(std::function<void(bool)> callback);
};
