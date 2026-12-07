#include "led_strip/led_strip.h"

#include <driver/gpio.h>
#include <esp_system.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "led_strip/effects.h"
#include "store/led_strip_store.h"

namespace {

	constexpr size_t VARS_WORDS = effects::VARS_BYTES / sizeof(uint32_t);

	// Every strip, in the order they were declared: its place is its number in the
	// captive portal. Built inside a function because strips are global objects of
	// other files, which may be constructed before this file's globals.
	std::vector<ILEDStrip*>& strips() {
		static std::vector<ILEDStrip*> list;
		return list;
	}

	// Held while a frame of every strip is drawn and shown, and while a strip joins,
	// so FastLED never sends while it takes on a new strip.
	SemaphoreHandle_t frame_lock = nullptr;

	TaskHandle_t task = nullptr;   // draws every strip
	uint8_t fps = 60;

	// Holds the lock for as long as it lives.
	class Locked {
		public:
		explicit Locked(SemaphoreHandle_t lock) : lock(lock) {
			xSemaphoreTake(lock, portMAX_DELAY);
		}
		~Locked() {
			xSemaphoreGive(lock);
		}

		private:
		SemaphoreHandle_t lock;
	};

	// 0-1 to 0-1, starting and ending gently (smoothstep).
	float ease(float p) {
		return p * p * (3 - 2 * p);
	}

}

// ---------------------------------------------------------------- glide

float ILEDStrip::Glide::at(uint32_t now) const {
	const uint32_t elapsed = now - start;
	if (elapsed >= ms) {
		return to;
	}
	return from + (to - from) * ease((float)elapsed / ms);
}

bool ILEDStrip::Glide::moving(uint32_t now) const {
	return now - start < ms;
}

void ILEDStrip::Glide::go(float target, uint32_t now, uint32_t length) {
	from = at(now);
	to = target;
	start = now;
	ms = length;
}

void ILEDStrip::Glide::jump(float target) {
	from = to = target;
	ms = 0;
}

// ---------------------------------------------------------------- lifecycle

ILEDStrip::ILEDStrip() {
	strips().push_back(this);   // before setup(): nothing else runs yet
	lock = xSemaphoreCreateMutex();
	speed.jump(128);
	mix.jump(255);
	color_mix.jump(255);
}

ILEDStrip::~ILEDStrip() {
	if (frame_lock) {
		xSemaphoreTake(frame_lock, portMAX_DELAY);   // the task must not draw it any more
	}
	strips().erase(std::remove(strips().begin(), strips().end(), this), strips().end());
	if (frame_lock) {
		xSemaphoreGive(frame_lock);
	}
	delete[] leds;
	delete[] output;
	for (Slot& slot : slots) {
		delete[] slot.leds;
		delete[] slot.bytes;
		delete[] slot.vars;
	}
	vSemaphoreDelete(lock);
}

void ILEDStrip::allocate(uint16_t leds_count) {
	Locked locked(lock);

	count = leds_count;

	leds = new CRGB[count];
	output = new CRGB[count];
	fill_solid(leds, count, CRGB::Black);
	fill_solid(output, count, CRGB::Black);   // dark until turned on
	for (Slot& slot : slots) {
		slot.leds = new CRGB[count];
		slot.bytes = new uint8_t[count * 2];
		slot.vars = new uint32_t[VARS_WORDS];
		start_effect(slot, slot.mode);   // keeps a mode set before begin()
	}
}

void ILEDStrip::begin() {
	if (output) {
		return;   // already begun
	}

	const uint8_t index = std::find(strips().begin(), strips().end(), this) - strips().begin();
	const LEDStripStore store;
	const uint8_t pin = store.get_pin(index);
	if (!usable_pin(pin)) {
		log_w("LED strip %u has no pin: set one in the setup portal", index + 1);
		return;
	}

	if (!frame_lock) {
		frame_lock = xSemaphoreCreateMutex();
		random16_set_seed(esp_random());
		FastLED.setBrightness(255);   // every strip dims its own output
	}

	{
		Locked frame(frame_lock);

		allocate(std::max<uint16_t>(store.get_count(index), 1));
		add_leds(output, count, pin);
		last_ms = millis();

		log_i("LED strip %u: pin %u, %u LEDs", index + 1, pin, count);
	}

	if (task) {
		xTaskNotifyGive(task);   // shows the new strip dark
	} else {
		xTaskCreate(&ILEDStrip::run, "strips", TASK_STACK, nullptr, TASK_PRIORITY, &task);
	}
}

uint8_t ILEDStrip::total() {
	return strips().size();
}

bool ILEDStrip::usable_pin(uint8_t pin) {
#if CONFIG_IDF_TARGET_ESP32S2
	if ((pin >= 26 && pin <= 32) || pin == 19 || pin == 20) {
		return false;   // the flash, and USB: the board's serial port
	}
#elif CONFIG_IDF_TARGET_ESP32
	if (pin >= 6 && pin <= 11) {
		return false;   // the flash
	}
#endif
	return pin < GPIO_NUM_MAX && GPIO_IS_VALID_OUTPUT_GPIO(pin);
}

// ---------------------------------------------------------------- drawing

void ILEDStrip::run(void*) {
	TickType_t wake = xTaskGetTickCount();

	for (;;) {
		bool dark = true;
		{
			Locked frame(frame_lock);
			const uint32_t now = millis();
			for (ILEDStrip* strip : strips()) {
				if (strip->output) {   // begun
					dark = strip->draw(now) && dark;
				}
			}
			FastLED.show();   // every strip at once: FastLED sends them together
		}

		if (dark) {
			ulTaskNotifyTake(pdTRUE, portMAX_DELAY);   // every strip is dark: sleep until one is turned on
			wake = xTaskGetTickCount();
			continue;
		}
		vTaskDelayUntil(&wake, std::max<TickType_t>(1, pdMS_TO_TICKS(1000 / fps)));
	}
}

bool ILEDStrip::draw(uint32_t now) {
	Locked locked(lock);

	// A long stall (the task starved, or asleep while dark) must not throw the effects forward.
	const uint32_t elapsed = std::min<uint32_t>(now - last_ms, 100);
	last_ms = now;

	// Speed scales the effect clock, so a change of speed never makes an effect jump.
	clock += (uint64_t)(elapsed * exp2f((speed.at(now) - 128) / 43.0f) * 65536);
	const uint32_t t = clock >> 16;
	const uint32_t dt = t - last_t;
	last_t = t;

	const CRGB color = blend(color_from, color_to, (uint8_t)color_mix.at(now));

	Slot& in = slots[current];
	Slot& out = slots[current ^ 1];
	render(in, t, dt, color);

	const uint8_t m = mix.at(now);
	if (m == 255) {
		memcpy(leds, in.leds, count * sizeof(CRGB));
	} else {
		if (!out.frozen) {
			render(out, t, dt, color);
		}
		for (uint16_t i = 0; i < count; i++) {
			leds[i] = blend(out.leds[i], in.leds[i], m);
		}
	}

	// Each strip has its own brightness, so it is applied here rather than by FastLED,
	// squared so it eases evenly to the eye.
	const uint8_t shown = level.at(now);
	memcpy(output, leds, count * sizeof(CRGB));
	nscale8_video(output, count, scale8_video(shown, shown));

	return !on && shown == 0 && !level.moving(now);
}

void ILEDStrip::render(Slot& slot, uint32_t t, uint32_t dt, CRGB color) {
	effects::Frame frame{slot.leds, count, t - slot.start, dt, color, slot.bytes, slot.vars};
	effects::list[slot.mode].render(frame);
}

void ILEDStrip::start_effect(Slot& slot, uint8_t mode) {
	slot.mode = mode;
	slot.frozen = false;
	slot.start = clock >> 16;
	if (!slot.leds) {
		return;   // before begin(): allocate() clears it
	}
	fill_solid(slot.leds, count, CRGB::Black);
	memset(slot.bytes, 0, count * 2);
	memset(slot.vars, 0, effects::VARS_BYTES);
}

uint32_t ILEDStrip::fade_ms(uint32_t now) const {
	return (on || level.at(now) > 0) ? transition : 0;
}

// ---------------------------------------------------------------- on / off

void ILEDStrip::turn_on() {
	{
		Locked locked(lock);
		if (on) {
			return;
		}
		on = true;
		level.go(brightness, millis(), transition);
	}
	if (task) {
		xTaskNotifyGive(task);   // wake it if it sleeps in the dark
	}
	fire_change(true);
}

void ILEDStrip::turn_off() {
	{
		Locked locked(lock);
		if (!on) {
			return;
		}
		on = false;
		level.go(0, millis(), transition);
	}
	fire_change(false);
}

void ILEDStrip::toggle() {
	set(!is_on());
}

void ILEDStrip::set(bool value) {
	if (value) {
		turn_on();
	} else {
		turn_off();
	}
}

bool ILEDStrip::is_on() const {
	return on;
}

// ---------------------------------------------------------------- settings

void ILEDStrip::set_mode(uint8_t effect) {
	uint8_t mode = 0;   // the effect's place in effects::list
	while (mode < effects::total && effects::list[mode].id != effect) {
		mode++;
	}
	if (mode == effects::total) {
		log_w("no LED strip effect %u", effect);
		return;
	}

	Locked locked(lock);
	if (mode == slots[current].mode) {
		return;
	}

	const uint32_t now = millis();
	const uint32_t ms = fade_ms(now);
	if (ms == 0 || !leds) {   // nothing shows, or begin() has not run yet: nothing to crossfade
		start_effect(slots[current], mode);
		mix.jump(255);
		return;
	}

	if (mix.moving(now)) {
		// Switching again mid-crossfade: what shows now becomes a still frame to fade out from.
		Slot& out = slots[current ^ 1];
		memcpy(out.leds, leds, count * sizeof(CRGB));
		out.frozen = true;
	} else {
		current ^= 1;   // the current effect keeps running while it fades out
	}

	start_effect(slots[current], mode);
	mix.jump(0);
	mix.go(255, now, ms);
}

std::vector<uint8_t> ILEDStrip::modes() {
	std::vector<uint8_t> ids;
	ids.reserve(effects::total);
	for (uint8_t i = 0; i < effects::total; i++) {
		ids.push_back(effects::list[i].id);
	}
	return ids;
}

void ILEDStrip::set_brightness(uint8_t value) {
	Locked locked(lock);
	brightness = value;
	if (on) {
		level.go(brightness, millis(), transition);
	}
}

void ILEDStrip::set_brightness_percentage(uint8_t value) {
	set_brightness(map(std::min<uint8_t>(value, 100), 0, 100, 0, 255));
}

void ILEDStrip::set_color(uint32_t value) {
	Locked locked(lock);
	const uint32_t now = millis();
	color_from = blend(color_from, color_to, (uint8_t)color_mix.at(now));   // from what shows now
	color_to = CRGB(value);
	color_mix.jump(0);
	color_mix.go(255, now, fade_ms(now));
}

void ILEDStrip::set_speed(uint8_t value) {
	Locked locked(lock);
	const uint32_t now = millis();
	speed.go(value, now, fade_ms(now));
}

void ILEDStrip::set_transition(uint16_t ms) {
	Locked locked(lock);
	transition = ms;
}

void ILEDStrip::set_fps(uint8_t value) {   // static: one task draws every strip
	fps = std::max<uint8_t>(value, 1);
}

// ---------------------------------------------------------------- callbacks

void ILEDStrip::on_change(std::function<void(bool)> callback) {
	change_callbacks.push_back(std::move(callback));
}

// Called after the state has changed, so a callback sees the new state.
void ILEDStrip::fire_change(bool value) {
	for (size_t i = 0; i < change_callbacks.size(); i++) {
		const std::function<void(bool)> callback = change_callbacks[i];   // a copy: it may register more
		callback(value);
	}
}
