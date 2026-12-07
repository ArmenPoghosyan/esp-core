#pragma once

#include <Arduino.h>
#include <FastLED.h>

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <functional>
#include <vector>

/**
 * @brief An addressable LED strip, driven through FastLED, with 100 effects ("modes").
 *
 * Every change is smooth. Turning on fades in from black, turning off fades to
 * black, a new mode crossfades from the previous one, and brightness, color and
 * speed glide to their new values. Each takes the transition time (set_transition(),
 * 500 ms by default); 0 makes changes instant. While the strip is off, changes
 * apply at once and show when it is turned on.
 *
 * Modes are the LIGHT_EFFECT_* of device/modes.h, LIGHT_EFFECT_SOLID (the start)
 * being the plain color; the effects that take a color use set_color().
 * Speed scales each effect's own pace: 128 is normal, and every 43 steps up or
 * down doubles or halves it.
 *
 * A board may drive several strips. One task draws them all, at 60 frames a
 * second by default (set_fps()), and sleeps while every strip is dark. Every
 * method may be called from any task.
 *
 * Declare a strip as LEDStrip<chipset, color order>, below; this base holds
 * everything that does not depend on them. Its pin and LED count are set in the
 * captive portal and apply the next time the board starts; until it has a pin,
 * a strip stays dark.
 */
class ILEDStrip {
	public:
	virtual ~ILEDStrip();

	// ILEDStrip owns its buffers, lock and task; copying would double-free them.
	ILEDStrip(const ILEDStrip&) = delete;
	ILEDStrip& operator=(const ILEDStrip&) = delete;

	/**
	 * Call once from setup(). The strip takes the pin and LED count set for its
	 * number in the captive portal (LEDStripStore::DEFAULT_COUNT LEDs until one is
	 * set); without a pin it does not begin and stays dark.
	 */
	void begin();

	/** How many strips are declared, numbered from 0 in the order of their declaration: the captive portal offers settings for each. */
	static uint8_t total();

	/** True when a strip may drive `pin`: an output that the flash and USB leave free. */
	static bool usable_pin(uint8_t pin);

	void turn_on();
	void turn_off();
	void toggle();
	void set(bool on);
	bool is_on() const;

	void set_mode(uint8_t mode);              // a LIGHT_EFFECT_*
	static std::vector<uint8_t> modes();      // every LIGHT_EFFECT_* the strip has

	void set_brightness(uint8_t brightness);              // 0-255
	void set_brightness_percentage(uint8_t brightness);   // 0-100
	void set_color(uint32_t color);                       // 0xRRGGBB
	void set_speed(uint8_t speed);                        // 0-255, 128 = normal
	void set_transition(uint16_t ms);                     // length of every fade
	static void set_fps(uint8_t fps);                     // frames drawn a second, for every strip

	void on_change(std::function<void(bool)> callback);   // on/off state changed; argument is the new state

	protected:
	ILEDStrip();

	virtual void add_leds(CRGB* leds, uint16_t count, uint8_t pin) = 0;   // hands the frame buffer to FastLED

	private:
	static constexpr uint32_t TASK_STACK = 4096;   // bytes
	static constexpr UBaseType_t TASK_PRIORITY = 2;   // above the network task, so a TLS handshake does not stall the animation

	// A value moving to a target over a set time, eased in and out.
	struct Glide {
		float from = 0;
		float to = 0;
		uint32_t start = 0;
		uint32_t ms = 0;

		float at(uint32_t now) const;
		bool moving(uint32_t now) const;
		void go(float target, uint32_t now, uint32_t ms);   // from wherever it is now
		void jump(float target);
	};

	// One running effect, drawing into a buffer of its own.
	struct Slot {
		uint8_t mode = 0;       // the effect's place in the list, not its LIGHT_EFFECT_*
		bool frozen = false;    // a still frame, left by switching modes mid-crossfade
		uint32_t start = 0;     // effect clock when the effect started
		CRGB* leds = nullptr;
		uint8_t* bytes = nullptr;
		uint32_t* vars = nullptr;
	};

	void allocate(uint16_t count);   // sets up the buffers for this many LEDs
	static void run(void*);          // the task drawing every strip
	bool draw(uint32_t now);         // draws one frame into output; true once faded out
	void render(Slot& slot, uint32_t t, uint32_t dt, CRGB color);
	void start_effect(Slot& slot, uint8_t mode);
	uint32_t fade_ms(uint32_t now) const;   // the transition time, or 0 while nothing shows

	void fire_change(bool on);   // runs the on_change callbacks

	uint16_t count = 0;       // set by begin()

	SemaphoreHandle_t lock = nullptr;

	CRGB* leds = nullptr;     // what is shown, before brightness
	CRGB* output = nullptr;   // what FastLED sends: leds at the shown brightness
	Slot slots[2];
	uint8_t current = 0;    // the slot of the current mode; the other one fades out

	bool on = false;
	uint8_t brightness = 255;
	uint16_t transition = 500;

	Glide level;        // shown brightness, 0-255, before gamma
	Glide mix;          // crossfade into the current mode, 0-255
	Glide speed;        // 0-255
	Glide color_mix;    // from color_from to color_to, 0-255
	CRGB color_from = CRGB::White;
	CRGB color_to = CRGB::White;

	uint32_t last_ms = 0;
	uint64_t clock = 0;      // effect clock in 1/65536 ms; runs at the set speed
	uint32_t last_t = 0;     // effect clock at the previous frame, in ms

	std::vector<std::function<void(bool)>> change_callbacks;
};

// The signal timing of each FastLED chipset a strip can be declared with.
// Another chipset needs a line here, with its timing from fl/chipsets/led_timing.h.
template<template<uint8_t DATA_PIN, EOrder RGB_ORDER> class CHIPSET> struct LEDStripTiming;
template<> struct LEDStripTiming<WS2812B> { using type = fl::TIMING_WS2812_800KHZ; };
template<> struct LEDStripTiming<WS2812> { using type = fl::TIMING_WS2812_800KHZ; };
template<> struct LEDStripTiming<WS2813> { using type = fl::TIMING_WS2813; };
template<> struct LEDStripTiming<SK6812> { using type = fl::TIMING_SK6812; };

/**
 * @brief An LED strip, e.g. LEDStrip<WS2812B> led_strip or LEDStrip<SK6812, RGB> led_strip.
 *        The chipset and color order are fixed at compile time; the pin is set in the captive portal.
 */
template<template<uint8_t DATA_PIN, EOrder RGB_ORDER> class CHIPSET = WS2812B, EOrder ORDER = GRB>
class LEDStrip : public ILEDStrip {
	protected:
	void add_leds(CRGB* leds, uint16_t count, uint8_t pin) override {
		FastLED.add(fl::ChannelConfig(fl::makeClockless<typename LEDStripTiming<CHIPSET>::type>(pin), fl::span<CRGB>(leds, count), ORDER));
	}
};
