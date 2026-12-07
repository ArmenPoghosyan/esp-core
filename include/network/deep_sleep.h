#pragma once

#include <Arduino.h>

namespace net {

/**
 * @brief Battery mode: the board is awake only to report. Each wake joins Wi-Fi,
 *        sends /iam with the devices' state and deep-sleeps again until the next
 *        period. Turn it on with every() before Network::begin().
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
	void every(uint32_t seconds);   // wake every `seconds`; call before Network::begin()
	bool is_enabled() const;

	void begin();   // Network::begin() calls it in place of MQTT when enabled
	void loop();

	private:
	void sleep();   // until the next period, or until the button is pressed; does not return

	uint32_t period_ms = 0;
	bool active = false;            // begun and allowed to sleep
	bool reported = false;          // /iam accepted on this wake
	unsigned long awake_ms = 0;     // when the time limit started: at wake, or when setup ended
};

}
