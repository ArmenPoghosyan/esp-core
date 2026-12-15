#include "network/captive_portal.h"

#include <WiFi.h>
#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>

#include "network/dns.h"
#include "network/http.h"
#include "network/network.h"

namespace {

	/**
	 * @brief Tells whether a certificate and a private key belong together.
	 * @param crt The certificate, PEM.
	 * @param key The private key, PEM.
	 * @return true when crt is a certificate and key is the private key that belongs to it.
	 */
	bool is_matching_pair(const String& crt, const String& key) {
		mbedtls_x509_crt cert;
		mbedtls_pk_context pk;
		mbedtls_x509_crt_init(&cert);
		mbedtls_pk_init(&pk);

		// PEM is only recognised when the length includes the terminating '\0'
		const bool matching =
			mbedtls_x509_crt_parse(&cert, reinterpret_cast<const unsigned char*>(crt.c_str()), crt.length() + 1) == 0
			&& mbedtls_pk_parse_key(&pk, reinterpret_cast<const unsigned char*>(key.c_str()), key.length() + 1, nullptr, 0) == 0
			&& mbedtls_pk_check_pair(&cert.pk, &pk) == 0;

		mbedtls_x509_crt_free(&cert);
		mbedtls_pk_free(&pk);
		return matching;
	}

	/**
	 * @brief Starts a page the way every page starts: the style, then its title and heading.
	 * @param title The page's title and heading.
	 * @param back Whether to lead back to the menu, as every page but the menu does.
	 * @return The page's HTML so far.
	 */
	String page_start(const String& title, bool back) {
		String html = F(
			"<!doctype html><meta charset=utf-8>"
			"<meta name=viewport content='width=device-width,initial-scale=1'><style>"
			"body{font-family:system-ui,sans-serif;max-width:380px;margin:0 auto;padding:16px;color:#222;background:#f2f2f7}"
			"h1{font-size:24px;margin:8px 4px 16px}"
			"h3{font-size:12px;color:#888;text-transform:uppercase;letter-spacing:.04em;margin:16px 4px 6px}"
			"a{text-decoration:none}"
			".back{display:inline-block;margin:4px;color:#0a84ff;font-size:15px}"
			".item,.row{display:flex;align-items:center;gap:10px;margin-bottom:10px;padding:16px;border-radius:14px;background:#fff;color:#222;font-size:17px}"
			".item b,.row b{flex:1;font-weight:600}"
			".item::after{content:'\\203A';color:#bbb;font-size:22px;line-height:1}"
			".value{color:#666;font-size:14px}"
			"ul{list-style:none;padding:0;margin:0;border-radius:14px;background:#fff}"
			"li{display:flex;justify-content:space-between;align-items:center;padding:12px 16px;border-bottom:1px solid #eee}"
			"li:last-child{border:0}"
			".remove{color:#d1242f;font-size:13px}"
			"input,textarea,button{width:100%;padding:10px;margin:4px 0;box-sizing:border-box;border:1px solid #ccc;border-radius:8px;font-size:14px}"
			"textarea{font:11px monospace;resize:vertical}"
			"button{padding:12px;border:0;background:#0a84ff;color:#fff;font-weight:600}"
			".badge{padding:2px 8px;border-radius:10px;color:#fff;font-size:12px;font-weight:600}"
			".ok{background:#1a7f37}.missing{background:#d1242f}"
			".note{margin:4px;color:#666;font-size:13px}.error{margin:4px 4px 10px;color:#d1242f;font-size:14px}"
			"</style><title>");
		html += title;
		html += F("</title>");
		if (back) {
			html += F("<a class=back href=/>&lsaquo; Setup</a>");
		}
		html += F("<h1>");
		html += title;
		html += F("</h1>");
		return html;
	}

	/**
	 * @brief Builds the certificate's status badge.
	 * @param saved Whether a certificate is saved.
	 * @return "OK" in green, or "Missing" in red, as HTML.
	 */
	const __FlashStringHelper* certificate_badge(bool saved) {
		return saved ? F("<span class='badge ok'>OK</span>") : F("<span class='badge missing'>Missing</span>");
	}

}

namespace net {

	void CaptivePortal::begin() {
		if (running) {
			return;
		}

		network.dns().start(WiFi.softAPIP());

		// Routes are registered once: WebServer::on() appends handlers and never
		// frees them, so registering them on every captive cycle would leak.
		if (!routes_registered) {
			server.on("/", [this]() { handle_root(); });

			server.on("/wifi", [this]() { handle_wifi_page(); });
			server.on("/add", HTTP_POST, [this]() { handle_add(); });
			server.on("/remove", [this]() { handle_remove(); });

			server.on("/certificate", HTTP_GET, [this]() { handle_certificate_page(); });
			server.on("/certificate", HTTP_POST, [this]() { handle_certificate(); });

			// Every module's section is registered by now, by a global object.
			for (PortalSection* section : PortalSection::all()) {
				server.on(section->get_path(), HTTP_GET, [this, section]() { handle_section_page(*section); });
				server.on(section->get_path(), HTTP_POST, [this, section]() { handle_section(*section); });
			}

			server.on("/connect", HTTP_POST, [this]() { handle_finish(); });

			// Redirecting any other URL, OS connectivity probes such as /generate_204
			// and /hotspot-detect.html too, is what makes phones show "Sign in to
			// network" and open the page by themselves.
			server.onNotFound([this]() { redirect_to_portal(); });

			routes_registered = true;
		}

		server.begin();
		running = true;
	}

	void CaptivePortal::loop() {
		if (running) {
			server.handleClient();
		}
	}

	void CaptivePortal::stop() {
		if (!running) {
			return;
		}

		server.stop();
		network.dns().stop();
		running = false;
	}

	bool CaptivePortal::is_running() const {
		return running;
	}

	void CaptivePortal::handle_root() {
		String html = page_start(F("Setup"), false);

		const size_t networks = credentials.count();
		html += F("<a class=item href=/wifi><b>Wi-Fi</b><span class=value>");
		html += networks;
		html += networks == 1 ? F(" network") : F(" networks");
		html += F("</span></a>");

		html += F("<a class=item href=/certificate><b>Certificate</b>");
		html += certificate_badge(certificate_store.has_certificate());
		html += F("</a>");

		for (PortalSection* section : PortalSection::all()) {
			for (uint8_t part = 0; part < section->total(); part++) {
				html += "<a class=item href='" + String(section->get_path()) + "?i=" + String(part) + "'><b>" + section->name(part) + "</b>";
				const String summary = section->summary(part);
				if (summary.isEmpty()) {
					html += F("<span class='badge missing'>Not set</span>");
				} else {
					html += "<span class=value>" + summary + "</span>";
				}
				html += F("</a>");
			}
		}

		html += F("<form method=POST action=/connect style='margin-top:24px'><button>Done &amp; Connect</button></form>");

		server.send(200, "text/html", html);
	}

	void CaptivePortal::handle_wifi_page() {
		String html = page_start(F("Wi-Fi"), true);

		html += F("<h3>Saved networks</h3>");
		const std::vector<Credentials> saved = credentials.get_credentials();
		if (saved.empty()) {
			html += F("<p class=note>None yet.</p>");
		} else {
			html += F("<ul>");
			for (size_t i = 0; i < saved.size(); i++) {
				html += "<li><span>" + saved[i].ssid + "</span>"
					"<a class=remove href='/remove?i=" + String(i) + "'>remove</a></li>";
			}
			html += F("</ul>");
		}

		html += F("<h3>Add network</h3><form method=POST action=/add>"
			"<input name=ssid placeholder='Network name'>"
			"<input name=pass type=password placeholder=Password>"
			"<button>Add</button></form>");

		server.send(200, "text/html", html);
	}

	void CaptivePortal::handle_certificate_page(const __FlashStringHelper* error) {
		String html = page_start(F("Certificate"), true);

		html += F("<div class=row><b>Status</b>");
		html += certificate_badge(certificate_store.has_certificate());
		html += F("</div>");

		if (error) {
			html += F("<p class=error>");
			html += error;
			html += F("</p>");
		}

		html += F("<form method=POST action=/certificate>"
			"<textarea name=crt rows=6 spellcheck=false placeholder='-----BEGIN CERTIFICATE-----'></textarea>"
			"<textarea name=key rows=4 spellcheck=false placeholder='-----BEGIN PRIVATE KEY-----'></textarea>"
			"<button>Save</button></form>");

		server.send(error ? 400 : 200, "text/html", html);
	}

	void CaptivePortal::handle_section_page(PortalSection& section) {
		const long part = server.arg("i").toInt();
		if (!server.hasArg("i") || part < 0 || part >= section.total()) {
			redirect("/");
			return;
		}

		send_section_page(section, part);
	}

	void CaptivePortal::send_section_page(PortalSection& section, uint8_t part, const String& error) {
		String html = page_start(section.name(part), true);

		if (!error.isEmpty()) {
			html += "<p class=error>" + error + "</p>";
		}

		html += "<form method=POST action=" + String(section.get_path()) + "><input type=hidden name=i value=" + String(part) + ">";
		html += section.fields(part);
		html += F("<button>Save</button></form>"
			"<p class=note>Changes apply once the device restarts: press Done &amp; Connect on the setup page.</p>");

		server.send(error.isEmpty() ? 200 : 400, "text/html", html);
	}

	void CaptivePortal::handle_add() {
		const String ssid = server.arg("ssid");
		const String pass = server.arg("pass");
		if (!ssid.isEmpty()) {
			credentials.add_credentials(ssid, pass);
		}
		redirect("/wifi");
	}

	void CaptivePortal::handle_remove() {
		if (server.hasArg("i")) {
			credentials.remove_credentials(server.arg("i").toInt());
		}
		redirect("/wifi");
	}

	void CaptivePortal::handle_certificate() {
		// Browsers end a textarea's lines with \r\n: the PEM is kept as the files have it.
		String crt = server.arg("crt");
		String key = server.arg("key");
		crt.replace("\r", "");
		key.replace("\r", "");
		crt.trim();
		key.trim();

		if (!is_matching_pair(crt, key)) {
			handle_certificate_page(F("Not saved: paste a certificate and the private key that belongs to it."));
			return;
		}

		certificate_store.set_certificate(crt, key);
		network.http().set_client_cert(crt, key);
		redirect("/certificate");
	}

	void CaptivePortal::handle_section(PortalSection& section) {
		const long part = server.arg("i").toInt();
		if (!server.hasArg("i") || part < 0 || part >= section.total()) {
			redirect("/");
			return;
		}

		const String error = section.save(part, [this](const char* name) { return server.arg(name); });
		if (!error.isEmpty()) {
			send_section_page(section, part, error);
			return;
		}
		redirect(String(section.get_path()) + "?i=" + String(part));
	}

	void CaptivePortal::handle_finish() {
		server.send(200, "text/html", F(
			"<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
			"<body style='font-family:system-ui,sans-serif;text-align:center;margin-top:48px'>"
			"<h2>Restarting&hellip;</h2><p>The device connects once it has started. You can close this page.</p>"));

		delay(500);
		ESP.restart();
	}

	void CaptivePortal::redirect(const String& path) {
		server.sendHeader("Location", path);
		server.send(303);
	}

	void CaptivePortal::redirect_to_portal() {
		server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/");
		server.send(302, "text/plain", "");
	}

}
