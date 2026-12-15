#pragma once

/** @brief DEVICE_MODE value: the board joins Wi-Fi and reports to the server. */
#define DEVICE_MODE_WIFI			1

/** @brief DEVICE_MODE value: an ESP-NOW node. Only DEVICE_MODE_WIFI starts Wi-Fi and the server connection. */
#define DEVICE_MODE_NOW_NODE		2

/** @brief DEVICE_MODE value: an ESP-NOW controller. Only DEVICE_MODE_WIFI starts Wi-Fi and the server connection. */
#define DEVICE_MODE_NOW_CONTROLLER	3

/** @brief MEMORY_TYPE value: Store keeps its data in NVS, through Preferences. */
#define MEMORY_PREFERENCES			1

/** @brief MEMORY_TYPE value: Store keeps all its data as one blob in the EEPROM, at most STORE_EEPROM_SIZE bytes. */
#define MEMORY_EEPROM				2

/** @brief MEMORY_TYPE value: Store keeps all its data as one blob in a LittleFS file. */
#define MEMORY_FLASH				3
