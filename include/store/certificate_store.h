#pragma once

#include "store/store.h"

/**
 * @brief Stores the board's certificate and private key, in PEM, in NVS.
 *
 * They are set in the setup portal, and the board presents them to the server,
 * which refuses a board without them. NVS survives firmware uploads, so the board
 * keeps its identity across flashes; only a full chip erase clears it.
 */
class CertificateStore : public Store {
	public:
	/**
	 * @brief Opens the "certificate" namespace.
	 */
	CertificateStore();

	/**
	 * @brief Tells whether a certificate is stored.
	 * @return true when both the certificate and its private key are stored.
	 */
	bool has_certificate() const;

	/**
	 * @brief Reads the certificate.
	 * @return The certificate, in PEM; empty when none is stored.
	 */
	String get_certificate() const;

	/**
	 * @brief Reads the certificate's private key.
	 * @return The private key, in PEM; empty when none is stored.
	 */
	String get_key() const;

	/**
	 * @brief Saves a certificate and its private key, replacing those stored before.
	 * @param crt The certificate, in PEM.
	 * @param key Its private key, in PEM.
	 */
	void set_certificate(const String& crt, const String& key);
};
