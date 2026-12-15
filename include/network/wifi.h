#pragma once

#include <Arduino.h>

#include <atomic>
#include <functional>
#include <vector>

#include "button/button.h"
#include "led/led.h"
#include "store/credentials_store.h"

namespace net {

	/**
	 * @brief Wi-Fi station with failover across the stored networks, plus the
	 *        captive (setup) mode, a status LED and a mode button. Configured in env.h.
	 *
	 * Networks are tried one at a time in a "pass". A pass starts with a preferred
	 * network and continues in stored order. Nothing ever scans: each join asks
	 * the driver for one network by name, and the driver's answer decides the
	 * next step:
	 *
	 *   connected            -> stay, and remember it as the last working network
	 *   "network not found"  -> next network at once
	 *   any other failure    -> same network again, up to WIFI_CONNECT_ATTEMPTS
	 *   no answer in time    -> next network after WIFI_CONNECT_TIMEOUT_MS
	 *
	 * When every network failed, a new pass starts after WIFI_RETRY_MS.
	 *
	 * The preferred network is the one that worked last (WIFI_PREFER_LAST_GOOD).
	 * When the connected network drops, a new pass starts with that same network:
	 * a brief drop rejoins quickly, and a network that is really gone fails over
	 * as soon as the driver reports it missing.
	 *
	 * LED: slow blink while not connected, fast blink in captive mode, solid when
	 * connected. Without a device certificate it shows error code
	 * WIFI_CODE_NO_CERTIFICATE instead (that many blinks, a pause, again), except
	 * in captive mode. Holding the button toggles captive mode.
	 *
	 * on_connected() callbacks run once a network is joined. on_disconnected()
	 * callbacks run when that network is lost, when disconnect() is called, or when
	 * captive mode opens while connected (is_connected() is false in captive mode).
	 * Both run in the network task: from loop(), or from the call that caused the change.
	 */
	class Wifi {
		public:
		/**
		 * @brief Creates the module, with the status LED on WIFI_LED_PIN and the mode
		 *        button on WIFI_BUTTON_PIN.
		 */
		Wifi();

		/**
		 * @brief Removes its Wi-Fi event handler, which captures this object.
		 */
		~Wifi();

		/**
		 * @brief Starts the module and the first pass over the stored networks.
		 *
		 * Call once from setup(); later calls do nothing. It keeps the radio awake
		 * (faster joins, fewer drops) and turns the driver's auto-reconnect off, so
		 * every join is issued by loop(), which then always knows what the radio does.
		 * With no network stored it waits for the setup portal to add one.
		 */
		void begin();

		/**
		 * @brief Moves the connection on: acts on a held mode button, a join's
		 *        outcome, a lost network and the end of the wait before a new pass.
		 *
		 * Call from loop(). A lost network starts a pass that rejoins it first and
		 * fails over if it is gone.
		 */
		void loop();

		/**
		 * @brief Starts a new pass over the stored networks, first with the one that
		 *        worked last when WIFI_PREFER_LAST_GOOD is set.
		 */
		void connect();

		/**
		 * @brief Turns the radio off; loop() starts a new pass after WIFI_RETRY_MS.
		 *
		 * Runs the on_disconnected() callbacks when a network was joined.
		 */
		void disconnect();

		/**
		 * @brief Opens captive mode: the setup access point and the setup portal.
		 *
		 * The access point is named after the board ("<manufacturer>-<MAC suffix>").
		 * A current connection stays up (AP_STA), but is_connected() is false from
		 * here on, so the on_disconnected() callbacks run when a network was joined.
		 * A join in progress is stopped first: one hopping across channels would make
		 * the setup access point unstable.
		 */
		void start_captive();

		/**
		 * @brief Closes the setup portal and access point, and starts a new pass, as
		 *        the portal may have changed the stored networks.
		 */
		void stop_captive();

		/**
		 * @brief Opens captive mode, or closes it when it is open.
		 *
		 * Holding the mode button WIFI_BUTTON_HOLD_MS ms calls it, from loop().
		 */
		void toggle_captive();

		/**
		 * @brief Tells whether a network is joined.
		 * @return true when connected; false while connecting, disconnected or in captive mode.
		 */
		bool is_connected() const;

		/**
		 * @brief Tells whether captive mode is open.
		 * @return true in captive mode.
		 */
		bool is_captive() const;

		/**
		 * @brief Names the network the driver is on.
		 * @return Its SSID; valid while connected.
		 */
		String ssid() const;

		/**
		 * @brief Gives the board's address on the joined network.
		 * @return Its IP address, e.g. "192.168.1.20"; valid while connected.
		 */
		String ip() const;

		/**
		 * @brief Registers a callback for when a network is joined.
		 * @param callback Called in the network task, once ssid() and ip() are valid.
		 */
		void on_connected(std::function<void()> callback);

		/**
		 * @brief Registers a callback for when the joined network is lost,
		 *        disconnect() is called, or captive mode opens while connected.
		 * @param callback Called in the network task.
		 */
		void on_disconnected(std::function<void()> callback);

		private:
		/**
		 * @brief Where the connection stands.
		 *
		 * DISCONNECTED is idle: no network is stored, or the module waits WIFI_RETRY_MS
		 * before a new pass. CONNECTING tries networks[index].
		 */
		enum class State { DISCONNECTED, CONNECTING, CONNECTED, CAPTIVE };

		/**
		 * @brief Starts a pass: reloads the stored networks and tries the preferred
		 *        one first, the others in stored order.
		 *
		 * With none stored it waits in DISCONNECTED for the setup portal to add one.
		 * @param preferred The SSID to try first, or empty for none. Taken by value:
		 *                  callers pass an entry of `networks`, which this rebuilds.
		 */
		void start_pass(String preferred);

		/**
		 * @brief Begins work on networks[index]: resets its attempts and timer, and joins it.
		 */
		void start_network();

		/**
		 * @brief Asks the driver to join networks[index].
		 *
		 * Clears join_failure first, as a failure noted before belongs to an earlier join.
		 */
		void join();

		/**
		 * @brief Moves on to the next network of the pass.
		 *
		 * After the last one it stops any join still in flight, so the radio really is
		 * idle, and waits WIFI_RETRY_MS in DISCONNECTED before a new pass.
		 */
		void next_network();

		/**
		 * @brief Acts on a failed join of networks[index].
		 *
		 * "Not found" will not change within seconds, so it moves on at once. Any other
		 * reason means the access point answered but the join failed, which is often
		 * transient, so it joins again, up to WIFI_CONNECT_ATTEMPTS times. The timer
		 * keeps running: WIFI_CONNECT_TIMEOUT_MS still bounds the total time spent on
		 * the network.
		 * @param reason The driver's disconnect reason (wifi_err_reason_t), e.g. WIFI_REASON_NO_AP_FOUND.
		 */
		void on_join_failed(uint8_t reason);

		/**
		 * @brief Acts on a completed join: enters CONNECTED, remembers the network as
		 *        the last working one and runs the on_connected() callbacks.
		 *
		 * The network is remembered only when WIFI_PREFER_LAST_GOOD is set, and flash
		 * is written only when it changed.
		 */
		void on_joined();

		/**
		 * @brief Enters a state and shows it on the LED.
		 *
		 * Solid when connected, a WIFI_BLINK_IDLE_MS blink while not, a
		 * WIFI_BLINK_CAPTIVE_MS blink in captive mode. The server refuses a board
		 * without its certificate, whatever the network, so without one the LED shows
		 * error code WIFI_CODE_NO_CERTIFICATE instead, except in captive mode, where
		 * the certificate is set. A blink or the code restarts only when it changes,
		 * so stepping through the networks keeps a steady rhythm.
		 * @param next The state to enter.
		 */
		void set_state(State next);

		/**
		 * @brief Runs the on_connected() callbacks.
		 *
		 * Called once the state change is complete, so a callback sees the new state
		 * and may call connect(), disconnect() or start_captive(). Each callback is
		 * copied before it runs, as it may register more.
		 */
		void fire_connected();

		/**
		 * @brief Runs the on_disconnected() callbacks.
		 *
		 * Called once the state change is complete, so a callback sees the new state
		 * and may call connect(), disconnect() or start_captive(). Each callback is
		 * copied before it runs, as it may register more.
		 */
		void fire_disconnected();

		/** @brief Where the connection stands. */
		State state = State::DISCONNECTED;

		/** @brief The status LED, on WIFI_LED_PIN. */
		LED led;

		/** @brief The mode button, on WIFI_BUTTON_PIN. */
		Button button;

		/** @brief The stored networks, and the one that worked last. */
		CredentialsStore credentials;

		/** @brief The current pass, in the order it is tried. */
		std::vector<Credentials> networks;

		/** @brief The network being tried, or the connected one: its index in `networks`. */
		size_t index = 0;

		/** @brief Failed joins of networks[index]. */
		uint8_t attempts = 0;

		/** @brief When work on networks[index], or the wait before a new pass, began, in ms (millis()). */
		unsigned long timer_ms = 0;

		/** @brief Why the latest join failed, 0 when it did not. Written by the Wi-Fi event task, consumed by loop(). */
		std::atomic<uint8_t> join_failure{0};

		/** @brief Set when the mode button was held, by the button's timer task; consumed by loop(). */
		std::atomic<bool> toggle_requested{false};

		/** @brief The WiFi.onEvent() registration, or 0 when none. */
		size_t event_id = 0;

		/** @brief The LED's current blink rate, in ms, or 0 when it is not blinking. */
		unsigned long blink_ms = 0;

		/** @brief Whether the LED shows the no-certificate error code. */
		bool code_shown = false;

		/** @brief The on_connected() callbacks. */
		std::vector<std::function<void()>> connected_callbacks;

		/** @brief The on_disconnected() callbacks. */
		std::vector<std::function<void()>> disconnected_callbacks;
	};

}
