#pragma once

#include "dht/dht11_sensor.h"
#include "dht_store.h"
#include "network/portal_section.h"

/**
 * @brief The setup portal's page for every DHT11 sensor's data pin.
 */
class DHTSection : public net::PortalSection {
	public:
	/**
	 * @brief Registers the page, at /dht.
	 */
	DHTSection() : PortalSection("/dht") {}

	/**
	 * @brief Counts the declared sensors.
	 * @return The number of sensors.
	 */
	uint8_t total() const override {
		return DHT11Sensor::total();
	}

	/**
	 * @brief Names a sensor, numbered only when the board has more than one.
	 * @param part The sensor's number, from 0.
	 * @return E.g. "Temperature Sensor" or "Temperature Sensor 2".
	 */
	String name(uint8_t part) const override {
		return total() > 1 ? "Temperature Sensor " + String(part + 1) : String(F("Temperature Sensor"));
	}

	/**
	 * @brief Sums up a sensor's setting for the menu.
	 * @param part The sensor's number, from 0.
	 * @return E.g. "Pin 4", or empty when no pin is set.
	 */
	String summary(uint8_t part) const override {
		const uint8_t pin = store.get_pin(part);
		return pin == DHTStore::NO_PIN ? String() : "Pin " + String(pin);
	}

	/**
	 * @brief Builds the form's input for a sensor's data pin.
	 * @param part The sensor's number, from 0.
	 * @return The input, as HTML.
	 */
	String fields(uint8_t part) const override {
		return pin_field(part, "Data pin") + F("<p class=note>The pin the DHT11's data line is wired to.</p>");
	}

	/**
	 * @brief Reads a sensor's data pin.
	 * @param part The sensor's number, from 0.
	 * @return Its pin, or DHTStore::NO_PIN when none is set.
	 */
	uint8_t get_pin(uint8_t part) const override {
		return store.get_pin(part);
	}

	/**
	 * @brief Saves a sensor's data pin, unless no part may use it or another part has it.
	 * @param part The sensor's number, from 0.
	 * @param field Gives the value sent for an input, by its name.
	 * @return Empty when saved, else what is wrong.
	 */
	String save(uint8_t part, const std::function<String(const char* name)>& field) override {
		const long pin = field("pin").toInt();
		const String error = check_pin(pin, part);
		if (!error.isEmpty()) {
			return error;
		}

		store.set_pin(part, pin);
		return String();
	}

	private:
	/** @brief Where the pins are saved. */
	DHTStore store;
};
