#include "store/certificate_store.h"

namespace {
	/** @brief The NVS key of the certificate. */
	constexpr const char* KEY_CRT = "crt";

	/** @brief The NVS key of the certificate's private key. */
	constexpr const char* KEY_KEY = "key";
}

CertificateStore::CertificateStore() : Store("certificate") {}

bool CertificateStore::has_certificate() const {
	return has_key(KEY_CRT) && has_key(KEY_KEY);
}

String CertificateStore::get_certificate() const {
	return get_string(KEY_CRT);
}

String CertificateStore::get_key() const {
	return get_string(KEY_KEY);
}

void CertificateStore::set_certificate(const String& crt, const String& key) {
	put_string(KEY_CRT, crt);
	put_string(KEY_KEY, key);
}
