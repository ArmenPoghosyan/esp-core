#pragma once

#include "consts.h"

/** @brief What the board does on the network: one of the DEVICE_MODE_* values of consts.h. */
#define DEVICE_MODE					DEVICE_MODE_WIFI

// ? Memory Type
/** @brief Where Store keeps its data: one of the MEMORY_* values of consts.h. */
#define MEMORY_TYPE					MEMORY_PREFERENCES

// ? WiFi configuration
/** @brief The status LED's pin. */
#define WIFI_LED_PIN				LED_BUILTIN

/** @brief The mode button's pin, LOW while pressed: holding it toggles captive mode, and it wakes a sleeping board. */
#define WIFI_BUTTON_PIN				0

/** @brief How long to hold the mode button to toggle captive mode, in ms. */
#define WIFI_BUTTON_HOLD_MS			5000

/** @brief The status LED's blink while not connected: how long each on and each off lasts, in ms. */
#define WIFI_BLINK_IDLE_MS			1000

/** @brief The status LED's blink in captive mode: how long each on and each off lasts, in ms. */
#define WIFI_BLINK_CAPTIVE_MS		125

/** @brief Error codes: how long each blink is on, and off between blinks, in ms. */
#define WIFI_BLINK_CODE_MS			300

/** @brief Error codes: how long the status LED stays off before the code repeats, in ms. */
#define WIFI_BLINK_CODE_PAUSE_MS	1000

/** @brief Error code, in blinks: no device certificate, set it in the setup portal. */
#define WIFI_CODE_NO_CERTIFICATE	2

/** @brief The longest it tries one network, in ms; a network that is not found is skipped much sooner. */
#define WIFI_CONNECT_TIMEOUT_MS		15000

/** @brief Joins tried per network while its AP answers but the join fails: a fast AUTH_FAIL after a restart is common. */
#define WIFI_CONNECT_ATTEMPTS		5

/** @brief 1: start with the network that connected last; 0: always the primary network, then the backups. */
#define WIFI_PREFER_LAST_GOOD		1

/** @brief How long to wait, once every stored network failed, before trying them again, in ms. */
#define WIFI_RETRY_MS				3000

/** @brief The start of the setup AP's name and of the LAN hostname; a MAC suffix is appended, e.g. "APLink-1A2B". */
#define WIFI_AP_PREFIX				DEVICE_MANUFACTURER

/** @brief The network task's stack, in bytes; the setup portal's web server needs most of it. */
#define NETWORK_TASK_STACK			8192

/** @brief The network task's priority: the same as the Arduino loop task's. */
#define NETWORK_TASK_PRIORITY		1

/** @brief How often the network task runs Network::loop(), in ms. */
#define NETWORK_LOOP_MS				10

// ? Server
/** @brief The server's base URL; the board posts /iam to it over HTTPS. */
#define SERVER_URL					"https://iot.aplink.am"

/** @brief The wait after a failed /iam, in ms; it doubles on each further failure. */
#define IAM_RETRY_MS				5000

/** @brief The longest wait between /iam tries, in ms (5 minutes). */
#define IAM_RETRY_MAX_MS			300000

/** @brief The time between alive reports, sent over MQTT once /iam is accepted, in ms (10 minutes). */
#define IAM_ALIVE_MS				600000

/** @brief Deep sleep: a wake that has not reported within this many ms sleeps anyway. */
#define DEEP_SLEEP_AWAKE_MAX_MS		20000

/** @brief The MQTT broker's host name. */
#define MQTT_HOST					"iot.aplink.am"

/** @brief The MQTT broker's port, for MQTT over TLS. */
#define MQTT_PORT					8883

/** @brief The MQTT buffer, in bytes: the largest message, topic included. */
#define MQTT_BUFFER_SIZE			1024

/** @brief The timeout of the TCP connect and of the TLS handshake, each, in s; they block the network task. */
#define MQTT_TIMEOUT_S				10

/** @brief The wait after a failed broker connect, in ms; it doubles on each further failure. */
#define MQTT_RETRY_MS				5000

/** @brief The longest wait between broker connects, in ms (5 minutes). */
#define MQTT_RETRY_MAX_MS			300000

// ? Device information
/** @brief How many decimal digits each device's id has, 1 to 19. */
#define DEVICE_ID_LENGTH			18

/** @brief The board's name, reported to the server. */
#define DEVICE_NAME					"APLink Controller"

/** @brief The manufacturer's name; WIFI_AP_PREFIX uses it. */
#define DEVICE_MANUFACTURER			"APLink"

/** @brief The board's hardware version, reported to the server. */
#define DEVICE_HARDWARE_VERSION		"1.0.0"

/** @brief The firmware's version, reported to the server. */
#define DEVICE_SOFTWARE_VERSION		"1.0.0"
