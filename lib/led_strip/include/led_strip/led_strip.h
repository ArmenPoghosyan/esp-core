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
 * setup portal and apply the next time the board starts; until it has a pin,
 * a strip stays dark.
 */
class ILEDStrip {
	public:
	/**
	 * @brief Waits for the frame being drawn, removes the strip from the strips the
	 *        drawing task draws, and frees its buffers and lock.
	 */
	virtual ~ILEDStrip();

	/** @brief Not copyable: the copy would free the same buffers and lock twice. */
	ILEDStrip(const ILEDStrip&) = delete;

	/** @brief Not copyable: the copy would free the same buffers and lock twice. */
	ILEDStrip& operator=(const ILEDStrip&) = delete;

	/**
	 * @brief Starts the strip, on the pin and with the LED count set for its number
	 *        in the setup portal.
	 *
	 * Call once from setup(); later calls do nothing. Until an LED count is set the
	 * strip has LEDStripStore::DEFAULT_COUNT LEDs. Without a pin it does not begin
	 * and stays dark. The strip shows dark at once; the first strip to begin starts
	 * the drawing task.
	 */
	void begin();

	/**
	 * @brief How many strips are declared, numbered from 0 in the order of their
	 *        declaration. The setup portal offers settings for each.
	 * @return The number of strips.
	 */
	static uint8_t total();

	/**
	 * @brief Turns the strip on, fading in from black to its brightness over the
	 *        transition time.
	 *
	 * Does nothing when it is on already. Wakes the drawing task if it sleeps while
	 * every strip is dark, then runs the on_change() callbacks.
	 */
	void turn_on();

	/**
	 * @brief Turns the strip off, fading to black over the transition time.
	 *
	 * Does nothing when it is off already. Then runs the on_change() callbacks.
	 */
	void turn_off();

	/**
	 * @brief Turns the strip off when it is on, and on when it is off.
	 */
	void toggle();

	/**
	 * @brief Turns the strip on or off, as turn_on() and turn_off() do.
	 * @param on true to turn it on, false to turn it off.
	 */
	void set(bool on);

	/**
	 * @brief Tells whether the strip is on.
	 * @return true from turn_on() until turn_off(): it changes at once, before the fade.
	 */
	bool is_on() const;

	/**
	 * @brief Switches to a mode, crossfading from the previous one over the
	 *        transition time.
	 *
	 * The previous effect keeps running while it fades out; switching again
	 * mid-crossfade fades out from the frame that shows. While nothing shows, or
	 * before begin(), it switches at once. An unknown mode is logged and ignored.
	 * @param mode A LIGHT_EFFECT_* of device/modes.h.
	 */
	void set_mode(uint16_t mode);

	/**
	 * @brief Lists the modes the strip has.
	 * @return Every LIGHT_EFFECT_* the strip has, starting with LIGHT_EFFECT_SOLID.
	 */
	static std::vector<uint16_t> modes();

	/**
	 * @brief Sets the brightness, gliding to it over the transition time while the
	 *        strip is on; while it is off, it shows when turned on.
	 * @param brightness 0-255.
	 */
	void set_brightness(uint8_t brightness);

	/**
	 * @brief Sets the brightness as a percentage, as set_brightness() does.
	 * @param brightness 0-100; more counts as 100.
	 */
	void set_brightness_percentage(uint8_t brightness);

	/**
	 * @brief Sets the color of the effects that take one, gliding from the color
	 *        that shows now over the transition time.
	 * @param color 0xRRGGBB.
	 */
	void set_color(uint32_t color);

	/**
	 * @brief Sets how fast the effects run, gliding to it over the transition time.
	 * @param speed 0-255: 128 is normal, and every 43 steps up or down doubles or
	 *              halves it.
	 */
	void set_speed(uint8_t speed);

	/**
	 * @brief Sets how long every fade, crossfade and glide takes, from the next change on.
	 * @param ms The transition time, in ms; 0 makes changes instant.
	 */
	void set_transition(uint16_t ms);

	/**
	 * @brief Sets how many frames a second are drawn, for every strip, as one task
	 *        draws them all.
	 * @param fps Frames a second; 0 counts as 1.
	 */
	static void set_fps(uint8_t fps);

	/**
	 * @brief Registers a callback for when the strip turns on or off.
	 * @param callback Called with the new state, true for on, after it has changed.
	 */
	void on_change(std::function<void(bool)> callback);

	protected:
	/**
	 * @brief Declares the strip, numbered after the ones declared before it, and
	 *        adds the strips' settings to the setup portal.
	 *
	 * Strips are declared before setup(), while the drawing task does not run yet.
	 */
	ILEDStrip();

	/**
	 * @brief Hands the strip's frame buffer to FastLED, with the chipset and color
	 *        order of the LEDStrip<> declared.
	 *
	 * Called once by begin(), holding the frame lock.
	 * @param leds The buffer FastLED sends.
	 * @param count Its number of LEDs.
	 * @param pin The data pin.
	 */
	virtual void add_leds(CRGB* leds, uint16_t count, uint8_t pin) = 0;

	private:
	/** @brief The drawing task's stack, in bytes. */
	static constexpr uint32_t TASK_STACK = 4096;

	/** @brief The drawing task's priority: above the network task, so a TLS handshake does not stall the animation. */
	static constexpr UBaseType_t TASK_PRIORITY = 2;

	/**
	 * @brief A value moving to a target over a set time, eased in and out.
	 */
	struct Glide {
		/** @brief The value it starts from. */
		float from = 0;

		/** @brief The value it moves to. */
		float to = 0;

		/** @brief When it started, in ms (millis()). */
		uint32_t start = 0;

		/** @brief How long it takes, in ms; 0 after jump(). */
		uint32_t ms = 0;

		/**
		 * @brief Gives the value at a moment.
		 * @param now The moment, in ms (millis()).
		 * @return The value, eased from `from` to `to`; `to` once the time is up.
		 */
		float at(uint32_t now) const;

		/**
		 * @brief Tells whether it is still moving.
		 * @param now The moment, in ms (millis()).
		 * @return true until its time is up.
		 */
		bool moving(uint32_t now) const;

		/**
		 * @brief Starts moving to a target, from wherever it is now.
		 * @param target The value to reach.
		 * @param now The moment it starts, in ms (millis()).
		 * @param ms How long it takes, in ms; 0 reaches it at once.
		 */
		void go(float target, uint32_t now, uint32_t ms);

		/**
		 * @brief Sets the value at once, ending any move.
		 * @param target The new value.
		 */
		void jump(float target);
	};

	/**
	 * @brief One running effect, drawing into a buffer of its own.
	 *
	 * A strip has two: the current mode's, and the previous mode's while it fades out.
	 */
	struct Slot {
		/** @brief The effect's place in effects::list, not its LIGHT_EFFECT_*. */
		uint16_t mode = 0;

		/** @brief A still frame, left by switching modes mid-crossfade: it is no longer drawn. */
		bool frozen = false;

		/** @brief The effect clock when the effect started, in ms. */
		uint32_t start = 0;

		/** @brief The frame the effect draws into, one CRGB per LED. */
		CRGB* leds = nullptr;

		/** @brief The effect's scratch bytes, 2 per LED. */
		uint8_t* bytes = nullptr;

		/** @brief The effect's own state, effects::VARS_BYTES. */
		uint32_t* vars = nullptr;
	};

	/**
	 * @brief Sets up the buffers for a number of LEDs, all dark, and starts both
	 *        slots' effects again, keeping a mode set before begin().
	 * @param count The number of LEDs.
	 */
	void allocate(uint16_t count);

	/**
	 * @brief The drawing task: draws a frame of every begun strip and shows them all
	 *        at once, set_fps() times a second. Its argument is unused.
	 *
	 * Holds the frame lock while it draws and shows. While every strip is dark it
	 * sleeps, until turn_on() or begin() wakes it.
	 */
	static void run(void*);

	/**
	 * @brief Draws one frame of the strip into output: the current effect,
	 *        crossfaded with the one fading out, at the shown brightness.
	 * @param now The time, in ms (millis()).
	 * @return true once the strip is off and has faded out.
	 */
	bool draw(uint32_t now);

	/**
	 * @brief Runs a slot's effect for one frame, into the slot's buffer.
	 * @param slot The slot.
	 * @param t The effect clock, in ms.
	 * @param dt The effect time since the previous frame, in ms.
	 * @param color The strip's color, as it shows now.
	 */
	void render(Slot& slot, uint32_t t, uint32_t dt, CRGB color);

	/**
	 * @brief Starts an effect in a slot, from the effect clock now, with a black frame
	 *        and zeroed scratch.
	 *
	 * Before begin() it sets only the mode, as there are no buffers yet: allocate()
	 * clears them.
	 * @param slot The slot.
	 * @param mode The effect's place in effects::list.
	 */
	void start_effect(Slot& slot, uint16_t mode);

	/**
	 * @brief Gives how long a change fades.
	 * @param now The time, in ms (millis()).
	 * @return The transition time in ms, or 0 while nothing shows.
	 */
	uint32_t fade_ms(uint32_t now) const;

	/**
	 * @brief Runs the on_change() callbacks.
	 *
	 * Called after the state has changed, so a callback sees the new state.
	 * @param on The new state: true for on.
	 */
	void fire_change(bool on);

	/** @brief The number of LEDs, set by begin(). */
	uint16_t count = 0;

	/** @brief Guards the strip's state between the drawing task and the tasks that change it. */
	SemaphoreHandle_t lock = nullptr;

	/** @brief What is shown, before brightness. */
	CRGB* leds = nullptr;

	/** @brief What FastLED sends: leds at the shown brightness. Null until begin(). */
	CRGB* output = nullptr;

	/** @brief The current mode's effect and the previous mode's, which fades out. */
	Slot slots[2];

	/** @brief The slot of the current mode; the other one fades out. */
	uint8_t current = 0;

	/** @brief Whether the strip is on. */
	bool on = false;

	/** @brief The brightness set, 0-255: the one shown while on. */
	uint8_t brightness = 255;

	/** @brief How long every fade takes, in ms. */
	uint16_t transition = 500;

	/** @brief The shown brightness, 0-255, before gamma. */
	Glide level;

	/** @brief The crossfade into the current mode, 0-255. */
	Glide mix;

	/** @brief The effect speed, 0-255: 128 is normal. */
	Glide speed;

	/** @brief The glide from color_from to color_to, 0-255. */
	Glide color_mix;

	/** @brief The color the strip's color glides from. */
	CRGB color_from = CRGB::White;

	/** @brief The color set: the one the strip's color glides to. */
	CRGB color_to = CRGB::White;

	/** @brief When the previous frame was drawn, in ms (millis()). */
	uint32_t last_ms = 0;

	/** @brief The effect clock, in 1/65536 ms; runs at the set speed. */
	uint64_t clock = 0;

	/** @brief The effect clock at the previous frame, in ms. */
	uint32_t last_t = 0;

	/** @brief The on_change() callbacks. */
	std::vector<std::function<void(bool)>> change_callbacks;
};

/**
 * @brief The signal timing of each FastLED chipset a strip can be declared with,
 *        as its member `type`.
 *
 * Another chipset needs a specialization here, with its timing from fl/chipsets/led_timing.h.
 * @tparam CHIPSET The FastLED chipset, e.g. WS2812B.
 */
template<template<uint8_t DATA_PIN, EOrder RGB_ORDER> class CHIPSET> struct LEDStripTiming;

/**
 * @brief The signal timing of WS2812B strips.
 */
template<> struct LEDStripTiming<WS2812B> { using type = fl::TIMING_WS2812_800KHZ; };

/**
 * @brief The signal timing of WS2812 strips.
 */
template<> struct LEDStripTiming<WS2812> { using type = fl::TIMING_WS2812_800KHZ; };

/**
 * @brief The signal timing of WS2813 strips.
 */
template<> struct LEDStripTiming<WS2813> { using type = fl::TIMING_WS2813; };

/**
 * @brief The signal timing of SK6812 strips.
 */
template<> struct LEDStripTiming<SK6812> { using type = fl::TIMING_SK6812; };

/**
 * @brief An LED strip, e.g. LEDStrip<WS2812B> led_strip or LEDStrip<SK6812, RGB> led_strip.
 *
 * The chipset and color order are fixed at compile time; the pin and LED count are
 * set in the setup portal.
 * @tparam CHIPSET The FastLED chipset: one with an LEDStripTiming.
 * @tparam ORDER The order the chipset takes the colors in.
 */
template<template<uint8_t DATA_PIN, EOrder RGB_ORDER> class CHIPSET = WS2812B, EOrder ORDER = GRB>
class LEDStrip : public ILEDStrip {
	protected:
	/**
	 * @brief Hands the strip's frame buffer to FastLED, as a channel of this chipset
	 *        and color order.
	 * @param leds The buffer FastLED sends.
	 * @param count Its number of LEDs.
	 * @param pin The data pin.
	 */
	void add_leds(CRGB* leds, uint16_t count, uint8_t pin) override {
		FastLED.add(fl::ChannelConfig(fl::makeClockless<typename LEDStripTiming<CHIPSET>::type>(pin), fl::span<CRGB>(leds, count), ORDER));
	}
};
