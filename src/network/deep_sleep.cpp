#include "network/deep_sleep.h"

#include <WiFi.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>

#include "env.h"
#include "network/iam.h"
#include "network/network.h"
#include "network/wifi.h"
#include "store/credentials_store.h"

namespace net {

	void DeepSleep::every(uint32_t seconds) {
		period_ms = seconds * 1000;
	}

	bool DeepSleep::is_enabled() const {
		return period_ms > 0;
	}

	void DeepSleep::begin() {
		// Nothing to join: the board can only be set up, so it waits for the portal.
		if (CredentialsStore().get_credentials().empty()) {
			log_w("no Wi-Fi network stored: not sleeping until one is set up");
			return;
		}

		// Fires in the network task, like loop(), so no locking is needed.
		network.iam().on_accepted([this](const MqttLogin&) { reported = true; });
		active = true;
	}

	void DeepSleep::loop() {
		if (!active) {
			return;
		}

		// Being set up: the portal is open, or the button is held, maybe to open it.
		if (network.wifi().is_captive() || digitalRead(WIFI_BUTTON_PIN) == LOW) {
			awake_ms = millis();   // the time limit counts from when setup ends
			return;
		}

		if (reported) {
			sleep();
		}

		if (millis() - awake_ms >= DEEP_SLEEP_AWAKE_MAX_MS) {
			log_w("not reported within %u ms: trying again at the next wake", DEEP_SLEEP_AWAKE_MAX_MS);
			sleep();
		}
	}

	void DeepSleep::sleep() {
		// Up to the next period since this wake began, so the reports keep their rhythm.
		const uint32_t awake = millis();
		const uint32_t sleep_ms = period_ms - awake % period_ms;
		log_i("awake for %u ms, sleeping for %u ms", awake, sleep_ms);

		esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(sleep_ms) * 1000);

		// The button (pressed = low) wakes it at once, e.g. to hold it and open the portal.
		const gpio_num_t button = static_cast<gpio_num_t>(WIFI_BUTTON_PIN);
		if (esp_sleep_is_valid_wakeup_gpio(button)) {
			rtc_gpio_pullup_en(button);
			rtc_gpio_pulldown_dis(button);
			esp_sleep_enable_ext0_wakeup(button, LOW);
		}

		WiFi.disconnect(true);   // the radio must be stopped before deep sleep
		esp_deep_sleep_start();
	}

}
