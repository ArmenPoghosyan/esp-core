#pragma once

#include <Arduino.h>

#include <WebServer.h>

#include "network/portal_section.h"
#include "store/certificate_store.h"
#include "store/credentials_store.h"

namespace net {

/**
 * @brief Serves the setup pages while in captive mode: a menu showing each
 *        setting at a glance, leading to a page each for the Wi-Fi networks,
 *        the board's certificate and every part of every PortalSection that the
 *        program's modules registered (each LED strip, each sensor).
 *        "Done & Connect" on the menu restarts the board with the new settings.
 *
 * Assumes the SoftAP is already up (the Wifi module brings it up). Uses the
 * lazily-created Dns module for the captive redirect.
 */
class CaptivePortal {
	public:
	/**
	 * @brief Opens the setup portal: the DNS redirect to the setup access point, and
	 *        the web server on port 80. Does nothing while it is open.
	 */
	void begin();

	/**
	 * @brief Serves the pending requests, while open. Call from loop().
	 */
	void loop();

	/**
	 * @brief Closes the setup portal: the web server and the DNS redirect. Does
	 *        nothing while it is closed.
	 */
	void stop();

	/**
	 * @brief Tells whether the setup portal is open.
	 * @return true between begin() and stop().
	 */
	bool is_running() const;

	private:
	/**
	 * @brief Serves the menu, at /: the number of Wi-Fi networks, the certificate's
	 *        status, an item for every part of every PortalSection, and "Done & Connect".
	 *
	 * A part's item shows its summary, or "Not set" while it is empty.
	 */
	void handle_root();

	/**
	 * @brief Serves /wifi: the stored networks, each with a remove link, and a form
	 *        to add one.
	 */
	void handle_wifi_page();

	/**
	 * @brief Serves /certificate: the certificate's status, and a form to paste a
	 *        certificate and its private key.
	 *
	 * The saved ones are never shown back: anyone who can open the portal could
	 * read the private key.
	 * @param error What is wrong with the form sent, shown above the form with
	 *              status 400, or nullptr for none.
	 */
	void handle_certificate_page(const __FlashStringHelper* error = nullptr);

	/**
	 * @brief Serves a part's page, at <path>?i=<part, from 0>, or redirects to the
	 *        menu when "i" is missing or names no part.
	 * @param section The section the page belongs to.
	 */
	void handle_section_page(PortalSection& section);

	/**
	 * @brief Sends a part's page: its heading, the section's inputs and a Save button.
	 * @param section The section the part belongs to.
	 * @param part The part's number, from 0.
	 * @param error What is wrong with the form sent, shown above the form with
	 *              status 400, or empty for none.
	 */
	void send_section_page(PortalSection& section, uint8_t part, const String& error = String());

	/**
	 * @brief Stores the network sent from /wifi, unless its name is empty, and
	 *        redirects back to /wifi.
	 */
	void handle_add();

	/**
	 * @brief Removes the stored network that "i" names, from 0, and redirects back to /wifi.
	 */
	void handle_remove();

	/**
	 * @brief Saves the certificate and private key sent from /certificate, and
	 *        redirects back to it.
	 *
	 * They are saved only when they are PEM and belong together; otherwise the page
	 * is served again with what is wrong. Once saved, the next /iam already
	 * presents them.
	 */
	void handle_certificate();

	/**
	 * @brief Saves a part's form, the part named by "i", and redirects back to its page.
	 *
	 * When the section refuses the form, the page is served again with what is
	 * wrong. When "i" is missing or names no part, it redirects to the menu.
	 * @param section The section the form belongs to.
	 */
	void handle_section(PortalSection& section);

	/**
	 * @brief Restarts the board, so every setting applies: modules read their parts'
	 *        settings only at start.
	 *
	 * Sends a "Restarting" page first, and waits 500 ms for it to reach the browser.
	 */
	void handle_finish();

	/**
	 * @brief Redirects the browser with 303 See Other, so it loads the page with GET.
	 * @param path The page, e.g. "/wifi".
	 */
	void redirect(const String& path);

	/**
	 * @brief Redirects any other URL to the menu.
	 *
	 * The URL is absolute, to the setup access point, so OS connectivity probes,
	 * sent with a foreign Host header, land here.
	 */
	void redirect_to_portal();

	/** @brief The web server, on port 80. */
	WebServer server{80};

	/** @brief The stored Wi-Fi networks. */
	CredentialsStore credentials;

	/** @brief The board's certificate and private key. */
	CertificateStore certificate_store;

	/** @brief Whether begin() was called and stop() was not since. */
	bool running = false;

	/** @brief Whether the routes are registered: the first begin() does it, once. */
	bool routes_registered = false;
};

}
