#pragma once

#include <Arduino.h>

#include <functional>
#include <vector>

namespace net {

/**
 * @brief Settings that a module adds to the setup portal: for each of its parts
 *        (each LED strip, each sensor) an item on the menu and a page with a
 *        form behind it, at get_path() + "?i=<part>".
 *
 * The portal knows no module: each registers a section of its own, so a program
 * without the module builds without it, and its setup portal shows none of it.
 */
class PortalSection {
	public:
	/**
	 * @brief Registers the section, so the setup portal shows it.
	 * @param path Where its pages are served, e.g. "/led_strip". It is kept, not
	 *             copied, so it must outlive the section.
	 */
	explicit PortalSection(const char* path);

	/**
	 * @brief Removes the section from the setup portal.
	 */
	virtual ~PortalSection();

	/** @brief Not copyable: a section is registered by its address. */
	PortalSection(const PortalSection&) = delete;

	/** @brief Not copyable: a section is registered by its address. */
	PortalSection& operator=(const PortalSection&) = delete;

	/**
	 * @brief Lists every registered section, in the order of registration.
	 * @return The sections.
	 */
	static const std::vector<PortalSection*>& all();

	/**
	 * @brief Gives where the section's pages are served.
	 * @return The path, e.g. "/led_strip".
	 */
	const char* get_path() const;

	/**
	 * @brief Counts the section's parts.
	 * @return The number of parts, numbered from 0.
	 */
	virtual uint8_t total() const = 0;

	/**
	 * @brief Names a part, for its menu item and page heading.
	 * @param part The part's number, from 0.
	 * @return The name.
	 */
	virtual String name(uint8_t part) const = 0;

	/**
	 * @brief Sums up a part's settings, at the end of its menu item.
	 * @param part The part's number, from 0.
	 * @return HTML, e.g. "Pin 4", or empty while the part is not set up.
	 */
	virtual String summary(uint8_t part) const = 0;

	/**
	 * @brief Builds a part's form inputs, showing what is saved.
	 * @param part The part's number, from 0.
	 * @return The inputs, as HTML.
	 */
	virtual String fields(uint8_t part) const = 0;

	/**
	 * @brief Gives the pin a part is set to, which no other part may take.
	 * @param part The part's number, from 0.
	 * @return Its pin, or one no part can use when none is set.
	 */
	virtual uint8_t get_pin(uint8_t part) const = 0;

	/**
	 * @brief Saves a part's form.
	 * @param part The part's number, from 0.
	 * @param field Gives the value sent for an input, by its name.
	 * @return Empty when saved, else what is wrong: the page shows it above the form.
	 */
	virtual String save(uint8_t part, const std::function<String(const char* name)>& field) = 0;

	protected:
	/**
	 * @brief Builds an input named "pin" under a heading, showing the part's saved
	 *        pin; empty while none is set.
	 * @param part The part's number, from 0.
	 * @param heading The heading above the input.
	 * @return The heading and the input, as HTML.
	 */
	String pin_field(uint8_t part, const char* heading = "Pin") const;

	/**
	 * @brief Checks whether a part may be set to a pin.
	 * @param pin The pin, as sent.
	 * @param part The part's number, from 0.
	 * @return Empty when it may, else what is wrong: a pin no part can use, or one
	 *         another part has.
	 */
	String check_pin(long pin, uint8_t part) const;

	private:
	/** @brief Where the section's pages are served. */
	const char* path;
};

}
