#pragma once

#include <Arduino.h>

#include <freertos/timers.h>

#include <functional>
#include <vector>

/**
 * @brief A push button, polled and debounced by a FreeRTOS software timer.
 *
 * Polling starts with start(), onPress() or onLongPress(). The callbacks run in
 * the FreeRTOS timer task, so they must be short and must not block.
 */
class Button {
	private:
	/**
	 * @brief A callback for when the button has been held for a given time.
	 */
	struct LongPressListener {
		/** @brief How long the button must be held, in ms. */
		unsigned long duration_ms;

		/** @brief Called once per press, when the button has been held duration_ms. */
		std::function<void()> callback;

		/** @brief Whether the callback has run during the current press. */
		bool fired;
	};

	/** @brief The button's pin. */
	uint8_t pin;

	/** @brief The pin mode, as passed to pinMode(). */
	uint8_t mode;

	/** @brief The level the pin reads while pressed: LOW with INPUT_PULLUP, else HIGH. */
	uint8_t pressed_state;

	/** @brief How long the level must stay unchanged to count, in ms. */
	unsigned long debounce_ms;

	/** @brief How often the timer polls the pin, in ms. */
	unsigned long poll_interval_ms;

	/** @brief When the level read last changed, in ms (millis()). */
	unsigned long last_raw_change_ms;

	/** @brief When the current press began, in ms (millis()). */
	unsigned long press_start_ms;

	/** @brief The level last read, before debouncing. */
	uint8_t raw_state;

	/** @brief The debounced level. */
	uint8_t stable_state;

	/** @brief Whether the button is held, after debouncing. */
	bool is_pressed;

	/** @brief Whether the polling timer is running. */
	bool timer_started;

	/** @brief The polling timer, once created. */
	TimerHandle_t timer;

	/** @brief The onPress() callback. */
	std::function<void()> press_callback;

	/** @brief The onLongPress() callbacks. */
	std::vector<LongPressListener> long_press_listeners;

	/**
	 * @brief Polls the pin once: debounces it, runs the onPress() callback when a
	 *        press begins, and each onLongPress() callback once its time is reached.
	 */
	void process();

	/**
	 * @brief Creates the polling timer if there is none, and starts it if it is not running.
	 */
	void ensure_timer_started();

	/**
	 * @brief The polling timer's callback: runs process() on its button.
	 * @param timer The polling timer; its ID is the Button.
	 */
	static void timer_tick(TimerHandle_t timer);

	public:
	/**
	 * @brief Sets up the pin and reads its level; polling starts later.
	 * @param pin The button's pin.
	 * @param mode The pin mode: with INPUT_PULLUP the button reads LOW while pressed,
	 *             with any other mode HIGH.
	 * @param debounce_ms How long the level must stay unchanged to count, in ms.
	 * @param poll_interval_ms How often the pin is polled, in ms.
	 */
	explicit Button(uint8_t pin, uint8_t mode = INPUT_PULLUP, unsigned long debounce_ms = 30, unsigned long poll_interval_ms = 10);

	/**
	 * @brief Stops polling and deletes the timer.
	 */
	~Button();

	/**
	 * @brief Starts polling the pin.
	 */
	void start();

	/**
	 * @brief Stops polling the pin and deletes the timer; start() creates it again.
	 */
	void stop();

	/**
	 * @brief Sets the callback for when a press begins, replacing any set before,
	 *        and starts polling.
	 * @param callback Called in the timer task once the press is debounced.
	 */
	void onPress(std::function<void()> callback);

	/**
	 * @brief Adds a callback for when the button has been held for a time, and starts polling.
	 * @param duration_ms How long the button must be held, in ms.
	 * @param callback Called in the timer task, once per press.
	 */
	void onLongPress(unsigned long duration_ms, std::function<void()> callback);

	/**
	 * @brief Sets how long the level must stay unchanged to count.
	 * @param debounce_ms The time, in ms.
	 */
	void setDebounce(unsigned long debounce_ms);

	/**
	 * @brief Tells whether the button is held.
	 * @return true while it is pressed, after debouncing.
	 */
	bool pressed() const;
};
