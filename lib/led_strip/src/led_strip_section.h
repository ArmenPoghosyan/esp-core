#pragma once

#include "led_strip/led_strip.h"
#include "led_strip_store.h"
#include "network/portal_section.h"

/**
 * @brief The setup portal's page for every LED strip's pin and LED count.
 */
class LEDStripSection : public net::PortalSection {
	public:
	/**
	 * @brief Registers the page, at /led_strip.
	 */
	LEDStripSection() : PortalSection("/led_strip") {}

	/**
	 * @brief Counts the declared strips.
	 * @return The number of strips.
	 */
	uint8_t total() const override {
		return ILEDStrip::total();
	}

	/**
	 * @brief Names a strip, numbered only when the board has more than one.
	 * @param part The strip's number, from 0.
	 * @return E.g. "LED Strip" or "LED Strip 2".
	 */
	String name(uint8_t part) const override {
		return total() > 1 ? "LED Strip " + String(part + 1) : String(F("LED Strip"));
	}

	/**
	 * @brief Sums up a strip's settings for the menu.
	 * @param part The strip's number, from 0.
	 * @return E.g. "Pin 4 &middot; 30 LEDs", or empty when no pin is set.
	 */
	String summary(uint8_t part) const override {
		const uint8_t pin = store.get_pin(part);
		if (pin == LEDStripStore::NO_PIN) {
			return String();
		}
		return "Pin " + String(pin) + " &middot; " + String(store.get_count(part)) + " LEDs";
	}

	/**
	 * @brief Builds the form's inputs for a strip's data pin and LED count.
	 * @param part The strip's number, from 0.
	 * @return The inputs, as HTML.
	 */
	String fields(uint8_t part) const override {
		return pin_field(part)
			+ "<h3>LED count</h3><input name=count type=number min=1 max=" + String(LEDStripStore::MAX_COUNT)
			+ " required value=" + String(store.get_count(part)) + ">";
	}

	/**
	 * @brief Reads a strip's data pin.
	 * @param part The strip's number, from 0.
	 * @return Its pin, or LEDStripStore::NO_PIN when none is set.
	 */
	uint8_t get_pin(uint8_t part) const override {
		return store.get_pin(part);
	}

	/**
	 * @brief Saves a strip's data pin and LED count, unless no part may use the pin,
	 *        another part has it, or the count is not 1 to LEDStripStore::MAX_COUNT.
	 *
	 * They apply the next time the board starts.
	 * @param part The strip's number, from 0.
	 * @param field Gives the value sent for an input, by its name.
	 * @return Empty when saved, else what is wrong.
	 */
	String save(uint8_t part, const std::function<String(const char* name)>& field) override {
		const long pin = field("pin").toInt();
		const String error = check_pin(pin, part);
		if (!error.isEmpty()) {
			return error;
		}

		const long count = field("count").toInt();
		if (count < 1 || count > LEDStripStore::MAX_COUNT) {
			return "The LED count goes from 1 to " + String(LEDStripStore::MAX_COUNT) + ".";
		}

		store.set_pin(part, pin);
		store.set_count(part, count);
		return String();
	}

	private:
	/** @brief Where the pins and LED counts are saved. */
	LEDStripStore store;
};
