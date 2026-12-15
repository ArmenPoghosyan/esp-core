#include "effects.h"

#include "device/modes.h"

#include <algorithm>
#include <cmath>

namespace effects {

	namespace {

		/**
		 * @brief Dims a color.
		 * @param color The color.
		 * @param level How much of it stays, 0-255: 0 is black, 255 the full color.
		 * @return The dimmed color.
		 */
		CRGB scaled(CRGB color, uint8_t level) {
			color.nscale8(level);
			return color;
		}

		/**
		 * @brief Finds the color opposite a color on the color wheel.
		 * @param color The color.
		 * @return The color with its hue turned by half the wheel, at about the same
		 *         saturation and brightness: FastLED's RGB to HSV is approximate.
		 */
		CRGB complement(CRGB color) {
			CHSV hsv = rgb2hsv_approximate(color);
			hsv.hue += 128;
			return hsv;
		}

		/**
		 * @brief Finds where a time falls within a repeating cycle.
		 * @param t The time, in ms.
		 * @param period The cycle's length, in ms.
		 * @return The place in the cycle, 0-65535.
		 */
		uint16_t phase16(uint32_t t, uint32_t period) {
			return (uint64_t)(t % period) * 65536 / period;
		}

		/**
		 * @brief Finds where a time falls within a repeating cycle, at a coarser step.
		 * @param t The time, in ms.
		 * @param period The cycle's length, in ms.
		 * @return The place in the cycle, 0-255.
		 */
		uint8_t phase8(uint32_t t, uint32_t period) {
			return phase16(t, period) >> 8;
		}

		/**
		 * @brief A position that swings from one end of the strip to the other and back
		 *        once a cycle, slowing at the ends.
		 * @param f The frame: its effect time and LED count.
		 * @param period The cycle's length, in ms of effect time.
		 * @param offset How far into the cycle to start, 0-65535 being a whole cycle.
		 * @return The position, in 1/256 LED, from the first LED to the last.
		 */
		uint32_t swing(const Frame& f, uint32_t period, uint16_t offset = 0) {
			const uint32_t s = sin16(phase16(f.t, period) + offset) + 32767;
			return (uint64_t)s * (f.count - 1) * 256 / 65534;
		}

		/**
		 * @brief A position that runs from the start of the strip to its end once a cycle.
		 * @param f The frame: its effect time and LED count.
		 * @param period The cycle's length, in ms of effect time.
		 * @return The position, in 1/256 LED, from 0 up to the strip's length.
		 */
		uint32_t sweep(const Frame& f, uint32_t period) {
			return (uint64_t)phase16(f.t, period) * f.count * 256 / 65536;
		}

		/**
		 * @brief Adds a dot of color, spread over the two nearest LEDs so that it moves
		 *        smoothly.
		 *
		 * The part of a dot past either end of the strip is dropped, unless it wraps.
		 * @param f The frame to draw into.
		 * @param pos The dot's position, in 1/256 LED.
		 * @param color The dot's color, added to what the LEDs hold.
		 * @param wrap Whether a dot past one end of the strip comes back in at the other.
		 */
		void dot(Frame& f, int32_t pos, CRGB color, bool wrap = false) {
			const int32_t span = (int32_t)f.count * 256;
			if (wrap) {
				pos = ((pos % span) + span) % span;
			}

			const int32_t i = pos >> 8;
			const uint8_t frac = pos & 0xFF;

			const auto add = [&](int32_t k, uint8_t level) {
				if (wrap) {
					k %= f.count;
				}
				if (k >= 0 && k < f.count && level) {
					f.leds[k] += scaled(color, level);
				}
			};
			add(i, 255 - frac);
			add(i + 1, frac);
		}

		/**
		 * @brief Turns an amount per 1/60 s of effect time into a whole amount for this frame.
		 *
		 * 1/60 s counts as 16 ms. The fraction is rounded up or down at random, in
		 * proportion to its size, so that slow changes still move at high frame rates.
		 * @param f The frame: its time since the previous frame.
		 * @param amount The amount per 1/60 s of effect time.
		 * @return The amount for this frame, at most 255.
		 */
		uint8_t per_frame(const Frame& f, uint32_t amount) {
			const uint32_t q = amount * f.dt;
			uint32_t by = q / 16;
			if (random8(16) < q % 16) {
				by++;
			}
			return std::min<uint32_t>(by, 255);
		}

		/**
		 * @brief Fades the whole frame toward black.
		 * @param f The frame to fade.
		 * @param amount How much of each LED's brightness to take away per 1/60 s of effect
		 *               time, in 1/256 of it.
		 */
		void fade(Frame& f, uint8_t amount) {
			const uint8_t by = per_frame(f, amount);
			if (by) {
				fadeToBlackBy(f.leds, f.count, by);
			}
		}

		/**
		 * @brief How far a 0-255 ramp moves this frame.
		 * @param f The frame: its time since the previous frame.
		 * @param ms How long the whole ramp takes, in ms of effect time.
		 * @return The step for this frame, 0-255.
		 */
		uint8_t step8(const Frame& f, uint32_t ms) {
			return per_frame(f, 256 * 16 / std::max<uint32_t>(ms / 16, 1) / 16);
		}

		/**
		 * @brief The odds that something that happens at a given rate happens this frame.
		 * @param f The frame: its time since the previous frame.
		 * @param per_second How often it happens on average, in times a second of effect time.
		 * @return The odds, out of 65536: to compare with random16().
		 */
		uint16_t odds(const Frame& f, float per_second) {
			const float p = per_second * f.dt * 65.536f;
			return p >= 65535 ? 65535 : (uint16_t)p;
		}

		/**
		 * @brief Decides at random whether something that happens at a given rate happens
		 *        this frame.
		 * @param f The frame: its time since the previous frame.
		 * @param per_second How often it happens on average, in times a second of effect time.
		 * @return true when it happens this frame.
		 */
		bool chance(const Frame& f, float per_second) {
			return random16() < odds(f, per_second);
		}

		/**
		 * @brief How many times something that happens at a given rate happens this frame.
		 *
		 * The fraction of the expected count is rounded up or down at random, in
		 * proportion to its size.
		 * @param f The frame: its time since the previous frame.
		 * @param per_second How often it happens on average, in times a second of effect time.
		 * @return The count for this frame.
		 */
		uint16_t how_many(const Frame& f, float per_second) {
			const float expected = per_second * f.dt / 1000;
			uint16_t n = expected;
			if (random16() < (expected - n) * 65535) {
				n++;
			}
			return n;
		}

		/**
		 * @brief How much of an LED lies below an edge: for fills with a soft edge.
		 * @param q Where the LED starts, in 1/256 LED: it spans [q, q + 256).
		 * @param edge The edge, in 1/256 LED.
		 * @return The share of the LED below the edge, 0-255.
		 */
		uint8_t below(uint32_t q, uint32_t edge) {
			if (edge >= q + 256) {
				return 255;
			}
			return edge <= q ? 0 : edge - q;
		}

		/**
		 * @brief How much of an LED falls on the lit half of repeating stripes: stripes with
		 *        soft edges.
		 * @param q Where the LED starts, in 1/256 LED.
		 * @param period The length of a stripe and the gap after it, in 1/256 LED: the first
		 *               half of each period is lit.
		 * @return The share of the LED that is lit, 0-255.
		 */
		uint8_t stripe(int32_t q, int32_t period) {
			q %= period;
			if (q < 0) {
				q += period;
			}
			const int32_t half = period / 2;
			if (q + 256 <= half) {
				return 255;
			}
			if (q < half) {
				return half - q;
			}
			if (q + 256 <= period) {
				return 0;
			}
			return q + 256 - period;
		}

		/**
		 * @brief Spreads a noise value over the whole of 0-255.
		 *
		 * inoise8() gathers around the middle of its range: 40-215 is stretched to 0-255,
		 * and what lies beyond is clipped.
		 * @param n The noise value, 0-255.
		 * @return The stretched value, 0-255.
		 */
		uint8_t stretch(uint8_t n) {
			if (n < 40) {
				return 0;
			}
			if (n > 215) {
				return 255;
			}
			return (uint16_t)(n - 40) * 255 / 175;
		}

		/**
		 * @brief Keeps only the upper half of a wave, rescaled: soft-edged dots instead of a
		 *        smooth wave.
		 * @param wave The wave's value, 0-255.
		 * @return The level, 0-254: 0 for the wave's lower half.
		 */
		uint8_t peaks(uint8_t wave) {
			return wave > 128 ? (wave - 128) * 2 : 0;
		}

		/** @brief Sunset: dark purple, crimson, orange, gold, dusky rose and back to dark purple. */
		DEFINE_GRADIENT_PALETTE(sunset_gp) {
			0, 40, 0, 40,
			60, 180, 20, 40,
			120, 255, 90, 0,
			180, 255, 180, 40,
			220, 120, 30, 60,
			255, 40, 0, 40,
		};

		/** @brief Northern lights: night blue, greens, teal, violet and back to night blue. */
		DEFINE_GRADIENT_PALETTE(aurora_gp) {
			0, 0, 5, 20,
			60, 0, 120, 60,
			110, 20, 255, 110,
			160, 0, 160, 140,
			210, 80, 30, 200,
			255, 0, 5, 20,
		};

		/** @brief Ice: deep blue, blue, pale blue, near white and back to deep blue. */
		DEFINE_GRADIENT_PALETTE(ice_gp) {
			0, 0, 10, 60,
			90, 0, 80, 200,
			170, 90, 190, 255,
			220, 220, 245, 255,
			255, 0, 10, 60,
		};

		/** @brief Pastels: pink, peach, mint, lavender and back to pink. */
		DEFINE_GRADIENT_PALETTE(pastel_gp) {
			0, 255, 140, 160,
			64, 255, 210, 140,
			128, 150, 255, 180,
			192, 150, 170, 255,
			255, 255, 140, 160,
		};

		/** @brief Neon: magenta, violet, cyan and back to magenta. */
		DEFINE_GRADIENT_PALETTE(cyber_gp) {
			0, 255, 0, 150,
			85, 110, 0, 255,
			170, 0, 220, 255,
			255, 255, 0, 150,
		};

		/** @brief Autumn leaves: rust, orange, gold, red-brown and back to rust. */
		DEFINE_GRADIENT_PALETTE(autumn_gp) {
			0, 120, 15, 0,
			70, 220, 70, 0,
			130, 255, 170, 10,
			190, 170, 30, 0,
			255, 120, 15, 0,
		};

		/** @brief Blue flame heat, from cold to hot: black, navy, blue, pale blue, near white. */
		DEFINE_GRADIENT_PALETTE(blue_fire_gp) {
			0, 0, 0, 0,
			80, 0, 0, 100,
			160, 0, 90, 255,
			220, 120, 200, 255,
			255, 230, 245, 255,
		};

		/** @brief Green flame heat, from cold to hot: black, dark green, green, lime, pale yellow-green. */
		DEFINE_GRADIENT_PALETTE(toxic_fire_gp) {
			0, 0, 0, 0,
			80, 0, 70, 0,
			160, 50, 220, 0,
			220, 160, 255, 60,
			255, 230, 255, 180,
		};

		/** @brief Halloween: red-orange, orange, purple, dark purple and back to red-orange. */
		DEFINE_GRADIENT_PALETTE(halloween_gp) {
			0, 255, 50, 0,
			90, 255, 110, 0,
			150, 120, 0, 170,
			210, 60, 0, 120,
			255, 255, 50, 0,
		};

		/** @brief FastLED's heat colors, from cold to hot: black, red, orange, yellow, white. */
		const CRGBPalette16 heat_p = HeatColors_p;

		/** @brief FastLED's party colors: blue, purple, pink, red, orange, yellow and back; no greens. */
		const CRGBPalette16 party_p = PartyColors_p;

		/** @brief FastLED's ocean colors: blues and sea greens. */
		const CRGBPalette16 ocean_p = OceanColors_p;

		/** @brief FastLED's lava colors: black, dark reds, red, orange and white. */
		const CRGBPalette16 lava_p = LavaColors_p;

		/** @brief FastLED's forest colors: greens. */
		const CRGBPalette16 forest_p = ForestColors_p;

		/** @brief FastLED's cloud colors: blues and white. */
		const CRGBPalette16 cloud_p = CloudColors_p;

		/** @brief FastLED's rainbow with black between the hues: stripes of color. */
		const CRGBPalette16 rainbow_stripe_p = RainbowStripeColors_p;

		/** @brief The sunset gradient as a palette of 16 colors. */
		const CRGBPalette16 sunset_p = sunset_gp;

		/** @brief The northern lights gradient as a palette of 16 colors. */
		const CRGBPalette16 aurora_p = aurora_gp;

		/** @brief The ice gradient as a palette of 16 colors. */
		const CRGBPalette16 ice_p = ice_gp;

		/** @brief The pastel gradient as a palette of 16 colors. */
		const CRGBPalette16 pastel_p = pastel_gp;

		/** @brief The neon gradient as a palette of 16 colors. */
		const CRGBPalette16 cyber_p = cyber_gp;

		/** @brief The autumn gradient as a palette of 16 colors. */
		const CRGBPalette16 autumn_p = autumn_gp;

		/** @brief The blue flame gradient as a palette of 16 colors. */
		const CRGBPalette16 blue_fire_p = blue_fire_gp;

		/** @brief The green flame gradient as a palette of 16 colors. */
		const CRGBPalette16 toxic_fire_p = toxic_fire_gp;

		/** @brief The Halloween gradient as a palette of 16 colors. */
		const CRGBPalette16 halloween_p = halloween_gp;

		/**
		 * @brief Lays a palette along the strip and scrolls it.
		 * @param f The frame to draw.
		 * @param palette The palette.
		 * @param period How long the palette takes to scroll by its whole length, in ms of
		 *               effect time.
		 * @param spread How much of the palette the strip shows, in 1/256 of it: 256 shows it
		 *               once, 512 twice.
		 */
		void palette_flow(Frame& f, const CRGBPalette16& palette, uint32_t period, uint16_t spread) {
			const uint8_t shift = phase8(f.t, period);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = ColorFromPalette(palette, shift + (uint32_t)i * spread / f.count);
			}
		}

		/**
		 * @brief Colors the strip from a palette by drifting noise: soft blobs of color that
		 *        slowly change.
		 * @param f The frame to draw.
		 * @param palette The palette.
		 * @param scale How fast the noise changes from one LED to the next: larger makes
		 *              smaller blobs.
		 * @param slow How slowly the blobs change: the noise moves at 1/slow of the effect
		 *             time in ms.
		 */
		void palette_noise(Frame& f, const CRGBPalette16& palette, uint16_t scale, uint16_t slow) {
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = ColorFromPalette(palette, stretch(inoise8(i * scale, f.t / slow)));
			}
		}

		/**
		 * @brief Twinkles: random LEDs brighten and fade away again, each on its own.
		 *
		 * The frame's scratch bytes hold each LED's phase, 0 while idle, then each LED's seed.
		 * @tparam Paint A callable: CRGB(uint8_t level, uint8_t seed).
		 * @param f The frame to draw.
		 * @param per_second How often each idle LED starts a twinkle, on average, in times a
		 *                   second of effect time.
		 * @param ms How long a twinkle lasts, in ms of effect time.
		 * @param paint Gives an LED's color from its level, 0-255, and its twinkle's seed,
		 *              random 0-255.
		 */
		template<typename Paint>
		void twinkles(Frame& f, float per_second, uint32_t ms, Paint paint) {
			uint8_t* phase = f.bytes;
			uint8_t* seed = f.bytes + f.count;
			const uint16_t start = odds(f, per_second);

			for (uint16_t i = 0; i < f.count; i++) {
				if (phase[i] == 0) {
					if (random16() < start) {
						phase[i] = 1;
						seed[i] = random8();
					}
				} else {
					const uint16_t next = phase[i] + step8(f, ms);
					phase[i] = next > 255 ? 0 : next;
				}
				f.leds[i] = paint(phase[i] ? quadwave8(phase[i]) : 0, seed[i]);
			}
		}

		/** @brief The state of ripples(). */
		struct Ripples {
			/** @brief The rings, up to 4 at a time. */
			struct {
				/** @brief The LED it spreads from. */
				uint16_t center;

				/** @brief How long it has spread, in ms of effect time. */
				uint16_t age;

				/** @brief Its hue, when the rings are rainbow colored. */
				uint8_t hue;

				/** @brief Whether it is spreading; a ring that is not is free for a new one. */
				bool on;
			} ring[4];
		};

		/**
		 * @brief Rings spreading from random points: each is two dots that run apart at 18
		 *        LEDs a second and fade out over 1.6 s.
		 *
		 * A ring starts 1.2 times a second on average, while fewer than 4 are spreading.
		 * @param f The frame to draw.
		 * @param rainbow Whether each ring has a random hue, on black; otherwise the rings are
		 *                the strip's color, on a dim glow of it.
		 */
		void ripples(Frame& f, bool rainbow) {
			auto& s = f.state<Ripples>();
			const uint32_t life = 1600;

			fill_solid(f.leds, f.count, rainbow ? CRGB(CRGB::Black) : scaled(f.color, 20));

			if (chance(f, 1.2f)) {
				for (auto& r : s.ring) {
					if (!r.on) {
						r = {random16(f.count), 0, random8(), true};
						break;
					}
				}
			}

			for (auto& r : s.ring) {
				if (!r.on) {
					continue;
				}
				if (r.age >= life) {
					r.on = false;
					continue;
				}

				const uint32_t radius = (uint32_t)r.age * 256 * 18 / 1000;
				const uint8_t level = 255 - r.age * 255 / life;
				const CRGB color = scaled(rainbow ? CRGB(CHSV(r.hue, 220, 255)) : f.color, scale8(level, level));
				dot(f, (int32_t)r.center * 256 + radius, color);
				dot(f, (int32_t)r.center * 256 - radius, color);
				r.age = std::min<uint32_t>(life, r.age + f.dt);
			}
		}

		/** @brief The state of balls(). */
		struct Balls {
			/** @brief Each ball's height above the start of the strip, in strip lengths. */
			float height[3];

			/** @brief Each ball's speed, in strip lengths a second: positive while it rises. */
			float speed[3];

			/** @brief Whether the balls have been launched. */
			bool started;
		};

		/**
		 * @brief Three balls bouncing off the start of the strip, each kicked up again once
		 *        it tires.
		 *
		 * Gravity pulls at 2 strip lengths per s², so a full kick just reaches the far end.
		 * Each bounce keeps 85% of a ball's speed; once that falls below 30% of a full kick,
		 * the ball gets a new kick of 75-99%.
		 * @param f The frame to draw.
		 * @param rainbow Whether the balls are three hues a third of the wheel apart, turning
		 *                once every 12 s; otherwise the strip's color, each ball paler.
		 */
		void balls(Frame& f, bool rainbow) {
			auto& s = f.state<Balls>();
			const float gravity = 2.0f;
			const float kick = sqrtf(2 * gravity);
			const float dt = f.dt / 1000.0f;

			if (!s.started) {
				for (uint8_t k = 0; k < 3; k++) {
					s.height[k] = 0;
					s.speed[k] = kick * (0.7f + 0.1f * k);
				}
				s.started = true;
			}

			fade(f, 64);
			for (uint8_t k = 0; k < 3; k++) {
				s.speed[k] -= gravity * dt;
				s.height[k] += s.speed[k] * dt;
				if (s.height[k] < 0) {
					s.height[k] = 0;
					s.speed[k] = -s.speed[k] * 0.85f;
					if (s.speed[k] < kick * 0.3f) {
						s.speed[k] = kick * (0.75f + random8(25) / 100.0f);
					}
				}

				const CRGB color = rainbow
					? CRGB(CHSV(k * 85 + phase8(f.t, 12000), 255, 255))
					: blend(f.color, CRGB(CRGB::White), k * 60);
				dot(f, s.height[k] * (f.count - 1) * 256, color);
			}
		}

		/** @brief The state of lightning(): the strike under way. */
		struct Bolt {
			/** @brief The first LED the strike lights. */
			uint16_t start;

			/** @brief How many LEDs the strike lights. */
			uint16_t length;

			/** @brief The time left until the next flash, in ms of effect time. */
			int16_t timer;

			/** @brief How many flashes the strike has left. */
			uint8_t flashes;

			/** @brief The brightness of the last flash as it fades, 0-255. */
			uint8_t level;
		};

		/**
		 * @brief Flickering strikes of light over whatever the frame holds.
		 *
		 * A strike lights a random stretch of over a quarter of the strip with 2-5 flashes,
		 * 40-220 ms apart, each fading out within 0.15 s.
		 * @param f The frame to draw over.
		 * @param s The strike's state, kept between frames.
		 * @param color The light's color.
		 * @param per_second How often a strike starts while none is flashing, on average, in
		 *                   times a second of effect time.
		 */
		void lightning(Frame& f, Bolt& s, CRGB color, float per_second) {
			s.level = qsub8(s.level, per_frame(f, 30));

			if (s.flashes == 0) {
				if (chance(f, per_second)) {
					s.flashes = random8(2, 6);
					s.length = random16(f.count / 4 + 1, f.count + 1);
					s.start = random16(f.count - s.length + 1);
					s.timer = 0;
				}
			} else {
				s.timer = s.timer - (int16_t)f.dt;
				if (s.timer <= 0) {
					s.level = random8(140, 255);
					s.flashes--;
					s.timer = random16(40, 220);
				}
			}

			if (s.level) {
				for (uint16_t i = s.start; i < s.start + s.length; i++) {
					f.leds[i] += scaled(color, s.level);
				}
			}
		}

		/**
		 * @brief Random LEDs fade in for 4 s, until the strip is nearly full, then fade out
		 *        again at random for 4 s.
		 *
		 * Each LED switches 0.6 times a second on average and fades over 600 ms. The frame's
		 * scratch bytes hold each LED's level, then its target: bit 0 whether it is on, the
		 * other bits its hue.
		 * @param f The frame to draw.
		 * @param rainbow Whether each LED lights in a random hue; otherwise in the strip's color.
		 */
		void dissolve(Frame& f, bool rainbow) {
			uint8_t* level = f.bytes;
			uint8_t* target = f.bytes + f.count;
			const bool filling = phase16(f.t, 8000) < 32768;
			const uint16_t flip = odds(f, 0.6f);

			for (uint16_t i = 0; i < f.count; i++) {
				if (random16() < flip) {
					if (filling && !(target[i] & 1)) {
						target[i] = random8() | 1;
					} else if (!filling && (target[i] & 1)) {
						target[i] &= 0xFE;
					}
				}

				const uint8_t step = step8(f, 600);
				level[i] = (target[i] & 1) ? qadd8(level[i], step) : qsub8(level[i], step);
				f.leds[i] = scaled(rainbow ? CRGB(CHSV(target[i] & 0xFE, 255, 255)) : f.color, level[i]);
			}
		}

		/**
		 * @brief A lit band that grows from the middle of the strip to both ends and shrinks
		 *        back, once every 3 s.
		 * @tparam Paint A callable: CRGB(uint16_t i, uint8_t lit).
		 * @param f The frame to draw.
		 * @param paint Gives an LED's color from its index and how much of it is lit, 0-255.
		 */
		template<typename Paint>
		void split(Frame& f, Paint paint) {
			const uint16_t p = phase16(f.t, 3000);
			const int32_t radius = (uint32_t)(p < 32768 ? p : 65535 - p) * f.count * 128 / 32768;
			const int32_t center = (int32_t)f.count * 128;

			for (uint16_t i = 0; i < f.count; i++) {
				const int32_t d = abs((int32_t)i * 256 + 128 - center);
				const int32_t lit = radius - d + 128;
				f.leds[i] = paint(i, lit <= 0 ? 0 : lit >= 255 ? 255 : lit);
			}
		}

		/** @brief The state of drops(). */
		struct Drops {
			/** @brief The drops, up to 8 at a time. */
			struct {
				/** @brief Where it is, in LEDs. */
				float pos;

				/** @brief How fast it runs, in LEDs a second. */
				float speed;

				/** @brief A random value for paint(), 0-255. */
				uint8_t seed;

				/** @brief Whether it is running; a drop that is not is free for a new one. */
				bool on;
			} drop[8];
		};

		/**
		 * @brief Drops running along the strip, each at its own random speed.
		 *
		 * Up to 8 run at a time: a drop starts only while one of them is free.
		 * @tparam Paint A callable: CRGB(uint8_t seed).
		 * @param f The frame to draw.
		 * @param per_second How often a drop starts, on average, in times a second of effect time.
		 * @param slowest The slowest speed, in strip lengths a second.
		 * @param fastest The fastest speed, in strip lengths a second.
		 * @param up Whether the drops run from the start of the strip to its end; otherwise
		 *           from its end to its start.
		 * @param paint Gives a drop's color from its seed, random 0-255.
		 */
		template<typename Paint>
		void drops(Frame& f, float per_second, float slowest, float fastest, bool up, Paint paint) {
			auto& s = f.state<Drops>();

			if (chance(f, per_second)) {
				for (auto& d : s.drop) {
					if (!d.on) {
						d.on = true;
						d.pos = up ? 0 : f.count - 1;
						d.speed = (slowest + (fastest - slowest) * random8() / 255.0f) * f.count;
						d.seed = random8();
						break;
					}
				}
			}

			for (auto& d : s.drop) {
				if (!d.on) {
					continue;
				}
				d.pos += (up ? d.speed : -d.speed) * f.dt / 1000;
				if (d.pos < -1 || d.pos > f.count) {
					d.on = false;
					continue;
				}
				dot(f, d.pos * 256, paint(d.seed));
			}
		}

		/** @brief The state of fire(). */
		struct Fire {
			/** @brief The effect time not yet simulated, in ms. */
			uint32_t clock;
		};

		/**
		 * @brief Rising flames, after FastLED's Fire2012: heat sparks near the start of the
		 *        strip, rises along it and cools.
		 *
		 * The simulation steps 60 times a second of effect time, at most 4 times a frame,
		 * and the frame's scratch bytes hold its heat. Heat maps onto only 0-240 of the
		 * palette's 0-255, as FastLED blends the top of a palette back into its first color.
		 * @param f The frame to draw.
		 * @param palette The flame's colors, from cold to hot.
		 * @param mirror Whether it burns from both ends toward the middle; otherwise from the
		 *               start of the strip toward its end.
		 */
		void fire(Frame& f, const CRGBPalette16& palette, bool mirror) {
			uint8_t* heat = f.bytes;
			const uint16_t n = mirror ? (f.count + 1) / 2 : f.count;
			const uint8_t cooling = std::min<uint16_t>(255, 550 / n + 2);
			auto& s = f.state<Fire>();

			s.clock += f.dt;
			for (uint8_t steps = 0; s.clock >= 16 && steps < 4; steps++) {
				s.clock -= 16;

				for (uint16_t i = 0; i < n; i++) {
					heat[i] = qsub8(heat[i], random8(0, cooling));
				}
				for (uint16_t k = n - 1; k >= 2; k--) {
					heat[k] = (heat[k - 1] + heat[k - 2] + heat[k - 2]) / 3;
				}
				if (random8() < 120) {
					const uint8_t y = random8(std::min<uint16_t>(7, n));
					heat[y] = qadd8(heat[y], random8(160, 255));
				}
			}
			s.clock = std::min<uint32_t>(s.clock, 64);

			for (uint16_t i = 0; i < n; i++) {
				const CRGB color = ColorFromPalette(palette, scale8(heat[i], 240));
				f.leds[i] = color;
				if (mirror) {
					f.leds[f.count - 1 - i] = color;
				}
			}
		}

		/**
		 * @brief Lights the whole strip in its color.
		 * @param f The frame to draw.
		 */
		void solid(Frame& f) {
			fill_solid(f.leds, f.count, f.color);
		}

		/**
		 * @brief The strip's color breathing: from a dim glow to full brightness and back
		 *        every 4 s.
		 * @param f The frame to draw.
		 */
		void breathe(Frame& f) {
			fill_solid(f.leds, f.count, scaled(f.color, 24 + scale8(cubicwave8(phase8(f.t, 4000)), 231)));
		}

		/**
		 * @brief The strip's color pulsing every 1.5 s: a quick rise, in about 190 ms, and a
		 *        long fall.
		 * @param f The frame to draw.
		 */
		void pulse(Frame& f) {
			const uint16_t p = phase16(f.t, 1500);
			const uint8_t level = p < 8192 ? p / 32 : 255 - (uint32_t)(p - 8192) * 255 / 57343;
			fill_solid(f.leds, f.count, scaled(f.color, qadd8(12, scale8(level, level))));
		}

		/**
		 * @brief The strip's color beating like a heart: a double beat, the second one softer,
		 *        every 1.1 s.
		 * @param f The frame to draw.
		 */
		void heartbeat(Frame& f) {
			const uint32_t t = f.t % 1100;
			const auto beat = [](uint32_t since, uint32_t length) -> uint8_t {
				return since < length ? 255 - since * 255 / length : 0;
			};

			uint8_t level = beat(t, 280);
			if (t >= 230) {
				level = std::max<uint8_t>(level, scale8(beat(t - 230, 420), 200));
			}
			fill_solid(f.leds, f.count, scaled(f.color, qadd8(12, scale8(level, level))));
		}

		/**
		 * @brief The strip's color blinking: on for the first half of each second, fading in
		 *        and out over 60 ms.
		 * @param f The frame to draw.
		 */
		void blink(Frame& f) {
			const uint32_t t = f.t % 1000;
			uint8_t level = t < 500 ? 255 : 0;
			if (t < 60) {
				level = t * 255 / 60;
			} else if (t >= 500 && t < 560) {
				level = 255 - (t - 500) * 255 / 60;
			}
			fill_solid(f.leds, f.count, scaled(f.color, level));
		}

		/**
		 * @brief The strip's color in short flashes: on for 25 ms every 140 ms.
		 * @param f The frame to draw.
		 */
		void strobe(Frame& f) {
			fill_solid(f.leds, f.count, f.t % 140 < 25 ? f.color : CRGB(CRGB::Black));
		}

		/**
		 * @brief The whole strip in its color, flickering at random between less than half
		 *        and full brightness.
		 * @param f The frame to draw.
		 */
		void flicker(Frame& f) {
			fill_solid(f.leds, f.count, scaled(f.color, qadd8(110, scale8(stretch(inoise8(f.t * 2)), 145))));
		}

		/**
		 * @brief The strip's color fills the strip from its start over 2.5 s, then empties
		 *        from its start over 2.5 s.
		 * @param f The frame to draw.
		 */
		void color_wipe(Frame& f) {
			const uint16_t p = phase16(f.t, 5000);
			const uint32_t edge = (uint32_t)(p & 0x7FFF) * f.count * 256 / 32768;
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t lit = below(i * 256, edge);
				f.leds[i] = scaled(f.color, p < 32768 ? lit : 255 - lit);
			}
		}

		/**
		 * @brief The strip's color fills the strip from its start over 2.5 s, then draws back
		 *        to the start over 2.5 s.
		 * @param f The frame to draw.
		 */
		void wipe_bounce(Frame& f) {
			const uint16_t p = phase16(f.t, 5000);
			const uint32_t edge = (uint32_t)(p < 32768 ? p : 65535 - p) * f.count * 256 / 32768;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, below(i * 256, edge));
			}
		}

		/**
		 * @brief Theater lights: every 3rd LED lit in the strip's color, the lit ones moving
		 *        along the strip one LED every 200 ms.
		 * @param f The frame to draw.
		 */
		void theater_chase(Frame& f) {
			const uint8_t shift = phase8(f.t, 600);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, peaks(cubicwave8(i * 85 - shift)));
			}
		}

		/**
		 * @brief A dot of the strip's color sweeping from end to end and back every 2.5 s,
		 *        with a short trail.
		 * @param f The frame to draw.
		 */
		void scanner(Frame& f) {
			fade(f, 24);
			dot(f, swing(f, 2500), f.color);
		}

		/**
		 * @brief Two dots of the strip's color sweeping from opposite ends and crossing in the
		 *        middle, there and back every 3 s, with short trails.
		 * @param f The frame to draw.
		 */
		void dual_scanner(Frame& f) {
			fade(f, 24);
			const uint32_t pos = swing(f, 3000);
			dot(f, pos, f.color);
			dot(f, (f.count - 1) * 256 - pos, f.color);
		}

		/**
		 * @brief A comet of the strip's color with a long tail, running from the start of the
		 *        strip to its end every 2.5 s.
		 * @param f The frame to draw.
		 */
		void comet(Frame& f) {
			fade(f, 14);
			dot(f, sweep(f, 2500), f.color, true);
		}

		/**
		 * @brief A meteor of the strip's color, two LEDs long, running from the start of the
		 *        strip to its end every 3 s.
		 *
		 * Its tail fades unevenly, LED by LED at random, so it breaks up as it decays.
		 * @param f The frame to draw.
		 */
		void meteor(Frame& f) {
			const uint8_t by = per_frame(f, 64);
			for (uint16_t i = 0; i < f.count; i++) {
				if (random8() < 96) {
					f.leds[i].fadeToBlackBy(by);
				}
			}
			const uint32_t pos = sweep(f, 3000);
			dot(f, pos, f.color, true);
			dot(f, pos + 256, f.color, true);
		}

		/**
		 * @brief Soft waves of the strip's color, one every 12 LEDs, rolling along the strip
		 *        by one wave every 1.8 s.
		 * @param f The frame to draw.
		 */
		void running_lights(Frame& f) {
			const uint8_t shift = phase8(f.t, 1800);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t wave = sin8(i * 21 - shift);
				f.leds[i] = scaled(f.color, scale8(wave, wave));
			}
		}

		/**
		 * @brief The strip's color, dimmed, with random LEDs flashing white and settling back.
		 *
		 * Each LED flashes 0.6 times a second on average.
		 * @param f The frame to draw.
		 */
		void sparkle(Frame& f) {
			const CRGB base = scaled(f.color, 90);
			const uint8_t settle = per_frame(f, 24);
			const uint16_t start = odds(f, 0.6f);
			for (uint16_t i = 0; i < f.count; i++) {
				nblend(f.leds[i], base, settle);
				if (random16() < start) {
					f.leds[i] = CRGB::White;
				}
			}
		}

		/**
		 * @brief Random LEDs brighten in the strip's color and fade away again, over 1.5 s
		 *        each, on black.
		 * @param f The frame to draw.
		 */
		void twinkle(Frame& f) {
			twinkles(f, 0.25f, 1500, [&](uint8_t level, uint8_t) { return scaled(f.color, level); });
		}

		/**
		 * @brief The strip's color with white glitter: single LEDs flash white for one frame,
		 *        a sixth of the LED count plus 2 times a second.
		 * @param f The frame to draw.
		 */
		void glitter(Frame& f) {
			fill_solid(f.leds, f.count, f.color);
			for (uint16_t n = how_many(f, f.count / 6.0f + 2); n; n--) {
				f.leds[random16(f.count)] = CRGB::White;
			}
		}

		/**
		 * @brief A gradient from the strip's color to its complement and back along the strip,
		 *        scrolling by its whole length every 6 s.
		 * @param f The frame to draw.
		 */
		void gradient(Frame& f) {
			const CRGB other = complement(f.color);
			const uint8_t shift = phase8(f.t, 6000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = blend(f.color, other, cubicwave8(i * 256 / f.count + shift));
			}
		}

		/**
		 * @brief Bands of the strip's color and its complement, a pair every 16 LEDs, with soft
		 *        edges, moving along the strip one pair every 2 s.
		 * @param f The frame to draw.
		 */
		void two_tone(Frame& f) {
			const CRGB other = complement(f.color);
			const uint8_t shift = phase8(f.t, 2000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = blend(f.color, other, ease8InOutCubic(cubicwave8(i * 16 - shift)));
			}
		}

		/**
		 * @brief Rings of the strip's color spreading from random points, on a dim glow of it.
		 * @param f The frame to draw.
		 */
		void ripple(Frame& f) {
			ripples(f, false);
		}

		/** @brief The state of drip(). */
		struct Drip {
			/** @brief Where the falling drop is, in LEDs. */
			float pos;

			/** @brief How fast the drop falls, in LEDs a second. */
			float speed;

			/** @brief The time spent swelling or splashing so far, in ms of effect time. */
			uint16_t timer;

			/** @brief What the drop does: 0 swells, 1 falls, 2 splashes. */
			uint8_t stage;
		};

		/**
		 * @brief A drop of the strip's color swells at the end of the strip for 1.5 s, falls
		 *        to its start, speeding up, and splashes there over 400 ms.
		 *
		 * It falls at 2 strip lengths per s².
		 * @param f The frame to draw.
		 */
		void drip(Frame& f) {
			auto& s = f.state<Drip>();
			const float top = f.count - 1;
			const float gravity = f.count * 2.0f;

			fade(f, 50);
			switch (s.stage) {
				case 0:
					s.timer += f.dt;
					dot(f, top * 256, scaled(f.color, std::min<uint32_t>(255, s.timer * 255 / 1500)));
					if (s.timer >= 1500) {
						s.stage = 1;
						s.pos = top;
						s.speed = 0;
					}
					break;

				case 1:
					s.speed += gravity * f.dt / 1000;
					s.pos -= s.speed * f.dt / 1000;
					if (s.pos <= 0) {
						s.pos = 0;
						s.stage = 2;
						s.timer = 0;
					}
					dot(f, s.pos * 256, f.color);
					break;

				default:
					s.timer += f.dt;
					for (uint8_t k = 0; k < 3 && k < f.count; k++) {
						f.leds[k] = scaled(f.color, (255 - std::min<uint32_t>(255, s.timer * 255 / 400)) >> k);
					}
					if (s.timer >= 400) {
						s.stage = 0;
						s.timer = 0;
					}
			}
		}

		/**
		 * @brief Three balls of the strip's color, each paler than the last, bouncing off the
		 *        start of the strip.
		 * @param f The frame to draw.
		 */
		void bouncing_balls(Frame& f) {
			balls(f, false);
		}

		/**
		 * @brief Lightning in the strip's color on black: flickering strikes, starting about
		 *        every 2 s.
		 * @param f The frame to draw.
		 */
		void lightning_strikes(Frame& f) {
			fill_solid(f.leds, f.count, CRGB::Black);
			lightning(f, f.state<Bolt>(), f.color, 0.5f);
		}

		/**
		 * @brief Random LEDs fade in, in the strip's color, until the strip is nearly full,
		 *        then fade out again, every 8 s.
		 * @param f The frame to draw.
		 */
		void dissolve_color(Frame& f) {
			dissolve(f, false);
		}

		/**
		 * @brief The strip's color, each LED shimmering at random between a dim glow and full
		 *        brightness.
		 * @param f The frame to draw.
		 */
		void shimmer(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, qadd8(50, scale8(stretch(inoise8(i * 45, f.t / 2)), 205)));
			}
		}

		/**
		 * @brief The strip's color shaped by two waves of brightness that run in opposite
		 *        directions at different speeds: where they meet, patches light up and fade.
		 * @param f The frame to draw.
		 */
		void interference(Frame& f) {
			const uint8_t s1 = phase8(f.t, 3000);
			const uint8_t s2 = phase8(f.t, 4300);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, scale8(sin8(i * 7 + s1), sin8(i * 11 - s2)));
			}
		}

		/**
		 * @brief Four dots in shades of the strip's color, swinging from end to end at
		 *        different rates, with trails.
		 * @param f The frame to draw.
		 */
		void juggle(Frame& f) {
			fade(f, 20);
			const CHSV base = rgb2hsv_approximate(f.color);
			for (uint8_t k = 0; k < 4; k++) {
				dot(f, swing(f, 2200 + k * 600), CHSV(base.hue + k * 10, base.sat, 255));
			}
		}

		/**
		 * @brief The strip's color with a dark gap every 8 LEDs, the gaps moving along the
		 *        strip 8 LEDs every 1.2 s.
		 * @param f The frame to draw.
		 */
		void inverse_chase(Frame& f) {
			const uint8_t shift = phase8(f.t, 1200);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, 255 - peaks(cubicwave8(i * 32 - shift)));
			}
		}

		/**
		 * @brief Stripes of the strip's color, 4 LEDs on and 4 off with soft edges, moving
		 *        toward the end of the strip 8 LEDs every 1.5 s.
		 * @param f The frame to draw.
		 */
		void stripes(Frame& f) {
			const int32_t shift = (uint32_t)phase16(f.t, 1500) * 2048 / 65536;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, stripe(i * 256 - shift, 2048));
			}
		}

		/**
		 * @brief The strip's color growing from the middle of the strip to both ends and
		 *        shrinking back, every 3 s.
		 * @param f The frame to draw.
		 */
		void split_color(Frame& f) {
			split(f, [&](uint16_t, uint8_t lit) { return scaled(f.color, lit); });
		}

		/**
		 * @brief Six dots in shades of the strip's color, swinging at slightly different
		 *        rates, with trails: they fall out of step and back in every 36 s.
		 * @param f The frame to draw.
		 */
		void pendulum(Frame& f) {
			fade(f, 40);
			const CHSV base = rgb2hsv_approximate(f.color);
			for (uint8_t k = 0; k < 6; k++) {
				dot(f, swing(f, 36000 / (18 + k)), CHSV(base.hue + k * 6, base.sat, 255));
			}
		}

		/**
		 * @brief Sawtooth waves of the strip's color, a tooth every 10 LEDs, each brightening
		 *        toward the end of the strip and then dropping sharply, moving along the strip
		 *        one tooth every 1.5 s.
		 * @param f The frame to draw.
		 */
		void saw(Frame& f) {
			const uint8_t shift = phase8(f.t, 1500);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t ramp = i * 25 - shift;
				f.leds[i] = scaled(f.color, scale8(ramp, ramp));
			}
		}

		/**
		 * @brief A long, soft wave of brightness in the strip's color, half a wave across the
		 *        strip, rolling along it so that each LED breathes once every 4 s.
		 * @param f The frame to draw.
		 */
		void breathing_wave(Frame& f) {
			const uint8_t shift = phase8(f.t, 4000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, qadd8(16, scale8(cubicwave8(i * 128 / f.count - shift), 239)));
			}
		}

		/**
		 * @brief The whole color wheel laid along the strip, scrolling by its whole length
		 *        every 5 s.
		 * @param f The frame to draw.
		 */
		void rainbow(Frame& f) {
			const uint8_t shift = phase8(f.t, 5000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CHSV(shift + i * 256 / f.count, 255, 255);
			}
		}

		/**
		 * @brief The whole strip in one color, going around the color wheel every 10 s.
		 * @param f The frame to draw.
		 */
		void rainbow_cycle(Frame& f) {
			fill_solid(f.leds, f.count, CHSV(phase8(f.t, 10000), 255, 255));
		}

		/**
		 * @brief A rainbow along the strip, the whole wheel every 128 LEDs, scrolling by a
		 *        whole wheel every 6 s and rippling back and forth.
		 * @param f The frame to draw.
		 */
		void rainbow_wave(Frame& f) {
			const uint8_t shift = phase8(f.t, 6000);
			const uint8_t wobble = phase8(f.t, 2300);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CHSV(shift + i * 2 + (sin8(i * 8 + wobble) >> 2), 255, 255);
			}
		}

		/**
		 * @brief The scrolling rainbow of rainbow() with white glitter: single LEDs flash white
		 *        for one frame, a sixth of the LED count plus 2 times a second.
		 * @param f The frame to draw.
		 */
		void rainbow_glitter(Frame& f) {
			rainbow(f);
			for (uint16_t n = how_many(f, f.count / 6.0f + 2); n; n--) {
				f.leds[random16(f.count)] = CRGB::White;
			}
		}

		/**
		 * @brief Theater lights in rainbow colors: every 3rd LED lit, moving along the strip
		 *        one LED every 200 ms, while the colors go around the wheel every 8 s.
		 * @param f The frame to draw.
		 */
		void rainbow_chase(Frame& f) {
			const uint8_t shift = phase8(f.t, 600);
			const uint8_t hue = phase8(f.t, 8000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CHSV(hue + i * 4, 255, peaks(cubicwave8(i * 85 - shift)));
			}
		}

		/**
		 * @brief A comet with a long tail running from the start of the strip to its end
		 *        every 2.5 s, its color going around the wheel every 7 s.
		 * @param f The frame to draw.
		 */
		void rainbow_comet(Frame& f) {
			fade(f, 14);
			dot(f, sweep(f, 2500), CHSV(phase8(f.t, 7000), 255, 255), true);
		}

		/**
		 * @brief A dot sweeping from end to end and back every 2.5 s, with a short trail, its
		 *        color going around the wheel every 9 s.
		 * @param f The frame to draw.
		 */
		void rainbow_scanner(Frame& f) {
			fade(f, 24);
			dot(f, swing(f, 2500), CHSV(phase8(f.t, 9000), 255, 255));
		}

		/**
		 * @brief Random LEDs brighten in random colors and fade away again, over 1.5 s each,
		 *        on black.
		 * @param f The frame to draw.
		 */
		void rainbow_twinkle(Frame& f) {
			twinkles(f, 0.25f, 1500, [](uint8_t level, uint8_t seed) { return CRGB(CHSV(seed, 230, level)); });
		}

		/**
		 * @brief Confetti: random LEDs light up and slowly fade, in colors near a hue that goes
		 *        around the wheel every 15 s.
		 *
		 * A third of the LED count plus 2 light up a second.
		 * @param f The frame to draw.
		 */
		void confetti(Frame& f) {
			fade(f, 10);
			const uint8_t hue = phase8(f.t, 15000);
			for (uint16_t n = how_many(f, f.count / 3.0f + 2); n; n--) {
				f.leds[random16(f.count)] += CHSV(hue + random8(64), 200, 255);
			}
		}

		/**
		 * @brief Every 3 s a new color wipes over the strip from its start, its hue 40 of 256
		 *        on from the one before.
		 * @param f The frame to draw.
		 */
		void rainbow_wipe(Frame& f) {
			const uint32_t pass = f.t / 3000;
			const uint32_t edge = sweep(f, 3000);
			const CRGB now = CHSV(pass * 40, 255, 255);
			const CRGB before = CHSV(pass * 40 - 40, 255, 255);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = blend(before, now, below(i * 256, edge));
			}
		}

		/**
		 * @brief The whole strip breathing like breathe(), every 4 s, while its color goes
		 *        around the wheel every 20 s.
		 * @param f The frame to draw.
		 */
		void rainbow_breathe(Frame& f) {
			fill_solid(f.leds, f.count, CHSV(phase8(f.t, 20000), 255, 24 + scale8(cubicwave8(phase8(f.t, 4000)), 231)));
		}

		/**
		 * @brief Eight dots in colors spread around the wheel, swinging from end to end at
		 *        different rates, with trails, while the colors turn every 10 s.
		 * @param f The frame to draw.
		 */
		void rainbow_juggle(Frame& f) {
			fade(f, 20);
			const uint8_t hue = phase8(f.t, 10000);
			for (uint8_t k = 0; k < 8; k++) {
				dot(f, swing(f, 1500 + k * 320), CHSV(hue + k * 32, 200, 255));
			}
		}

		/**
		 * @brief Three balls in colors a third of the wheel apart, bouncing off the start of
		 *        the strip.
		 * @param f The frame to draw.
		 */
		void rainbow_bounce(Frame& f) {
			balls(f, true);
		}

		/**
		 * @brief Rings in random colors spreading from random points, on black.
		 * @param f The frame to draw.
		 */
		void rainbow_ripple(Frame& f) {
			ripples(f, true);
		}

		/**
		 * @brief Drifting blobs of color, their hues all going around the wheel every 20 s.
		 * @param f The frame to draw.
		 */
		void rainbow_noise(Frame& f) {
			const uint8_t shift = phase8(f.t, 20000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CHSV(shift + stretch(inoise8(i * 20, f.t / 6)), 255, 255);
			}
		}

		/**
		 * @brief Soft waves, one every 12 LEDs, rolling along a rainbow by one wave every
		 *        1.8 s, while the rainbow goes around the wheel every 9 s.
		 * @param f The frame to draw.
		 */
		void rainbow_running(Frame& f) {
			const uint8_t shift = phase8(f.t, 1800);
			const uint8_t hue = phase8(f.t, 9000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t wave = sin8(i * 21 - shift);
				f.leds[i] = CHSV(hue + i * 3, 255, scale8(wave, wave));
			}
		}

		/**
		 * @brief A band growing from the middle of the strip to both ends and shrinking back
		 *        every 3 s, its hue changing with the distance from the middle, half the wheel
		 *        out to the ends, while the colors go around the wheel every 8 s.
		 * @param f The frame to draw.
		 */
		void rainbow_split(Frame& f) {
			const uint8_t hue = phase8(f.t, 8000);
			split(f, [&](uint16_t i, uint8_t lit) {
				const uint8_t away = abs((int32_t)i * 2 - f.count) * 128 / f.count;
				return CRGB(CHSV(hue + away, 255, lit));
			});
		}

		/**
		 * @brief Random LEDs fade in, in random colors, until the strip is nearly full, then
		 *        fade out again, every 8 s.
		 * @param f The frame to draw.
		 */
		void rainbow_dissolve(Frame& f) {
			dissolve(f, true);
		}

		/**
		 * @brief Rainbow stripes with black between them, twice along the strip, scrolling by
		 *        one rainbow every 4 s.
		 * @param f The frame to draw.
		 */
		void rainbow_stripes(Frame& f) {
			palette_flow(f, rainbow_stripe_p, 4000, 512);
		}

		/**
		 * @brief Short flashes, 25 ms every 140 ms, each a hue 37 of 256 on from the one before.
		 * @param f The frame to draw.
		 */
		void rainbow_strobe(Frame& f) {
			fill_solid(f.leds, f.count, f.t % 140 < 25 ? CRGB(CHSV((f.t / 140) * 37, 255, 255)) : CRGB(CRGB::Black));
		}

		/**
		 * @brief Rainbow waves of hue and brightness rolling along the strip, their lengths
		 *        and saturation changing all the time.
		 * @param f The frame to draw.
		 */
		void pride(Frame& f) {
			const uint8_t saturation = 220 + (sin8(phase8(f.t, 11000)) >> 3);
			const uint16_t hue_step = 200 + (sin8(phase8(f.t, 13000)) << 2);
			const uint16_t bright_step = 1500 + (sin8(phase8(f.t, 7000)) << 3);
			uint16_t hue = phase16(f.t, 9000);
			uint16_t bright = phase16(f.t, 2700);

			for (uint16_t i = 0; i < f.count; i++) {
				hue += hue_step;
				bright += bright_step;
				const uint8_t level = (sin16(bright) + 32768) >> 8;
				f.leds[i] = CHSV(hue >> 8, saturation, qadd8(40, scale8(level, level)));
			}
		}

		/**
		 * @brief Plasma: three sine waves of different lengths drifting at different speeds,
		 *        two setting the hue and two the brightness.
		 * @param f The frame to draw.
		 */
		void plasma(Frame& f) {
			const uint8_t s1 = phase8(f.t, 3000);
			const uint8_t s2 = phase8(f.t, 4700);
			const uint8_t s3 = phase8(f.t, 6100);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t a = sin8(i * 16 + s1);
				const uint8_t b = sin8(i * 7 - s2);
				const uint8_t c = cos8(i * 3 + s3);
				f.leds[i] = CHSV(a + b, 255, qadd8(60, (b + c) / 2));
			}
		}

		/**
		 * @brief The party palette along the strip, cycling through it every 8 s, under waves
		 *        of brightness about 21 LEDs long that roll along the strip by one wave every
		 *        1.5 s.
		 * @param f The frame to draw.
		 */
		void color_waves(Frame& f) {
			const uint8_t index = phase8(f.t, 8000);
			const uint8_t shift = phase8(f.t, 1500);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = ColorFromPalette(party_p, index + i * 3, qadd8(40, scale8(cubicwave8(i * 12 - shift), 215)));
			}
		}

		/**
		 * @brief Stripes of the party palette's colors pulsing at 120 beats a minute, while the
		 *        colors cycle through the palette every 10 s.
		 * @param f The frame to draw.
		 */
		void bpm(Frame& f) {
			const uint8_t beat = sin8(phase8(f.t, 500));
			const uint8_t hue = phase8(f.t, 10000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = ColorFromPalette(party_p, hue + i * 2, beat - hue + i * 10);
			}
		}

		/** @brief The state of disco(). */
		struct Disco {
			/** @brief The beat the colors were picked for: the effect time in 400 ms steps. */
			uint32_t beat;

			/** @brief Whether the first colors have been picked. */
			bool started;
		};

		/**
		 * @brief Disco: every 400 ms, each 5-LED segment of the strip glides to a new random
		 *        color.
		 *
		 * The frame's scratch bytes hold each segment's hue.
		 * @param f The frame to draw.
		 */
		void disco(Frame& f) {
			auto& s = f.state<Disco>();
			uint8_t* hue = f.bytes;
			const uint32_t beat = f.t / 400;

			if (!s.started || beat != s.beat) {
				s.started = true;
				s.beat = beat;
				for (uint16_t k = 0; k < (f.count + 4) / 5; k++) {
					hue[k] = random8();
				}
			}

			const uint8_t amount = per_frame(f, 40);
			for (uint16_t i = 0; i < f.count; i++) {
				nblend(f.leds[i], CRGB(CHSV(hue[i / 5], 255, 255)), amount);
			}
		}

		/**
		 * @brief Candlelight: deep orange flickering along the strip, brighter parts turning
		 *        a paler, yellower orange.
		 * @param f The frame to draw.
		 */
		void candle(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t fast = scale8(stretch(inoise8(i * 12, f.t / 2)), 110);
				const uint8_t slow = scale8(stretch(inoise8(i * 4 + 9000, f.t / 5)), 145);
				const uint8_t level = qadd8(fast, slow);
				f.leds[i] = scaled(blend(CRGB(255, 50, 0), CRGB(255, 160, 50), level), qadd8(40, level));
			}
		}

		/**
		 * @brief Embers: random LEDs flare up orange to yellow and cool through red to black
		 *        within 2.5 s.
		 *
		 * Each LED flares 0.15 times a second on average. The frame's scratch bytes hold
		 * each LED's heat.
		 * @param f The frame to draw.
		 */
		void embers(Frame& f) {
			uint8_t* heat = f.bytes;
			const uint16_t spark = odds(f, 0.15f);
			for (uint16_t i = 0; i < f.count; i++) {
				heat[i] = qsub8(heat[i], step8(f, 2500));
				if (random16() < spark) {
					heat[i] = random8(150, 255);
				}
				f.leds[i] = ColorFromPalette(heat_p, scale8(heat[i], 170), heat[i]);
			}
		}

		/**
		 * @brief Ocean: waves of blues and sea greens rolling at different speeds, under
		 *        drifting swells of brightness, with white caps where two waves crest together.
		 * @param f The frame to draw.
		 */
		void ocean(Frame& f) {
			const uint8_t s1 = phase8(f.t, 7000);
			const uint8_t s2 = phase8(f.t, 5300);
			const uint8_t s3 = phase8(f.t, 11000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t a = sin8(i * 6 + s1);
				const uint8_t b = sin8(i * 10 - s2);
				const uint8_t swell = stretch(inoise8(i * 25, f.t / 7));
				CRGB color = ColorFromPalette(ocean_p, (a >> 1) + (b >> 2) + s3, qadd8(60, scale8(swell, 195)));
				if (a > 235 && b > 200) {
					color += CRGB(30, 50, 50);
				}
				f.leds[i] = color;
			}
		}

		/**
		 * @brief Northern lights: drifting curtains of green, teal and violet over a dark
		 *        night blue.
		 * @param f The frame to draw.
		 */
		void aurora(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t index = stretch(inoise8(i * 18, f.t / 12));
				const uint8_t level = stretch(inoise8(i * 10 + 20000, f.t / 9));
				f.leds[i] = ColorFromPalette(aurora_p, index, qadd8(20, scale8(level, level)));
			}
		}

		/**
		 * @brief A storm: dark, slowly churning blue clouds lit by bluish white lightning,
		 *        a strike starting about every 3 s.
		 * @param f The frame to draw.
		 */
		void storm(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CRGB(0, 2, 6 + scale8(stretch(inoise8(i * 15, f.t / 8)), 26));
			}
			lightning(f, f.state<Bolt>(), CRGB(200, 200, 255), 0.35f);
		}

		/**
		 * @brief Rain: blue drops with short trails running from the end of the strip to its
		 *        start, 2.5 a second, at 0.6-1 strip lengths a second.
		 * @param f The frame to draw.
		 */
		void rain(Frame& f) {
			fade(f, 45);
			drops(f, 2.5f, 0.6f, 1.0f, false, [](uint8_t) { return CRGB(40, 90, 255); });
		}

		/**
		 * @brief Snow: random LEDs glow white and fade away again over 2.5 s, on a faint blue.
		 * @param f The frame to draw.
		 */
		void snow(Frame& f) {
			twinkles(f, 0.15f, 2500, [](uint8_t level, uint8_t) { return CRGB(0, 2, 10) + CRGB(level, level, level); });
		}

		/**
		 * @brief Stars: random LEDs twinkle over 2 s, each a warm or a cool white and of its
		 *        own brightness, from half to full.
		 * @param f The frame to draw.
		 */
		void stars(Frame& f) {
			twinkles(f, 0.2f, 2000, [](uint8_t level, uint8_t seed) {
				return scaled(blend(CRGB(255, 220, 180), CRGB(180, 200, 255), seed), scale8(level, 128 + (seed >> 1)));
			});
		}

		/**
		 * @brief A meteor shower: meteors of pale random tints shooting from the start of the
		 *        strip to its end, 1.5 a second, their tails breaking up as they fade.
		 * @param f The frame to draw.
		 */
		void meteor_shower(Frame& f) {
			const uint8_t by = per_frame(f, 40);
			for (uint16_t i = 0; i < f.count; i++) {
				if (random8() < 110) {
					f.leds[i].fadeToBlackBy(by);
				}
			}
			drops(f, 1.5f, 0.5f, 1.2f, true, [](uint8_t hue) { return CRGB(CHSV(hue, 60, 255)); });
		}

		/** @brief The state of fireworks(): one rocket and its burst. */
		struct Fireworks {
			/** @brief The burst's sparks. */
			struct {
				/** @brief Where it is, in LEDs. */
				float pos;

				/** @brief How fast it flies, in LEDs a second: positive toward the end of the strip. */
				float speed;
			} spark[12];

			/** @brief Where the rocket is, in LEDs. */
			float pos;

			/** @brief How fast the rocket climbs, in LEDs a second. */
			float speed;

			/** @brief The time left until the next rocket, in ms of effect time. */
			int32_t wait;

			/** @brief How long the burst has spread, in ms of effect time. */
			uint16_t age;

			/** @brief What is happening: 0 waiting for a rocket, 1 a rocket climbing, 2 a burst. */
			uint8_t stage;

			/** @brief The burst's hue. */
			uint8_t hue;
		};

		/**
		 * @brief Fireworks: a rocket climbs from the start of the strip, slowing, and bursts
		 *        into 12 sparks of one random hue that spread, slow down and fade over 1.4 s.
		 *
		 * Gravity pulls at 1.2 strip lengths per s², and a rocket peaks at 45-89% of the
		 * strip. Air drag slows the sparks. The next rocket follows 0.2-1.5 s after a burst.
		 * @param f The frame to draw.
		 */
		void fireworks(Frame& f) {
			auto& s = f.state<Fireworks>();
			const float gravity = f.count * 1.2f;
			const float dt = f.dt / 1000.0f;
			const uint16_t life = 1400;

			fade(f, 40);
			switch (s.stage) {
				case 0:
					s.wait -= (int32_t)f.dt;
					if (s.wait <= 0) {
						s.stage = 1;
						s.pos = 0;
						s.speed = sqrtf(2 * gravity * f.count * (0.45f + random8(45) / 100.0f));
						s.hue = random8();
					}
					break;

				case 1:
					s.speed -= gravity * dt;
					s.pos += s.speed * dt;
					dot(f, s.pos * 256, CRGB(255, 160, 60));
					if (s.speed <= 0) {
						s.stage = 2;
						s.age = 0;
						for (auto& p : s.spark) {
							p.pos = s.pos;
							p.speed = (random8() - 128) / 128.0f * f.count * 0.35f;
						}
					}
					break;

				default: {
					s.age = std::min<uint32_t>(life, s.age + f.dt);
					const uint8_t level = 255 - s.age * 255 / life;
					for (auto& p : s.spark) {
						p.speed *= 1 - 1.5f * dt;
						p.pos += p.speed * dt;
						dot(f, p.pos * 256, CHSV(s.hue + random8(24), 220, scale8(level, level)));
					}
					if (s.age >= life) {
						s.stage = 0;
						s.wait = random16(200, 1500);
					}
				}
			}
		}

		/**
		 * @brief Digital rain: green drops with long trails running from the end of the strip
		 *        to its start, 3 a second, at 0.3-0.6 strip lengths a second.
		 * @param f The frame to draw.
		 */
		void matrix(Frame& f) {
			fade(f, 18);
			drops(f, 3.0f, 0.3f, 0.6f, false, [](uint8_t) { return CRGB(60, 255, 40); });
		}

		/**
		 * @brief Bubbles of blue to pale cyan rising slowly from the start of the strip to its
		 *        end, 2 a second, at 0.15-0.35 strip lengths a second.
		 * @param f The frame to draw.
		 */
		void bubbles(Frame& f) {
			fade(f, 30);
			drops(f, 2.0f, 0.15f, 0.35f, true, [](uint8_t seed) { return blend(CRGB(0, 120, 255), CRGB(140, 255, 255), seed); });
		}

		/**
		 * @brief Fireflies: now and then a random LED glows yellow-green and fades away again
		 *        over 3 s, on black.
		 * @param f The frame to draw.
		 */
		void fireflies(Frame& f) {
			twinkles(f, 0.06f, 3000, [](uint8_t level, uint8_t) { return scaled(CRGB(170, 255, 20), scale8(level, level)); });
		}

		/**
		 * @brief Police lights: a double red flash on the first half of the strip, then a
		 *        double blue flash on the second half, every second.
		 * @param f The frame to draw.
		 */
		void police(Frame& f) {
			fill_solid(f.leds, f.count, CRGB::Black);
			const uint32_t t = f.t % 1000;
			const uint32_t u = t % 500;
			if (u < 90 || (u >= 180 && u < 270)) {
				const uint16_t half = f.count / 2;
				if (t < 500) {
					fill_solid(f.leds, half, CRGB::Red);
				} else {
					fill_solid(f.leds + half, f.count - half, CRGB::Blue);
				}
			}
		}

		/**
		 * @brief Red and green bands with soft edges, a pair about every 13 LEDs, moving along
		 *        the strip one pair every 3 s.
		 * @param f The frame to draw.
		 */
		void christmas(Frame& f) {
			const uint8_t shift = phase8(f.t, 3000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = blend(CRGB(255, 0, 0), CRGB(0, 200, 0), ease8InOutCubic(cubicwave8(i * 20 - shift)));
			}
		}

		/**
		 * @brief A candy cane: red and white stripes, 4 LEDs each with soft edges, moving
		 *        toward the end of the strip 8 LEDs every 2 s.
		 * @param f The frame to draw.
		 */
		void candy_cane(Frame& f) {
			const int32_t shift = (uint32_t)phase16(f.t, 2000) * 2048 / 65536;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = blend(CRGB(255, 255, 255), CRGB(255, 0, 0), stripe(i * 256 - shift, 2048));
			}
		}

		/**
		 * @brief Halloween: drifting blobs of orange and purple, flickering in brightness.
		 * @param f The frame to draw.
		 */
		void halloween(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t index = stretch(inoise8(i * 25, f.t / 5));
				const uint8_t level = stretch(inoise8(i * 9 + 7000, f.t / 3));
				f.leds[i] = ColorFromPalette(halloween_p, index, qadd8(80, scale8(level, 175)));
			}
		}

		/**
		 * @brief Fairy lights: a dim amber glow, with random LEDs brightening to a warm gold
		 *        and fading back over 2 s.
		 * @param f The frame to draw.
		 */
		void fairy_lights(Frame& f) {
			twinkles(f, 0.3f, 2000, [](uint8_t level, uint8_t) { return blend(CRGB(25, 10, 0), CRGB(255, 150, 40), level); });
		}

	}

	/** @brief Every effect with its LIGHT_EFFECT_* id: LEDStrip finds an effect here by its id. */
	const Effect list[] = {
		// one color: set_color()
		{LIGHT_EFFECT_SOLID, solid},
		{LIGHT_EFFECT_BREATHE, breathe},
		{LIGHT_EFFECT_PULSE, pulse},
		{LIGHT_EFFECT_HEARTBEAT, heartbeat},
		{LIGHT_EFFECT_BLINK, blink},
		{LIGHT_EFFECT_STROBE, strobe},
		{LIGHT_EFFECT_FLICKER, flicker},
		{LIGHT_EFFECT_COLOR_WIPE, color_wipe},
		{LIGHT_EFFECT_WIPE_BOUNCE, wipe_bounce},
		{LIGHT_EFFECT_THEATER_CHASE, theater_chase},
		{LIGHT_EFFECT_SCANNER, scanner},
		{LIGHT_EFFECT_DUAL_SCANNER, dual_scanner},
		{LIGHT_EFFECT_COMET, comet},
		{LIGHT_EFFECT_METEOR, meteor},
		{LIGHT_EFFECT_RUNNING_LIGHTS, running_lights},
		{LIGHT_EFFECT_SPARKLE, sparkle},
		{LIGHT_EFFECT_TWINKLE, twinkle},
		{LIGHT_EFFECT_GLITTER, glitter},
		{LIGHT_EFFECT_GRADIENT, gradient},
		{LIGHT_EFFECT_TWO_TONE, two_tone},
		{LIGHT_EFFECT_RIPPLE, ripple},
		{LIGHT_EFFECT_DRIP, drip},
		{LIGHT_EFFECT_BOUNCING_BALLS, bouncing_balls},
		{LIGHT_EFFECT_LIGHTNING, lightning_strikes},
		{LIGHT_EFFECT_DISSOLVE, dissolve_color},
		{LIGHT_EFFECT_SHIMMER, shimmer},
		{LIGHT_EFFECT_INTERFERENCE, interference},
		{LIGHT_EFFECT_JUGGLE, juggle},
		{LIGHT_EFFECT_INVERSE_CHASE, inverse_chase},
		{LIGHT_EFFECT_STRIPES, stripes},
		{LIGHT_EFFECT_SPLIT, split_color},
		{LIGHT_EFFECT_PENDULUM, pendulum},
		{LIGHT_EFFECT_SAW, saw},
		{LIGHT_EFFECT_BREATHING_WAVE, breathing_wave},

		// rainbow
		{LIGHT_EFFECT_RAINBOW, rainbow},
		{LIGHT_EFFECT_RAINBOW_CYCLE, rainbow_cycle},
		{LIGHT_EFFECT_RAINBOW_WAVE, rainbow_wave},
		{LIGHT_EFFECT_RAINBOW_GLITTER, rainbow_glitter},
		{LIGHT_EFFECT_RAINBOW_CHASE, rainbow_chase},
		{LIGHT_EFFECT_RAINBOW_COMET, rainbow_comet},
		{LIGHT_EFFECT_RAINBOW_SCANNER, rainbow_scanner},
		{LIGHT_EFFECT_RAINBOW_TWINKLE, rainbow_twinkle},
		{LIGHT_EFFECT_CONFETTI, confetti},
		{LIGHT_EFFECT_RAINBOW_WIPE, rainbow_wipe},
		{LIGHT_EFFECT_RAINBOW_BREATHE, rainbow_breathe},
		{LIGHT_EFFECT_RAINBOW_JUGGLE, rainbow_juggle},
		{LIGHT_EFFECT_RAINBOW_BOUNCE, rainbow_bounce},
		{LIGHT_EFFECT_RAINBOW_RIPPLE, rainbow_ripple},
		{LIGHT_EFFECT_RAINBOW_NOISE, rainbow_noise},
		{LIGHT_EFFECT_RAINBOW_RUNNING, rainbow_running},
		{LIGHT_EFFECT_RAINBOW_SPLIT, rainbow_split},
		{LIGHT_EFFECT_RAINBOW_DISSOLVE, rainbow_dissolve},
		{LIGHT_EFFECT_RAINBOW_STRIPES, rainbow_stripes},
		{LIGHT_EFFECT_RAINBOW_STROBE, rainbow_strobe},
		{LIGHT_EFFECT_PRIDE, pride},
		{LIGHT_EFFECT_PLASMA, plasma},
		{LIGHT_EFFECT_COLOR_WAVES, color_waves},
		{LIGHT_EFFECT_BPM, bpm},
		{LIGHT_EFFECT_DISCO, disco},

		// nature
		{LIGHT_EFFECT_FIRE, [](Frame& f) { fire(f, heat_p, false); }},
		{LIGHT_EFFECT_FIRE_MIRROR, [](Frame& f) { fire(f, heat_p, true); }},
		{LIGHT_EFFECT_BLUE_FIRE, [](Frame& f) { fire(f, blue_fire_p, false); }},
		{LIGHT_EFFECT_TOXIC_FIRE, [](Frame& f) { fire(f, toxic_fire_p, false); }},
		{LIGHT_EFFECT_CANDLE, candle},
		{LIGHT_EFFECT_EMBERS, embers},
		{LIGHT_EFFECT_LAVA_LAMP, [](Frame& f) { palette_noise(f, lava_p, 18, 12); }},
		{LIGHT_EFFECT_OCEAN, ocean},
		{LIGHT_EFFECT_AURORA, aurora},
		{LIGHT_EFFECT_FOREST, [](Frame& f) { palette_noise(f, forest_p, 30, 8); }},
		{LIGHT_EFFECT_CLOUDS, [](Frame& f) { palette_noise(f, cloud_p, 20, 10); }},
		{LIGHT_EFFECT_SUNSET, [](Frame& f) { palette_flow(f, sunset_p, 20000, 160); }},
		{LIGHT_EFFECT_STORM, storm},
		{LIGHT_EFFECT_RAIN, rain},
		{LIGHT_EFFECT_SNOW, snow},
		{LIGHT_EFFECT_STARS, stars},
		{LIGHT_EFFECT_METEOR_SHOWER, meteor_shower},
		{LIGHT_EFFECT_FIREWORKS, fireworks},
		{LIGHT_EFFECT_MATRIX, matrix},
		{LIGHT_EFFECT_BUBBLES, bubbles},
		{LIGHT_EFFECT_HEAT_WAVE, [](Frame& f) { palette_noise(f, heat_p, 25, 4); }},
		{LIGHT_EFFECT_FIREFLIES, fireflies},

		// themes
		{LIGHT_EFFECT_POLICE, police},
		{LIGHT_EFFECT_CHRISTMAS, christmas},
		{LIGHT_EFFECT_CANDY_CANE, candy_cane},
		{LIGHT_EFFECT_HALLOWEEN, halloween},
		{LIGHT_EFFECT_FAIRY_LIGHTS, fairy_lights},

		// palettes
		{LIGHT_EFFECT_PARTY_FLOW, [](Frame& f) { palette_flow(f, party_p, 6000, 256); }},
		{LIGHT_EFFECT_PARTY_NOISE, [](Frame& f) { palette_noise(f, party_p, 25, 6); }},
		{LIGHT_EFFECT_OCEAN_FLOW, [](Frame& f) { palette_flow(f, ocean_p, 8000, 256); }},
		{LIGHT_EFFECT_LAVA_FLOW, [](Frame& f) { palette_flow(f, lava_p, 8000, 256); }},
		{LIGHT_EFFECT_FOREST_FLOW, [](Frame& f) { palette_flow(f, forest_p, 9000, 256); }},
		{LIGHT_EFFECT_ICE_FLOW, [](Frame& f) { palette_flow(f, ice_p, 8000, 256); }},
		{LIGHT_EFFECT_ICE_NOISE, [](Frame& f) { palette_noise(f, ice_p, 25, 8); }},
		{LIGHT_EFFECT_PASTEL_FLOW, [](Frame& f) { palette_flow(f, pastel_p, 8000, 256); }},
		{LIGHT_EFFECT_PASTEL_NOISE, [](Frame& f) { palette_noise(f, pastel_p, 25, 8); }},
		{LIGHT_EFFECT_CYBER_FLOW, [](Frame& f) { palette_flow(f, cyber_p, 6000, 256); }},
		{LIGHT_EFFECT_CYBER_NOISE, [](Frame& f) { palette_noise(f, cyber_p, 25, 6); }},
		{LIGHT_EFFECT_AUTUMN_FLOW, [](Frame& f) { palette_flow(f, autumn_p, 9000, 256); }},
		{LIGHT_EFFECT_AUTUMN_NOISE, [](Frame& f) { palette_noise(f, autumn_p, 25, 8); }},
		{LIGHT_EFFECT_SUNSET_NOISE, [](Frame& f) { palette_noise(f, sunset_p, 22, 9); }},
	};

	/** @brief How many effects the list holds. */
	const uint8_t total = sizeof(list) / sizeof(list[0]);

	static_assert(sizeof(list) / sizeof(list[0]) <= 255, "a mode is a uint8_t");

}
