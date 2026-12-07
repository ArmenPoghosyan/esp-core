#pragma once

#include <FastLED.h>

/**
 * The LED strip's effects. Each draws one frame at a time into a buffer of its
 * own; LEDStrip runs it, crossfades it with the previous one while switching,
 * and applies brightness.
 */
namespace effects {

	constexpr size_t VARS_BYTES = 256;

	struct Frame {
		CRGB* leds;       // the effect's own frame: kept between frames, black when the effect starts
		uint16_t count;
		uint32_t t;       // effect time in ms since the effect started; runs at the strip's speed
		uint32_t dt;      // effect time since the previous frame
		CRGB color;       // the strip's color
		uint8_t* bytes;   // 2 x count bytes of scratch, zeroed when the effect starts
		void* vars;       // VARS_BYTES of scratch for an effect's own struct, zeroed when it starts

		template<typename T>
		T& state() {
			static_assert(sizeof(T) <= VARS_BYTES, "effect state too large");
			return *static_cast<T*>(vars);
		}
	};

	struct Effect {
		uint8_t id;   // a LIGHT_EFFECT_* (device/modes.h)
		void (*render)(Frame& f);
	};

	extern const Effect list[];
	extern const uint8_t total;

}
