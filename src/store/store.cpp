#include "store/store.h"

#include "env.h"

// An undefined name counts as 0 inside #if, so a missing include would
// silently select the EEPROM backend. Fail loudly instead.
#if !defined(MEMORY_TYPE) || !defined(MEMORY_PREFERENCES)
#error "MEMORY_TYPE is not defined: it comes from env.h and consts.h"
#endif

#if MEMORY_TYPE == MEMORY_EEPROM
#include <EEPROM.h>
#include <vector>
#include <cstdlib>
#elif MEMORY_TYPE == MEMORY_FLASH
#include <LittleFS.h>
#include <vector>
#include <cstdlib>
#else
#include <Preferences.h>
#endif

Store::Store(const char* ns) : ns(ns) {}

#if MEMORY_TYPE == MEMORY_EEPROM || MEMORY_TYPE == MEMORY_FLASH

namespace {
	/**
	 * @brief One stored value, with the namespace and key it is stored under.
	 */
	struct Record {
		/** @brief The namespace. */
		String ns;

		/** @brief The key. */
		String key;

		/** @brief The value, as text: numbers are kept in decimal. */
		String value;
	};

	/**
	 * @brief Reads the serialized store from the backend: the EEPROM region or the LittleFS file.
	 * @return The blob; empty when nothing valid is stored yet.
	 */
	std::vector<uint8_t> backend_read();

	/**
	 * @brief Writes the serialized store to the backend, replacing what it held.
	 * @param blob The serialized store.
	 */
	void backend_write(const std::vector<uint8_t>& blob);

	/**
	 * @brief Appends a 16-bit number, high byte first.
	 * @param out The blob it appends to.
	 * @param value The number.
	 */
	void write_u16(std::vector<uint8_t>& out, uint16_t value) {
		out.push_back(static_cast<uint8_t>(value >> 8));
		out.push_back(static_cast<uint8_t>(value & 0xFF));
	}

	/**
	 * @brief Appends a string: its length, as write_u16() writes it, then its bytes.
	 * @param out The blob it appends to.
	 * @param s The string, at most 65535 bytes.
	 */
	void write_str(std::vector<uint8_t>& out, const String& s) {
		write_u16(out, static_cast<uint16_t>(s.length()));
		for (size_t i = 0; i < s.length(); i++) {
			out.push_back(static_cast<uint8_t>(s[i]));
		}
	}

	/**
	 * @brief Reads a 16-bit number written by write_u16().
	 * @param in The blob.
	 * @param pos Where to read, from 0; moved past the number, or to the end when
	 *            fewer than 2 bytes are left.
	 * @return The number, or 0 when fewer than 2 bytes are left.
	 */
	uint16_t read_u16(const std::vector<uint8_t>& in, size_t& pos) {
		if (pos + 1 >= in.size()) {
			pos = in.size();
			return 0;
		}
		const uint16_t value = (static_cast<uint16_t>(in[pos]) << 8) | in[pos + 1];
		pos += 2;
		return value;
	}

	/**
	 * @brief Reads a string written by write_str().
	 * @param in The blob.
	 * @param pos Where to read, from 0; moved past the string.
	 * @return The string, cut short when the blob ends first.
	 */
	String read_str(const std::vector<uint8_t>& in, size_t& pos) {
		const uint16_t len = read_u16(in, pos);
		String s;
		s.reserve(len);
		for (uint16_t i = 0; i < len && pos < in.size(); i++) {
			s += static_cast<char>(in[pos++]);
		}
		return s;
	}

	/**
	 * @brief Reads the whole store from the backend: the number of records, then each
	 *        record's namespace, key and value.
	 * @return Every record of every namespace; none when nothing is stored yet.
	 */
	std::vector<Record> load_all() {
		std::vector<Record> records;

		const std::vector<uint8_t> blob = backend_read();
		if (blob.size() < 2) {
			return records;
		}

		size_t pos = 0;
		const uint16_t count = read_u16(blob, pos);
		for (uint16_t i = 0; i < count && pos < blob.size(); i++) {
			Record r;
			r.ns = read_str(blob, pos);
			r.key = read_str(blob, pos);
			r.value = read_str(blob, pos);
			records.push_back(r);
		}

		return records;
	}

	/**
	 * @brief Writes the whole store to the backend, as load_all() reads it.
	 * @param records Every record of every namespace.
	 */
	void save_all(const std::vector<Record>& records) {
		std::vector<uint8_t> blob;
		write_u16(blob, static_cast<uint16_t>(records.size()));
		for (const Record& r : records) {
			write_str(blob, r.ns);
			write_str(blob, r.key);
			write_str(blob, r.value);
		}
		backend_write(blob);
	}
}

void Store::clear() {
	std::vector<Record> kept;
	for (const Record& r : load_all()) {
		if (r.ns != ns) {
			kept.push_back(r);
		}
	}
	save_all(kept);
}

bool Store::has_key(const char* key) const {
	for (const Record& r : load_all()) {
		if (r.ns == ns && r.key == key) {
			return true;
		}
	}
	return false;
}

void Store::remove_key(const char* key) {
	std::vector<Record> records = load_all();
	for (size_t i = 0; i < records.size(); i++) {
		if (records[i].ns == ns && records[i].key == key) {
			records.erase(records.begin() + i);
			save_all(records);
			return;
		}
	}
}

String Store::get_string(const char* key, const String& fallback) const {
	for (const Record& r : load_all()) {
		if (r.ns == ns && r.key == key) {
			return r.value;
		}
	}
	return fallback;
}

void Store::put_string(const char* key, const String& value) {
	std::vector<Record> records = load_all();
	for (Record& r : records) {
		if (r.ns == ns && r.key == key) {
			r.value = value;
			save_all(records);
			return;
		}
	}
	records.push_back(Record{ String(ns), String(key), value });
	save_all(records);
}

uint32_t Store::get_uint(const char* key, uint32_t fallback) const {
	for (const Record& r : load_all()) {
		if (r.ns == ns && r.key == key) {
			return static_cast<uint32_t>(strtoul(r.value.c_str(), nullptr, 10));
		}
	}
	return fallback;
}

void Store::put_uint(const char* key, uint32_t value) {
	put_string(key, String(value));
}

#endif

#if MEMORY_TYPE == MEMORY_EEPROM

#ifndef STORE_EEPROM_SIZE
/** @brief The EEPROM region's size, in bytes: a 2-byte length, then the serialized store. */
#define STORE_EEPROM_SIZE 512
#endif

namespace {
	/** @brief Whether EEPROM.begin() has run. */
	bool eeprom_ready = false;

	/**
	 * @brief Starts the EEPROM, STORE_EEPROM_SIZE bytes, on the first call.
	 */
	void eeprom_ensure() {
		if (!eeprom_ready) {
			EEPROM.begin(STORE_EEPROM_SIZE);
			eeprom_ready = true;
		}
	}

	/**
	 * @brief Reads the serialized store from the EEPROM: a 2-byte length, high byte
	 *        first, then the blob.
	 * @return The blob; empty when the region is blank (length 0xFFFF) or its length
	 *         does not fit the region.
	 */
	std::vector<uint8_t> backend_read() {
		eeprom_ensure();

		std::vector<uint8_t> blob;
		const uint16_t length = (static_cast<uint16_t>(EEPROM.read(0)) << 8) | EEPROM.read(1);
		if (length == 0xFFFF || static_cast<size_t>(length) + 2 > STORE_EEPROM_SIZE) {
			return blob;
		}

		blob.reserve(length);
		for (uint16_t i = 0; i < length; i++) {
			blob.push_back(EEPROM.read(2 + i));
		}
		return blob;
	}

	/**
	 * @brief Writes the serialized store to the EEPROM, after its 2-byte length.
	 *
	 * A blob that does not fit in STORE_EEPROM_SIZE is not written at all, rather
	 * than corrupt the region: the change is lost.
	 * @param blob The serialized store.
	 */
	void backend_write(const std::vector<uint8_t>& blob) {
		eeprom_ensure();

		if (blob.size() + 2 > STORE_EEPROM_SIZE) {
			return;
		}

		EEPROM.write(0, static_cast<uint8_t>(blob.size() >> 8));
		EEPROM.write(1, static_cast<uint8_t>(blob.size() & 0xFF));
		for (size_t i = 0; i < blob.size(); i++) {
			EEPROM.write(2 + i, blob[i]);
		}
		EEPROM.commit();
	}
}

#elif MEMORY_TYPE == MEMORY_FLASH

namespace {
	/** @brief The LittleFS file that holds the whole serialized store. */
	constexpr const char* STORE_PATH = "/store.kv";

	/** @brief Whether LittleFS.begin() has run. */
	bool fs_ready = false;

	/**
	 * @brief Mounts LittleFS on the first call, formatting it when it does not mount.
	 */
	void fs_ensure() {
		if (!fs_ready) {
			LittleFS.begin(true);
			fs_ready = true;
		}
	}

	/**
	 * @brief Reads the serialized store from STORE_PATH.
	 * @return The file's bytes; empty when there is no file yet.
	 */
	std::vector<uint8_t> backend_read() {
		fs_ensure();

		std::vector<uint8_t> blob;
		File file = LittleFS.open(STORE_PATH, "r");
		if (!file) {
			return blob;
		}

		blob.reserve(file.size());
		while (file.available()) {
			blob.push_back(static_cast<uint8_t>(file.read()));
		}
		file.close();
		return blob;
	}

	/**
	 * @brief Overwrites STORE_PATH with the serialized store; does nothing when the
	 *        file cannot be opened.
	 * @param blob The serialized store.
	 */
	void backend_write(const std::vector<uint8_t>& blob) {
		fs_ensure();

		File file = LittleFS.open(STORE_PATH, "w");
		if (!file) {
			return;
		}

		if (!blob.empty()) {
			file.write(blob.data(), blob.size());
		}
		file.close();
	}
}

#else

void Store::clear() {
	Preferences prefs;
	prefs.begin(ns, false);
	prefs.clear();
	prefs.end();
}

bool Store::has_key(const char* key) const {
	Preferences prefs;
	prefs.begin(ns, true);
	const bool present = prefs.isKey(key);
	prefs.end();
	return present;
}

void Store::remove_key(const char* key) {
	Preferences prefs;
	prefs.begin(ns, false);
	prefs.remove(key);
	prefs.end();
}

String Store::get_string(const char* key, const String& fallback) const {
	Preferences prefs;
	prefs.begin(ns, true);
	String value = prefs.getString(key, fallback);
	prefs.end();
	return value;
}

void Store::put_string(const char* key, const String& value) {
	Preferences prefs;
	prefs.begin(ns, false);
	prefs.putString(key, value);
	prefs.end();
}

uint32_t Store::get_uint(const char* key, uint32_t fallback) const {
	Preferences prefs;
	prefs.begin(ns, true);
	const uint32_t value = prefs.getUInt(key, fallback);
	prefs.end();
	return value;
}

void Store::put_uint(const char* key, uint32_t value) {
	Preferences prefs;
	prefs.begin(ns, false);
	prefs.putUInt(key, value);
	prefs.end();
}

#endif
