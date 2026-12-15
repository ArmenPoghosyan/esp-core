#pragma once

#include <Arduino.h>

#include <vector>

namespace net {

/**
 * @brief The answer to an Http request.
 */
struct HttpResponse {
	/** @brief The HTTP status code (> 0), or a negative error code when the request failed. */
	int status = 0;

	/** @brief The response body; empty when the request failed. */
	String body;

	/**
	 * @brief Tells whether the request succeeded.
	 * @return true for a 2xx status.
	 */
	bool ok() const { return status >= 200 && status < 300; }
};

/**
 * @brief A minimal HTTP/HTTPS client, which uses TLS for https:// URLs.
 *
 * HTTPS verifies the server certificate automatically against the built-in
 * Mozilla root-CA bundle (like a browser) — no certificates to ship. Call
 * set_ca_cert() to instead pin one specific root CA (PEM).
 */
class Http {
	public:
	/**
	 * @brief Sends a GET request.
	 * @param url The URL, http:// or https://.
	 * @return The response.
	 */
	HttpResponse get(const String& url);

	/**
	 * @brief Sends a POST request.
	 * @param url The URL, http:// or https://.
	 * @param body The request body.
	 * @param content_type The body's Content-Type.
	 * @return The response.
	 */
	HttpResponse post(const String& url, const String& body, const String& content_type = "application/json");

	/**
	 * @brief Adds a header to every request from now on.
	 * @param name The header's name.
	 * @param value Its value.
	 */
	void set_header(const String& name, const String& value);

	/**
	 * @brief Removes every header added with set_header().
	 */
	void clear_headers();

	/**
	 * @brief Pins one root CA for HTTPS, in place of the Mozilla bundle.
	 * @param pem The root CA, PEM, or nullptr to use the bundle again. It is not copied:
	 *            it must stay valid while requests are made.
	 */
	void set_ca_cert(const char* pem);

	/**
	 * @brief Sets the certificate presented to HTTPS servers that ask for one (mTLS).
	 * @param crt_pem The certificate, PEM.
	 * @param key_pem Its private key, PEM. Neither is presented unless both are set.
	 */
	void set_client_cert(const String& crt_pem, const String& key_pem);

	/**
	 * @brief Sets how long a request waits to connect, and then for the response.
	 * @param ms Each wait, in ms.
	 */
	void set_timeout(uint16_t ms);

	private:
	/**
	 * @brief A header added to every request.
	 */
	struct Header {
		/** @brief The header's name. */
		String name;

		/** @brief Its value. */
		String value;
	};

	/**
	 * @brief Sends a request, over TLS for https:// URLs, and logs the TLS error when an
	 *        HTTPS request fails.
	 * @param method "GET" or "POST". Not read: a body sends a POST, no body a GET.
	 * @param url The URL, http:// or https://.
	 * @param body The request body, or nullptr for none.
	 * @param content_type The body's Content-Type; unused without a body.
	 * @return The response: status -1 when the URL could not be used, another negative
	 *         error code when the request failed.
	 */
	HttpResponse request(const char* method, const String& url, const String* body, const String& content_type);

	/** @brief The headers added with set_header(). */
	std::vector<Header> headers;

	/** @brief The pinned root CA, PEM, or nullptr to use the Mozilla bundle. */
	const char* ca_cert = nullptr;

	/** @brief The client certificate, PEM; empty for none. */
	String client_crt;

	/** @brief The client certificate's private key, PEM; empty for none. */
	String client_key;

	/** @brief How long a request waits to connect, and then for the response, in ms. */
	uint16_t timeout_ms = 10000;
};

}
