#pragma once

#include <Arduino.h>

#include <WebServer.h>

#include "store/certificate_store.h"
#include "store/credentials_store.h"
#include "store/led_strip_store.h"

namespace net {

/**
 * @brief Serves the setup pages while in captive mode: a menu showing each
 *        setting at a glance, leading to a page each for the Wi-Fi networks,
 *        the board's certificate and every LED strip's pin and LED count.
 *        "Done & Connect" on the menu restarts the board with the new settings.
 *
 * Assumes the SoftAP is already up (the Wifi module brings it up). Uses the
 * lazily-created Dns module for the captive redirect.
 */
class CaptivePortal {
	public:
	void begin();
	void loop();
	void stop();
	bool is_running() const;

	private:
	// Pages: the menu, and one for each setting
	void handle_root();
	void handle_wifi_page();
	void handle_certificate_page(const __FlashStringHelper* error = nullptr);
	void handle_led_strip_page();   // /led_strip?i=<strip, from 0>
	void send_led_strip_page(uint8_t index, const String& error = String());

	// Forms
	void handle_add();
	void handle_remove();
	void handle_certificate();
	void handle_led_strip();
	void handle_finish();

	void redirect(const String& path);
	void redirect_to_portal();

	WebServer server{80};
	CredentialsStore credentials;
	CertificateStore certificate_store;
	LEDStripStore led_strip_store;
	bool running = false;
	bool routes_registered = false;
};

}
