#pragma once

#include <FastLED.h>

/**
 * @brief The LED strip's effects.
 *
 * Each draws one frame at a time into a buffer of its own; the strip runs it,
 * crossfades it with the previous one while switching, and applies brightness.
 */
namespace effects {

	/** @brief The size of an effect's own state (Frame::vars), in bytes. */
	constexpr size_t VARS_BYTES = 256;

	/**
	 * @brief What an effect draws a frame with: its buffer, its time and its scratch memory.
	 */
	struct Frame {
		/** @brief The effect's own frame: kept between frames, black when the effect starts. */
		CRGB* leds;

		/** @brief The number of LEDs in leds. */
		uint16_t count;

		/** @brief The effect time since the effect started, in ms; runs at the strip's speed. */
		uint32_t t;

		/** @brief The effect time since the previous frame, in ms. */
		uint32_t dt;

		/** @brief The strip's color. */
		CRGB color;

		/** @brief 2 x count bytes of scratch, zeroed when the effect starts. */
		uint8_t* bytes;

		/** @brief VARS_BYTES of scratch for an effect's own struct, zeroed when it starts: see state(). */
		void* vars;

		/**
		 * @brief Gives the effect's own state, kept in vars between frames.
		 * @tparam T The effect's state struct, at most VARS_BYTES.
		 * @return The state, zeroed when the effect starts.
		 */
		template<typename T>
		T& state() {
			static_assert(sizeof(T) <= VARS_BYTES, "effect state too large");
			return *static_cast<T*>(vars);
		}
	};

	/**
	 * @brief An effect: its mode and the function that draws it.
	 */
	struct Effect {
		/** @brief Its mode: a LIGHT_EFFECT_* of device/modes.h. */
		uint16_t id;

		/** @brief Draws one frame into the Frame it is given. */
		void (*render)(Frame& f);
	};

	/** @brief Every effect, starting with LIGHT_EFFECT_SOLID, the one a strip starts with. */
	extern const Effect list[];

	/** @brief The number of effects in list. */
	extern const uint16_t total;

}
