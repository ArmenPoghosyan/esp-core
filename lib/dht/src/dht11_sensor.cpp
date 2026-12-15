#include "dht/dht11_sensor.h"

#include "dht_section.h"
#include "dht_store.h"

#include <algorithm>

namespace {
	/**
	 * @brief Every declared sensor, in the order of declaration: its number for the
	 *        setup portal.
	 *
	 * Built inside a function because sensors are global objects of other files,
	 * which may be constructed before this file's globals.
	 * @return The list of sensors.
	 */
	std::vector<DHT11Sensor*>& sensors() {
		static std::vector<DHT11Sensor*> list;
		return list;
	}

	/** @brief The start signal: how long the line is held low, in ms. The DHT11 needs at least 18. */
	constexpr uint32_t START_MS = 20;

	/** @brief The longest a level of a reply may last, in µs. None lasts longer than ~90. */
	constexpr uint32_t TIMEOUT_US = 200;

	/** @brief A bit's high level above this many µs is a 1: ~27 µs is a 0, ~70 µs a 1. */
	constexpr uint32_t ONE_US = 48;

	/**
	 * @brief Measures how long the line stays at a level.
	 * @param pin The data pin.
	 * @param level The level it is at: HIGH or LOW.
	 * @return The time in µs until it changed, or TIMEOUT_US when it did not change in time.
	 */
	uint32_t hold_time(uint8_t pin, int level) {
		const uint32_t start = micros();
		uint32_t elapsed = 0;
		while (digitalRead(pin) == level && elapsed < TIMEOUT_US) {
			elapsed = micros() - start;
		}
		return elapsed;
	}
}

DHT11Sensor::DHT11Sensor() {
	static DHTSection section;
	sensors().push_back(this);
}

DHT11Sensor::~DHT11Sensor() {
	if (task) {
		vTaskDelete(task);
	}
	sensors().erase(std::remove(sensors().begin(), sensors().end(), this), sensors().end());
}

void DHT11Sensor::begin() {
	if (task) {
		return;
	}

	const uint8_t index = std::find(sensors().begin(), sensors().end(), this) - sensors().begin();
	pin = DHTStore().get_pin(index);
	if (pin == DHTStore::NO_PIN) {
		log_w("DHT11 %u has no pin: set one in the setup portal", index + 1);
		return;
	}

	// Open drain: the pin pulls the line low or lets it go, and reads it back
	pinMode(pin, OUTPUT_OPEN_DRAIN | PULLUP);
	digitalWrite(pin, HIGH);
	xTaskCreate(&DHT11Sensor::run, "dht", TASK_STACK, this, TASK_PRIORITY, &task);
}

uint8_t DHT11Sensor::total() {
	return sensors().size();
}

void DHT11Sensor::on_read(std::function<void(float, uint8_t)> callback) {
	read_callbacks.push_back(std::move(callback));
}

void DHT11Sensor::run(void* sensor) {
	DHT11Sensor* self = static_cast<DHT11Sensor*>(sensor);
	for (;;) {
		vTaskDelay(pdMS_TO_TICKS(READ_MS));
		self->read();
	}
}

void DHT11Sensor::read() {
	uint8_t data[5] = {};
	if (!receive(data)) {
		log_w("DHT11 on pin %u did not answer: check its wiring", pin);
		return;
	}
	if (static_cast<uint8_t>(data[0] + data[1] + data[2] + data[3]) != data[4]) {
		log_w("DHT11 on pin %u sent a garbled reading: skipped", pin);
		return;
	}

	const float humidity = data[0] + data[1] * 0.1f;
	float celsius = data[2] + (data[3] & 0x7F) * 0.1f;
	if (data[3] & 0x80) {
		celsius = -celsius;
	}
	fire_read(celsius, lroundf(humidity));
}

bool DHT11Sensor::receive(uint8_t (&data)[5]) {
	digitalWrite(pin, LOW);
	vTaskDelay(pdMS_TO_TICKS(START_MS));

	// The reply is timed by polling with interrupts on: a short one between two
	// edges stays well within the 21 µs either side of ONE_US, and the checksum
	// catches the rest. Task switches wait, as one would lose the reply.
	vTaskSuspendAll();
	digitalWrite(pin, HIGH);

	bool answered = hold_time(pin, LOW) < TIMEOUT_US
		&& hold_time(pin, HIGH) < TIMEOUT_US
		&& hold_time(pin, LOW) < TIMEOUT_US
		&& hold_time(pin, HIGH) < TIMEOUT_US;
	for (uint8_t bit = 0; answered && bit < 40; bit++) {
		const bool started = hold_time(pin, LOW) < TIMEOUT_US;
		const uint32_t high = hold_time(pin, HIGH);
		answered = started && high < TIMEOUT_US;
		data[bit / 8] = data[bit / 8] << 1 | (high > ONE_US);
	}

	xTaskResumeAll();
	return answered;
}

void DHT11Sensor::fire_read(float celsius, uint8_t humidity) {
	for (const auto& callback : read_callbacks) {
		callback(celsius, humidity);
	}
}
