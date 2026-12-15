#include "dht/dht11_sensor.h"

#include "store/dht_store.h"

#include <algorithm>

namespace {
	// Every declared sensor, in the order of declaration: its number for the
	// captive portal. Built inside a function because sensors are global objects
	// of other files, which may be constructed before this file's globals.
	std::vector<DHT11Sensor*>& sensors() {
		static std::vector<DHT11Sensor*> list;
		return list;
	}

	constexpr uint32_t START_MS = 20;      // the start signal: the line held low for at least 18 ms
	constexpr uint32_t TIMEOUT_US = 200;   // no level of a reply lasts longer than ~90 us
	constexpr uint32_t ONE_US = 48;        // a bit's high level: ~27 us is a 0, ~70 us a 1

	// How long the line stays at `level`, in us, up to TIMEOUT_US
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
	sensors().push_back(this);   // before setup(): nothing else runs yet
}

DHT11Sensor::~DHT11Sensor() {
	if (task) {
		vTaskDelete(task);
	}
	sensors().erase(std::remove(sensors().begin(), sensors().end(), this), sensors().end());
}

void DHT11Sensor::begin() {
	if (task) {
		return;   // already begun
	}

	const uint8_t index = std::find(sensors().begin(), sensors().end(), this) - sensors().begin();
	pin = DHTStore().get_pin(index);
	if (pin == DHTStore::NO_PIN) {
		log_w("DHT11 %u has no pin: set one in the setup portal", index + 1);
		return;
	}

	pinMode(pin, OUTPUT_OPEN_DRAIN | PULLUP);   // pulls the line low or lets it go, and reads it back
	digitalWrite(pin, HIGH);                    // let go: idle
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
		vTaskDelay(pdMS_TO_TICKS(READ_MS));   // first too: the DHT11 needs a second after power-up
		self->read();
	}
}

void DHT11Sensor::read() {
	uint8_t data[5] = {};   // humidity, its tenths, temperature, its tenths, checksum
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
		celsius = -celsius;   // below zero
	}
	fire_read(celsius, lroundf(humidity));
}

bool DHT11Sensor::receive(uint8_t (&data)[5]) {
	digitalWrite(pin, LOW);   // the start signal
	vTaskDelay(pdMS_TO_TICKS(START_MS));

	// The reply is timed by polling. Interrupts stay on: a short one between two
	// edges stays well within the 21 us either side of ONE_US, and the checksum
	// catches the rest. Only task switches wait, as one would lose the reply.
	vTaskSuspendAll();
	digitalWrite(pin, HIGH);   // let go: the sensor answers 20-40 us later

	bool answered = hold_time(pin, LOW) < TIMEOUT_US   // the line rising once let go
		&& hold_time(pin, HIGH) < TIMEOUT_US           // until the sensor pulls it low
		&& hold_time(pin, LOW) < TIMEOUT_US            // its reply: 80 us low,
		&& hold_time(pin, HIGH) < TIMEOUT_US;          // then 80 us high
	for (uint8_t bit = 0; answered && bit < 40; bit++) {
		const bool started = hold_time(pin, LOW) < TIMEOUT_US;   // ~50 us low before every bit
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
