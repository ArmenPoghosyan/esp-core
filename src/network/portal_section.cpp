#include "network/portal_section.h"

#include <driver/gpio.h>

#include <algorithm>

namespace {

	/**
	 * @brief Every registered section, in the order of registration.
	 *
	 * Built inside a function because sections are registered by global objects of
	 * other files, which may be constructed before this file's globals.
	 * @return The list of sections.
	 */
	std::vector<net::PortalSection*>& sections() {
		static std::vector<net::PortalSection*> list;
		return list;
	}

	/**
	 * @brief Tells whether a pin is an output that the flash and USB leave free.
	 *
	 * On the ESP32-S2 the flash has GPIO 26-32 and USB, the board's serial port,
	 * has GPIO 19 and 20. On the ESP32 the flash has GPIO 6-11.
	 * @param pin The GPIO number.
	 * @return true when a part may use it.
	 */
	bool usable_pin(long pin) {
		if (pin < 0 || pin >= GPIO_NUM_MAX) {
			return false;
		}
#if CONFIG_IDF_TARGET_ESP32S2
		if ((pin >= 26 && pin <= 32) || pin == 19 || pin == 20) {
			return false;
		}
#elif CONFIG_IDF_TARGET_ESP32
		if (pin >= 6 && pin <= 11) {
			return false;
		}
#endif
		return GPIO_IS_VALID_OUTPUT_GPIO(pin);
	}

}

namespace net {

	PortalSection::PortalSection(const char* path) : path(path) {
		sections().push_back(this);
	}

	PortalSection::~PortalSection() {
		sections().erase(std::remove(sections().begin(), sections().end(), this), sections().end());
	}

	const std::vector<PortalSection*>& PortalSection::all() {
		return sections();
	}

	const char* PortalSection::get_path() const {
		return path;
	}

	String PortalSection::pin_field(uint8_t part, const char* heading) const {
		String html = "<h3>" + String(heading) + "</h3>"
			"<input name=pin type=number min=0 max=48 required placeholder='GPIO number, e.g. 4'";
		const uint8_t pin = get_pin(part);
		if (usable_pin(pin)) {
			html += " value=" + String(pin);
		}
		return html + ">";
	}

	String PortalSection::check_pin(long pin, uint8_t part) const {
		if (!usable_pin(pin)) {
			return "Pin " + String(pin) + " can't be used.";
		}

		for (const PortalSection* section : sections()) {
			for (uint8_t other = 0; other < section->total(); other++) {
				if ((section != this || other != part) && section->get_pin(other) == pin) {
					return "Pin " + String(pin) + " is taken by " + section->name(other) + ".";
				}
			}
		}
		return String();
	}

}
