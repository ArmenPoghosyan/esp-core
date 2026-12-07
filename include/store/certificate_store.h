#pragma once

#include "store/store.h"

/**
 * @brief Stores this board's certificate and private key (PEM) in NVS, set in
 *        the captive portal. NVS survives firmware uploads, so the board keeps
 *        its identity across flashes; only a full chip erase clears it.
 */
class CertificateStore : public Store {
	public:
	CertificateStore();

	bool has_certificate() const;
	String get_certificate() const;
	String get_key() const;
	void set_certificate(const String& crt, const String& key);
};
