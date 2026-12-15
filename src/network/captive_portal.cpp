#include "network/captive_portal.h"

#include <WiFi.h>
#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>

#include "dht/dht11_sensor.h"
#include "led_strip/led_strip.h"
#include "network/dns.h"
#include "network/http.h"
#include "network/network.h"

namespace {

	// True when crt is a certificate and key is the private key that belongs to it, both PEM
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

	// Every page starts the same: the style, then its heading. Pages other than
	// the menu lead back to it.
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

	const __FlashStringHelper* certificate_badge(bool saved) {
		return saved ? F("<span class='badge ok'>OK</span>") : F("<span class='badge missing'>Missing</span>");
	}

	// Numbered only when the board has more than one
	String strip_name(uint8_t index) {
		return ILEDStrip::total() > 1 ? "LED Strip " + String(index + 1) : String(F("LED Strip"));
	}

	String dht_name(uint8_t index) {
		return DHT11Sensor::total() > 1 ? "Temperature Sensor " + String(index + 1) : String(F("Temperature Sensor"));
	}

}

namespace net {

	void CaptivePortal::begin() {
		if (running) {
			return;
		}

		network.dns().start(WiFi.softAPIP());

		// Register routes once — WebServer::on() appends handlers and never frees
		// them, so re-registering on every captive cycle would leak.
		if (!routes_registered) {
			server.on("/", [this]() { handle_root(); });

			server.on("/wifi", [this]() { handle_wifi_page(); });
			server.on("/add", HTTP_POST, [this]() { handle_add(); });
			server.on("/remove", [this]() { handle_remove(); });

			server.on("/certificate", HTTP_GET, [this]() { handle_certificate_page(); });
			server.on("/certificate", HTTP_POST, [this]() { handle_certificate(); });

			server.on("/led_strip", HTTP_GET, [this]() { handle_led_strip_page(); });
			server.on("/led_strip", HTTP_POST, [this]() { handle_led_strip(); });

			server.on("/dht", HTTP_GET, [this]() { handle_dht_page(); });
			server.on("/dht", HTTP_POST, [this]() { handle_dht(); });

			server.on("/connect", HTTP_POST, [this]() { handle_finish(); });

			// Any other URL (incl. OS connectivity probes like /generate_204,
			// /hotspot-detect.html) gets redirected to the portal, which is what
			// makes phones show "Sign in to network" and auto-open the page.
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

	// ---------------------------------------------------------------- pages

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

		for (uint8_t i = 0; i < ILEDStrip::total(); i++) {
			html += "<a class=item href='/led_strip?i=" + String(i) + "'><b>" + strip_name(i) + "</b>";
			const uint8_t pin = led_strip_store.get_pin(i);
			if (pin == LEDStripStore::NO_PIN) {
				html += F("<span class='badge missing'>No pin</span>");
			} else {
				html += F("<span class=value>Pin ");
				html += pin;
				html += F(" &middot; ");
				html += led_strip_store.get_count(i);
				html += F(" LEDs</span>");
			}
			html += F("</a>");
		}

		for (uint8_t i = 0; i < DHT11Sensor::total(); i++) {
			html += "<a class=item href='/dht?i=" + String(i) + "'><b>" + dht_name(i) + "</b>";
			const uint8_t pin = dht_store.get_pin(i);
			if (pin == DHTStore::NO_PIN) {
				html += F("<span class='badge missing'>No pin</span>");
			} else {
				html += F("<span class=value>Pin ");
				html += pin;
				html += F("</span>");
			}
			html += F("</a>");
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

		// Never shown back: anyone who can open the portal could read the private key
		html += F("<form method=POST action=/certificate>"
			"<textarea name=crt rows=6 spellcheck=false placeholder='-----BEGIN CERTIFICATE-----'></textarea>"
			"<textarea name=key rows=4 spellcheck=false placeholder='-----BEGIN PRIVATE KEY-----'></textarea>"
			"<button>Save</button></form>");

		server.send(error ? 400 : 200, "text/html", html);
	}

	void CaptivePortal::handle_led_strip_page() {
		const long index = server.arg("i").toInt();
		if (!server.hasArg("i") || index < 0 || index >= ILEDStrip::total()) {
			redirect("/");
			return;
		}

		send_led_strip_page(index);
	}

	void CaptivePortal::send_led_strip_page(uint8_t index, const String& error) {
		String html = page_start(strip_name(index), true);

		if (!error.isEmpty()) {
			html += "<p class=error>" + error + "</p>";
		}

		html += F("<form method=POST action=/led_strip><input type=hidden name=i value=");
		html += index;
		html += F("><h3>Pin</h3><input name=pin type=number min=0 max=48 required placeholder='GPIO number, e.g. 16'");
		const uint8_t pin = led_strip_store.get_pin(index);
		if (pin != LEDStripStore::NO_PIN) {
			html += F(" value=");
			html += pin;
		}
		html += F("><h3>LED count</h3><input name=count type=number min=1 max=");
		html += LEDStripStore::MAX_COUNT;
		html += F(" required value=");
		html += led_strip_store.get_count(index);
		html += F("><button>Save</button></form>"
			"<p class=note>Changes apply once the device restarts: press Done &amp; Connect on the setup page.</p>");

		server.send(error.isEmpty() ? 200 : 400, "text/html", html);
	}

	void CaptivePortal::handle_dht_page() {
		const long index = server.arg("i").toInt();
		if (!server.hasArg("i") || index < 0 || index >= DHT11Sensor::total()) {
			redirect("/");
			return;
		}

		send_dht_page(index);
	}

	void CaptivePortal::send_dht_page(uint8_t index, const String& error) {
		String html = page_start(dht_name(index), true);

		if (!error.isEmpty()) {
			html += "<p class=error>" + error + "</p>";
		}

		html += F("<form method=POST action=/dht><input type=hidden name=i value=");
		html += index;
		html += F("><h3>Data pin</h3><input name=pin type=number min=0 max=48 required placeholder='GPIO number, e.g. 4'");
		const uint8_t pin = dht_store.get_pin(index);
		if (pin != DHTStore::NO_PIN) {
			html += F(" value=");
			html += pin;
		}
		html += F("><button>Save</button></form>"
			"<p class=note>The pin the DHT11's data line is wired to. "
			"Changes apply once the device restarts: press Done &amp; Connect on the setup page.</p>");

		server.send(error.isEmpty() ? 200 : 400, "text/html", html);
	}

	// ---------------------------------------------------------------- forms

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
		// Browsers end a textarea's lines with \r\n: keep the PEM as the files have it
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
		network.http().set_client_cert(crt, key);   // the next /iam already presents it
		redirect("/certificate");
	}

	void CaptivePortal::handle_led_strip() {
		const long index = server.arg("i").toInt();
		if (!server.hasArg("i") || index < 0 || index >= ILEDStrip::total()) {
			redirect("/");
			return;
		}

		const long pin = server.arg("pin").toInt();
		const long count = server.arg("count").toInt();

		if (pin < 0 || pin > UINT8_MAX || !ILEDStrip::usable_pin(pin)) {
			send_led_strip_page(index, "Pin " + String(pin) + " can't drive a strip.");
			return;
		}
		const String owner = pin_owner(pin, strip_name(index));
		if (!owner.isEmpty()) {
			send_led_strip_page(index, "Pin " + String(pin) + " is taken by " + owner + ".");
			return;
		}
		if (count < 1 || count > LEDStripStore::MAX_COUNT) {
			send_led_strip_page(index, "The LED count goes from 1 to " + String(LEDStripStore::MAX_COUNT) + ".");
			return;
		}

		led_strip_store.set_pin(index, pin);
		led_strip_store.set_count(index, count);
		redirect("/led_strip?i=" + String(index));
	}

	void CaptivePortal::handle_dht() {
		const long index = server.arg("i").toInt();
		if (!server.hasArg("i") || index < 0 || index >= DHT11Sensor::total()) {
			redirect("/");
			return;
		}

		// A strip's pins suit it too: the DHT11's data line is driven as well as read
		const long pin = server.arg("pin").toInt();
		if (pin < 0 || pin > UINT8_MAX || !ILEDStrip::usable_pin(pin)) {
			send_dht_page(index, "Pin " + String(pin) + " can't be used.");
			return;
		}
		const String owner = pin_owner(pin, dht_name(index));
		if (!owner.isEmpty()) {
			send_dht_page(index, "Pin " + String(pin) + " is taken by " + owner + ".");
			return;
		}

		dht_store.set_pin(index, pin);
		redirect("/dht?i=" + String(index));
	}

	// Restarts the board, so every setting applies: a strip's pin and LED count, and a sensor's pin, are only read at start.
	void CaptivePortal::handle_finish() {
		server.send(200, "text/html", F(
			"<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
			"<body style='font-family:system-ui,sans-serif;text-align:center;margin-top:48px'>"
			"<h2>Restarting&hellip;</h2><p>The device connects once it has started. You can close this page.</p>"));

		delay(500);   // lets the page reach the browser first
		ESP.restart();
	}

	String CaptivePortal::pin_owner(uint8_t pin, const String& except) const {
		for (uint8_t i = 0; i < ILEDStrip::total(); i++) {
			if (led_strip_store.get_pin(i) == pin && strip_name(i) != except) {
				return strip_name(i);
			}
		}
		for (uint8_t i = 0; i < DHT11Sensor::total(); i++) {
			if (dht_store.get_pin(i) == pin && dht_name(i) != except) {
				return dht_name(i);
			}
		}
		return String();
	}

	void CaptivePortal::redirect(const String& path) {
		server.sendHeader("Location", path);
		server.send(303);   // See Other -> GET path
	}

	void CaptivePortal::redirect_to_portal() {
		// Absolute URL to the AP so probes (sent with a foreign Host header) land here.
		server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/");
		server.send(302, "text/plain", "");
	}

}
