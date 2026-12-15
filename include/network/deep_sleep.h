#pragma once

#include <Arduino.h>

namespace net {

/**
 * @brief Battery mode: the board is awake only to report.
 *
 * Each wake joins Wi-Fi, sends /iam with the devices' state and deep-sleeps again
 * until the next period. Turn it on with every() before Network::begin().
 *
 * MQTT is left out: a sleeping board cannot be commanded, and the server would
 * see it go offline after every report.
 *
 * It stays awake while it is being set up: while the setup portal is open, while
 * the Wi-Fi button is held (holding it opens the portal) and, when no Wi-Fi
 * network is stored, for good. The button also wakes it, so the portal can be
 * reached between periods. A wake that has not reported within
 * DEEP_SLEEP_AWAKE_MAX_MS sleeps anyway and tries again at the next one.
 *
 * Every wake starts the firmware over from setup(), so a sensor reads its
 * values there.
 */
class DeepSleep {
	public:
	/**
	 * @brief Turns battery mode on. Call before Network::begin().
	 * @param seconds How often the board wakes to report, in s; 0 leaves battery mode off.
	 */
	void every(uint32_t seconds);

	/**
	 * @brief Tells whether battery mode is on.
	 * @return true once every() set a period.
	 */
	bool is_enabled() const;

	/**
	 * @brief Lets loop() put the board to sleep once /iam is accepted.
	 *
	 * Network::begin() calls it in place of Mqtt::begin() when battery mode is on. With no
	 * Wi-Fi network stored the board can only be set up, so it never sleeps and waits for
	 * the setup portal.
	 */
	void begin();

	/**
	 * @brief Puts the board to sleep once /iam is accepted on this wake, or once
	 *        DEEP_SLEEP_AWAKE_MAX_MS pass without it.
	 *
	 * Called last by Network::loop(), as it may not return. While the setup portal is
	 * open or the Wi-Fi button is held, maybe to open it, the board stays awake and the
	 * time limit starts over.
	 */
	void loop();

	private:
	/**
	 * @brief Deep-sleeps until the next period, or until the Wi-Fi button is pressed.
	 *
	 * It wakes a whole number of periods after this wake began, so the reports keep their rhythm. The
	 * button (pressed = LOW) wakes the board at once when its pin can, e.g. to hold it and
	 * open the setup portal. Does not return: the board starts over from setup().
	 */
	void sleep();

	/** @brief How often the board wakes, in ms; 0 = battery mode off. */
	uint32_t period_ms = 0;

	/** @brief Begun and allowed to sleep. */
	bool active = false;

	/** @brief /iam was accepted on this wake. */
	bool reported = false;

	/** @brief When the time limit started, in ms since boot: at wake, or when setup ended. */
	unsigned long awake_ms = 0;
};

}
