#pragma once

#include "consts.h"

#define DEVICE_MODE					DEVICE_MODE_WIFI

// ? Memory Type
#define MEMORY_TYPE					MEMORY_PREFERENCES

// ? WiFi configuration
#define WIFI_LED_PIN				LED_BUILTIN		// status LED
#define WIFI_BUTTON_PIN				0				// mode button
#define WIFI_BUTTON_HOLD_MS			5000			// hold to toggle captive mode
#define WIFI_BLINK_IDLE_MS			1000			// blink: not connected
#define WIFI_BLINK_CAPTIVE_MS		125				// blink: captive mode
#define WIFI_BLINK_CODE_MS			300				// error code: each blink on, and off between blinks
#define WIFI_BLINK_CODE_PAUSE_MS	1000			// error code: off before it repeats
#define WIFI_CODE_NO_CERTIFICATE	2				// error code (blinks): no device certificate, set it in the setup portal
#define WIFI_CONNECT_TIMEOUT_MS		15000			// upper bound per credential (absent networks are skipped much sooner)
#define WIFI_CONNECT_ATTEMPTS		5				// tries per credential when the AP answers but the join fails (a fast AUTH_FAIL right after a restart is common)
#define WIFI_PREFER_LAST_GOOD		1				// 1: start with the network that worked last, 0: always primary -> backups
#define WIFI_RETRY_MS				3000			// wait before retrying after all fail
#define WIFI_AP_PREFIX				DEVICE_MANUFACTURER	// AP + LAN hostname prefix (a MAC suffix is appended)

#define NETWORK_TASK_STACK			8192			// bytes; the setup portal's web server needs most of it
#define NETWORK_TASK_PRIORITY		1				// same as the Arduino loop task
#define NETWORK_LOOP_MS				10				// period of Network::loop()

// ? Server
#define SERVER_URL					"https://iot.aplink.am"
#define IAM_RETRY_MS				5000			// wait after a failed /iam; doubles on each further failure
#define IAM_RETRY_MAX_MS			300000			// upper bound for that wait
#define IAM_ALIVE_MS				600000			// between alive reports (over MQTT) once /iam is accepted (10 minutes)
#define DEEP_SLEEP_AWAKE_MAX_MS		20000			// battery mode: a wake that has not reported by then sleeps anyway

#define MQTT_HOST					"iot.aplink.am"
#define MQTT_PORT					8883			// TLS
#define MQTT_BUFFER_SIZE			1024			// bytes; the largest message, topic included
#define MQTT_TIMEOUT_S				10				// TCP connect and TLS handshake, each; blocks the network task
#define MQTT_RETRY_MS				5000			// wait after a failed broker connect; doubles on each further failure
#define MQTT_RETRY_MAX_MS			300000			// upper bound for that wait

// ? Device information
#define DEVICE_ID_LENGTH			18
#define DEVICE_NAME					"APLink Controller"
#define DEVICE_MANUFACTURER			"APLink"
#define DEVICE_HARDWARE_VERSION		"1.0.0"
#define DEVICE_SOFTWARE_VERSION		"1.0.0"
