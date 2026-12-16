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

		/**
		 * @brief How bright a soft hump of light is at a distance from its middle: full in
		 *        the middle, falling smoothly to dark at its edge.
		 * @param d The distance from the hump's middle, in 1/256 LED, either way.
		 * @param half How far its edge is from its middle, in 1/256 LED.
		 * @return The level, 0-255.
		 */
		uint8_t soft_hump(int32_t d, int32_t half) {
			d = abs(d);
			if (half <= 0 || d >= half) {
				return 0;
			}
			return ease8InOutCubic(255 - d * 255 / half);
		}

		/**
		 * @brief How much of an LED lies within a lit stretch of the strip, with soft ends.
		 *
		 * A stretch that runs past the end of the strip comes back in at its start.
		 * @param f The frame: its LED count.
		 * @param i The LED.
		 * @param from Where the stretch starts, in 1/256 LED, from 0 up to the strip's length.
		 * @param length How long it is, in 1/256 LED, at most the strip's length.
		 * @return The share of the LED that is lit, 0-255.
		 */
		uint8_t lit_between(const Frame& f, uint16_t i, uint32_t from, uint32_t length) {
			const uint32_t span = (uint32_t)f.count * 256;
			const uint32_t to = from + length;
			uint16_t lit = 0;
			for (uint32_t q = (uint32_t)i * 256; q < to; q += span) {
				lit += below(q, to) - below(q, from);
			}
			return std::min<uint16_t>(lit, 255);
		}

		/**
		 * @brief A position that runs from one end of the strip to the other and back once a
		 *        cycle, at an even speed.
		 * @param f The frame: its effect time and LED count.
		 * @param period The cycle's length, in ms of effect time.
		 * @return The position, in 1/256 LED, from the first LED to the last.
		 */
		uint32_t back_and_forth(const Frame& f, uint32_t period) {
			const uint16_t p = phase16(f.t, period);
			return (uint64_t)(p < 32768 ? p : 65535 - p) * (f.count - 1) * 256 / 32767;
		}

		/**
		 * @brief The brightness of a double heartbeat, the second beat softer, at a time in
		 *        its 1.1 s cycle: as heartbeat() beats.
		 * @param t The time, in ms; only its place in the cycle counts.
		 * @return The level, 0-255.
		 */
		uint8_t heartbeat_envelope(uint32_t t) {
			t %= 1100;
			const auto beat = [](uint32_t since, uint32_t length) -> uint8_t {
				return since < length ? 255 - since * 255 / length : 0;
			};

			uint8_t level = beat(t, 280);
			if (t >= 230) {
				level = std::max<uint8_t>(level, scale8(beat(t - 230, 420), 200));
			}
			return scale8(level, level);
		}

		/**
		 * @brief SOS in Morse code, one character per 150 ms unit, '1' for light: three
		 *        dots, three dashes and three dots, with the standard gaps and a 7-unit pause.
		 */
		const char sos_pattern[] = "1010100011101110111000101010000000";

		/**
		 * @brief The strip's color blinking twice, 120 ms on and 120 ms off, then dark for the
		 *        rest of each 1.6 s.
		 * @param f The frame to draw.
		 */
		void double_blink(Frame& f) {
			const uint32_t t = f.t % 1600;
			const bool on = t < 120 || (t >= 240 && t < 360);
			fill_solid(f.leds, f.count, on ? f.color : CRGB(CRGB::Black));
		}

		/**
		 * @brief The strip's color in three short flashes, 50 ms on and 50 ms off, then dark
		 *        for the rest of each 1.5 s.
		 * @param f The frame to draw.
		 */
		void triple_flash(Frame& f) {
			const uint32_t t = f.t % 1500;
			const bool on = t < 300 && t % 100 < 50;
			fill_solid(f.leds, f.count, on ? f.color : CRGB(CRGB::Black));
		}

		/**
		 * @brief A lighthouse lamp: a wide, soft beam of the strip's color going round the
		 *        strip once every 4 s, coming back in at its start, over a dim glow of it.
		 *
		 * The beam is a quarter of the strip wide, at least 4 LEDs.
		 * @param f The frame to draw.
		 */
		void lighthouse(Frame& f) {
			const int32_t span = (int32_t)f.count * 256;
			const int32_t center = sweep(f, 4000);
			const int32_t half = std::max<int32_t>(512, span / 8);
			const CRGB glow = scaled(f.color, 20);

			for (uint16_t i = 0; i < f.count; i++) {
				int32_t d = abs((int32_t)i * 256 + 128 - center);
				d = std::min(d, span - d);
				f.leds[i] = glow + scaled(f.color, soft_hump(d, half));
			}
		}

		/** @brief The state of radar(). */
		struct Radar {
			/** @brief The LED the sweep reached by the previous frame. */
			uint16_t head;
		};

		/**
		 * @brief A radar screen: a sweep of the strip's color runs from the start of the strip
		 *        to its end every 2.5 s with a long fading tail. About one LED in 13 that it
		 *        passes lights up as a paler blip, which fades over 3 s.
		 *
		 * The frame's scratch bytes hold each LED's blip.
		 * @param f The frame to draw.
		 */
		void radar(Frame& f) {
			auto& s = f.state<Radar>();
			uint8_t* blip = f.bytes;
			const uint32_t pos = sweep(f, 2500);
			const uint16_t head = std::min<uint32_t>(pos >> 8, f.count - 1);

			const uint8_t decay = step8(f, 3000);
			for (uint16_t i = 0; i < f.count; i++) {
				blip[i] = qsub8(blip[i], decay);
			}
			while (s.head != head) {
				s.head = (s.head + 1) % f.count;
				if (random8() < 20) {
					blip[s.head] = 255;
				}
			}

			fade(f, 10);
			dot(f, pos, f.color, true);
			const CRGB pale = blend(f.color, CRGB(CRGB::White), 90);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] |= scaled(pale, scale8(blip[i], blip[i]));
			}
		}

		/** @brief The state of stacking(). */
		struct Stacking {
			/** @brief Where the falling block's lower end is, in LEDs. */
			float pos;

			/** @brief How many LEDs the stack holds. */
			uint16_t height;

			/** @brief How long the full stack has been fading out, in ms of effect time. */
			uint16_t timer;

			/** @brief Whether a block is falling. */
			bool falling;
		};

		/**
		 * @brief Blocks of the strip's color, a sixteenth of the strip long, fall from its end
		 *        at 1.5 strip lengths a second and stack up at its start. Once the strip is
		 *        full, it fades out over 1 s and the stacking starts again.
		 * @param f The frame to draw.
		 */
		void stacking(Frame& f) {
			auto& s = f.state<Stacking>();
			const uint16_t block = std::max<uint16_t>(1, f.count / 16);

			if (s.height >= f.count) {
				s.timer += f.dt;
				const uint8_t level = 255 - std::min<uint32_t>(255, s.timer * 255 / 1000);
				fill_solid(f.leds, f.count, scaled(f.color, level));
				if (s.timer >= 1000) {
					s.height = 0;
					s.timer = 0;
					s.falling = false;
				}
				return;
			}

			if (!s.falling) {
				s.falling = true;
				s.pos = f.count;
			}
			s.pos -= f.count * 1.5f * f.dt / 1000;
			if (s.pos <= s.height) {
				s.height = std::min<uint16_t>(f.count, s.height + block);
				s.falling = false;
			}

			fill_solid(f.leds, f.count, CRGB::Black);
			fill_solid(f.leds, s.height, f.color);
			if (s.falling) {
				for (uint16_t k = 0; k < block; k++) {
					dot(f, (s.pos + k) * 256, f.color);
				}
			}
		}

		/**
		 * @brief A curtain of the strip's color closing in from both ends to meet in the middle
		 *        over 2.5 s, then opening back out over 2.5 s.
		 * @param f The frame to draw.
		 */
		void curtain(Frame& f) {
			const uint16_t p = phase16(f.t, 5000);
			const uint32_t edge = (uint32_t)(p < 32768 ? p : 65535 - p) * (f.count + 1) * 128 / 32768;
			for (uint16_t i = 0; i < f.count; i++) {
				const uint16_t from_end = std::min<uint16_t>(i, f.count - 1 - i);
				f.leds[i] = scaled(f.color, below((uint32_t)from_end * 256, edge));
			}
		}

		/**
		 * @brief Two dots of the strip's color run from the ends of the strip to meet in the
		 *        middle in 1.2 s, where a flash spreads a quarter of the strip each way and
		 *        fades within 0.6 s; every 1.8 s.
		 * @param f The frame to draw.
		 */
		void converge(Frame& f) {
			const uint32_t t = f.t % 1800;
			const int32_t last = ((int32_t)f.count - 1) * 256;
			const int32_t middle = last / 2;

			fade(f, 40);
			if (t < 1200) {
				const int32_t run = (int64_t)middle * t / 1200;
				dot(f, run, f.color);
				dot(f, last - run, f.color);
				return;
			}

			const uint32_t age = t - 1200;
			const uint8_t level = 255 - age * 255 / 600;
			const int32_t half = 256 + (int32_t)f.count * 64 * (int32_t)age / 600;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] |= scaled(f.color, scale8(soft_hump((int32_t)i * 256 - middle, half), level));
			}
		}

		/**
		 * @brief A flash of the strip's color in the middle of the strip, fading within 0.4 s,
		 *        sends two dots out to its ends in 1.2 s; every 1.6 s.
		 *
		 * The flash is an eighth of the strip wide each way, at least 2 LEDs.
		 * @param f The frame to draw.
		 */
		void diverge(Frame& f) {
			const uint32_t t = f.t % 1600;
			const int32_t middle = ((int32_t)f.count - 1) * 128;

			fade(f, 40);
			if (t < 1200) {
				const int32_t run = (int64_t)middle * t / 1200;
				dot(f, middle - run, f.color);
				dot(f, middle + run, f.color);
			}
			if (t < 400) {
				const uint8_t level = 255 - t * 255 / 400;
				const int32_t half = std::max<int32_t>(512, (int32_t)f.count * 32);
				for (uint16_t i = 0; i < f.count; i++) {
					f.leds[i] |= scaled(f.color, scale8(soft_hump((int32_t)i * 256 - middle, half), level));
				}
			}
		}

		/**
		 * @brief A bar of the strip's color, a fifth of the strip long, bouncing from end to
		 *        end and back at an even speed every 4 s, with soft ends.
		 * @param f The frame to draw.
		 */
		void bouncing_bar(Frame& f) {
			const uint32_t length = std::max<uint32_t>(256, (uint32_t)f.count * 256 / 5);
			const uint32_t room = (uint32_t)f.count * 256 - length;
			const uint16_t p = phase16(f.t, 4000);
			const uint32_t start = (uint64_t)(p < 32768 ? p : 65535 - p) * room / 32767;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, lit_between(f, i, start, length));
			}
		}

		/**
		 * @brief An inchworm of the strip's color, a tenth of the strip long, at least 2 LEDs,
		 *        creeping along the strip and coming back in at its start: every 1.2 s it
		 *        stretches its front forward by its length, then pulls its back up after it.
		 * @param f The frame to draw.
		 */
		void inchworm(Frame& f) {
			const uint32_t span = (uint32_t)f.count * 256;
			const uint32_t body = std::max<uint32_t>(512, span / 10);
			const uint32_t u = f.t % 1200;
			uint32_t back = (uint64_t)(f.t / 1200) * body % span;
			uint32_t length;

			if (u < 600) {
				length = body + body * ease8InOutCubic(u * 255 / 600) / 255;
			} else {
				const uint32_t moved = body * ease8InOutCubic((u - 600) * 255 / 600) / 255;
				back = (back + moved) % span;
				length = 2 * body - moved;
			}

			length = std::min(length, span);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, lit_between(f, i, back, length));
			}
		}

		/**
		 * @brief A loading spinner: three short segments of the strip's color, evenly spaced,
		 *        going round the strip once every 3 s, coming back in at its start.
		 *
		 * Each is a twelfth of the strip long, at least 1 LED.
		 * @param f The frame to draw.
		 */
		void spinner(Frame& f) {
			const uint32_t span = (uint32_t)f.count * 256;
			const uint32_t length = std::max<uint32_t>(256, span / 12);
			const uint32_t start = sweep(f, 3000);
			for (uint16_t i = 0; i < f.count; i++) {
				uint8_t lit = 0;
				for (uint8_t k = 0; k < 3; k++) {
					lit = qadd8(lit, lit_between(f, i, (start + k * span / 3) % span, length));
				}
				f.leds[i] = scaled(f.color, lit);
			}
		}

		/**
		 * @brief A progress bar: a dimmed bar of the strip's color fills the strip in ten steps
		 *        over 6 s, a soft glow pulsing at its front twice a second. Once full it
		 *        flashes and fades out within 0.5 s, stays dark for 0.5 s and starts again.
		 * @param f The frame to draw.
		 */
		void progress(Frame& f) {
			const uint32_t t = f.t % 7000;

			if (t >= 6000) {
				const uint32_t u = t - 6000;
				fill_solid(f.leds, f.count, scaled(f.color, u < 500 ? 255 - u * 255 / 500 : 0));
				return;
			}

			const uint32_t step = t / 600;
			const uint32_t glide = std::min<uint32_t>(255, (t % 600) * 255 / 200);
			const uint32_t edge = (step * 256 + glide) * f.count / 10;
			const uint8_t pulse = sin8(phase8(f.t, 500));
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t bar = scale8(below((uint32_t)i * 256, edge), 150);
				const uint8_t glow = scale8(soft_hump((int32_t)i * 256 + 128 - (int32_t)edge, 768), pulse);
				f.leds[i] = scaled(f.color, qadd8(bar, glow));
			}
		}

		/**
		 * @brief A countdown: the strip full of its color goes out LED by LED from its end at
		 *        an even pace over 10 s, then flashes 5 times in 1 s and starts again full.
		 * @param f The frame to draw.
		 */
		void countdown(Frame& f) {
			const uint32_t t = f.t % 11000;

			if (t >= 10000) {
				fill_solid(f.leds, f.count, (t - 10000) % 200 < 100 ? f.color : CRGB(CRGB::Black));
				return;
			}

			const uint32_t lit = f.count - (uint64_t)f.count * t / 10000;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = i < lit ? f.color : CRGB(CRGB::Black);
			}
		}

		/**
		 * @brief A heartbeat in the strip's color, beating as heartbeat() does, that starts in
		 *        the middle of the strip and travels out to both ends in 0.7 s, on a dim glow.
		 * @param f The frame to draw.
		 */
		void heartbeat_wave(Frame& f) {
			const uint32_t half = std::max<uint16_t>(1, f.count / 2);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint32_t away = abs((int32_t)i * 2 + 1 - f.count) / 2;
				const uint32_t delay = away * 700 / half;
				f.leds[i] = scaled(f.color, qadd8(12, heartbeat_envelope(f.t + 1100 - delay)));
			}
		}

		/**
		 * @brief Ping pong: a ball of the strip's color going from end to end and back at an
		 *        even speed every 2 s, between two dim paddles at the ends, each a tenth of the
		 *        strip long. The paddle the ball hits flashes and dims again within 0.3 s.
		 * @param f The frame to draw.
		 */
		void ping_pong(Frame& f) {
			const auto flash = [](uint32_t since) -> uint8_t {
				return qadd8(16, since < 300 ? 255 - since * 255 / 300 : 0);
			};
			const uint16_t paddle = std::max<uint16_t>(1, f.count / 10);
			const uint8_t start = flash(f.t % 2000);
			const uint8_t end = flash((f.t + 1000) % 2000);

			fill_solid(f.leds, f.count, CRGB::Black);
			for (uint16_t k = 0; k < paddle; k++) {
				const uint8_t away = 255 - k * 200 / paddle;
				f.leds[k] += scaled(f.color, scale8(start, away));
				f.leds[f.count - 1 - k] += scaled(f.color, scale8(end, away));
			}
			dot(f, back_and_forth(f, 2000), f.color);
		}

		/**
		 * @brief A train of 5 dots of the strip's color, 3 LEDs apart, the first brightest,
		 *        running along the strip at 40 LEDs a second and coming back in at its start.
		 * @param f The frame to draw.
		 */
		void train(Frame& f) {
			fill_solid(f.leds, f.count, CRGB::Black);
			const int32_t head = sweep(f, std::max<uint32_t>(1000, f.count * 25));
			for (uint8_t k = 0; k < 5; k++) {
				dot(f, head - k * 3 * 256, scaled(f.color, k == 0 ? 255 : 140), true);
			}
		}

		/**
		 * @brief The strip in 6 segments that light up in the strip's color one at a time, in
		 *        order, for 0.4 s each, fading in and out over 60 ms.
		 * @param f The frame to draw.
		 */
		void sequence(Frame& f) {
			const uint32_t u = f.t % 400;
			const uint8_t current = f.t / 400 % 6;
			uint8_t level = 255;
			if (u < 60) {
				level = u * 255 / 60;
			} else if (u >= 340) {
				level = (400 - u) * 255 / 60;
			}

			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = (uint32_t)i * 6 / f.count == current ? scaled(f.color, level) : CRGB(CRGB::Black);
			}
		}

		/**
		 * @brief Blocks of 3 to 8 LEDs switching on and off in the strip's color at random,
		 *        fading over 150 ms; about half the strip is lit.
		 *
		 * A tenth of the LED count plus 1 blocks switch a second. The frame's scratch bytes
		 * hold each LED's level, then whether it is on.
		 * @param f The frame to draw.
		 */
		void blocks(Frame& f) {
			uint8_t* level = f.bytes;
			uint8_t* on = f.bytes + f.count;

			for (uint16_t n = how_many(f, f.count / 10.0f + 1); n; n--) {
				const uint16_t length = std::min<uint16_t>(random8(3, 9), f.count);
				const uint16_t start = random16(f.count - length + 1);
				const uint8_t lit = random8() < 128;
				for (uint16_t k = 0; k < length; k++) {
					on[start + k] = lit;
				}
			}

			const uint8_t step = step8(f, 150);
			for (uint16_t i = 0; i < f.count; i++) {
				level[i] = on[i] ? qadd8(level[i], step) : qsub8(level[i], step);
				f.leds[i] = scaled(f.color, level[i]);
			}
		}

		/**
		 * @brief Both ends of the strip glow brightest in its color, fading toward the middle.
		 *        Every 5 s the glow breathes in and out, reaching from a third of the way to
		 *        the middle to nearly all of it.
		 * @param f The frame to draw.
		 */
		void edge_glow(Frame& f) {
			const uint8_t breath = cubicwave8(phase8(f.t, 5000));
			const uint32_t reach = (uint32_t)f.count * 128 * (90 + scale8(breath, 130)) / 255 + 256;
			const uint8_t peak = 120 + scale8(breath, 135);

			for (uint16_t i = 0; i < f.count; i++) {
				const uint32_t from_end = (uint32_t)std::min<uint16_t>(i, f.count - 1 - i) * 256;
				const uint8_t lit = from_end >= reach ? 0 : 255 - from_end * 255 / reach;
				f.leds[i] = scaled(f.color, scale8(scale8(lit, lit), peak));
			}
		}

		/**
		 * @brief The middle of the strip glows in its color, fading toward the ends. Every 6 s
		 *        the glow swells out to the ends and shrinks back to a fifth of the way.
		 * @param f The frame to draw.
		 */
		void center_glow(Frame& f) {
			const uint8_t swell = cubicwave8(phase8(f.t, 6000));
			const int32_t middle = ((int32_t)f.count - 1) * 128;
			const int32_t reach = (int32_t)f.count * 128 * (50 + scale8(swell, 205)) / 255 + 256;

			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, qadd8(6, soft_hump((int32_t)i * 256 - middle, reach)));
			}
		}

		/**
		 * @brief Three soft dots of the strip's color, each about a twelfth of the strip wide,
		 *        wandering slowly along the strip, each its own way.
		 * @param f The frame to draw.
		 */
		void wanderer(Frame& f) {
			const int32_t last = ((int32_t)f.count - 1) * 256;
			const int32_t half = std::max<int32_t>(384, (int32_t)f.count * 256 / 24);
			int32_t pos[3];
			for (uint8_t k = 0; k < 3; k++) {
				pos[k] = (int32_t)stretch(inoise8(k * 7919 + 1000, f.t / 30)) * last / 255;
			}

			for (uint16_t i = 0; i < f.count; i++) {
				uint8_t lit = 0;
				for (uint8_t k = 0; k < 3; k++) {
					lit = qadd8(lit, soft_hump((int32_t)i * 256 - pos[k], half));
				}
				f.leds[i] = scaled(f.color, lit);
			}
		}

		/**
		 * @brief A standing wave in the strip's color: lobes 8 LEDs long between fixed dark
		 *        nodes, each swelling and falling once every 2 s, its neighbors in turn.
		 * @param f The frame to draw.
		 */
		void standing_wave(Frame& f) {
			const int16_t sway = (int16_t)cos8(phase8(f.t, 2000)) - 128;
			for (uint16_t i = 0; i < f.count; i++) {
				const int16_t shape = (int16_t)sin8(i * 16) - 128;
				const int16_t value = shape * sway / 64;
				const uint8_t lit = value <= 0 ? 0 : value >= 255 ? 255 : value;
				f.leds[i] = scaled(f.color, scale8(lit, lit));
			}
		}

		/**
		 * @brief Sonar: a soft pulse of the strip's color travels from the start of the strip
		 *        to its end in 1.2 s, and a fainter echo comes back in 1.2 s; every 3 s.
		 *
		 * The pulse is an eighth of the strip wide, at least 3 LEDs.
		 * @param f The frame to draw.
		 */
		void sonar(Frame& f) {
			const uint32_t t = f.t % 3000;
			const int32_t last = ((int32_t)f.count - 1) * 256;
			const int32_t half = std::max<int32_t>(384, (int32_t)f.count * 16);

			fade(f, 30);
			int32_t pos;
			uint8_t level;
			if (t < 1200) {
				pos = (int64_t)last * t / 1200;
				level = 255;
			} else if (t < 2400) {
				pos = last - (int64_t)last * (t - 1200) / 1200;
				level = 90;
			} else {
				return;
			}

			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] |= scaled(f.color, scale8(soft_hump((int32_t)i * 256 - pos, half), level));
			}
		}

		/**
		 * @brief A shockwave every 2 s: a flash of the strip's color in the middle of the strip
		 *        spreads out to both ends in 1.2 s as a band that widens and fades within 1.4 s.
		 * @param f The frame to draw.
		 */
		void shockwave(Frame& f) {
			const uint32_t age = f.t % 2000;
			const int32_t middle = ((int32_t)f.count - 1) * 128;
			const int32_t radius = ((int32_t)f.count * 128 + 256) * (int32_t)std::min<uint32_t>(age, 1400) / 1200;
			const int32_t width = 256 + radius / 3;
			const uint8_t level = age < 1400 ? 255 - age * 255 / 1400 : 0;

			for (uint16_t i = 0; i < f.count; i++) {
				const int32_t d = abs((int32_t)i * 256 - middle);
				f.leds[i] = scaled(f.color, scale8(soft_hump(d - radius, width), scale8(level, level)));
			}
		}

		/**
		 * @brief Rain in the strip's color: drops of their own brightness, with short trails,
		 *        running from the end of the strip to its start, 2.5 a second, at 0.6-1 strip
		 *        lengths a second.
		 * @param f The frame to draw.
		 */
		void color_rain(Frame& f) {
			fade(f, 45);
			drops(f, 2.5f, 0.6f, 1.0f, false, [&](uint8_t seed) { return scaled(f.color, 120 + (seed >> 1)); });
		}

		/**
		 * @brief The strip's color blinking SOS in Morse code: three dots, three dashes, three
		 *        dots, 150 ms a unit, then a pause; 5.1 s in all.
		 * @param f The frame to draw.
		 */
		void sos(Frame& f) {
			const uint32_t units = sizeof(sos_pattern) - 1;
			const bool on = sos_pattern[f.t / 150 % units] == '1';
			fill_solid(f.leds, f.count, on ? f.color : CRGB(CRGB::Black));
		}

		/**
		 * @brief The strip's color climbing in four steps, to a quarter, a half, three quarters
		 *        and full brightness, then dark: 0.7 s a step.
		 * @param f The frame to draw.
		 */
		void steps(Frame& f) {
			const uint8_t levels[] = {64, 128, 191, 255, 0};
			fill_solid(f.leds, f.count, scaled(f.color, levels[f.t / 700 % 5]));
		}

		/**
		 * @brief A comet of the strip's color with a long tail, going from end to end and back
		 *        at an even speed every 3 s.
		 * @param f The frame to draw.
		 */
		void comet_bounce(Frame& f) {
			fade(f, 14);
			dot(f, back_and_forth(f, 3000), f.color);
		}

		/**
		 * @brief Two comets of the strip's color with long tails, running along the strip in
		 *        opposite directions every 3 s, crossing each other and coming back in at the
		 *        other end.
		 * @param f The frame to draw.
		 */
		void twin_comets(Frame& f) {
			fade(f, 14);
			const int32_t pos = sweep(f, 3000);
			dot(f, pos, f.color, true);
			dot(f, (int32_t)f.count * 256 - pos, f.color, true);
		}

		/**
		 * @brief A sparkler: a pale dot of the strip's color running along the strip every 4 s,
		 *        coming back in at its start, throwing off whitish sparks of it up to 7 LEDs
		 *        behind it, 40 a second, that fade quickly.
		 * @param f The frame to draw.
		 */
		void sparkler(Frame& f) {
			fade(f, 22);
			const uint32_t head = sweep(f, 4000);
			const uint16_t at = head >> 8;
			const CRGB spark = blend(f.color, CRGB(CRGB::White), 180);

			for (uint16_t n = how_many(f, 40); n; n--) {
				const uint16_t i = (at + f.count * 8 - random8(1, 8)) % f.count;
				f.leds[i] += scaled(spark, random8(80, 255));
			}
			dot(f, head, blend(f.color, CRGB(CRGB::White), 100), true);
		}

		/**
		 * @brief A burning fuse: a flickering, pale spark burns along the strip from its start
		 *        to its end in 5 s, throwing sparks, the strip ahead of it dimly lit in its color
		 *        and dark behind it. At the end the whole strip flashes and fades out within
		 *        0.6 s, then the dim fuse lights again over 0.4 s.
		 * @param f The frame to draw.
		 */
		void fuse(Frame& f) {
			const uint32_t t = f.t % 6000;
			const CRGB dim = scaled(f.color, 40);
			const CRGB pale = blend(f.color, CRGB(CRGB::White), 140);

			if (t >= 5000) {
				const uint32_t u = t - 5000;
				if (u < 600) {
					fill_solid(f.leds, f.count, scaled(pale, 255 - u * 255 / 600));
				} else {
					fill_solid(f.leds, f.count, scaled(dim, (u - 600) * 255 / 400));
				}
				return;
			}

			const uint32_t spark = (uint64_t)f.count * 256 * t / 5000;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(dim, 255 - below((uint32_t)i * 256, spark));
			}

			const CRGB hot = scaled(pale, random8(170, 255));
			for (uint16_t n = how_many(f, 20); n; n--) {
				const int32_t i = (int32_t)(spark >> 8) + random8(5) - 2;
				if (i >= 0 && i < f.count) {
					f.leds[i] += scaled(hot, random8(60, 160));
				}
			}
			dot(f, spark, hot);
		}

		/**
		 * @brief The strip's color charging up from dark to 80% over 3 s, crackling more and
		 *        more as it builds, then a pale 150 ms discharge flash and a fall to dark
		 *        within 0.4 s; every 4 s.
		 * @param f The frame to draw.
		 */
		void charge(Frame& f) {
			const uint32_t t = f.t % 4000;

			if (t < 3000) {
				const int16_t base = t * 200 / 3000;
				const int16_t jitter = t * 90 / 3000;
				for (uint16_t i = 0; i < f.count; i++) {
					const int16_t level = base + ((int16_t)inoise8(i * 60, f.t / 2) - 128) * jitter / 128;
					f.leds[i] = scaled(f.color, level <= 0 ? 0 : level >= 255 ? 255 : level);
				}
			} else if (t < 3150) {
				fill_solid(f.leds, f.count, blend(f.color, CRGB(CRGB::White), 140));
			} else {
				const uint32_t u = t - 3150;
				const uint8_t level = u < 400 ? 255 - u * 255 / 400 : 0;
				fill_solid(f.leds, f.count, scaled(f.color, scale8(level, level)));
			}
		}

		/** @brief The state of glitch(): the glitch under way. */
		struct Glitch {
			/** @brief The time the glitch has left, in ms of effect time. */
			int16_t timer;

			/** @brief The first LED it hits. */
			uint16_t start;

			/** @brief How many LEDs it hits. */
			uint16_t length;

			/** @brief How far a shift moves the LEDs, in LEDs: positive toward the end of the strip. */
			int16_t shift;

			/** @brief What it does: 0 blanks the LEDs, 1 flashes them, 2 shifts them. */
			uint8_t kind;
		};

		/**
		 * @brief The strip's color, steady, broken 1.5 times a second on average by a glitch
		 *        of 30-100 ms: a stretch of the strip blanks, flashes pale or shifts by 2-6 LEDs.
		 *
		 * A stretch is 2 LEDs to a quarter of the strip long.
		 * @param f The frame to draw.
		 */
		void glitch(Frame& f) {
			auto& s = f.state<Glitch>();
			fill_solid(f.leds, f.count, f.color);

			if (s.timer <= 0) {
				if (!chance(f, 1.5f)) {
					return;
				}
				s.kind = random8(3);
				s.length = std::min<uint16_t>(random16(2, f.count / 4 + 3), f.count);
				s.start = random16(f.count - s.length + 1);
				s.shift = random8(2, 7) * (random8() < 128 ? 1 : -1);
				s.timer = random16(30, 100);
			}
			s.timer = s.timer - (int16_t)f.dt;

			const CRGB pale = blend(f.color, CRGB(CRGB::White), 160);
			if (s.kind != 1) {
				for (uint16_t k = 0; k < s.length; k++) {
					f.leds[s.start + k] = CRGB::Black;
				}
			}
			if (s.kind == 0) {
				return;
			}
			for (uint16_t k = 0; k < s.length; k++) {
				const int32_t i = (int32_t)s.start + k + (s.kind == 2 ? s.shift : 0);
				if (i >= 0 && i < f.count) {
					f.leds[i] = pale;
				}
			}
		}

		/** @brief The state of static_noise(). */
		struct StaticNoise {
			/** @brief The 30 ms step the levels were picked for, plus 1: 0 before the first. */
			uint32_t tick;
		};

		/**
		 * @brief TV static in the strip's color: every LED at a random brightness, new ones
		 *        every 30 ms.
		 *
		 * The frame's scratch bytes hold each LED's level.
		 * @param f The frame to draw.
		 */
		void static_noise(Frame& f) {
			auto& s = f.state<StaticNoise>();
			uint8_t* level = f.bytes;
			const uint32_t tick = f.t / 30 + 1;

			if (tick != s.tick) {
				s.tick = tick;
				for (uint16_t i = 0; i < f.count; i++) {
					level[i] = random8();
				}
			}
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, scale8(level[i], level[i]));
			}
		}

		/**
		 * @brief The even and the odd LEDs light in the strip's color in turn, each for 0.5 s,
		 *        crossfading over 150 ms.
		 * @param f The frame to draw.
		 */
		void alternate(Frame& f) {
			const uint32_t u = f.t % 1000;
			uint8_t even = 0;
			if (u < 350) {
				even = 255;
			} else if (u < 500) {
				even = 255 - (u - 350) * 255 / 150;
			} else if (u >= 850) {
				even = (u - 850) * 255 / 150;
			}

			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, i & 1 ? 255 - even : even);
			}
		}

		/**
		 * @brief A railway crossing: the two halves of the strip flash in its color in turn,
		 *        each for 0.5 s, fading in and out over 80 ms like lamps.
		 * @param f The frame to draw.
		 */
		void wig_wag(Frame& f) {
			const auto lamp = [](uint32_t t) -> uint8_t {
				if (t >= 500) {
					return 0;
				}
				if (t < 80) {
					return t * 255 / 80;
				}
				return t > 420 ? (500 - t) * 255 / 80 : 255;
			};
			const uint32_t t = f.t % 1000;
			const uint8_t first = lamp(t);
			const uint8_t second = lamp((t + 500) % 1000);
			const uint16_t half = (f.count + 1) / 2;

			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, i < half ? first : second);
			}
		}

		/**
		 * @brief Marquee lights: blocks of 3 LEDs lit in the strip's color and 3 dark, stepping
		 *        toward the end of the strip one LED at a time, 8 times a second.
		 * @param f The frame to draw.
		 */
		void marquee(Frame& f) {
			const uint8_t step = f.t / 125 % 6;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = (i + 6 - step) % 6 < 3 ? f.color : CRGB(CRGB::Black);
			}
		}

		/** @brief The state of random_fill(). */
		struct RandomFill {
			/** @brief How many LEDs are lit. */
			uint16_t lit;

			/** @brief How long the strip has been full, in ms of effect time. */
			uint16_t timer;
		};

		/**
		 * @brief LEDs light up in the strip's color one by one at random, each fading in over
		 *        200 ms, until the strip is full after 6 s. It stays full for 0.7 s, then all go
		 *        dark at once and the filling starts again.
		 *
		 * The frame's scratch bytes hold each LED's level, then whether it is lit.
		 * @param f The frame to draw.
		 */
		void random_fill(Frame& f) {
			auto& s = f.state<RandomFill>();
			uint8_t* level = f.bytes;
			uint8_t* on = f.bytes + f.count;

			if (s.lit >= f.count) {
				s.timer += f.dt;
				if (s.timer >= 700) {
					for (uint16_t i = 0; i < f.count; i++) {
						level[i] = 0;
						on[i] = 0;
					}
					s.lit = 0;
					s.timer = 0;
				}
			}

			for (uint16_t n = how_many(f, f.count / 6.0f); n && s.lit < f.count; n--) {
				uint16_t i = random16(f.count);
				while (on[i]) {
					i = (i + 1) % f.count;
				}
				on[i] = 1;
				s.lit++;
			}

			const uint8_t step = step8(f, 200);
			for (uint16_t i = 0; i < f.count; i++) {
				if (on[i]) {
					level[i] = qadd8(level[i], step);
				}
				f.leds[i] = scaled(f.color, level[i]);
			}
		}

		/**
		 * @brief The strip's color in a very slow, deep breath every 12 s, from nearly dark to
		 *        full brightness and back.
		 * @param f The frame to draw.
		 */
		void slow_breathe(Frame& f) {
			const uint8_t breath = cubicwave8(phase8(f.t, 12000));
			fill_solid(f.leds, f.count, scaled(f.color, qadd8(3, scale8(scale8(breath, breath), 252))));
		}

		/** @brief The state of neon_sign(). */
		struct NeonSign {
			/** @brief The time left until the next sputter, in ms of effect time. */
			int32_t wait;

			/** @brief How long the sputter has gone on, in ms of effect time. */
			uint16_t age;

			/** @brief Whether the tube is sputtering. */
			bool sputtering;
		};

		/**
		 * @brief A neon tube in the strip's color, steady with a faint hum. Every 4-12 s it
		 *        sputters for 0.9 s: it flickers, drops out for a quarter of a second and buzzes
		 *        back on. It also starts with a sputter, as a tube does.
		 * @param f The frame to draw.
		 */
		void neon_sign(Frame& f) {
			auto& s = f.state<NeonSign>();
			uint8_t level = 245 + (inoise8(f.t * 3) >> 5);

			if (!s.sputtering) {
				s.wait -= (int32_t)f.dt;
				if (s.wait <= 0) {
					s.sputtering = true;
					s.age = 0;
				}
			}

			if (s.sputtering) {
				s.age += f.dt;
				if (s.age < 400) {
					level = inoise8(f.t * 8 + 5000) > 120 ? 255 : 30;
				} else if (s.age < 650) {
					level = 8;
				} else if (s.age < 900) {
					level = inoise8(f.t * 12) > 90 ? 255 : 60;
				} else {
					s.sputtering = false;
					s.wait = random16(4000, 12000);
				}
			}

			fill_solid(f.leds, f.count, scaled(f.color, level));
		}

		/**
		 * @brief The strip's color sloshing from end to end and back every 2.6 s, like liquid
		 *        in a tube tipped one way and then the other: the low end bright and the high
		 *        end dark, with small ripples running along it.
		 * @param f The frame to draw.
		 */
		void slosh(Frame& f) {
			const int16_t tilt = (int16_t)sin8(phase8(f.t, 2600)) - 128;
			const uint8_t ripple = phase8(f.t, 900);
			const uint16_t last = std::max<uint16_t>(1, f.count - 1);

			for (uint16_t i = 0; i < f.count; i++) {
				const int16_t x = (int16_t)((uint32_t)i * 255 / last) - 128;
				const int16_t level = 128 - tilt * x / 48 + ((int16_t)sin8(i * 24 - ripple) - 128) / 8;
				f.leds[i] = scaled(f.color, level <= 6 ? 6 : level >= 255 ? 255 : level);
			}
		}

		/**
		 * @brief A clock's second hand: one LED of the strip's color stepping along the strip
		 *        once a second, coming back in at its start, over a dim marker every 5 LEDs.
		 * @param f The frame to draw.
		 */
		void clock(Frame& f) {
			const uint16_t hand = f.t / 1000 % f.count;
			for (uint16_t i = 0; i < f.count; i++) {
				if (i == hand) {
					f.leds[i] = f.color;
				} else {
					f.leds[i] = i % 5 == 0 ? scaled(f.color, 18) : CRGB(CRGB::Black);
				}
			}
		}

		/**
		 * @brief Dominoes: the strip stands dimly lit in its color, and its LEDs topple one
		 *        after another from its start to its end over 4 s, each flashing pale and
		 *        falling to a faint glow within 0.3 s. After 0.6 s they stand back up over 0.4 s.
		 * @param f The frame to draw.
		 */
		void domino(Frame& f) {
			const uint32_t t = f.t % 5000;
			const CRGB pale = blend(f.color, CRGB(CRGB::White), 100);
			const CRGB fallen = scaled(f.color, 25);

			for (uint16_t i = 0; i < f.count; i++) {
				const uint32_t at = (uint32_t)i * 4000 / f.count;
				if (t >= 4600) {
					f.leds[i] = scaled(f.color, 25 + (t - 4600) * 85 / 400);
				} else if (t < at) {
					f.leds[i] = scaled(f.color, 110);
				} else {
					const uint32_t age = t - at;
					f.leds[i] = age < 300 ? blend(pale, fallen, age * 255 / 300) : fallen;
				}
			}
		}

		/** @brief The state of blackout(). */
		struct Blackout {
			/** @brief How many LEDs have switched off. */
			uint16_t off;

			/** @brief How long since the last LED switched off, in ms of effect time. */
			uint16_t timer;
		};

		/**
		 * @brief A blackout: the strip full of its color, and its LEDs switching off one by one
		 *        at random, each fading over 200 ms, until it is dark after 6 s. After 0.9 s all
		 *        come back on at once.
		 *
		 * The frame's scratch bytes hold how far each LED has faded, then whether it is off.
		 * @param f The frame to draw.
		 */
		void blackout(Frame& f) {
			auto& s = f.state<Blackout>();
			uint8_t* faded = f.bytes;
			uint8_t* out = f.bytes + f.count;

			if (s.off >= f.count) {
				s.timer += f.dt;
				if (s.timer >= 900) {
					for (uint16_t i = 0; i < f.count; i++) {
						faded[i] = 0;
						out[i] = 0;
					}
					s.off = 0;
					s.timer = 0;
				}
			}

			for (uint16_t n = how_many(f, f.count / 6.0f); n && s.off < f.count; n--) {
				uint16_t i = random16(f.count);
				while (out[i]) {
					i = (i + 1) % f.count;
				}
				out[i] = 1;
				s.off++;
			}

			const uint8_t step = step8(f, 200);
			for (uint16_t i = 0; i < f.count; i++) {
				if (out[i]) {
					faded[i] = qadd8(faded[i], step);
				}
				f.leds[i] = scaled(f.color, 255 - faded[i]);
			}
		}

		/** @brief The state of traffic(). */
		struct Traffic {
			/** @brief Where each car is, in LEDs. */
			float pos[6];

			/** @brief How fast each car goes, in LEDs a second. */
			float speed[6];

			/** @brief Whether the cars have been placed. */
			bool started;
		};

		/**
		 * @brief Traffic: up to 6 cars of the strip's color, one for every 8 LEDs, each a
		 *        bright dot with a dim tail light, driving along the strip at 0.12-0.5 strip
		 *        lengths a second and coming back in at its start, faster ones overtaking.
		 *        Each picks a new speed as it comes back in.
		 * @param f The frame to draw.
		 */
		void traffic(Frame& f) {
			auto& s = f.state<Traffic>();
			const uint8_t cars = std::min<uint16_t>(6, f.count / 8 + 1);
			const auto speed = [&]() { return (0.12f + random8() / 255.0f * 0.38f) * f.count; };

			if (!s.started) {
				s.started = true;
				for (uint8_t k = 0; k < 6; k++) {
					s.pos[k] = random16(f.count);
					s.speed[k] = speed();
				}
			}

			fade(f, 90);
			for (uint8_t k = 0; k < cars; k++) {
				s.pos[k] += s.speed[k] * f.dt / 1000;
				if (s.pos[k] >= f.count) {
					s.pos[k] -= f.count;
					s.speed[k] = speed();
				}
				dot(f, s.pos[k] * 256, f.color, true);
				dot(f, (s.pos[k] - 1) * 256, scaled(f.color, 70), true);
			}
		}

		/**
		 * @brief A strobing segment of the strip's color, a twelfth of the strip long, at least
		 *        2 LEDs, flashing 30 ms in every 100 ms as it runs along the strip every 4 s,
		 *        coming back in at its start.
		 * @param f The frame to draw.
		 */
		void flash_chase(Frame& f) {
			const bool on = f.t % 100 < 30;
			const uint32_t span = (uint32_t)f.count * 256;
			const uint32_t length = std::min(std::max<uint32_t>(512, span / 12), span);
			const uint32_t start = sweep(f, 4000);

			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = on ? scaled(f.color, lit_between(f, i, start, length)) : CRGB(CRGB::Black);
			}
		}

		/** @brief The state of puddles(). */
		struct Puddles {
			/** @brief The drops, up to 5 at a time. */
			struct {
				/** @brief The LED it falls on. */
				uint16_t center;

				/** @brief How long it has spread, in ms of effect time. */
				uint16_t age;

				/** @brief Whether it is spreading; a drop that is not is free for a new one. */
				bool on;
			} drop[5];
		};

		/**
		 * @brief Raindrops on a puddle, in the strip's color: spots light up at random, 1.5 a
		 *        second, and spread into a soft glow up to an eighth of the strip wide each way,
		 *        at most 12 LEDs, fading out within 1.8 s.
		 * @param f The frame to draw.
		 */
		void puddles(Frame& f) {
			auto& s = f.state<Puddles>();
			const uint32_t life = 1800;
			const int32_t widest = std::min<int32_t>((int32_t)f.count * 32, 12 * 256);

			fill_solid(f.leds, f.count, CRGB::Black);
			if (chance(f, 1.5f)) {
				for (auto& d : s.drop) {
					if (!d.on) {
						d = {random16(f.count), 0, true};
						break;
					}
				}
			}

			for (auto& d : s.drop) {
				if (!d.on) {
					continue;
				}
				if (d.age >= life) {
					d.on = false;
					continue;
				}

				const int32_t half = 256 + widest * d.age / (int32_t)life;
				const uint8_t level = 255 - d.age * 255 / life;
				const int32_t reach = half / 256 + 1;
				const int32_t from = std::max<int32_t>(0, d.center - reach);
				const int32_t to = std::min<int32_t>(f.count - 1, d.center + reach);
				for (int32_t i = from; i <= to; i++) {
					f.leds[i] += scaled(f.color, scale8(soft_hump((i - d.center) * 256, half), scale8(level, level)));
				}
				d.age = std::min<uint32_t>(life, d.age + f.dt);
			}
		}

		/**
		 * @brief A dot of the strip's color running along the strip every 3 s, coming back in
		 *        at its start, followed by three fainter echoes, each where it was 0.2 s before
		 *        and half as bright as the one ahead.
		 * @param f The frame to draw.
		 */
		void echo(Frame& f) {
			const uint32_t period = 3000;
			fill_solid(f.leds, f.count, CRGB::Black);
			for (uint8_t k = 0; k < 4; k++) {
				const uint32_t t = f.t + period - k * 200;
				const int32_t pos = (uint64_t)phase16(t, period) * f.count * 256 / 65536;
				dot(f, pos, scaled(f.color, 255 >> k), true);
			}
		}

		/**
		 * @brief A spotlight: a wide, soft pool of the strip's color, a third of the strip
		 *        wide, at least 4 LEDs, drifting slowly to and fro along the strip, dim elsewhere.
		 * @param f The frame to draw.
		 */
		void spotlight(Frame& f) {
			const int32_t last = ((int32_t)f.count - 1) * 256;
			const int32_t center = (int32_t)stretch(inoise8(f.t / 20, 4321)) * last / 255;
			const int32_t half = std::max<int32_t>(512, (int32_t)f.count * 256 / 6);

			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, qadd8(14, soft_hump((int32_t)i * 256 - center, half)));
			}
		}

		/**
		 * @brief One LED of the strip's color stepping along the strip, one LED every 80 ms,
		 *        with no trail, coming back in at its start.
		 * @param f The frame to draw.
		 */
		void chase(Frame& f) {
			fill_solid(f.leds, f.count, CRGB::Black);
			f.leds[f.t / 80 % f.count] = f.color;
		}

		/**
		 * @brief Adds a bar of color, a dot per LED of its length, so that it moves smoothly
		 *        and its ends are soft.
		 * @param f The frame to draw into.
		 * @param start Where the bar starts, in 1/256 LED.
		 * @param length How long the bar is, in LEDs.
		 * @param color The bar's color, added to what the LEDs hold.
		 * @param wrap Whether the part past one end of the strip comes back in at the other.
		 */
		void line_of_dots(Frame& f, int32_t start, uint16_t length, CRGB color, bool wrap = false) {
			for (uint16_t j = 0; j < length; j++) {
				dot(f, start + (int32_t)j * 256, color, wrap);
			}
		}

		/**
		 * @brief Red, green or blue, in turn.
		 * @param k Which: 0 red, 1 green, 2 blue, 3 red again and so on.
		 * @return The color.
		 */
		CRGB rgb_primary(uint32_t k) {
			switch (k % 3) {
				case 0: return CRGB(255, 0, 0);
				case 1: return CRGB(0, 255, 0);
				default: return CRGB(0, 0, 255);
			}
		}

		/** @brief The colors of color_jump(), color_fade() and color_flash(), as on a strip's remote: red, orange, yellow, green, cyan, blue and purple. */
		const CRGB remote_colors[7] = {
			CRGB(255, 0, 0),
			CRGB(255, 100, 0),
			CRGB(255, 220, 0),
			CRGB(0, 255, 0),
			CRGB(0, 255, 255),
			CRGB(0, 0, 255),
			CRGB(170, 0, 255),
		};

		/**
		 * @brief FastLED's beat88() on effect time: a sawtooth wave at a given rate.
		 * @param t The effect time, in ms.
		 * @param bpm88 The rate, in beats a minute as Q8.8: 256 is one beat a minute.
		 * @return The place in the beat, 0-65535.
		 */
		uint16_t effect_beat88(uint32_t t, uint16_t bpm88) {
			return (uint64_t)t * bpm88 * 280 >> 16;
		}

		/**
		 * @brief FastLED's beatsin8() on effect time: a sine wave at a given rate, within a range.
		 * @param t The effect time, in ms.
		 * @param bpm The rate, in beats a minute.
		 * @param low The wave's lowest value.
		 * @param high The wave's highest value.
		 * @return The wave's value now.
		 */
		uint8_t effect_beatsin8(uint32_t t, uint8_t bpm, uint8_t low, uint8_t high) {
			return low + scale8(sin8(effect_beat88(t, bpm << 8) >> 8), high - low);
		}

		/**
		 * @brief FastLED's beatsin88() on effect time: a sine wave at a given rate, within a range.
		 * @param t The effect time, in ms.
		 * @param bpm88 The rate, in beats a minute as Q8.8: 256 is one beat a minute.
		 * @param low The wave's lowest value.
		 * @param high The wave's highest value.
		 * @return The wave's value now.
		 */
		uint16_t effect_beatsin88(uint32_t t, uint16_t bpm88, uint16_t low, uint16_t high) {
			return low + scale16(sin16(effect_beat88(t, bpm88)) + 32768, high - low);
		}

		/**
		 * @brief A rainbow fills the strip from its start over 2.5 s, then empties from its
		 *        start over 2.5 s, its colors turning around the wheel every 20 s.
		 * @param f The frame to draw.
		 */
		void rainbow_fill(Frame& f) {
			const uint16_t p = phase16(f.t, 5000);
			const uint32_t edge = (uint64_t)(p & 0x7FFF) * f.count * 256 / 32768;
			const uint8_t shift = phase8(f.t, 20000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t lit = below(i * 256, edge);
				f.leds[i] = CHSV(shift + i * 256 / f.count, 255, p < 32768 ? lit : 255 - lit);
			}
		}

		/**
		 * @brief Three segments, each a tenth of the strip and a third of the strip apart,
		 *        going around the strip every 3 s, off its end and back in at its start, in
		 *        hues a third of the wheel apart that turn every 12 s.
		 * @param f The frame to draw.
		 */
		void rainbow_spinner(Frame& f) {
			fill_solid(f.leds, f.count, CRGB::Black);
			const uint32_t start = sweep(f, 3000);
			const uint16_t length = std::max<uint16_t>(1, f.count / 10);
			const uint8_t hue = phase8(f.t, 12000);
			for (uint8_t k = 0; k < 3; k++) {
				line_of_dots(f, start + (uint32_t)f.count * 256 * k / 3, length, CHSV(hue + k * 85, 255, 255), true);
			}
		}

		/**
		 * @brief A lighthouse lamp: a soft beam a quarter of the strip wide going around the
		 *        strip every 4 s over a faint glow, its hue going around the wheel every 15 s.
		 * @param f The frame to draw.
		 */
		void rainbow_beacon(Frame& f) {
			const int32_t span = (int32_t)f.count * 256;
			const int32_t center = sweep(f, 4000);
			const int32_t half = std::max<int32_t>(span / 8, 256);
			const uint8_t hue = phase8(f.t, 15000);
			for (uint16_t i = 0; i < f.count; i++) {
				int32_t d = abs((int32_t)i * 256 + 128 - center);
				d = std::min(d, span - d);
				const uint8_t closeness = d >= half ? 0 : 255 - d * 255 / half;
				f.leds[i] = CHSV(hue, 255, qadd8(12, scale8(closeness, closeness)));
			}
		}

		/**
		 * @brief Two dots of one color run from the ends of the strip to its middle in 1.6 s,
		 *        with short trails, and meet in a flash of the whole strip that fades over
		 *        0.4 s; each round is a hue 40 of 256 on from the one before.
		 * @param f The frame to draw.
		 */
		void rainbow_converge(Frame& f) {
			const uint32_t t = f.t % 2000;
			const CRGB color = CHSV((f.t / 2000) * 40, 255, 255);
			if (t < 1600) {
				fade(f, 40);
				const uint32_t pos = (uint64_t)t * (f.count - 1) * 128 / 1600;
				dot(f, pos, color);
				dot(f, (f.count - 1) * 256 - pos, color);
			} else {
				const uint8_t level = 255 - (t - 1600) * 255 / 400;
				fill_solid(f.leds, f.count, scaled(color, scale8(level, level)));
			}
		}

		/**
		 * @brief Five dots evenly spaced around the strip, in hues a fifth of the wheel apart,
		 *        running along it by its whole length every 6 s, off its end and back in at its
		 *        start, with short trails, while their hues turn every 10 s.
		 * @param f The frame to draw.
		 */
		void rainbow_train(Frame& f) {
			fade(f, 50);
			const uint32_t pos = sweep(f, 6000);
			const uint8_t hue = phase8(f.t, 10000);
			for (uint8_t k = 0; k < 5; k++) {
				dot(f, pos + (uint32_t)f.count * 256 * k / 5, CHSV(hue + k * 51, 255, 255), true);
			}
		}

		/**
		 * @brief A rainbow along the strip, scrolling by its whole length every 10 s, each LED
		 *        shimmering at random between a dim glow and full brightness.
		 * @param f The frame to draw.
		 */
		void rainbow_shimmer(Frame& f) {
			const uint8_t shift = phase8(f.t, 10000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CHSV(shift + i * 256 / f.count, 255, qadd8(50, scale8(stretch(inoise8(i * 45, f.t / 2)), 205)));
			}
		}

		/**
		 * @brief The whole strip pulsing like pulse(), every 1.5 s, each pulse a hue 40 of 256
		 *        on from the one before.
		 * @param f The frame to draw.
		 */
		void rainbow_pulse(Frame& f) {
			Frame tinted = f;
			tinted.color = CHSV((f.t / 1500) * 40, 255, 255);
			pulse(tinted);
		}

		/**
		 * @brief The whole strip beating like heartbeat(), every 1.1 s, its hue going around
		 *        the wheel every 20 s.
		 * @param f The frame to draw.
		 */
		void rainbow_heartbeat(Frame& f) {
			Frame tinted = f;
			tinted.color = CHSV(phase8(f.t, 20000), 255, 255);
			heartbeat(tinted);
		}

		/**
		 * @brief The whole strip fades in from black and out again every 3 s, each time in a
		 *        hue 40 of 256 on from the one before.
		 * @param f The frame to draw.
		 */
		void rainbow_fade(Frame& f) {
			fill_solid(f.leds, f.count, CHSV((f.t / 3000) * 40, 255, quadwave8(phase8(f.t, 3000))));
		}

		/**
		 * @brief The whole wheel from the middle of the strip out to each end, mirrored,
		 *        flowing outward by the whole wheel every 5 s.
		 * @param f The frame to draw.
		 */
		void rainbow_center(Frame& f) {
			const uint8_t shift = phase8(f.t, 5000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint16_t away = abs((int32_t)i * 2 + 1 - f.count);
				f.leds[i] = CHSV(shift - away * 256 / f.count, 255, 255);
			}
		}

		/**
		 * @brief The whole wheel from each end of the strip in to its middle, mirrored,
		 *        flowing inward by the whole wheel every 5 s.
		 * @param f The frame to draw.
		 */
		void rainbow_inward(Frame& f) {
			const uint8_t shift = phase8(f.t, 5000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint16_t away = abs((int32_t)i * 2 + 1 - f.count);
				f.leds[i] = CHSV(shift + away * 256 / f.count, 255, 255);
			}
		}

		/**
		 * @brief A rainbow scrolling by the whole wheel every 6 s while it stretches and
		 *        squeezes about the middle of the strip, from half a wheel along the strip to
		 *        three wheels and back, every 7 s.
		 * @param f The frame to draw.
		 */
		void rainbow_stretch(Frame& f) {
			const uint8_t shift = phase8(f.t, 6000);
			const int32_t wheels = 128 + (uint32_t)sin8(phase8(f.t, 7000)) * 640 / 255;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CHSV(shift + ((int32_t)i * 2 + 1 - f.count) * wheels / (2 * f.count), 255, 255);
			}
		}

		/**
		 * @brief Two rainbows along the strip, half the wheel apart, one scrolling toward its
		 *        end every 5 s and the other toward its start every 7 s, woven together: each
		 *        shows in turn, crossing over about every 11 LEDs, the crossings drifting along
		 *        the strip every 3 s.
		 * @param f The frame to draw.
		 */
		void rainbow_weave(Frame& f) {
			const uint8_t forward = phase8(f.t, 5000);
			const uint8_t backward = phase8(f.t, 7000);
			const uint8_t cross = phase8(f.t, 3000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t along = i * 256 / f.count;
				const CRGB one = CHSV(along - forward, 255, 255);
				const CRGB other = CHSV(along + backward + 128, 255, 255);
				f.leds[i] = blend(one, other, cubicwave8(i * 12 + cross));
			}
		}

		/**
		 * @brief Ten blocks, each a tenth of the strip, in hues a tenth of the wheel apart,
		 *        stepping toward the end of the strip one LED every 150 ms.
		 * @param f The frame to draw.
		 */
		void rainbow_blocks(Frame& f) {
			const uint16_t length = std::max<uint16_t>(1, f.count / 10);
			const uint32_t period = (uint32_t)length * 10;
			const uint32_t step = (f.t / 150) % period;
			for (uint16_t i = 0; i < f.count; i++) {
				const uint32_t block = (i + period - step) % period / length;
				f.leds[i] = CHSV(block * 256 / 10, 255, 255);
			}
		}

		/**
		 * @brief Marquee lights: 3 LEDs lit and 3 dark, stepping toward the end of the strip
		 *        one LED every 150 ms, in a rainbow along the strip that turns every 10 s.
		 * @param f The frame to draw.
		 */
		void rainbow_marquee(Frame& f) {
			const uint32_t step = (f.t / 150) % 6;
			const uint8_t hue = phase8(f.t, 10000);
			for (uint16_t i = 0; i < f.count; i++) {
				const bool lit = (i + 6 - step) % 6 < 3;
				f.leds[i] = lit ? CRGB(CHSV(hue + i * 256 / f.count, 255, 255)) : CRGB(CRGB::Black);
			}
		}

		/** @brief The state of mood_waves(). */
		struct MoodWaves {
			/** @brief The palette the waves show, blending toward target. */
			CRGBPalette16 shown;

			/** @brief The palette that shown blends toward. */
			CRGBPalette16 target;

			/** @brief The 5 s of effect time that target was picked in. */
			uint32_t pick;

			/** @brief Whether the palettes have been set up. */
			bool started;
		};

		/**
		 * @brief Mood waves, effect 14 of the old firmware: two waves of different lengths,
		 *        swaying back and forth, pick colors from a palette, dark where they run low.
		 *
		 * The waves sway at 6 and 7 beats a minute, and the level below which they are dark
		 * rises and falls at 7. The palette starts as a rainbow; every 5 s it starts blending
		 * toward four new random colors close in hue, about 250 small steps a second.
		 * @param f The frame to draw.
		 */
		void mood_waves(Frame& f) {
			auto& s = f.state<MoodWaves>();
			const uint32_t pick = f.t / 5000;

			if (!s.started) {
				s.started = true;
				s.shown = RainbowColors_p;
				s.target = RainbowColors_p;
				s.pick = pick;
			}
			if (pick != s.pick) {
				s.pick = pick;
				const uint8_t base = random8();
				s.target = CRGBPalette16(
					CHSV(base + random8(32), 192, random8(200, 255)),
					CHSV(base + random8(32), 255, random8(200, 255)),
					CHSV(base + random8(32), 192, random8(200, 255)),
					CHSV(base + random8(32), 255, random8(200, 255)));
			}

			const uint8_t changes = per_frame(f, 4);
			if (changes) {
				nblendPaletteTowardPalette(s.shown, s.target, changes);
			}

			// The old firmware's beatsin8(bpm, -64, 64): a swing of a quarter of the wave either way
			const uint8_t this_phase = effect_beatsin8(f.t, 6, 0, 128) - 64;
			const uint8_t that_phase = effect_beatsin8(f.t, 7, 0, 128) - 64;
			const uint8_t dark = effect_beatsin8(f.t, 7, 0, 96);

			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t index = cubicwave8(i * 23 + this_phase) / 2 + cos8(i * 15 + that_phase) / 2;
				f.leds[i] = ColorFromPalette(s.shown, index, qsub8(index, dark), LINEARBLEND);
			}
		}

		/**
		 * @brief The whole strip in one color, jumping every second to the next of red,
		 *        orange, yellow, green, cyan, blue and purple.
		 * @param f The frame to draw.
		 */
		void color_jump(Frame& f) {
			fill_solid(f.leds, f.count, remote_colors[(f.t / 1000) % 7]);
		}

		/**
		 * @brief The whole strip crossfading through red, orange, yellow, green, cyan, blue and
		 *        purple, 2 s from one to the next.
		 * @param f The frame to draw.
		 */
		void color_fade(Frame& f) {
			const uint32_t k = (f.t / 2000) % 7;
			fill_solid(f.leds, f.count, blend(remote_colors[k], remote_colors[(k + 1) % 7], (f.t % 2000) * 256 / 2000));
		}

		/**
		 * @brief Flashes of the whole strip, 150 ms every 500 ms, each in the next of red,
		 *        orange, yellow, green, cyan, blue and purple.
		 * @param f The frame to draw.
		 */
		void color_flash(Frame& f) {
			fill_solid(f.leds, f.count, f.t % 500 < 150 ? remote_colors[(f.t / 500) % 7] : CRGB(CRGB::Black));
		}

		/**
		 * @brief Red, green and blue dots in turn, evenly spaced, a set of three about every
		 *        24 LEDs, chasing each other along the strip by its whole length every 6 s, off
		 *        its end and back in at its start, with short trails.
		 * @param f The frame to draw.
		 */
		void rgb_chase(Frame& f) {
			fade(f, 50);
			const uint16_t dots = std::max<uint16_t>(1, f.count / 24) * 3;
			const uint32_t pos = sweep(f, 6000);
			for (uint16_t k = 0; k < dots; k++) {
				dot(f, pos + (uint32_t)f.count * 256 * k / dots, rgb_primary(k), true);
			}
		}

		/**
		 * @brief Red, green and blue bands, each a ninth of the strip, with crisp edges,
		 *        scrolling toward the end of the strip by three bands every 3 s.
		 * @param f The frame to draw.
		 */
		void rgb_bands(Frame& f) {
			const uint32_t band = (uint32_t)std::max<uint16_t>(1, f.count / 9) * 256;
			const uint32_t shift = (uint64_t)phase16(f.t, 3000) * band * 3 / 65536;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = rgb_primary(((uint32_t)i * 256 + 128 + band * 3 - shift) / band);
			}
		}

		/**
		 * @brief A kaleidoscope: drifting noise colors, folded back and forth every eighth of
		 *        the strip and mirrored about its middle, so that the pattern is symmetric; the
		 *        colors turn around the wheel every 30 s.
		 * @param f The frame to draw.
		 */
		void kaleidoscope(Frame& f) {
			const uint16_t tile = std::max<uint16_t>(1, f.count / 8);
			const uint8_t hue = phase8(f.t, 30000);
			for (uint16_t i = 0; i < f.count; i++) {
				uint16_t m = std::min<uint16_t>(i, f.count - 1 - i) % (2 * tile);
				if (m >= tile) {
					m = 2 * tile - 1 - m;
				}
				const uint8_t color = stretch(inoise8(m * 40, f.t / 6));
				const uint8_t level = stretch(inoise8(m * 30 + 9000, f.t / 5));
				f.leds[i] = CHSV(hue + color, 255, qadd8(40, scale8(level, 215)));
			}
		}

		/**
		 * @brief A prism: white in the middle of the strip, spreading out into the colors of
		 *        the rainbow, red to violet, toward each end, shimmering.
		 * @param f The frame to draw.
		 */
		void prism(Frame& f) {
			const int32_t reach = std::max<int32_t>(f.count - 1, 1);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t away = abs((int32_t)i * 2 + 1 - f.count) * 255 / reach;
				const uint8_t level = qadd8(120, scale8(stretch(inoise8(i * 40, f.t / 3)), 135));
				f.leds[i] = CHSV(scale8(away, 200), away < 128 ? away * 2 : 255, level);
			}
		}

		/**
		 * @brief A still rainbow along the strip, from red at its start to violet at its end.
		 * @param f The frame to draw.
		 */
		void spectrum(Frame& f) {
			const uint16_t reach = std::max<uint16_t>(f.count - 1, 1);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CHSV(i * 192 / reach, 255, 255);
			}
		}

		/**
		 * @brief Drops of random hues with short trails running from the end of the strip to
		 *        its start, 3 a second, at 0.5-1 strip lengths a second.
		 * @param f The frame to draw.
		 */
		void rainbow_rain(Frame& f) {
			fade(f, 45);
			drops(f, 3.0f, 0.5f, 1.0f, false, [](uint8_t hue) { return CRGB(CHSV(hue, 255, 255)); });
		}

		/** @brief The state of paint_splash(). */
		struct PaintSplash {
			/** @brief The splashes, up to 8 at a time. */
			struct {
				/** @brief The LED it landed on. */
				uint16_t center;

				/** @brief How long since it landed, in ms of effect time. */
				uint16_t age;

				/** @brief How far it spreads to each side, in LEDs. */
				uint8_t size;

				/** @brief Its hue. */
				uint8_t hue;

				/** @brief Whether it shows; a splash that does not is free for a new one. */
				bool on;
			} splash[8];
		};

		/**
		 * @brief Splashes of paint: spots of random colors land at random 1.5 times a second,
		 *        spread to 2-6 LEDs each side within 250 ms and fade over 3 s, adding up where
		 *        they overlap.
		 * @param f The frame to draw.
		 */
		void paint_splash(Frame& f) {
			auto& s = f.state<PaintSplash>();
			const uint16_t spread = 250;
			const uint16_t life = 3250;

			fill_solid(f.leds, f.count, CRGB::Black);

			if (chance(f, 1.5f)) {
				for (auto& p : s.splash) {
					if (!p.on) {
						p = {random16(f.count), 0, random8(2, 7), random8(), true};
						break;
					}
				}
			}

			for (auto& p : s.splash) {
				if (!p.on) {
					continue;
				}
				if (p.age >= life) {
					p.on = false;
					continue;
				}

				const uint32_t radius = (uint32_t)p.size * 256 * std::min(p.age, spread) / spread + 128;
				const uint8_t level = p.age < spread ? 255 : 255 - (uint32_t)(p.age - spread) * 255 / (life - spread);
				const CRGB color = CHSV(p.hue, 230, scale8(level, level));
				const int32_t from = std::max<int32_t>(0, (int32_t)p.center - p.size - 1);
				const int32_t to = std::min<int32_t>(f.count - 1, (int32_t)p.center + p.size + 1);
				for (int32_t i = from; i <= to; i++) {
					const uint32_t d = abs((i - p.center) * 256);
					if (d < radius) {
						f.leds[i] += scaled(color, 255 - d * 255 / radius);
					}
				}
				p.age = std::min<uint32_t>(life, p.age + f.dt);
			}
		}

		/**
		 * @brief Two hues blending into each other along the strip, the blend rolling along it
		 *        every 9 s, while the first drifts around the wheel every 23 s and the second
		 *        keeps 60-190 of 256 away from it, swaying every 31 s.
		 * @param f The frame to draw.
		 */
		void color_drift(Frame& f) {
			const uint8_t first = phase8(f.t, 23000);
			const uint8_t second = first + 60 + scale8(sin8(phase8(f.t, 31000)), 130);
			const uint8_t shift = phase8(f.t, 9000);
			const CRGB one = CHSV(first, 255, 255);
			const CRGB other = CHSV(second, 255, 255);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = blend(one, other, cubicwave8(i * 128 / f.count + shift));
			}
		}

		/**
		 * @brief Two bars, each a quarter of the strip, in hues half the wheel apart, sweeping
		 *        from opposite ends to the other end and back every 4 s; where they overlap
		 *        their colors add up. Their hues turn around the wheel every 20 s.
		 * @param f The frame to draw.
		 */
		void color_mix(Frame& f) {
			const uint16_t length = std::max<uint16_t>(1, f.count / 4);
			const uint32_t room = (uint32_t)(f.count - length) * 256;
			const uint32_t one = f.count > 1 ? (uint64_t)swing(f, 4000) * (f.count - length) / (f.count - 1) : 0;
			const uint32_t other = room - one;
			const uint32_t bar = (uint32_t)length * 256;
			const uint8_t hue = phase8(f.t, 20000);
			const CRGB first = CHSV(hue, 255, 255);
			const CRGB second = CHSV(hue + 128, 255, 255);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint32_t q = (uint32_t)i * 256;
				f.leds[i] = scaled(first, below(q, one + bar) - below(q, one)) + scaled(second, below(q, other + bar) - below(q, other));
			}
		}

		/**
		 * @brief Now and then a random LED glows in a random hue and fades away again over
		 *        3 s, on black.
		 * @param f The frame to draw.
		 */
		void rainbow_fireflies(Frame& f) {
			twinkles(f, 0.06f, 3000, [](uint8_t level, uint8_t hue) { return CRGB(CHSV(hue, 255, scale8(level, level))); });
		}

		/**
		 * @brief Four comets with long tails, in hues a quarter of the wheel apart, each running
		 *        from the start of the strip to its end at its own pace, every 2-4.3 s, while
		 *        their hues turn every 12 s.
		 * @param f The frame to draw.
		 */
		void comet_party(Frame& f) {
			const uint16_t periods[4] = {2000, 2700, 3400, 4300};
			fade(f, 16);
			const uint8_t hue = phase8(f.t, 12000);
			for (uint8_t k = 0; k < 4; k++) {
				dot(f, sweep(f, periods[k]), CHSV(hue + k * 64, 255, 255), true);
			}
		}

		/**
		 * @brief The meteor of meteor(), its color going around the wheel every 6 s.
		 * @param f The frame to draw.
		 */
		void rainbow_meteor(Frame& f) {
			Frame tinted = f;
			tinted.color = CHSV(phase8(f.t, 6000), 255, 255);
			meteor(tinted);
		}

		/**
		 * @brief Eight dots in hues an eighth of the wheel apart, swinging from end to end at
		 *        slightly different rates, with trails: they fall out of step and back in
		 *        every 36 s.
		 * @param f The frame to draw.
		 */
		void rainbow_pendulum(Frame& f) {
			fade(f, 40);
			for (uint8_t k = 0; k < 8; k++) {
				dot(f, swing(f, 36000 / (18 + k)), CHSV(k * 32, 255, 255));
			}
		}

		/**
		 * @brief Moiré: two gratings of soft dots, one every 6.4 LEDs scrolling toward the end
		 *        of the strip and one every 7.1 toward its start, in rainbows half the wheel
		 *        apart; where their dots line up, about every 64 LEDs, they stand out pale, and
		 *        these beats drift along the strip.
		 * @param f The frame to draw.
		 */
		void moire(Frame& f) {
			const uint8_t forward = phase8(f.t, 2000);
			const uint8_t backward = phase8(f.t, 2600);
			const uint8_t hue = phase8(f.t, 15000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t one = sin8(i * 40 - forward);
				const uint8_t other = sin8(i * 36 + backward);
				f.leds[i] = CRGB(CHSV(hue + i * 2, 255, scale8(one, one))) + CRGB(CHSV(hue + 128 + i * 2, 255, scale8(other, other)));
			}
		}

		/**
		 * @brief Psychedelic: fast, high-contrast plasma in saturated colors, from three waves
		 *        13-37 LEDs long rolling at different speeds, the colors turning every 4 s.
		 * @param f The frame to draw.
		 */
		void psychedelic(Frame& f) {
			const uint8_t s1 = phase8(f.t, 1100);
			const uint8_t s2 = phase8(f.t, 1700);
			const uint8_t s3 = phase8(f.t, 2300);
			const uint8_t hue = phase8(f.t, 4000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t a = sin8(i * 20 + s1);
				const uint8_t b = sin8(i * 11 - s2);
				const uint8_t c = sin8(i * 7 + s3);
				f.leds[i] = CHSV(hue + a + b, 255, cubicwave8(b + c));
			}
		}

		/**
		 * @brief Big, slowly drifting blobs of color, about 18 LEDs across, with darkness
		 *        between them, their hues spread over half the wheel and turning around it
		 *        every 40 s.
		 * @param f The frame to draw.
		 */
		void color_blobs(Frame& f) {
			const uint8_t hue = phase8(f.t, 40000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t color = stretch(inoise8(i * 12, f.t / 10)) >> 1;
				const uint8_t level = peaks(stretch(inoise8(i * 14 + 5000, f.t / 8)));
				f.leds[i] = CHSV(hue + color, 255, level);
			}
		}

		/**
		 * @brief Hypnotic rings: rings of light spreading from the middle of the strip toward
		 *        both ends, one every 800 ms, about 11 LEDs apart, each a hue 40 of 256 on from
		 *        the one before.
		 * @param f The frame to draw.
		 */
		void hypnotic(Frame& f) {
			// How far the rings have spread, 256 to a ring: the ring a LED shows and where in it
			const uint32_t spread = f.t / 800 * 256 + f.t % 800 * 256 / 800;
			for (uint16_t i = 0; i < f.count; i++) {
				const uint32_t x = spread - (uint32_t)abs((int32_t)i * 2 + 1 - f.count) * 12;
				f.leds[i] = CHSV((x >> 8) * 40, 255, cubicwave8(x & 0xFF));
			}
		}

		/**
		 * @brief A mirror ball: spots of pale colors, one about every 8 LEDs, drifting along the
		 *        strip by its whole length every 12 s on dark, each glinting brighter and dimmer
		 *        at its own pace.
		 * @param f The frame to draw.
		 */
		void disco_ball(Frame& f) {
			fill_solid(f.leds, f.count, CRGB::Black);
			const uint16_t spots = std::max<uint16_t>(1, f.count / 8);
			const uint32_t pos = sweep(f, 12000);
			const uint8_t glint = phase8(f.t, 1500);
			for (uint16_t k = 0; k < spots; k++) {
				const uint8_t level = qadd8(50, scale8(sin8(glint * (1 + k % 3) + k * 67), 205));
				dot(f, pos + (uint32_t)f.count * 256 * k / spots, CHSV(k * 53, 90, level), true);
			}
		}

		/**
		 * @brief A laser show: three thin beams, red, green and violet, sweeping back and forth
		 *        along the strip every 0.9, 1.3 and 1.7 s, with very short trails.
		 * @param f The frame to draw.
		 */
		void laser_show(Frame& f) {
			fade(f, 90);
			dot(f, swing(f, 900), CRGB(255, 0, 0));
			dot(f, swing(f, 1300, 21845), CRGB(0, 255, 0));
			dot(f, swing(f, 1700, 43690), CRGB(140, 0, 255));
		}

		/** @brief The state of rave(). */
		struct Rave {
			/** @brief The flash the segments were picked for: the effect time in 90 ms steps. */
			uint32_t flash;

			/** @brief Whether the first segments have been picked. */
			bool started;
		};

		/**
		 * @brief A rave: every 90 ms a 30 ms strobe flash lights about a third of the strip's
		 *        6-LED segments, picked at random, each in a random color.
		 *
		 * The frame's scratch bytes hold each segment's hue, then whether it is lit.
		 * @param f The frame to draw.
		 */
		void rave(Frame& f) {
			auto& s = f.state<Rave>();
			uint8_t* hue = f.bytes;
			uint8_t* lit = f.bytes + f.count;
			const uint32_t flash = f.t / 90;

			if (!s.started || flash != s.flash) {
				s.started = true;
				s.flash = flash;
				for (uint16_t k = 0; k < (f.count + 5) / 6; k++) {
					hue[k] = random8();
					lit[k] = random8() < 85;
				}
			}

			const bool on = f.t % 90 < 30;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = on && lit[i / 6] ? CRGB(CHSV(hue[i / 6], 255, 255)) : CRGB(CRGB::Black);
			}
		}

		/**
		 * @brief A club: the whole strip punches to a beat at 128 beats a minute and fades to a
		 *        dim glow within 300 ms, its color changing every 4 beats.
		 * @param f The frame to draw.
		 */
		void club(Frame& f) {
			const uint64_t beats = (uint64_t)f.t * 128;
			const uint32_t beat = beats / 60000;
			const uint32_t since = beats % 60000 / 128;
			const uint8_t punch = since < 300 ? 255 - since * 255 / 300 : 0;
			fill_solid(f.leds, f.count, CHSV((beat / 4) * 72, 255, qadd8(30, scale8(punch, punch))));
		}

		/** @brief The state of vu_meter(). */
		struct VuMeter {
			/** @brief The bar's level, 0-255: 255 fills the strip. */
			uint8_t level;

			/** @brief The peak dot's level, 0-255. */
			uint8_t peak;

			/** @brief How long the peak dot has held still, in ms of effect time. */
			uint16_t held;
		};

		/**
		 * @brief A level meter, as if music played: a bar from the start of the strip, green,
		 *        then yellow from 60% and red from 85% of its length, jumping up to the music's
		 *        level and falling back within 0.6 s, with a peak dot that holds for 0.6 s and
		 *        then falls slowly, the whole strip in 2.5 s.
		 *
		 * The music's level is drifting noise, quick and slow, with a beat at 120 a minute.
		 * @param f The frame to draw.
		 */
		void vu_meter(Frame& f) {
			auto& s = f.state<VuMeter>();
			const uint32_t since = f.t % 500;
			const uint8_t beat = since < 200 ? 255 - since * 255 / 200 : 0;
			const uint8_t loud = scale8(stretch(inoise8(f.t)), 90) + scale8(stretch(inoise8(f.t / 10 + 40000)), 90) + scale8(beat, 75);

			if (loud >= s.level) {
				s.level = loud;
			} else {
				s.level = qsub8(s.level, step8(f, 600));
			}

			if (s.level >= s.peak) {
				s.peak = s.level;
				s.held = 0;
			} else if (s.held < 600) {
				s.held += f.dt;
			} else {
				s.peak = qsub8(s.peak, step8(f, 2500));
			}

			const auto zone = [&](uint16_t i) -> CRGB {
				const uint32_t share = (uint32_t)i * 256 / f.count;
				return share < 154 ? CRGB(0, 255, 0) : share < 218 ? CRGB(255, 200, 0) : CRGB(255, 0, 0);
			};

			const uint32_t edge = (uint32_t)s.level * f.count;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(zone(i), below(i * 256, edge));
			}
			const uint32_t peak = (uint32_t)s.peak * (f.count - 1);
			dot(f, peak, zone(peak >> 8));
		}

		/**
		 * @brief Segments of 4 LEDs, each a hue 48 of 256 on from the one before, with 4 dark
		 *        LEDs between them, chasing toward the end of the strip 8 LEDs every second.
		 * @param f The frame to draw.
		 */
		void color_chase(Frame& f) {
			// Unbounded, so a segment keeps its hue: it wraps with q, every 2^21 segments
			const uint32_t shift = f.t / 1000 * 2048 + f.t % 1000 * 2048 / 1000;
			for (uint16_t i = 0; i < f.count; i++) {
				const uint32_t q = (uint32_t)i * 256 - shift;
				f.leds[i] = CHSV((q + 128) / 2048 * 48, 255, stripe(q % 2048, 2048));
			}
		}

		/**
		 * @brief An inchworm in rainbow colors, an eighth of the strip long, creeping along the
		 *        strip: every 1.2 s its head stretches ahead by half its length, then its tail
		 *        catches up; off the end of the strip it comes back in at the start.
		 * @param f The frame to draw.
		 */
		void rainbow_inchworm(Frame& f) {
			const uint32_t span = (uint32_t)f.count * 256;
			const uint32_t length = std::max<uint32_t>(2, f.count / 8) * 256;
			const uint32_t stride = length / 2;
			const uint32_t step = f.t % 1200;
			const uint32_t base = (uint64_t)(f.t / 1200) * stride % span;
			const uint32_t head = step < 600 ? (uint32_t)ease8InOutCubic(step * 255 / 600) * stride / 255 : stride;
			const uint32_t tail = step < 600 ? 0 : (uint32_t)ease8InOutCubic((step - 600) * 255 / 600) * stride / 255;
			const uint32_t start = (base + tail) % span;
			const uint32_t body = length + head - tail;
			const uint8_t hue = phase8(f.t, 10000);

			for (uint16_t i = 0; i < f.count; i++) {
				// How far the LED starts past the worm's tail, around the strip
				const uint32_t d = ((uint32_t)i * 256 + span - start) % span;
				uint8_t lit = 0;
				if (d < body) {
					lit = body - d >= 256 ? 255 : body - d;
				} else if (d > span - 256) {
					lit = d - (span - 256);
				}
				f.leds[i] = CHSV(hue + (d < body ? d * 256 / body : 0), 255, lit);
			}
		}

		/** @brief The state of bokeh(). */
		struct Bokeh {
			/** @brief The circles, up to 6 at a time. */
			struct {
				/** @brief The LED it is centered on. */
				uint16_t center;

				/** @brief How long it has shown, in ms of effect time. */
				uint16_t age;

				/** @brief How long it shows, in ms of effect time. */
				uint16_t life;

				/** @brief How far it reaches to each side, in LEDs. */
				uint8_t radius;

				/** @brief Its hue. */
				uint8_t hue;

				/** @brief Whether it shows; a circle that does not is free for a new one. */
				bool on;
			} circle[6];
		};

		/**
		 * @brief Bokeh: soft, wide circles of light, as if out of focus, in random colors, each
		 *        fading in and out over 2-4 s at a random spot and reaching 2-10% of the strip
		 *        to each side, adding up where they overlap.
		 *
		 * A circle starts 1.5 times a second on average, while fewer than 6 show.
		 * @param f The frame to draw.
		 */
		void bokeh(Frame& f) {
			auto& s = f.state<Bokeh>();
			fill_solid(f.leds, f.count, CRGB::Black);

			if (chance(f, 1.5f)) {
				for (auto& c : s.circle) {
					if (!c.on) {
						const uint8_t small = std::min<uint16_t>(255, std::max<uint16_t>(1, f.count / 50));
						const uint8_t large = std::min<uint16_t>(255, std::max<uint16_t>(small + 1, f.count / 10));
						c = {random16(f.count), 0, random16(2000, 4000), random8(small, large), random8(), true};
						break;
					}
				}
			}

			for (auto& c : s.circle) {
				if (!c.on) {
					continue;
				}
				if (c.age >= c.life) {
					c.on = false;
					continue;
				}

				const CRGB color = CHSV(c.hue, 190, quadwave8((uint32_t)c.age * 255 / c.life));
				const uint32_t reach = (uint32_t)c.radius * 256;
				const int32_t from = std::max<int32_t>(0, (int32_t)c.center - c.radius);
				const int32_t to = std::min<int32_t>(f.count - 1, (int32_t)c.center + c.radius);
				for (int32_t i = from; i <= to; i++) {
					const uint32_t d = abs((i - c.center) * 256);
					if (d < reach) {
						f.leds[i] += scaled(color, ease8InOutQuad(255 - d * 255 / reach));
					}
				}
				c.age = std::min<uint32_t>(c.life, c.age + f.dt);
			}
		}

		/**
		 * @brief A sparkler: a hot white spark running along the strip by its whole length
		 *        every 4 s, off its end and back in at its start, throwing off sparks in random
		 *        colors up to 5 LEDs behind it, 40 a second, that fade.
		 * @param f The frame to draw.
		 */
		void rainbow_sparkler(Frame& f) {
			fade(f, 25);
			const uint32_t pos = sweep(f, 4000);
			const uint16_t at = pos >> 8;
			for (uint16_t sparks = how_many(f, 40); sparks; sparks--) {
				f.leds[(at + f.count * 8 - random8(6)) % f.count] += CHSV(random8(), 255, random8(120, 255));
			}
			dot(f, pos, CRGB(255, 240, 200), true);
		}

		/** @brief The state of rainbow_stack(). */
		struct RainbowStack {
			/** @brief Where the falling brick's lower end is, in LEDs. */
			float pos;

			/** @brief How fast the brick falls, in LEDs a second. */
			float speed;

			/** @brief How many LEDs the stack holds. */
			uint16_t filled;

			/** @brief How long the full stack has shown, in ms of effect time. */
			uint16_t timer;

			/** @brief Whether a brick is falling. */
			bool falling;
		};

		/**
		 * @brief Bricks of a fortieth of the strip drop from its end, speeding up, and stack up
		 *        at its start, each in the next color of a rainbow that the full stack shows.
		 *        The full stack shows for 1 s and fades out over 1 s, and it starts over.
		 *
		 * The bricks fall at 6 strip lengths per s².
		 * @param f The frame to draw.
		 */
		void rainbow_stack(Frame& f) {
			auto& s = f.state<RainbowStack>();
			const uint16_t brick = std::max<uint16_t>(1, f.count / 40);
			const float gravity = f.count * 6.0f;
			uint8_t level = 255;

			if (s.filled >= f.count) {
				s.timer = std::min<uint32_t>(2000, s.timer + f.dt);
				level = s.timer < 1000 ? 255 : 255 - (s.timer - 1000) * 255 / 1000;
				if (s.timer >= 2000) {
					s.filled = 0;
					s.timer = 0;
				}
			} else if (!s.falling) {
				s.falling = true;
				s.pos = f.count - brick;
				s.speed = 0;
			} else {
				s.speed += gravity * f.dt / 1000;
				s.pos -= s.speed * f.dt / 1000;
				if (s.pos <= s.filled) {
					s.filled = std::min<uint16_t>(f.count, s.filled + brick);
					s.falling = false;
				}
			}

			fill_solid(f.leds, f.count, CRGB::Black);
			for (uint16_t i = 0; i < s.filled; i++) {
				f.leds[i] = CHSV(i * 256 / f.count, 255, level);
			}
			if (s.falling) {
				line_of_dots(f, s.pos * 256, brick, CHSV(s.filled * 256 / f.count, 255, 255));
			}
		}

		/**
		 * @brief A rainbow curtain: the strip fills from both ends toward its middle over 2.5 s,
		 *        then opens back out to the ends over 2.5 s, in a rainbow from each end to the
		 *        middle that turns around the wheel every 15 s.
		 * @param f The frame to draw.
		 */
		void rainbow_curtain(Frame& f) {
			const uint16_t p = phase16(f.t, 5000);
			const uint32_t edge = (uint64_t)(p < 32768 ? p : 65535 - p) * f.count * 128 / 32768;
			const uint8_t hue = phase8(f.t, 15000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint16_t from_end = std::min<uint16_t>(i, f.count - 1 - i);
				f.leds[i] = CHSV(hue + from_end * 512 / f.count, 255, below(from_end * 256, edge));
			}
		}

		/** @brief The state of pride_waves(). */
		struct PrideWaves {
			/** @brief The brightness waves' clock, running at a rate that keeps changing. */
			uint16_t time;

			/** @brief The hue at the end of the strip, in 1/256 of a hue step. */
			uint16_t hue16;
		};

		/**
		 * @brief Pride waves, effect 15 of the old firmware (Mark Kriegsman's Pride2015):
		 *        rolling waves of hue and brightness drawn from the end of the strip, their
		 *        lengths, speed, depth and saturation all changing all the time, each LED gliding
		 *        toward its new color.
		 * @param f The frame to draw.
		 */
		void pride_waves(Frame& f) {
			auto& s = f.state<PrideWaves>();
			const uint8_t saturation = effect_beatsin88(f.t, 87, 220, 250);
			const uint8_t depth = effect_beatsin88(f.t, 341, 96, 224);
			const uint16_t bright_step = effect_beatsin88(f.t, 203, 25 * 256, 40 * 256);
			const uint8_t time_rate = effect_beatsin88(f.t, 340, 23, 60);
			const uint16_t hue_step = effect_beatsin88(f.t, 113, 0, 500);

			uint16_t hue16 = s.hue16;
			s.time += f.dt * time_rate;
			s.hue16 += f.dt * effect_beatsin88(f.t, 400, 5, 9);
			uint16_t theta = s.time;
			const uint8_t glide = per_frame(f, 64);

			for (uint16_t i = 0; i < f.count; i++) {
				hue16 += hue_step;
				theta += bright_step;
				const uint16_t wave = sin16(theta) + 32768;
				const uint16_t squared = (uint32_t)wave * wave / 65536;
				const uint8_t level = (uint32_t)squared * depth / 65536 + (255 - depth);
				nblend(f.leds[f.count - 1 - i], CRGB(CHSV(hue16 >> 8, saturation, level)), glide);
			}
		}

		/**
		 * @brief A ball running from end to end of the strip at a steady speed, one way every
		 *        1.5 s, with a short trail, its hue moving 40 of 256 on at each bounce.
		 * @param f The frame to draw.
		 */
		void rainbow_ping_pong(Frame& f) {
			fade(f, 40);
			const uint16_t p = phase16(f.t, 3000);
			const uint32_t pos = (uint64_t)(p < 32768 ? p : 65535 - p) * (f.count - 1) * 256 / 32768;
			dot(f, pos, CHSV((f.t / 1500) * 40, 255, 255));
		}

		/**
		 * @brief Chromatic: red, green and blue dots running along the strip by its whole length
		 *        every 4 s, a set about every 40 LEDs, almost on top of each other so that they
		 *        mix to a white with colored fringes; every 6 s they split up to 2.5 LEDs apart
		 *        and close again.
		 * @param f The frame to draw.
		 */
		void chromatic(Frame& f) {
			fade(f, 60);
			const uint16_t sets = std::max<uint16_t>(1, f.count / 40);
			const uint32_t pos = sweep(f, 4000);
			const int32_t apart = 64 + (uint32_t)peaks(sin8(phase8(f.t, 6000))) * 576 / 254;
			for (uint16_t k = 0; k < sets; k++) {
				const int32_t at = pos + (uint32_t)f.count * 256 * k / sets;
				dot(f, at - apart, CRGB(255, 0, 0), true);
				dot(f, at, CRGB(0, 255, 0), true);
				dot(f, at + apart, CRGB(0, 0, 255), true);
			}
		}

		/** @brief Sunrise, from night to day: dark deep red, crimson, orange, warm white, bright warm white. */
		DEFINE_GRADIENT_PALETTE(sunrise_gp) {
			0, 20, 0, 0,
			50, 110, 8, 0,
			100, 230, 50, 0,
			150, 255, 120, 20,
			200, 255, 190, 100,
			255, 255, 230, 180,
		};

		/** @brief Nightfall, from evening to night: warm light, amber, deep orange, dark red, a faint red glow. */
		DEFINE_GRADIENT_PALETTE(nightfall_gp) {
			0, 255, 190, 110,
			80, 255, 130, 30,
			150, 200, 60, 0,
			210, 90, 15, 0,
			255, 25, 2, 0,
		};

		/** @brief A log fire's heat, from cold to hot: a dark ember red, deep red, red-orange, orange, pale orange. */
		DEFINE_GRADIENT_PALETTE(fireplace_gp) {
			0, 25, 2, 0,
			90, 130, 15, 0,
			170, 220, 55, 0,
			230, 255, 100, 5,
			255, 255, 140, 30,
		};

		/** @brief A river: deep blue, blue, teal, pale teal and back to deep blue. */
		DEFINE_GRADIENT_PALETTE(river_gp) {
			0, 0, 10, 60,
			80, 0, 50, 140,
			150, 0, 110, 150,
			210, 20, 150, 170,
			255, 0, 10, 60,
		};

		/** @brief A coral reef: coral, yellow, teal, pink coral and back to coral. */
		DEFINE_GRADIENT_PALETTE(coral_reef_gp) {
			0, 255, 70, 50,
			60, 255, 170, 30,
			120, 0, 150, 140,
			180, 255, 100, 120,
			255, 255, 70, 50,
		};

		/** @brief A galaxy: near black, deep blue-violet, purple, dark blue and back to near black. */
		DEFINE_GRADIENT_PALETTE(galaxy_gp) {
			0, 0, 0, 10,
			70, 20, 0, 70,
			130, 70, 0, 110,
			190, 10, 20, 100,
			255, 0, 0, 10,
		};

		/** @brief A nebula: dark violet, violet, pink, blue and back to dark violet. */
		DEFINE_GRADIENT_PALETTE(nebula_gp) {
			0, 15, 0, 40,
			60, 120, 0, 150,
			120, 255, 50, 150,
			180, 40, 40, 210,
			255, 15, 0, 40,
		};

		/** @brief A jungle canopy: near black green, deep green, leaf green, yellow-green and back. */
		DEFINE_GRADIENT_PALETTE(jungle_gp) {
			0, 0, 15, 0,
			80, 0, 50, 5,
			150, 10, 90, 20,
			210, 40, 120, 10,
			255, 0, 15, 0,
		};

		/** @brief Twilight: deep blue, indigo, violet, dark blue and back to deep blue. */
		DEFINE_GRADIENT_PALETTE(twilight_gp) {
			0, 10, 0, 60,
			80, 50, 0, 110,
			140, 110, 20, 120,
			200, 20, 10, 90,
			255, 10, 0, 60,
		};

		/** @brief The sunrise gradient as a palette of 16 colors. */
		const CRGBPalette16 sunrise_p = sunrise_gp;

		/** @brief The nightfall gradient as a palette of 16 colors. */
		const CRGBPalette16 nightfall_p = nightfall_gp;

		/** @brief The log fire gradient as a palette of 16 colors. */
		const CRGBPalette16 fireplace_p = fireplace_gp;

		/** @brief The river gradient as a palette of 16 colors. */
		const CRGBPalette16 river_p = river_gp;

		/** @brief The coral reef gradient as a palette of 16 colors. */
		const CRGBPalette16 coral_reef_p = coral_reef_gp;

		/** @brief The galaxy gradient as a palette of 16 colors. */
		const CRGBPalette16 galaxy_p = galaxy_gp;

		/** @brief The nebula gradient as a palette of 16 colors. */
		const CRGBPalette16 nebula_p = nebula_gp;

		/** @brief The jungle gradient as a palette of 16 colors. */
		const CRGBPalette16 jungle_p = jungle_gp;

		/** @brief The twilight gradient as a palette of 16 colors. */
		const CRGBPalette16 twilight_p = twilight_gp;

		/** @brief The state of falling_flakes(). */
		struct FallingFlakes {
			/** @brief The flakes, up to 10 at a time. */
			struct {
				/** @brief Where it is, in LEDs, before its sway. */
				float pos;

				/** @brief How fast it falls, in LEDs a second. */
				float speed;

				/** @brief Where in its sway it starts, 0-255 being a whole sway. */
				uint8_t phase;

				/** @brief A random value for paint(), 0-255. */
				uint8_t seed;

				/** @brief Whether it is falling; a flake that is not is free for a new one. */
				bool on;
			} flake[10];
		};

		/**
		 * @brief Flakes drifting down from the end of the strip to its start, each at its own
		 *        slow speed and swaying to and fro as it falls.
		 *
		 * Up to 10 fall at a time: a flake starts only while one of them is free. Each sways
		 * once every 1.6 s of effect time.
		 * @tparam Paint A callable: CRGB(uint8_t seed).
		 * @param f The frame to draw.
		 * @param per_second How often a flake starts, on average, in times a second of effect time.
		 * @param slowest The slowest speed, in strip lengths a second.
		 * @param fastest The fastest speed, in strip lengths a second.
		 * @param sway How far a flake sways either way, in LEDs.
		 * @param paint Gives a flake's color from its seed, random 0-255.
		 */
		template<typename Paint>
		void falling_flakes(Frame& f, float per_second, float slowest, float fastest, float sway, Paint paint) {
			auto& s = f.state<FallingFlakes>();

			if (chance(f, per_second)) {
				for (auto& k : s.flake) {
					if (!k.on) {
						k = {f.count - 1 + sway, (slowest + (fastest - slowest) * random8() / 255.0f) * f.count, random8(), random8(), true};
						break;
					}
				}
			}

			for (auto& k : s.flake) {
				if (!k.on) {
					continue;
				}
				k.pos -= k.speed * f.dt / 1000;
				if (k.pos < -sway - 1) {
					k.on = false;
					continue;
				}
				const float aside = sway * sin16(phase16(f.t, 1600) + k.phase * 256) / 32767.0f;
				dot(f, (k.pos + aside) * 256, paint(k.seed));
			}
		}

		/**
		 * @brief A sunrise, played once over 5 minutes of effect time: from a dark deep red
		 *        through crimson and orange to warm white, ending in a bright warm white that
		 *        stays.
		 *
		 * The start of the strip, the horizon, runs a little ahead until full daylight.
		 * @param f The frame to draw.
		 */
		void sunrise(Frame& f) {
			const uint32_t length = 300000;
			const uint8_t progress = std::min<uint32_t>(f.t, length) * 255 / length;
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t lead = scale8(255 - progress, 40) * (f.count - i) / f.count;
				f.leds[i] = ColorFromPalette(sunrise_p, scale8(qadd8(progress, lead), 240));
			}
		}

		/**
		 * @brief Nightfall, played once over 10 minutes of effect time: from a warm light
		 *        down through amber and deep orange to a faint dim red glow that stays.
		 *
		 * The end of the strip, away from the setting sun, runs a little ahead into the dark.
		 * @param f The frame to draw.
		 */
		void nightfall(Frame& f) {
			const uint32_t length = 600000;
			const uint8_t progress = std::min<uint32_t>(f.t, length) * 255 / length;
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t lead = scale8(255 - progress, 40) * (i + 1) / f.count;
				f.leds[i] = ColorFromPalette(nightfall_p, scale8(qadd8(progress, lead), 240));
			}
		}

		/** @brief The state of campfire(). */
		struct Campfire {
			/** @brief fire()'s state: it keeps it at the start of the effect's state. */
			Fire fire;

			/** @brief The sparks, up to 6 at a time. */
			struct {
				/** @brief Where it is, in LEDs. */
				float pos;

				/** @brief How fast it rises, in LEDs a second: negative once it falls back. */
				float speed;

				/** @brief How hot it is, 0-255: it dims and reddens as it cools, and is out at 0. */
				uint8_t heat;
			} spark[6];
		};

		/**
		 * @brief A campfire: low flames, dying away above the first third of the strip, with
		 *        sparks popping up out of them.
		 *
		 * A spark pops 1.5 times a second on average, at 0.25-0.5 strip lengths a second,
		 * slows under 0.3 strip lengths per s² and cools to nothing within 1.2 s.
		 * @param f The frame to draw.
		 */
		void campfire(Frame& f) {
			auto& s = f.state<Campfire>();
			const uint16_t low = f.count / 3;

			fire(f, heat_p, false);
			for (uint16_t i = low; i < f.count; i++) {
				const uint8_t left = 255 - (uint32_t)(i - low) * 255 / (f.count - low);
				f.leds[i].nscale8(scale8(left, left));
			}

			if (chance(f, 1.5f)) {
				for (auto& p : s.spark) {
					if (!p.heat) {
						p = {low * (0.5f + random8(128) / 255.0f), f.count * (0.25f + random8(100) / 400.0f), random8(180, 255)};
						break;
					}
				}
			}

			for (auto& p : s.spark) {
				if (!p.heat) {
					continue;
				}
				p.speed -= f.count * 0.3f * f.dt / 1000;
				p.pos += p.speed * f.dt / 1000;
				p.heat = qsub8(p.heat, step8(f, 1200));
				if (p.pos < 0 || p.pos > f.count) {
					p.heat = 0;
					continue;
				}
				dot(f, p.pos * 256, ColorFromPalette(heat_p, scale8(p.heat, 240), p.heat));
			}
		}

		/**
		 * @brief A fireplace: a deep red-orange glow rolling slowly along the strip, hottest at
		 *        its start, where the logs are, with a gentle flicker.
		 * @param f The frame to draw.
		 */
		void fireplace(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t glow = scale8(stretch(inoise8(i * 16, f.t / 7)), 190);
				const uint8_t flicker = scale8(stretch(inoise8(i * 40 + 5000, f.t / 3)), 65);
				const uint8_t height = 255 - (uint32_t)i * 150 / f.count;
				f.leds[i] = ColorFromPalette(fireplace_p, scale8(scale8(qadd8(glow, flicker), height), 240));
			}
		}

		/** @brief The state of volcano(). */
		struct Volcano {
			/** @brief The blobs of lava, up to 10 at a time. */
			struct {
				/** @brief Where it is, in LEDs. */
				float pos;

				/** @brief How fast it flies, in LEDs a second: positive while it rises. */
				float speed;

				/** @brief Whether it is flying; a blob that is not is free for a new one. */
				bool on;
			} blob[10];

			/** @brief The crater's glow after an eruption, 0-255, fading over 1.5 s. */
			uint8_t crater;
		};

		/**
		 * @brief A volcano: a dark red glow, rippling slowly, and about every 3 s an eruption
		 *        that throws 6-9 blobs of lava up from the start of the strip, leaving trails.
		 *
		 * The blobs reach 30-89% of the strip, falling back under 1.5 strip lengths per s²,
		 * yellow-orange while they rise and red as they fall. The crater flares orange.
		 * @param f The frame to draw.
		 */
		void volcano(Frame& f) {
			auto& s = f.state<Volcano>();
			const float gravity = f.count * 1.5f;
			const float dt = f.dt / 1000.0f;
			const uint16_t crater = f.count / 10 + 1;

			fade(f, 35);

			if (chance(f, 0.33f)) {
				uint8_t n = random8(6, 10);
				for (auto& b : s.blob) {
					if (!b.on && n) {
						b = {0, sqrtf(2 * gravity * f.count * (0.3f + random8(60) / 100.0f)), true};
						n--;
					}
				}
				s.crater = 255;
			}
			s.crater = qsub8(s.crater, step8(f, 1500));

			for (auto& b : s.blob) {
				if (!b.on) {
					continue;
				}
				b.speed -= gravity * dt;
				b.pos += b.speed * dt;
				if (b.pos < 0) {
					b.on = false;
					continue;
				}
				dot(f, b.pos * 256, ColorFromPalette(heat_p, b.speed > 0 ? 200 : 140));
			}

			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t glow = 30 + scale8(stretch(inoise8(i * 20, f.t / 10)), 50);
				CRGB base(glow, glow / 16, 0);
				if (i < crater) {
					base += scaled(CRGB(255, 90, 0), scale8(s.crater, 255 - i * 255 / crater));
				}
				f.leds[i] |= base;
			}
		}

		/**
		 * @brief A waterfall: white and pale blue streaks falling fast from the end of the strip
		 *        to its start, 7 a second at 1.2-2 strip lengths a second, over a dim sheet of
		 *        streaming water, with mist glowing where it lands, in the first sixth of the
		 *        strip.
		 * @param f The frame to draw.
		 */
		void waterfall(Frame& f) {
			const uint16_t pool = f.count / 6 + 1;

			fade(f, 60);
			drops(f, 7.0f, 1.2f, 2.0f, false, [](uint8_t seed) { return blend(CRGB(110, 170, 255), CRGB(230, 240, 255), seed); });

			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t sheet = scale8(stretch(inoise8(i * 40 + phase16(f.t, 20000), 7000)), 70);
				CRGB water = scaled(CRGB(90, 150, 255), sheet);
				if (i < pool) {
					const uint8_t mist = qadd8(70, scale8(stretch(inoise8(i * 60, f.t / 4)), 120));
					water += scaled(CRGB(170, 200, 230), scale8(255 - i * 255 / pool, mist));
				}
				f.leds[i] |= water;
			}
		}

		/**
		 * @brief A river: blues and teals flowing steadily toward the end of the strip, about
		 *        8 LEDs a second, with ripples of light drifting faster over them and glinting.
		 * @param f The frame to draw.
		 */
		void river(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t water = stretch(inoise8(i * 22 - phase16(f.t, 360000), f.t / 40));
				const uint8_t ripple = stretch(inoise8(i * 50 - phase16(f.t, 110000) + 30000, f.t / 20));
				CRGB color = ColorFromPalette(river_p, water, 130 + scale8(ripple, 125));
				if (ripple > 200) {
					const uint8_t glint = (ripple - 200) * 2;
					color += CRGB(glint, glint, glint);
				}
				f.leds[i] = color;
			}
		}

		/**
		 * @brief A calm lake: a dark blue and teal shimmer, swelling gently, with now and then
		 *        a warm sun glint that flashes and settles within 0.4 s.
		 *
		 * Each LED glints 0.04 times a second on average. The frame's scratch bytes hold each
		 * LED's glint.
		 * @param f The frame to draw.
		 */
		void lake(Frame& f) {
			uint8_t* glint = f.bytes;
			const uint16_t start = odds(f, 0.04f);
			const uint8_t settle = step8(f, 400);

			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t tint = stretch(inoise8(i * 15, f.t / 12));
				const uint8_t swell = qadd8(150, scale8(stretch(inoise8(i * 30 + 20000, f.t / 8)), 105));
				glint[i] = qsub8(glint[i], settle);
				if (random16() < start) {
					glint[i] = 255;
				}
				f.leds[i] = scaled(blend(CRGB(0, 15, 60), CRGB(0, 60, 70), tint), swell) + scaled(CRGB(255, 240, 200), scale8(glint[i], glint[i]));
			}
		}

		/**
		 * @brief The deep sea: a very dark, slowly stirring blue, with blue-green specks of
		 *        bioluminescence drifting toward the end of the strip, about 3 LEDs a second.
		 * @param f The frame to draw.
		 */
		void deep_sea(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t depth = scale8(stretch(inoise8(i * 12, f.t / 30)), 14);
				CRGB color(0, depth / 3, 6 + depth);
				const uint8_t n = inoise8(i * 70 - phase16(f.t, 300000), f.t / 25);
				if (n > 170) {
					const uint8_t speck = std::min<uint16_t>((n - 170) * 5, 255);
					color += scaled(CRGB(0, 200, 150), scale8(speck, speck));
				}
				f.leds[i] = color;
			}
		}

		/**
		 * @brief Three jellyfish: soft blobs, pink to violet, a twelfth of the strip wide,
		 *        drifting slowly to and fro on dark blue, each pulsing every 2.6-3.4 s with a
		 *        quick squeeze and a slow release.
		 * @param f The frame to draw.
		 */
		void jellyfish(Frame& f) {
			const int32_t width = std::max<int32_t>(2, f.count / 12) * 256;

			fill_solid(f.leds, f.count, CRGB(0, 0, 12));
			for (uint8_t k = 0; k < 3; k++) {
				const int32_t pos = swing(f, 23000 + k * 7000, k * 21845);
				const uint16_t p = phase16(f.t + k * 900, 2600 + k * 400);
				const uint8_t pulse = p < 16384 ? p / 64 : 255 - (uint32_t)(p - 16384) * 255 / 49151;
				const CRGB color = blend(CRGB(255, 60, 160), CRGB(140, 40, 255), k * 100);

				for (uint16_t i = 0; i < f.count; i++) {
					const int32_t d = abs((int32_t)i * 256 - pos);
					if (d < width) {
						const uint8_t body = 255 - d * 255 / width;
						f.leds[i] += scaled(color, scale8(scale8(body, body), qadd8(60, scale8(pulse, 195))));
					}
				}
			}
		}

		/**
		 * @brief A coral reef: drifting blobs of coral, yellow, teal and pink.
		 * @param f The frame to draw.
		 */
		void coral_reef(Frame& f) {
			palette_noise(f, coral_reef_p, 22, 9);
		}

		/**
		 * @brief The tide: water filling the strip from its start, its edge rising from 15% to
		 *        85% of the strip and falling back every 20 s, with churning white foam where
		 *        it meets the dry shore.
		 * @param f The frame to draw.
		 */
		void tide(Frame& f) {
			const uint32_t span = (uint32_t)f.count * 256;
			const uint32_t level = sin16(phase16(f.t, 20000)) + 32768;
			const uint32_t edge = span * 15 / 100 + (uint64_t)level * span * 70 / 100 / 65535;

			for (uint16_t i = 0; i < f.count; i++) {
				const uint32_t q = (uint32_t)i * 256;
				const uint8_t tint = stretch(inoise8(i * 20, f.t / 10));
				CRGB color = scaled(blend(CRGB(0, 30, 100), CRGB(0, 100, 120), tint), below(q, edge));

				const int32_t d = abs((int32_t)q + 128 - (int32_t)edge);
				if (d < 512) {
					const uint8_t foam = scale8(255 - d / 2, qadd8(120, scale8(stretch(inoise8(i * 80, f.t / 2)), 135)));
					color += CRGB(foam, foam, foam);
				}
				f.leds[i] = color;
			}
		}

		/**
		 * @brief Waves rolling in to the shore, at the start of the strip: two along the strip,
		 *        one reaching the shore every 3 s, each with a steep front and a long back, its
		 *        crest breaking into churning white foam in the first quarter of the strip.
		 * @param f The frame to draw.
		 */
		void waves(Frame& f) {
			const uint16_t roll = phase16(f.t, 6000);
			const uint16_t shore = std::max<uint16_t>(1, f.count / 4);

			for (uint16_t i = 0; i < f.count; i++) {
				const uint16_t u = (uint32_t)i * 131072 / f.count + roll;
				const uint8_t crest = u < 8192 ? u / 32 : 255 - (uint32_t)(u - 8192) * 255 / 57343;
				const uint8_t swell = scale8(crest, crest);
				CRGB color = scaled(blend(CRGB(0, 25, 80), CRGB(0, 110, 140), swell), qadd8(50, swell));

				if (i < shore) {
					const uint8_t near_shore = 255 - (uint32_t)i * 255 / shore;
					const uint8_t foam = scale8(scale8(swell, near_shore), qadd8(90, stretch(inoise8(i * 90, f.t / 2))));
					color += CRGB(foam, foam, foam);
				}
				f.leds[i] = color;
			}
		}

		/**
		 * @brief A galaxy: dark purple and blue clouds drifting slowly, with warm and cool white
		 *        stars twinkling over 1.8 s each.
		 * @param f The frame to draw.
		 */
		void galaxy(Frame& f) {
			twinkles(f, 0.12f, 1800, [](uint8_t level, uint8_t seed) {
				return scaled(blend(CRGB(255, 230, 200), CRGB(200, 210, 255), seed), scale8(level, level));
			});
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t index = stretch(inoise8(i * 16, f.t / 15));
				const uint8_t level = qadd8(40, scale8(stretch(inoise8(i * 9 + 30000, f.t / 11)), 140));
				f.leds[i] += ColorFromPalette(galaxy_p, index, level);
			}
		}

		/**
		 * @brief A nebula: clouds of pink, violet and blue gas, drifting toward the start of the
		 *        strip and slowly changing shape and brightness.
		 * @param f The frame to draw.
		 */
		void nebula(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t index = stretch(inoise8(i * 14 + phase16(f.t, 400000), f.t / 14));
				const uint8_t level = qadd8(30, scale8(stretch(inoise8(i * 9 + 40000, f.t / 10)), 225));
				f.leds[i] = ColorFromPalette(nebula_p, index, level);
			}
		}

		/** @brief The state of shooting_star(). */
		struct ShootingStar {
			/** @brief Where its head is, in LEDs. */
			float pos;

			/** @brief How fast it flies, in LEDs a second: negative toward the start of the strip. */
			float speed;

			/** @brief Whether one is flying. */
			bool on;
		};

		/**
		 * @brief A dark sky of faint, slowly twinkling stars, with now and then a bright shooting
		 *        star crossing it either way.
		 *
		 * A shooting star starts 0.25 times a second on average while none is flying, crosses
		 * at 1.2-2.2 strip lengths a second and has a tail a sixth of the strip long, at least
		 * 3 LEDs.
		 * @param f The frame to draw.
		 */
		void shooting_star(Frame& f) {
			auto& s = f.state<ShootingStar>();

			twinkles(f, 0.08f, 3000, [](uint8_t level, uint8_t seed) {
				return scaled(CRGB(200, 210, 255), scale8(level, 40 + (seed >> 2)));
			});

			if (!s.on && chance(f, 0.25f)) {
				const bool up = random8() & 1;
				s = {up ? 0.0f : f.count - 1.0f, f.count * (1.2f + random8(100) / 100.0f) * (up ? 1 : -1), true};
			}
			if (!s.on) {
				return;
			}

			s.pos += s.speed * f.dt / 1000;
			const int32_t tail = std::max<int32_t>(3, f.count / 6);
			if (s.pos < -tail || s.pos > f.count + tail) {
				s.on = false;
				return;
			}
			const int32_t back = s.speed > 0 ? -256 : 256;
			for (int32_t k = 0; k < tail; k++) {
				const uint8_t level = 255 - k * 255 / tail;
				dot(f, s.pos * 256 + k * back, scaled(CRGB(255, 250, 230), scale8(level, level)));
			}
		}

		/**
		 * @brief Moonlight: a dim, cool bluish white, darkened in patches by clouds drifting
		 *        slowly toward the end of the strip, about 6 LEDs a second.
		 * @param f The frame to draw.
		 */
		void moonlight(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t cloud = stretch(inoise8(i * 18 - phase16(f.t, 600000), f.t / 40));
				f.leds[i] = scaled(CRGB(70, 90, 130), 255 - scale8(cloud, 180));
			}
		}

		/**
		 * @brief A night sky: navy blue, with stars twinkling over 2.5 s each, warm and cool
		 *        whites of their own brightness.
		 * @param f The frame to draw.
		 */
		void night_sky(Frame& f) {
			twinkles(f, 0.15f, 2500, [](uint8_t level, uint8_t seed) {
				const CRGB star = blend(CRGB(255, 210, 160), CRGB(170, 190, 255), seed);
				return CRGB(0, 3, 22) + scaled(star, scale8(level, 120 + scale8((uint8_t)(seed * 37), 135)));
			});
		}

		/** @brief The state of thunderstorm(). */
		struct Thunderstorm {
			/** @brief drops()' state, for the rain: it keeps it at the start of the effect's state. */
			Drops rain;

			/** @brief The time left until the next flash, in ms of effect time. */
			int16_t timer;

			/** @brief How many flashes the strike has left. */
			uint8_t flashes;

			/** @brief The brightness of the last flash as it fades, 0-255. */
			uint8_t flash;
		};

		/**
		 * @brief A thunderstorm: blue rain with short trails falling from the end of the strip
		 *        to its start, 5 drops a second, and lightning that flashes the whole strip
		 *        bluish white.
		 *
		 * A strike starts 0.2 times a second on average while none is flashing, with 1-3
		 * flashes 60-300 ms apart, each fading out within 0.15 s.
		 * @param f The frame to draw.
		 */
		void thunderstorm(Frame& f) {
			auto& s = f.state<Thunderstorm>();

			fade(f, 60);
			drops(f, 5.0f, 0.8f, 1.3f, false, [](uint8_t seed) { return blend(CRGB(40, 70, 160), CRGB(90, 120, 200), seed); });

			s.flash = qsub8(s.flash, per_frame(f, 25));
			if (s.flashes == 0) {
				if (chance(f, 0.2f)) {
					s.flashes = random8(1, 4);
					s.timer = 0;
				}
			} else {
				s.timer = s.timer - (int16_t)f.dt;
				if (s.timer <= 0) {
					s.flash = random8(160, 255);
					s.flashes--;
					s.timer = random16(60, 300);
				}
			}

			if (s.flash) {
				const CRGB light = scaled(CRGB(210, 210, 255), s.flash);
				for (uint16_t i = 0; i < f.count; i++) {
					f.leds[i] |= light;
				}
			}
		}

		/**
		 * @brief Drizzle: a soft grey-blue, with drops landing as gentle twinkles over 0.9 s,
		 *        and a few dim drops falling slowly from the end of the strip to its start,
		 *        1.2 a second at 0.3-0.5 strip lengths a second.
		 * @param f The frame to draw.
		 */
		void drizzle(Frame& f) {
			twinkles(f, 0.1f, 900, [](uint8_t level, uint8_t) { return CRGB(18, 24, 36) + scaled(CRGB(110, 140, 190), scale8(level, 150)); });
			drops(f, 1.2f, 0.3f, 0.5f, false, [](uint8_t) { return CRGB(70, 90, 130); });
		}

		/**
		 * @brief A blizzard: white streaks blowing fast toward the end of the strip, 9 a second
		 *        at 1.5-2.6 strip lengths a second, over a cold blue with snow haze racing along.
		 * @param f The frame to draw.
		 */
		void blizzard(Frame& f) {
			fade(f, 50);
			drops(f, 9.0f, 1.5f, 2.6f, true, [](uint8_t seed) { return blend(CRGB(200, 220, 255), CRGB(255, 255, 255), seed); });
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t haze = scale8(stretch(inoise8(i * 30 - phase16(f.t, 30000), f.t / 6)), 60);
				f.leds[i] |= CRGB(haze / 2, haze / 2 + 8, 40 + haze);
			}
		}

		/**
		 * @brief Flurries: snowflakes of their own brightness drifting slowly down from the end
		 *        of the strip to its start, once a second at 0.06-0.12 strip lengths a second,
		 *        swaying by up to 1.5 LEDs either way, on a faint night blue.
		 * @param f The frame to draw.
		 */
		void flurries(Frame& f) {
			fill_solid(f.leds, f.count, CRGB(0, 1, 8));
			falling_flakes(f, 1.0f, 0.06f, 0.12f, 1.5f, [](uint8_t seed) { return scaled(CRGB(220, 235, 255), 150 + (seed * 105 >> 8)); });
		}

		/** @brief The state of icicles(). */
		struct Icicles {
			/** @brief Where the falling drop is, in LEDs. */
			float pos;

			/** @brief How fast the drop falls, in LEDs a second. */
			float speed;

			/** @brief How long the drop has swelled so far, in ms of effect time. */
			uint16_t timer;

			/** @brief How long this drop swells, 1.5-3 s; 0 until it is picked. */
			uint16_t wait;

			/** @brief What the drop does: 0 swells at the tip, 1 falls. */
			uint8_t stage;
		};

		/**
		 * @brief An icicle hanging from the end of the strip, a sixth of it long, glinting
		 *        white-blue: a drop swells at its tip for 1.5-3 s, then falls to the start of the
		 *        strip under 2 strip lengths per s², leaving a short trail.
		 * @param f The frame to draw.
		 */
		void icicles(Frame& f) {
			auto& s = f.state<Icicles>();
			const uint16_t length = std::max<uint16_t>(1, f.count / 6);
			const uint16_t tip = f.count - length;

			fade(f, 50);
			for (uint16_t i = tip; i < f.count; i++) {
				const uint8_t root = 120 + (uint32_t)(i - tip + 1) * 135 / length;
				const uint8_t glint = scale8(stretch(inoise8(i * 60, f.t / 6)), 80);
				f.leds[i] |= scaled(CRGB(150, 200, 255), qadd8(scale8(root, 175), glint));
			}

			if (s.stage == 0) {
				if (!s.wait) {
					s.wait = random16(1500, 3000);
				}
				s.timer += f.dt;
				dot(f, ((int32_t)tip - 1) * 256, scaled(CRGB(200, 230, 255), std::min<uint32_t>(255, (uint32_t)s.timer * 255 / s.wait)));
				if (s.timer >= s.wait) {
					s.stage = 1;
					s.pos = (float)tip - 1;
					s.speed = 0;
				}
				return;
			}

			s.speed += f.count * 2.0f * f.dt / 1000;
			s.pos -= s.speed * f.dt / 1000;
			if (s.pos < 0) {
				s.stage = 0;
				s.timer = 0;
				s.wait = 0;
				return;
			}
			dot(f, s.pos * 256, CRGB(200, 230, 255));
		}

		/**
		 * @brief Frost: ice creeps over the strip from its start in 8 s, its edge glittering,
		 *        stays for 2 s, glittering here and there, then thaws away unevenly in 6 s.
		 *
		 * The ice is pale to icy blue, shifting slowly. Each frozen LED glitters white 0.5
		 * times a second on average.
		 * @param f The frame to draw.
		 */
		void frost(Frame& f) {
			const uint32_t cycle = f.t % 16000;
			const uint32_t span = (uint32_t)f.count * 256;
			const uint32_t edge = cycle < 8000 ? (uint64_t)cycle * span / 8000 : span + 256;
			const uint8_t thaw = cycle < 10000 ? 0 : (cycle - 10000) * 255 / 6000;
			const uint16_t glitter = odds(f, 0.5f);

			for (uint16_t i = 0; i < f.count; i++) {
				const uint32_t q = (uint32_t)i * 256;
				uint8_t frozen = below(q, edge);

				// Each LED starts to thaw at its own point: a fixed noise value for it
				const uint8_t melt_at = scale8(stretch(inoise8(i * 37, 12345)), 190);
				if (thaw > melt_at) {
					frozen = scale8(frozen, 255 - std::min<uint16_t>(255, (thaw - melt_at) * 4));
				}

				CRGB color = scaled(blend(CRGB(30, 80, 160), CRGB(170, 210, 255), stretch(inoise8(i * 50, f.t / 10))), frozen);
				const int32_t d = abs((int32_t)q + 128 - (int32_t)edge);
				if (cycle < 8000 && d < 384) {
					color += scaled(CRGB(220, 240, 255), scale8(255 - d * 255 / 384, random8(128, 255)));
				}
				if (frozen > 128 && random16() < glitter) {
					color = CRGB::White;
				}
				f.leds[i] = color;
			}
		}

		/**
		 * @brief A meadow: greens swaying to and fro every 5 s, with flowers of pastel colors
		 *        blooming and fading over 2.5 s each.
		 * @param f The frame to draw.
		 */
		void meadow(Frame& f) {
			twinkles(f, 0.08f, 2500, [](uint8_t level, uint8_t seed) { return ColorFromPalette(pastel_p, seed, scale8(level, 220)); });

			const int16_t sway = sin16(phase16(f.t, 5000)) / 64;
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t blade = stretch(inoise8(i * 20 + sway, f.t / 15));
				f.leds[i] += scaled(blend(CRGB(10, 60, 0), CRGB(90, 170, 20), blade), 90 + scale8(blade, 120));
			}
		}

		/**
		 * @brief Cherry blossom: pink petals drifting slowly down from the end of the strip to
		 *        its start, 1.2 a second at 0.05-0.1 strip lengths a second, swaying by up to
		 *        2.5 LEDs either way, over soft drifting pink and white.
		 * @param f The frame to draw.
		 */
		void cherry_blossom(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = blend(CRGB(70, 20, 35), CRGB(90, 70, 80), stretch(inoise8(i * 14, f.t / 16)));
			}
			falling_flakes(f, 1.2f, 0.05f, 0.1f, 2.5f, [](uint8_t seed) { return blend(CRGB(255, 90, 150), CRGB(255, 200, 220), seed); });
		}

		/**
		 * @brief Falling leaves: leaves in autumn colors falling from the end of the strip to
		 *        its start, once a second at 0.08-0.16 strip lengths a second, swaying by up to
		 *        3 LEDs either way, on a dark brown.
		 * @param f The frame to draw.
		 */
		void falling_leaves(Frame& f) {
			fill_solid(f.leds, f.count, CRGB(8, 3, 0));
			falling_flakes(f, 1.0f, 0.08f, 0.16f, 3.0f, [](uint8_t seed) { return ColorFromPalette(autumn_p, seed); });
		}

		/**
		 * @brief A jungle: dark greens drifting slowly, with specks of sunlight breaking
		 *        through gaps in the canopy, drifting as the leaves move.
		 * @param f The frame to draw.
		 */
		void jungle(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t leaves = stretch(inoise8(i * 18, f.t / 14));
				CRGB color = ColorFromPalette(jungle_p, leaves, 110 + scale8(stretch(inoise8(i * 11 + 20000, f.t / 9)), 110));
				const uint8_t gap = inoise8(i * 70, f.t / 6);
				if (gap > 185) {
					const uint8_t light = std::min<uint16_t>((gap - 185) * 5, 255);
					color += scaled(CRGB(200, 220, 90), scale8(light, light));
				}
				f.leds[i] = color;
			}
		}

		/**
		 * @brief A desert: sand gold, in slow dunes of lighter and darker, under a fast, fine
		 *        heat-haze shimmer.
		 * @param f The frame to draw.
		 */
		void desert(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t dune = stretch(inoise8(i * 10, f.t / 30));
				const uint8_t haze = scale8(stretch(inoise8(i * 90, f.t)), 50);
				f.leds[i] = scaled(blend(CRGB(180, 100, 20), CRGB(245, 185, 90), dune), 175 + haze);
			}
		}

		/**
		 * @brief Sunshine: a bright warm yellow, with brighter, paler rays where two slow waves
		 *        crest together, drifting across the strip.
		 * @param f The frame to draw.
		 */
		void sunshine(Frame& f) {
			const uint8_t s1 = phase8(f.t, 9000);
			const uint8_t s2 = phase8(f.t, 14000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t ray = scale8(sin8(i * 9 + s1), sin8(i * 5 - s2));
				f.leds[i] = scaled(blend(CRGB(255, 140, 10), CRGB(255, 225, 130), ray), 170 + scale8(ray, 85));
			}
		}

		/** @brief The state of solar_flare(). */
		struct SolarFlare {
			/** @brief The flares, up to 3 at a time. */
			struct {
				/** @brief The LED it bursts from. */
				uint16_t center;

				/** @brief How long it has burned, in ms of effect time. */
				uint16_t age;

				/** @brief Whether it is burning; a flare that is not is free for a new one. */
				bool on;
			} flare[3];
		};

		/**
		 * @brief A solar flare: the sun's surface boiling orange to yellow, with flares bursting
		 *        out at random points 0.6 times a second.
		 *
		 * A flare spreads a sixth of the strip either way, at least 2 LEDs, in 0.3 s, in pale
		 * yellow-white, and fades out by 1.4 s.
		 * @param f The frame to draw.
		 */
		void solar_flare(Frame& f) {
			auto& s = f.state<SolarFlare>();
			const uint16_t life = 1400;
			const int32_t reach = std::max<int32_t>(2, f.count / 6) * 256;

			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t boil = stretch(inoise8(i * 25, f.t / 3));
				f.leds[i] = ColorFromPalette(heat_p, 110 + scale8(boil, 100), 150 + scale8(boil, 105));
			}

			if (chance(f, 0.6f)) {
				for (auto& p : s.flare) {
					if (!p.on) {
						p = {random16(f.count), 0, true};
						break;
					}
				}
			}

			for (auto& p : s.flare) {
				if (!p.on) {
					continue;
				}
				if (p.age >= life) {
					p.on = false;
					continue;
				}

				const int32_t radius = (int32_t)std::min<uint32_t>(p.age, 300) * reach / 300;
				const uint8_t level = 255 - (uint32_t)p.age * 255 / life;
				for (uint16_t i = 0; i < f.count; i++) {
					const int32_t d = abs(((int32_t)i - p.center) * 256);
					if (d <= radius) {
						f.leds[i] += scaled(CRGB(255, 230, 160), scale8(level, 255 - d * 255 / (radius + 1)));
					}
				}
				p.age = std::min<uint32_t>(life, p.age + f.dt);
			}
		}

		/**
		 * @brief Magma: a dark crust with cracks of glowing lava, yellow-orange in the middle,
		 *        that slowly shift and pulse in waves every 2.5 s.
		 *
		 * The cracks are where a slowly changing noise passes its middle value.
		 * @param f The frame to draw.
		 */
		void magma(Frame& f) {
			const uint8_t shift = phase8(f.t, 2500);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t crust = scale8(stretch(inoise8(i * 15, f.t / 25)), 20);
				CRGB color(crust, crust / 5, 0);

				const uint8_t n = inoise8(i * 40, f.t / 12);
				const uint8_t gap = n > 128 ? n - 128 : 128 - n;
				if (gap < 14) {
					const uint8_t pulse = qadd8(120, scale8(sin8(shift + i * 3), 135));
					color += ColorFromPalette(heat_p, 200 - gap * 5, scale8(255 - gap * 18, pulse));
				}
				f.leds[i] = color;
			}
		}

		/**
		 * @brief Plankton: dark water where a wave rolls toward the start of the strip every
		 *        4 s, about 43 LEDs long, lighting the plankton blue to cyan as it passes; their
		 *        glow fades over 1.5 s.
		 *
		 * Some places hold more plankton than others, and glow brighter and greener. The
		 * frame's scratch bytes hold each LED's glow.
		 * @param f The frame to draw.
		 */
		void plankton(Frame& f) {
			uint8_t* glow = f.bytes;
			const uint8_t settle = step8(f, 1500);
			const uint8_t shift = phase8(f.t, 4000);

			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t wave = peaks(sin8(i * 6 + shift));
				const uint8_t density = stretch(inoise8(i * 50, 777));
				glow[i] = std::max<uint8_t>(qsub8(glow[i], settle), scale8(wave, density));
				f.leds[i] = CRGB(0, 0, 8) + scaled(blend(CRGB(0, 120, 255), CRGB(0, 255, 190), density), scale8(glow[i], glow[i]));
			}
		}

		/**
		 * @brief Twilight: a deep blue and violet gradient, half of it along the strip,
		 *        shifting slowly through it every 30 s.
		 * @param f The frame to draw.
		 */
		void twilight(Frame& f) {
			palette_flow(f, twilight_p, 30000, 128);
		}

		/**
		 * @brief A blue sky: pale blue at the start of the strip deepening toward its end, with
		 *        white clouds drifting toward the end, about 8 LEDs a second.
		 * @param f The frame to draw.
		 */
		void blue_sky(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const CRGB sky = blend(CRGB(110, 175, 255), CRGB(20, 90, 255), (uint32_t)i * 255 / f.count);
				const uint8_t n = stretch(inoise8(i * 16 - phase16(f.t, 500000), f.t / 50));
				f.leds[i] = blend(sky, CRGB(235, 240, 255), n > 130 ? (n - 130) * 2 : 0);
			}
		}

		/**
		 * @brief Fog: a dim grey-white, thicker and thinner in patches drifting slowly toward
		 *        the start of the strip, about 7 LEDs a second.
		 * @param f The frame to draw.
		 */
		void fog(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t level = 40 + scale8(stretch(inoise8(i * 10 + phase16(f.t, 900000), f.t / 40)), 110);
				f.leds[i] = scaled(CRGB(190, 200, 215), level);
			}
		}

		/** @brief The state of glowworms(). */
		struct Glowworms {
			/** @brief Whether each LED's seed has been picked: the frame's scratch bytes hold them. */
			bool started;
		};

		/**
		 * @brief A glowworm cave: about one LED in five is a glowworm, blue to blue-green,
		 *        breathing slowly at its own pace, once every 3-5 s, in the dark.
		 * @param f The frame to draw.
		 */
		void glowworms(Frame& f) {
			auto& s = f.state<Glowworms>();
			uint8_t* seed = f.bytes;

			if (!s.started) {
				for (uint16_t i = 0; i < f.count; i++) {
					seed[i] = random8();
				}
				s.started = true;
			}

			for (uint16_t i = 0; i < f.count; i++) {
				if (seed[i] >= 52) {
					f.leds[i] = CRGB(0, 1, 2);
					continue;
				}
				const uint8_t breath = cubicwave8(phase8(f.t, 3000 + seed[i] * 40) + seed[i] * 5);
				f.leds[i] = scaled(blend(CRGB(0, 110, 255), CRGB(0, 255, 170), seed[i] * 5), qadd8(12, scale8(breath, breath)));
			}
		}

		/**
		 * @brief Wind: pale streaks of light blown toward the end of the strip, with trails, in
		 *        gusts that come and go: the stronger the gust, the more streaks and the faster.
		 *
		 * A calm sends one streak a second at 0.3-0.6 strip lengths a second, the strongest
		 * gust 7 a second at 1.5-2.2.
		 * @param f The frame to draw.
		 */
		void wind(Frame& f) {
			const float gust = stretch(inoise8(f.t / 8)) / 255.0f;

			fade(f, 40);
			drops(f, 1.0f + gust * 6, 0.3f + gust * 1.2f, 0.6f + gust * 1.6f, true, [](uint8_t seed) {
				return blend(CRGB(120, 150, 180), CRGB(220, 235, 255), seed);
			});
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] |= CRGB(0, 2, 8);
			}
		}

		/**
		 * @brief A sandstorm: two layers of gold-brown sand racing toward the end of the strip,
		 *        about 90 and 120 LEDs a second, the nearer one finer, faster and paler.
		 * @param f The frame to draw.
		 */
		void sandstorm(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t back = stretch(inoise8(i * 30 - phase16(f.t, 25000), f.t / 8));
				const uint8_t front = stretch(inoise8(i * 60 - phase16(f.t, 9000) + 20000, f.t / 4));
				const CRGB sand = blend(CRGB(110, 60, 15), CRGB(240, 175, 80), front);
				f.leds[i] = scaled(sand, qadd8(50, scale8(qadd8(back >> 1, front >> 1), 205)));
			}
		}

		/**
		 * @brief Underwater: blue and teal water, with the bright, shifting lines of sunlight
		 *        that waves throw on the seabed, where two drifting noise fields cross.
		 * @param f The frame to draw.
		 */
		void underwater(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				CRGB color = blend(CRGB(0, 30, 90), CRGB(0, 90, 110), stretch(inoise8(i * 12, f.t / 20)));
				const uint8_t a = inoise8(i * 40, f.t / 4);
				const uint8_t b = inoise8(i * 55 + 20000, f.t / 5);
				const uint8_t gap = a > b ? a - b : b - a;
				if (gap < 16) {
					color += scaled(CRGB(140, 220, 230), (16 - gap) * 16 - 1);
				}
				f.leds[i] = color;
			}
		}

		/**
		 * @brief A swamp: murky dark greens, with fog drifting slowly over them and now and
		 *        then a firefly glowing yellow-green over 2.5 s.
		 * @param f The frame to draw.
		 */
		void swamp(Frame& f) {
			twinkles(f, 0.03f, 2500, [](uint8_t level, uint8_t) { return scaled(CRGB(170, 255, 20), scale8(level, level)); });
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t murk = stretch(inoise8(i * 14, f.t / 20));
				const uint8_t mist = scale8(stretch(inoise8(i * 9 + phase16(f.t, 700000), f.t / 30)), 45);
				f.leds[i] += CRGB(mist / 2, 12 + scale8(murk, 28) + mist / 2, 2 + mist / 3);
			}
		}

		/**
		 * @brief Tea lights: a small candle three LEDs wide every 8 LEDs, its middle brightest,
		 *        with dark gaps between them, each flickering on its own, deep to pale orange.
		 *
		 * A strip of fewer than 8 LEDs is one candle.
		 * @param f The frame to draw.
		 */
		void tea_lights(Frame& f) {
			const uint16_t spacing = 8;
			for (uint16_t i = 0; i < f.count; i++) {
				const uint16_t candle = i / spacing;
				const uint16_t at = i % spacing;
				const bool whole = f.count < spacing;
				if (!whole && (at < 2 || at > 4)) {
					f.leds[i] = CRGB::Black;
					continue;
				}

				const uint8_t sway = scale8(stretch(inoise8(candle * 3001, f.t / 3)), 150);
				const uint8_t flicker = scale8(stretch(inoise8(candle * 3001 + 1500, f.t)), 60);
				uint8_t level = qadd8(45, qadd8(sway, flicker));
				if (!whole && at != 3) {
					level = scale8(level, 150);
				}
				f.leds[i] = scaled(blend(CRGB(255, 55, 0), CRGB(255, 150, 40), level), level);
			}
		}

		/**
		 * @brief A lantern: a warm glow, half the strip wide, swinging to and fro around the
		 *        middle of the strip every 3 s, flickering a little, over a faint amber.
		 * @param f The frame to draw.
		 */
		void lantern(Frame& f) {
			const int32_t center = (int32_t)(f.count - 1) * 128;
			const int32_t pos = center + (int32_t)sin16(phase16(f.t, 3000)) * std::max<int32_t>(1, f.count / 6) / 128;
			const int32_t radius = std::max<int32_t>(2, f.count / 4) * 256;
			const uint8_t flicker = qadd8(200, scale8(stretch(inoise8(f.t / 2)), 55));

			for (uint16_t i = 0; i < f.count; i++) {
				const int32_t d = abs((int32_t)i * 256 - pos);
				const uint8_t lit = d < radius ? 255 - d * 255 / radius : 0;
				f.leds[i] = CRGB(8, 3, 0) + scaled(CRGB(255, 130, 30), scale8(scale8(lit, lit), flicker));
			}
		}

		/**
		 * @brief A pulsar: a blue-white beam an eighth of the strip wide sweeping around it every
		 *        0.6 s, and each time it turns toward us the whole strip flashes, over a dark blue.
		 * @param f The frame to draw.
		 */
		void pulsar(Frame& f) {
			const int32_t pos = sweep(f, 600);
			const int32_t span = (int32_t)f.count * 256;
			const int32_t width = std::max<int32_t>(2, f.count / 8) * 256;
			const uint32_t since = f.t % 600;
			const uint8_t flash = since < 80 ? 255 - since * 255 / 80 : 0;

			for (uint16_t i = 0; i < f.count; i++) {
				int32_t d = abs((int32_t)i * 256 - pos);
				d = std::min(d, span - d);
				const uint8_t beam = d < width ? 255 - d * 255 / width : 0;
				f.leds[i] = CRGB(0, 0, 10) + scaled(CRGB(180, 200, 255), qadd8(scale8(beam, beam), scale8(flash, 140)));
			}
		}

		/**
		 * @brief A supernova, every 7 s: a star in the middle of the strip swells and brightens
		 *        for 3 s, flickering, then explodes, flashing the strip.
		 *
		 * A shell of light flies out to the ends in 1.2 s, white turning orange then red, and
		 * fades out by 2.5 s. Behind it the remnant glows violet to blue and fades over 4 s.
		 * @param f The frame to draw.
		 */
		void supernova(Frame& f) {
			const uint32_t cycle = f.t % 7000;
			const int32_t middle = std::max<int32_t>(1, (int32_t)f.count * 128);
			const uint8_t flicker = random8(170, 255);

			for (uint16_t i = 0; i < f.count; i++) {
				// The distance from the middle, 0-255 out to the ends
				const uint8_t dist = std::min<int32_t>(255, abs((int32_t)i * 256 + 128 - middle) * 255 / middle);
				CRGB color = CRGB::Black;

				if (cycle < 3000) {
					const uint8_t grow = cycle * 255 / 3000;
					const uint8_t size = 15 + grow / 8;
					if (dist < size) {
						const uint8_t core = 255 - dist * 255 / size;
						color = scaled(CRGB(255, 235, 190), scale8(scale8(core, core), qadd8(30, scale8(grow, flicker))));
					}
				} else {
					const uint32_t e = cycle - 3000;
					const int32_t shell = (int32_t)e * 255 / 1200;
					const int32_t gap = abs((int32_t)dist - shell);
					if (gap < 30) {
						const CRGB tint = e < 1200
							? blend(CRGB(255, 255, 255), CRGB(255, 120, 0), e * 255 / 1200)
							: blend(CRGB(255, 120, 0), CRGB(150, 0, 0), std::min<uint32_t>(255, (e - 1200) * 255 / 1300));
						color += scaled(tint, scale8(255 - gap * 8, 255 - std::min<uint32_t>(255, e * 255 / 2500)));
					}
					if (dist < shell) {
						color += scaled(blend(CRGB(140, 0, 170), CRGB(20, 40, 200), dist), scale8(255 - e * 255 / 4000, 120));
					}
					if (e < 150) {
						const uint8_t flash = 128 - e * 128 / 150;
						color += CRGB(flash, flash, flash);
					}
				}
				f.leds[i] = color;
			}
		}

		/** @brief The state of black_hole(). */
		struct BlackHole {
			/** @brief The specks of light, up to 10 at a time. */
			struct {
				/** @brief Where it is, in LEDs. */
				float pos;

				/** @brief How fast it falls toward the middle, in LEDs a second. */
				float speed;

				/** @brief Whether it is falling; a speck that is not is free for a new one. */
				bool on;
			} speck[10];
		};

		/**
		 * @brief A black hole in the middle of the strip: a dark core, a twentieth of the strip
		 *        either way, at least 1 LED, in a flickering orange ring, and specks of light
		 *        appearing at random points, 3 a second, that fall into it ever faster,
		 *        reddening, with trails, and vanish.
		 * @param f The frame to draw.
		 */
		void black_hole(Frame& f) {
			auto& s = f.state<BlackHole>();
			const float middle = (f.count - 1) / 2.0f;
			const float horizon = std::max(1.0f, f.count / 20.0f);
			const float dt = f.dt / 1000.0f;

			fade(f, 40);

			if (chance(f, 3.0f)) {
				for (auto& b : s.speck) {
					if (!b.on) {
						b = {(float)random16(f.count), 0, true};
						break;
					}
				}
			}

			for (auto& b : s.speck) {
				if (!b.on) {
					continue;
				}
				const float away = b.pos - middle;
				const float dist = fabsf(away);
				b.speed += f.count * (0.4f + 2.0f / (dist + 1)) * dt;
				b.pos += (away > 0 ? -b.speed : b.speed) * dt;
				if (dist <= horizon || (b.pos - middle) * away <= 0) {
					b.on = false;
					continue;
				}
				const uint8_t nearness = 255 - std::min(255.0f, dist * 255 / std::max(middle, 1.0f));
				dot(f, b.pos * 256, blend(CRGB(150, 180, 255), CRGB(255, 90, 10), nearness));
			}

			const int32_t center = (int32_t)(f.count - 1) * 128;
			const int32_t core = std::max<int32_t>(256, (int32_t)f.count * 256 / 20);
			const uint8_t flicker = random8(150, 255);
			for (uint16_t i = 0; i < f.count; i++) {
				const int32_t d = abs((int32_t)i * 256 - center);
				if (d < core) {
					f.leds[i] = CRGB::Black;
				} else if (d < core + 384) {
					f.leds[i] |= scaled(CRGB(255, 110, 20), scale8(255 - (d - core) * 255 / 384, flicker));
				}
			}
		}

		/**
		 * @brief An eclipse, every 12 s: a bright warm strip, and a shadow a third of the strip
		 *        wide crossing it from its start to its end in 8 s, leaving only a dim red glow,
		 *        with a white corona shining at its rim.
		 * @param f The frame to draw.
		 */
		void eclipse(Frame& f) {
			const int32_t span = (int32_t)f.count * 256;
			const int32_t radius = std::max<int32_t>(1, f.count / 6) * 256;
			const uint32_t cycle = f.t % 12000;
			const int32_t center = cycle < 8000
				? -radius - 512 + (int64_t)cycle * (span + 2 * radius + 1024) / 8000
				: span + radius + 1024;

			for (uint16_t i = 0; i < f.count; i++) {
				const int32_t d = abs((int32_t)i * 256 + 128 - center);
				const uint8_t lit = d <= radius - 128 ? 0 : d >= radius + 127 ? 255 : d - (radius - 128);
				CRGB color = blend(CRGB(25, 4, 0), CRGB(255, 170, 60), lit);
				const int32_t rim = abs(d - radius);
				if (rim < 640) {
					const uint8_t corona = 255 - rim * 255 / 640;
					color += scaled(CRGB(255, 245, 220), scale8(corona, corona));
				}
				f.leds[i] = color;
			}
		}

		/** @brief The state of hail(). */
		struct Hail {
			/** @brief The hailstones, up to 8 at a time. */
			struct {
				/** @brief Where it is, in LEDs. */
				float pos;

				/** @brief How fast it flies, in LEDs a second: negative while it falls. */
				float speed;

				/** @brief How often it has bounced. */
				uint8_t bounces;

				/** @brief Whether it is flying; a stone that is not is free for a new one. */
				bool on;
			} stone[8];
		};

		/**
		 * @brief Hail: icy white stones thrown down from the end of the strip, 4 a second at
		 *        1.2-2.2 strip lengths a second, falling faster under 3 strip lengths per s²,
		 *        bouncing off its start twice with a third of their speed, with short trails.
		 *
		 * The start of the strip flashes at each bounce.
		 * @param f The frame to draw.
		 */
		void hail(Frame& f) {
			auto& s = f.state<Hail>();
			const float gravity = f.count * 3.0f;
			const float dt = f.dt / 1000.0f;

			fade(f, 70);

			if (chance(f, 4.0f)) {
				for (auto& h : s.stone) {
					if (!h.on) {
						h = {f.count - 1.0f, -f.count * (1.2f + random8(100) / 100.0f), 0, true};
						break;
					}
				}
			}

			for (auto& h : s.stone) {
				if (!h.on) {
					continue;
				}
				h.speed -= gravity * dt;
				h.pos += h.speed * dt;
				if (h.pos < 0) {
					h.pos = 0;
					h.speed = -h.speed * 0.33f;
					f.leds[0] += CRGB(120, 130, 150);
					if (++h.bounces > 2) {
						h.on = false;
						continue;
					}
				}
				dot(f, h.pos * 256, CRGB(220, 235, 255));
			}
		}

		/**
		 * @brief A torch: a bright yellow-orange flame flickering fast, its tongues racing
		 *        toward the end of the strip.
		 * @param f The frame to draw.
		 */
		void torch(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t flame = stretch(inoise8(i * 30 - phase16(f.t, 6000), f.t));
				const uint8_t flicker = stretch(inoise8(i * 70 + 9000, f.t * 2));
				f.leds[i] = ColorFromPalette(heat_p, 110 + scale8(flame, 110), qadd8(150, scale8(flicker, 105)));
			}
		}

		/** @brief The state of geyser(). */
		struct Geyser {
			/** @brief The drops of spray, all 10 thrown when the jet tops out. */
			struct {
				/** @brief Where it is, in LEDs. */
				float pos;

				/** @brief How fast it flies, in LEDs a second: positive while it rises. */
				float speed;

				/** @brief Whether it is still falling. */
				bool on;
			} drop[10];

			/** @brief Where the head of the jet is, in LEDs. */
			float top;

			/** @brief How fast the jet's head rises, in LEDs a second. */
			float speed;

			/** @brief The time left until the next eruption, in ms of effect time. */
			int32_t wait;

			/** @brief What is happening: 0 resting, 1 the jet rising, 2 the spray falling. */
			uint8_t stage;
		};

		/**
		 * @brief A geyser: steam bubbling at the start of the strip, then a jet of water
		 *        shooting up from it to 60-94% of the strip, slowing under 1.5 strip lengths
		 *        per s², and bursting into 10 drops of spray that fall back, with trails.
		 *
		 * Once the spray is down it rests for 1.5-4 s.
		 * @param f The frame to draw.
		 */
		void geyser(Frame& f) {
			auto& s = f.state<Geyser>();
			const float gravity = f.count * 1.5f;
			const float dt = f.dt / 1000.0f;
			const uint16_t vent = f.count / 12 + 1;

			fade(f, 45);
			for (uint16_t i = 0; i < vent && i < f.count; i++) {
				f.leds[i] |= scaled(CRGB(90, 120, 150), scale8(stretch(inoise8(i * 80, f.t / 3)), 100));
			}

			if (s.stage == 0) {
				s.wait -= (int32_t)f.dt;
				if (s.wait <= 0) {
					s.stage = 1;
					s.top = 0;
					s.speed = sqrtf(2 * gravity * f.count * (0.6f + random8(35) / 100.0f));
				}
				return;
			}

			if (s.stage == 1) {
				s.speed -= gravity * dt;
				s.top += s.speed * dt;
				for (uint16_t i = 0; i < f.count && i <= s.top; i++) {
					f.leds[i] |= blend(CRGB(30, 90, 200), CRGB(220, 240, 255), (uint8_t)(i * 255 / (s.top + 1)));
				}
				if (s.speed <= 0) {
					s.stage = 2;
					for (auto& d : s.drop) {
						d = {s.top * (0.4f + random8(60) / 100.0f), f.count * (random8() - 128) / 400.0f, true};
					}
				}
				return;
			}

			bool falling = false;
			for (auto& d : s.drop) {
				if (!d.on) {
					continue;
				}
				d.speed -= gravity * dt;
				d.pos += d.speed * dt;
				if (d.pos < 0) {
					d.on = false;
					continue;
				}
				falling = true;
				dot(f, d.pos * 256, CRGB(150, 200, 255));
			}
			if (!falling) {
				s.stage = 0;
				s.wait = random16(1500, 4000);
			}
		}

		/** @brief St Patrick's Day: dark green, green, light green, gold and back to dark green. */
		DEFINE_GRADIENT_PALETTE(saint_patrick_gp) {
			0, 0, 70, 10,
			90, 0, 190, 40,
			150, 80, 255, 60,
			200, 255, 180, 20,
			255, 0, 70, 10,
		};

		/** @brief Diwali's accents: magenta, orange, teal, gold and back to magenta. */
		DEFINE_GRADIENT_PALETTE(diwali_gp) {
			0, 255, 0, 120,
			64, 255, 90, 0,
			128, 0, 180, 160,
			192, 255, 190, 0,
			255, 255, 0, 120,
		};

		/** @brief Spring: fresh green, light green, soft pink, pale pink and back to fresh green. */
		DEFINE_GRADIENT_PALETTE(spring_gp) {
			0, 40, 200, 20,
			70, 150, 255, 60,
			130, 255, 120, 170,
			190, 255, 200, 220,
			255, 40, 200, 20,
		};

		/** @brief Summer: warm yellow, golden orange, turquoise, aqua and back to warm yellow. */
		DEFINE_GRADIENT_PALETTE(summer_gp) {
			0, 255, 200, 0,
			70, 255, 140, 0,
			140, 0, 210, 200,
			200, 60, 255, 230,
			255, 255, 200, 0,
		};

		/** @brief Spa: aqua, teal, seafoam, deep teal and back to aqua. */
		DEFINE_GRADIENT_PALETTE(spa_gp) {
			0, 0, 200, 200,
			80, 0, 140, 140,
			150, 90, 255, 200,
			210, 0, 90, 110,
			255, 0, 200, 200,
		};

		/** @brief Tropical: orange, pink, turquoise and back to orange. */
		DEFINE_GRADIENT_PALETTE(tropical_gp) {
			0, 255, 90, 0,
			85, 255, 30, 120,
			170, 0, 200, 180,
			255, 255, 90, 0,
		};

		/** @brief Berries: purple, magenta, deep blue and back to purple. */
		DEFINE_GRADIENT_PALETTE(berry_gp) {
			0, 90, 0, 160,
			85, 220, 0, 140,
			170, 10, 0, 140,
			255, 90, 0, 160,
		};

		/** @brief Mint: mint green, aqua, near white and back to mint green. */
		DEFINE_GRADIENT_PALETTE(mint_gp) {
			0, 60, 255, 150,
			90, 0, 220, 220,
			170, 200, 255, 240,
			255, 60, 255, 150,
		};

		/** @brief Roses: rose, blush, cream and back to rose. */
		DEFINE_GRADIENT_PALETTE(rose_gp) {
			0, 255, 30, 80,
			85, 255, 120, 130,
			170, 255, 210, 170,
			255, 255, 30, 80,
		};

		/** @brief Citrus: lemon, lime, orange and back to lemon. */
		DEFINE_GRADIENT_PALETTE(citrus_gp) {
			0, 255, 230, 0,
			85, 120, 255, 0,
			170, 255, 120, 0,
			255, 255, 230, 0,
		};

		/** @brief A peacock's feathers: teal, blue, green, gold and back to teal. */
		DEFINE_GRADIENT_PALETTE(peacock_gp) {
			0, 0, 160, 140,
			64, 0, 60, 255,
			128, 0, 200, 60,
			192, 255, 180, 0,
			255, 0, 160, 140,
		};

		/** @brief Opal: pastel pink, pale blue, mint, cream, lavender and back to pink. */
		DEFINE_GRADIENT_PALETTE(opal_gp) {
			0, 255, 200, 220,
			50, 200, 230, 255,
			100, 200, 255, 220,
			150, 255, 250, 200,
			200, 220, 200, 255,
			255, 255, 200, 220,
		};

		/** @brief Candy: bubblegum pink, sky blue, lemon and back to bubblegum pink. */
		DEFINE_GRADIENT_PALETTE(candy_gp) {
			0, 255, 80, 170,
			85, 60, 180, 255,
			170, 255, 240, 60,
			255, 255, 80, 170,
		};

		/** @brief Vaporwave: pink, purple, cyan and back to pink. */
		DEFINE_GRADIENT_PALETTE(vapor_gp) {
			0, 255, 40, 160,
			85, 140, 0, 255,
			170, 0, 230, 255,
			255, 255, 40, 160,
		};

		/** @brief Emerald: shades of green, from deep to bright and back to deep. */
		DEFINE_GRADIENT_PALETTE(emerald_gp) {
			0, 0, 60, 10,
			80, 0, 180, 50,
			150, 40, 255, 110,
			210, 0, 120, 40,
			255, 0, 60, 10,
		};

		/** @brief Sapphire: shades of blue, from deep to bright and back to deep. */
		DEFINE_GRADIENT_PALETTE(sapphire_gp) {
			0, 0, 0, 80,
			80, 0, 40, 200,
			150, 40, 110, 255,
			210, 0, 20, 150,
			255, 0, 0, 80,
		};

		/** @brief Ruby: shades of red, from deep to bright and back to deep. */
		DEFINE_GRADIENT_PALETTE(ruby_gp) {
			0, 80, 0, 10,
			80, 200, 0, 30,
			150, 255, 40, 70,
			210, 150, 0, 20,
			255, 80, 0, 10,
		};

		/** @brief Amber: shades of amber, from deep to bright and back to deep. */
		DEFINE_GRADIENT_PALETTE(amber_gp) {
			0, 120, 40, 0,
			80, 220, 100, 0,
			150, 255, 170, 30,
			210, 200, 80, 0,
			255, 120, 40, 0,
		};

		/** @brief The St Patrick's Day gradient as a palette of 16 colors. */
		const CRGBPalette16 saint_patrick_p = saint_patrick_gp;

		/** @brief The Diwali accents gradient as a palette of 16 colors. */
		const CRGBPalette16 diwali_p = diwali_gp;

		/** @brief The spring gradient as a palette of 16 colors. */
		const CRGBPalette16 spring_p = spring_gp;

		/** @brief The summer gradient as a palette of 16 colors. */
		const CRGBPalette16 summer_p = summer_gp;

		/** @brief The spa gradient as a palette of 16 colors. */
		const CRGBPalette16 spa_p = spa_gp;

		/** @brief The tropical gradient as a palette of 16 colors. */
		const CRGBPalette16 tropical_p = tropical_gp;

		/** @brief The berry gradient as a palette of 16 colors. */
		const CRGBPalette16 berry_p = berry_gp;

		/** @brief The mint gradient as a palette of 16 colors. */
		const CRGBPalette16 mint_p = mint_gp;

		/** @brief The rose gradient as a palette of 16 colors. */
		const CRGBPalette16 rose_p = rose_gp;

		/** @brief The citrus gradient as a palette of 16 colors. */
		const CRGBPalette16 citrus_p = citrus_gp;

		/** @brief The peacock gradient as a palette of 16 colors. */
		const CRGBPalette16 peacock_p = peacock_gp;

		/** @brief The opal gradient as a palette of 16 colors. */
		const CRGBPalette16 opal_p = opal_gp;

		/** @brief The candy gradient as a palette of 16 colors. */
		const CRGBPalette16 candy_p = candy_gp;

		/** @brief The vaporwave gradient as a palette of 16 colors. */
		const CRGBPalette16 vapor_p = vapor_gp;

		/** @brief The emerald gradient as a palette of 16 colors. */
		const CRGBPalette16 emerald_p = emerald_gp;

		/** @brief The sapphire gradient as a palette of 16 colors. */
		const CRGBPalette16 sapphire_p = sapphire_gp;

		/** @brief The ruby gradient as a palette of 16 colors. */
		const CRGBPalette16 ruby_p = ruby_gp;

		/** @brief The amber gradient as a palette of 16 colors. */
		const CRGBPalette16 amber_p = amber_gp;

		/**
		 * @brief How brightly a soft beam going round the strip lights an LED: fully at its
		 *        center, fading out toward its edges.
		 * @param f The frame: its LED count.
		 * @param i The LED.
		 * @param center The beam's center, in 1/256 LED: it wraps around the strip.
		 * @param half The beam's half width, in 1/256 LED: more than 0.
		 * @return The level, 0-255.
		 */
		uint8_t turning_beam(const Frame& f, uint16_t i, uint32_t center, uint32_t half) {
			const uint32_t span = (uint32_t)f.count * 256;
			uint32_t d = ((uint32_t)i * 256 + 128 + span - center % span) % span;
			d = std::min(d, span - d);
			return d >= half ? 0 : ease8InOutCubic(255 - d * 255 / half);
		}

		/**
		 * @brief Adds glints over whatever the frame holds: random LEDs flash up and fade away
		 *        again, each on its own.
		 *
		 * The frame's scratch bytes hold each LED's glint level.
		 * @param f The frame to draw over.
		 * @param per_second How often each LED glints, on average, in times a second of effect time.
		 * @param ms How long a glint takes to fade, in ms of effect time.
		 * @param color The glints' color, at full brightness.
		 */
		void glint_layer(Frame& f, float per_second, uint32_t ms, CRGB color) {
			uint8_t* level = f.bytes;
			const uint16_t start = odds(f, per_second);
			const uint8_t step = step8(f, ms);
			for (uint16_t i = 0; i < f.count; i++) {
				level[i] = random16() < start ? 255 : qsub8(level[i], step);
				if (level[i]) {
					f.leds[i] += scaled(color, scale8(level[i], level[i]));
				}
			}
		}

		/**
		 * @brief A soft gradient from one color to another and back along the strip, scrolling
		 *        slowly, while the whole strip breathes.
		 * @param f The frame to draw.
		 * @param a One color.
		 * @param b The other color.
		 * @param scroll How long the gradient takes to scroll by its whole length, in ms of
		 *               effect time.
		 * @param breath How long a breath takes, in ms of effect time.
		 * @param low The brightness at the bottom of a breath, 0-255.
		 */
		void breathing_blend(Frame& f, CRGB a, CRGB b, uint32_t scroll, uint32_t breath, uint8_t low) {
			const uint8_t shift = phase8(f.t, scroll);
			const uint8_t level = low + scale8(cubicwave8(phase8(f.t, breath)), 255 - low);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(blend(a, b, cubicwave8(i * 256 / f.count + shift)), level);
			}
		}

		/**
		 * @brief A gemstone: shades of its color drifting in soft blobs, with random LEDs
		 *        glinting about every 25 s each and fading over 0.5 s.
		 * @param f The frame to draw.
		 * @param palette The gem's shades.
		 * @param glint The glints' color.
		 */
		void gemstone(Frame& f, const CRGBPalette16& palette, CRGB glint) {
			palette_noise(f, palette, 22, 10);
			glint_layer(f, 0.04f, 500, glint);
		}

		/**
		 * @brief An ambulance: a triple red flash on the first half of the strip, then a
		 *        triple white flash on the second half, every 0.8 s.
		 * @param f The frame to draw.
		 */
		void ambulance(Frame& f) {
			fill_solid(f.leds, f.count, CRGB::Black);
			const uint32_t t = f.t % 800;
			const uint32_t u = t % 400;
			if (u < 60 || (u >= 120 && u < 180) || (u >= 240 && u < 300)) {
				const uint16_t half = f.count / 2;
				if (t < 400) {
					fill_solid(f.leds, half, CRGB::Red);
				} else {
					fill_solid(f.leds + half, f.count - half, CRGB::White);
				}
			}
		}

		/**
		 * @brief Hazard lights: the whole strip flashing amber, on for 0.4 s and off for 0.4 s,
		 *        coming on within 40 ms and going out over 120 ms like a bulb.
		 * @param f The frame to draw.
		 */
		void hazard_lights(Frame& f) {
			const uint32_t t = f.t % 800;
			uint8_t level = 0;
			if (t < 40) {
				level = t * 255 / 40;
			} else if (t < 400) {
				level = 255;
			} else if (t < 520) {
				level = 255 - (t - 400) * 255 / 120;
			}
			fill_solid(f.leds, f.count, scaled(CRGB(255, 110, 0), level));
		}

		/**
		 * @brief An amber turning beacon: a soft beam a third of the strip wide going round the
		 *        strip once every 1.2 s, from its start to its end and in again at its start,
		 *        over a faint amber glow.
		 * @param f The frame to draw.
		 */
		void beacon(Frame& f) {
			const CRGB color(255, 110, 0);
			const uint32_t center = sweep(f, 1200);
			const uint32_t half = std::max<uint32_t>(f.count * 256 / 6, 384);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(color, qadd8(16, turning_beam(f, i, center, half)));
			}
		}

		/**
		 * @brief A traffic light: the strip in thirds, the first green, the middle amber and
		 *        the last red. Green shines for 4 s, then amber for 1.5 s, then red for 4 s,
		 *        each unlit lamp glowing faintly in its color.
		 * @param f The frame to draw.
		 */
		void traffic_light(Frame& f) {
			const CRGB lamp[3] = {CRGB(0, 255, 40), CRGB(255, 140, 0), CRGB(255, 0, 0)};
			const uint32_t t = f.t % 9500;
			const uint8_t lit = t < 4000 ? 0 : t < 5500 ? 1 : 2;
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t k = (uint32_t)i * 3 / f.count;
				f.leds[i] = scaled(lamp[k], k == lit ? 255 : 12);
			}
		}

		/**
		 * @brief Runway approach lights: a white flash runs from the start of the strip to its
		 *        end in 0.35 s, every 0.6 s, each LED flashing briefly as it passes, while every
		 *        8th LED glows a steady dim white.
		 * @param f The frame to draw.
		 */
		void runway(Frame& f) {
			fade(f, 90);
			for (uint16_t i = 0; i < f.count; i += 8) {
				f.leds[i] |= CRGB(60, 55, 40);
			}
			const uint32_t t = f.t % 600;
			if (t < 350) {
				dot(f, t * f.count * 256 / 350, CRGB::White);
			}
		}

		/**
		 * @brief An alarm: a red beam a quarter of the strip wide going round the strip every
		 *        0.8 s, over a red glow pulsing between 8% and 27% every second.
		 * @param f The frame to draw.
		 */
		void alarm(Frame& f) {
			const uint32_t center = sweep(f, 800);
			const uint32_t half = std::max<uint32_t>(f.count * 256 / 8, 384);
			const uint8_t glow = 20 + scale8(sin8(phase8(f.t, 1000)), 50);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(CRGB(255, 0, 0), qadd8(glow, turning_beam(f, i, center, half)));
			}
		}

		/**
		 * @brief Valentine: soft hearts of red and pink, alternating every 12 LEDs and drifting
		 *        toward the end of the strip 1 LED a second, all beating together with a soft
		 *        double beat every 1.3 s.
		 * @param f The frame to draw.
		 */
		void valentine(Frame& f) {
			const uint32_t t = f.t % 1300;
			const auto beat = [](uint32_t since, uint32_t length) -> uint8_t {
				return since < length ? 255 - since * 255 / length : 0;
			};
			uint8_t level = beat(t, 350);
			if (t >= 280) {
				level = std::max<uint8_t>(level, scale8(beat(t - 280, 500), 190));
			}
			level = qadd8(70, scale8(ease8InOutCubic(level), 185));

			const uint32_t heart = 12 * 256;
			const uint32_t shift = (uint32_t)phase16(f.t, 24000) * 2 * heart / 65536;
			for (uint16_t i = 0; i < f.count; i++) {
				const uint32_t q = ((uint32_t)i * 256 + 2 * heart - shift) % (2 * heart);
				const CRGB color = q < heart ? CRGB(255, 0, 10) : CRGB(255, 40, 100);
				const uint8_t shape = qadd8(40, scale8(quadwave8((q % heart) / 12), 215));
				f.leds[i] = scaled(color, scale8(shape, level));
			}
		}

		/**
		 * @brief Easter eggs: 6-LED segments in five pastel colors, pink, yellow, mint, lavender
		 *        and sky blue, with a dark LED between them, each LED twinkling gently between
		 *        half and full brightness.
		 * @param f The frame to draw.
		 */
		void easter(Frame& f) {
			const CRGB eggs[5] = {CRGB(255, 140, 170), CRGB(255, 220, 110), CRGB(130, 255, 170), CRGB(180, 140, 255), CRGB(120, 200, 255)};
			for (uint16_t i = 0; i < f.count; i++) {
				if (i % 7 == 6) {
					f.leds[i] = CRGB::Black;
					continue;
				}
				const uint8_t twinkle = stretch(inoise8(i * 40, f.t / 3));
				f.leds[i] = scaled(eggs[(i / 7) % 5], qadd8(120, scale8(twinkle, 135)));
			}
		}

		/**
		 * @brief St Patrick's Day: drifting greens and gold, each LED shimmering between under
		 *        half and full brightness.
		 * @param f The frame to draw.
		 */
		void saint_patrick(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t index = stretch(inoise8(i * 22, f.t / 9));
				const uint8_t shine = stretch(inoise8(i * 60 + 5000, f.t / 2));
				f.leds[i] = ColorFromPalette(saint_patrick_p, index, qadd8(110, scale8(shine, 145)));
			}
		}

		/**
		 * @brief The flag of Armenia waving: red, blue and apricot, a third of the strip each
		 *        from its start, under two ripples of brightness rolling toward the end of the
		 *        strip at different speeds, a wave every 2.4 s and every 3.7 s.
		 * @param f The frame to draw.
		 */
		void armenian_flag(Frame& f) {
			const CRGB stripes[3] = {CRGB(255, 0, 15), CRGB(0, 40, 255), CRGB(255, 120, 0)};
			const uint8_t s1 = phase8(f.t, 2400);
			const uint8_t s2 = phase8(f.t, 3700);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t ripple = (sin8(i * 9 - s1) + sin8(i * 5 - s2)) / 2;
				f.leds[i] = scaled(stripes[(uint32_t)i * 3 / f.count], qadd8(110, scale8(ripple, 145)));
			}
		}

		/**
		 * @brief New Year: gold and silver sparkles, a fifth of the LED count plus 2 a second,
		 *        fading slowly on black, and about every 2.5 s a burst that lights a stretch a
		 *        sixth of the strip long at once.
		 * @param f The frame to draw.
		 */
		void new_year(Frame& f) {
			const CRGB gold(255, 170, 40);
			const CRGB silver(190, 200, 255);

			fade(f, 20);
			for (uint16_t n = how_many(f, f.count / 5.0f + 2); n; n--) {
				f.leds[random16(f.count)] += scaled(random8() < 128 ? gold : silver, random8(80, 255));
			}

			if (chance(f, 0.4f)) {
				const int32_t half = f.count / 12 + 1;
				const int32_t center = random16(f.count);
				for (int32_t k = center - half; k <= center + half; k++) {
					if (k >= 0 && k < f.count) {
						f.leds[k] += scaled(random8() < 160 ? gold : silver, random8(150, 255));
					}
				}
			}
		}

		/**
		 * @brief Birthday: candle flames, 2 LEDs every 8, flickering warm orange to yellow,
		 *        between colorful confetti that lights an eighth of the LED count plus 1 a second
		 *        and fades slowly.
		 * @param f The frame to draw.
		 */
		void birthday(Frame& f) {
			fade(f, 12);
			for (uint16_t n = how_many(f, f.count / 8.0f + 1); n; n--) {
				f.leds[random16(f.count)] += CHSV(random8(), 200, 255);
			}

			for (uint16_t i = 3; i < f.count; i += 8) {
				for (uint16_t k = i; k < i + 2 && k < f.count; k++) {
					const uint8_t flame = stretch(inoise8(k * 50, f.t / 2));
					f.leds[k] = scaled(blend(CRGB(255, 60, 0), CRGB(255, 170, 60), flame), qadd8(90, scale8(flame, 165)));
				}
			}
		}

		/**
		 * @brief Hanukkah: a menorah of 9 candles spread along the strip on a deep blue glow.
		 *
		 * The centre candle lights first, then the other 8 one by one from the start of the
		 * strip, one every 1.5 s, with white flames flickering. Once all of them have burned
		 * together for 3 s they go out over 1 s, and it starts again: every 16 s. A candle is
		 * a 54th of the strip either side of its place, at least 1 LED.
		 * @param f The frame to draw.
		 */
		void hanukkah(Frame& f) {
			const uint32_t t = f.t % 16000;
			const uint8_t lit = std::min<uint32_t>(t / 1500, 8);
			const uint8_t out = t < 15000 ? 255 : 255 - (t - 15000) * 255 / 1000;
			const int32_t half = f.count / 54;
			const CRGB unlit(30, 40, 90);

			fill_solid(f.leds, f.count, CRGB(0, 8, 50));
			for (uint8_t k = 0; k < 9; k++) {
				// The centre candle, k = 4, comes first; then the others from the start of the strip.
				const uint8_t rank = k < 4 ? k + 1 : k > 4 ? k : 0;
				CRGB color = unlit;
				if (rank <= lit) {
					const uint8_t flame = stretch(inoise8(k * 1000, f.t / 2));
					const CRGB burning = scaled(blend(CRGB(255, 200, 120), CRGB(255, 255, 230), flame), qadd8(170, scale8(flame, 85)));
					color = blend(unlit, burning, out);
				}

				const int32_t center = (uint32_t)(2 * k + 1) * f.count / 18;
				for (int32_t j = center - half; j <= center + half; j++) {
					if (j >= 0 && j < f.count) {
						f.leds[j] = color;
					}
				}
			}
		}

		/**
		 * @brief Diwali: rows of diya lamps, one LED in every 5, flickering warm orange to
		 *        gold, between dim colorful accents of magenta, orange, teal and gold that
		 *        drift along the strip, going through all their colors every 10 s.
		 * @param f The frame to draw.
		 */
		void diwali(Frame& f) {
			const uint8_t shift = phase8(f.t, 10000);
			for (uint16_t i = 0; i < f.count; i++) {
				if (i % 5 == 2) {
					const uint8_t flame = stretch(inoise8(i * 60, f.t / 2));
					f.leds[i] = scaled(blend(CRGB(255, 80, 0), CRGB(255, 190, 50), flame), qadd8(140, scale8(flame, 115)));
				} else {
					f.leds[i] = ColorFromPalette(diwali_p, i * 8 + shift, 45);
				}
			}
		}

		/** @brief The state of holi(). */
		struct Holi {
			/** @brief The powder clouds, up to 6 at a time. */
			struct {
				/** @brief Its center, in 1/256 LED. */
				int32_t pos;

				/** @brief How fast it drifts, in 1/256 LED a second: positive toward the end of the strip. */
				int32_t speed;

				/** @brief How long it has been out, in ms of effect time. */
				uint16_t age;

				/** @brief Its hue. */
				uint8_t hue;

				/** @brief Whether it is out; a cloud that is not is free for a new one. */
				bool on;
			} cloud[6];
		};

		/**
		 * @brief Holi: clouds of colored powder on black. A cloud of a random vivid hue puffs
		 *        up at a random point over 0.6 s, until it reaches an eighth of the strip
		 *        either side, drifting slowly either way, and fades out over the next 2.4 s.
		 *
		 * A cloud starts 1.2 times a second on average, while fewer than 6 are out; it drifts
		 * at up to a tenth of the strip a second. Clouds that overlap mix their colors.
		 * @param f The frame to draw.
		 */
		void holi(Frame& f) {
			auto& s = f.state<Holi>();
			const uint16_t grow = 600;
			const uint16_t life = 3000;
			const int32_t radius = std::max<int32_t>(f.count * 256 / 8, 3 * 256);

			if (chance(f, 1.2f)) {
				for (auto& c : s.cloud) {
					if (!c.on) {
						const int32_t speed = ((int32_t)random16() - 32768) * f.count / 1280;
						c = {(int32_t)random16(f.count) * 256 + 128, speed, 0, random8(), true};
						break;
					}
				}
			}

			fill_solid(f.leds, f.count, CRGB::Black);
			for (auto& c : s.cloud) {
				if (!c.on) {
					continue;
				}
				if (c.age >= life) {
					c.on = false;
					continue;
				}

				const int32_t r = radius * std::min<uint16_t>(c.age, grow) / grow + 256;
				const uint8_t strength = c.age < grow ? 255 : 255 - (uint32_t)(c.age - grow) * 255 / (life - grow);
				for (uint16_t i = 0; i < f.count; i++) {
					const int32_t d = abs((int32_t)i * 256 + 128 - c.pos);
					if (d < r) {
						const uint8_t level = 255 - d * 255 / r;
						f.leds[i] += CHSV(c.hue, 230, scale8(scale8(level, level), strength));
					}
				}

				c.pos += c.speed * (int32_t)f.dt / 1000;
				c.age = std::min<uint32_t>(life, c.age + f.dt);
			}
		}

		/**
		 * @brief Winter: drifting icy blues and whites at about 60% brightness, with random
		 *        LEDs glinting white, each about every 10 s, and fading over 0.7 s.
		 * @param f The frame to draw.
		 */
		void winter(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = ColorFromPalette(ice_p, stretch(inoise8(i * 20, f.t / 10)), 150);
			}
			glint_layer(f, 0.1f, 700, CRGB(200, 220, 255));
		}

		/**
		 * @brief Spring: drifting blobs of fresh green, light green and soft pinks.
		 * @param f The frame to draw.
		 */
		void spring(Frame& f) {
			palette_noise(f, spring_p, 22, 10);
		}

		/**
		 * @brief Summer: warm yellow, golden orange, turquoise and aqua along the strip,
		 *        scrolling by their whole length every 12 s.
		 * @param f The frame to draw.
		 */
		void summer(Frame& f) {
			palette_flow(f, summer_p, 12000, 256);
		}

		/**
		 * @brief A Christmas tree: green needles, shading gently, with a bulb every 4 LEDs in
		 *        red, gold, blue, pink and warm white, each twinkling slowly between a quarter
		 *        and full brightness every 1.8-2.8 s.
		 * @param f The frame to draw.
		 */
		void christmas_tree(Frame& f) {
			const CRGB bulbs[5] = {CRGB(255, 0, 0), CRGB(255, 160, 20), CRGB(0, 60, 255), CRGB(255, 40, 140), CRGB(255, 255, 220)};
			for (uint16_t i = 0; i < f.count; i++) {
				if (i % 4 == 0) {
					const uint16_t k = i / 4;
					const uint8_t level = qadd8(60, scale8(sin8(phase8(f.t, 1800 + (k % 3) * 500) + k * 67), 195));
					f.leds[i] = scaled(bulbs[k % 5], level);
				} else {
					f.leds[i] = CRGB(0, 60 + scale8(stretch(inoise8(i * 30, f.t / 8)), 50), 6);
				}
			}
		}

		/**
		 * @brief Retro bulbs: vintage colored bulbs, red, green, blue, orange and yellow over
		 *        and over, one every 3 LEDs with its glow spilling faintly onto the LEDs either
		 *        side, each glowing softly up and down every 3 s.
		 * @param f The frame to draw.
		 */
		void retro_bulbs(Frame& f) {
			const CRGB bulbs[5] = {CRGB(255, 20, 0), CRGB(20, 200, 10), CRGB(20, 40, 255), CRGB(255, 80, 0), CRGB(255, 170, 10)};
			const uint8_t shift = phase8(f.t, 3000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint16_t k = i / 3;
				const CRGB bulb = scaled(bulbs[k % 5], 220 + scale8(sin8(shift + k * 50), 35));
				f.leds[i] = i % 3 == 1 ? bulb : scaled(bulb, 30);
			}
		}

		/**
		 * @brief Jingle: blocks of red, green and white, 4 LEDs each, stepping toward the end
		 *        of the strip one LED every 150 ms.
		 * @param f The frame to draw.
		 */
		void jingle(Frame& f) {
			const CRGB colors[3] = {CRGB(255, 0, 0), CRGB(0, 200, 0), CRGB(255, 255, 255)};
			const uint32_t step = (f.t / 150) % 12;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = colors[((i + 12 - step) / 4) % 3];
			}
		}

		/**
		 * @brief Holly: dark green leaves, shading gently, with a pair of red berries every
		 *        7 LEDs, each pair twinkling slowly between under half and full brightness
		 *        every 1.7-3 s.
		 * @param f The frame to draw.
		 */
		void holly(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t within = i % 7;
				if (within == 3 || within == 4) {
					const uint16_t k = i / 7;
					const uint8_t level = qadd8(110, scale8(sin8(phase8(f.t, 1700 + (k % 4) * 450) + k * 90), 145));
					f.leds[i] = scaled(CRGB(255, 0, 0), level);
				} else {
					f.leds[i] = CRGB(0, 35 + scale8(stretch(inoise8(i * 35, f.t / 10)), 35), 4);
				}
			}
		}

		/**
		 * @brief Romance: a soft gradient of deep red and pink scrolling along the strip every
		 *        12 s, the whole strip breathing slowly every 6 s, from a third to full
		 *        brightness.
		 * @param f The frame to draw.
		 */
		void romance(Frame& f) {
			breathing_blend(f, CRGB(150, 0, 10), CRGB(255, 30, 90), 12000, 6000, 90);
		}

		/**
		 * @brief Relax: a soft gradient of blue and purple scrolling along the strip every
		 *        15 s, the whole strip breathing slowly every 8 s, from under a third to full
		 *        brightness.
		 * @param f The frame to draw.
		 */
		void relax(Frame& f) {
			breathing_blend(f, CRGB(0, 40, 255), CRGB(110, 0, 255), 15000, 8000, 80);
		}

		/**
		 * @brief Focus: a steady cool white, its tint and brightness shifting very slightly and
		 *        very slowly along the strip, never below 91%.
		 * @param f The frame to draw.
		 */
		void focus(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t drift = stretch(inoise8(i * 8, f.t / 40));
				f.leds[i] = scaled(blend(CRGB(190, 215, 255), CRGB(225, 235, 255), drift), 232 + scale8(drift, 23));
			}
		}

		/**
		 * @brief A breathing guide in teal: the strip brightens from a dim glow over 4 s as you
		 *        breathe in, stays bright for 7 s as you hold, and dims over 8 s as you breathe
		 *        out: 19 s a breath, at normal speed.
		 * @param f The frame to draw.
		 */
		void meditation(Frame& f) {
			const uint32_t t = f.t % 19000;
			uint8_t level = 255;
			if (t < 4000) {
				level = ease8InOutCubic(t * 255 / 4000);
			} else if (t >= 11000) {
				level = ease8InOutCubic(255 - (t - 11000) * 255 / 8000);
			}
			fill_solid(f.leds, f.count, scaled(CRGB(0, 200, 150), qadd8(20, scale8(level, 235))));
		}

		/**
		 * @brief Sleep: a warm amber that dims slowly over 30 minutes of effect time, evenly to
		 *        the eye, to a very faint glow, where it stays.
		 * @param f The frame to draw.
		 */
		void sleep(Frame& f) {
			const uint32_t length = 30UL * 60 * 1000;
			const uint8_t left = (length - std::min<uint32_t>(f.t, length)) * 255 / length;
			fill_solid(f.leds, f.count, scaled(CRGB(255, 90, 10), 6 + scale8(scale8(left, left), 249)));
		}

		/**
		 * @brief Cozy: warm amber drifting between deeper and paler tints, each LED shimmering
		 *        gently between two thirds and full brightness.
		 * @param f The frame to draw.
		 */
		void cozy(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t tint = stretch(inoise8(i * 25, f.t / 8));
				const uint8_t shine = stretch(inoise8(i * 40 + 12000, f.t / 4));
				f.leds[i] = scaled(blend(CRGB(255, 75, 5), CRGB(255, 130, 30), tint), qadd8(170, scale8(shine, 85)));
			}
		}

		/**
		 * @brief Spa: aqua, teal, seafoam and deep teal along the strip, three quarters of them
		 *        at a time, scrolling slowly by their whole length every 16 s.
		 * @param f The frame to draw.
		 */
		void spa(Frame& f) {
			palette_flow(f, spa_p, 16000, 192);
		}

		/**
		 * @brief Lounge: soft bands of purple and blue, two of each along the strip, drifting
		 *        along it every 20 s and pulsing slowly together every 5 s: up over 1.5 s, down
		 *        over 3.5 s, never below a fifth of full brightness.
		 * @param f The frame to draw.
		 */
		void lounge(Frame& f) {
			const uint16_t p = phase16(f.t, 5000);
			const uint8_t pulse = p < 19661 ? ease8InOutCubic(p / 77) : ease8InOutCubic(255 - (uint32_t)(p - 19661) * 255 / 45875);
			const uint8_t level = qadd8(50, scale8(pulse, 205));
			const uint8_t shift = phase8(f.t, 20000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(blend(CRGB(120, 0, 255), CRGB(0, 30, 255), cubicwave8(i * 512 / f.count + shift)), level);
			}
		}

		/**
		 * @brief Movie night: a dim deep blue, between a fifth and a third of full brightness,
		 *        rising and falling very slowly every 12 s.
		 * @param f The frame to draw.
		 */
		void movie_night(Frame& f) {
			fill_solid(f.leds, f.count, scaled(CRGB(0, 15, 140), 50 + scale8(cubicwave8(phase8(f.t, 12000)), 40)));
		}

		/**
		 * @brief Arcade: neon segments, 5 LEDs each with a dark LED after them, in magenta,
		 *        cyan, lime, orange and violet, flashing in a pattern that changes every 4 s.
		 *
		 * The patterns, in turn: one lit segment racing along the strip, a segment every
		 * 120 ms; every other segment lit, swapping every 250 ms; all of them flashing
		 * together twice a second; and the segments filling the strip one by one. An unlit
		 * segment glows faintly in its color.
		 * @param f The frame to draw.
		 */
		void arcade(Frame& f) {
			const CRGB neon[5] = {CRGB(255, 0, 180), CRGB(0, 230, 255), CRGB(150, 255, 0), CRGB(255, 100, 0), CRGB(140, 0, 255)};
			const uint16_t segments = (f.count + 5) / 6;
			const uint32_t t = f.t % 4000;
			const uint8_t pattern = (f.t / 4000) % 4;

			for (uint16_t i = 0; i < f.count; i++) {
				const uint16_t k = i / 6;
				bool lit;
				switch (pattern) {
					case 0:
						lit = (t / 120) % segments == k;
						break;

					case 1:
						lit = (k + t / 250) % 2 == 0;
						break;

					case 2:
						lit = t % 500 < 200;
						break;

					default:
						lit = k < t * (segments + 1) / 4000;
				}
				f.leds[i] = i % 6 == 5 ? CRGB(CRGB::Black) : scaled(neon[k % 5], lit ? 255 : 18);
			}
		}

		/**
		 * @brief A stadium wave: a crowd of dim LEDs in many colors, each standing up, brighter
		 *        and paler, as a wave a fifth of the strip wide passes by, running from the
		 *        start of the strip to its end every 4.5 s.
		 * @param f The frame to draw.
		 */
		void stadium_wave(Frame& f) {
			const int32_t width = std::max<int32_t>(f.count * 256 / 10, 2 * 256);
			const int32_t pos = (int32_t)((uint64_t)phase16(f.t, 4500) * (f.count * 256 + 2 * width) / 65536) - width;
			for (uint16_t i = 0; i < f.count; i++) {
				const int32_t d = abs((int32_t)i * 256 + 128 - pos);
				const uint8_t level = d >= width ? 0 : ease8InOutCubic(255 - d * 255 / width);
				f.leds[i] = CHSV(i * 37, 150 - scale8(level, 110), qadd8(35, scale8(level, 220)));
			}
		}

		/**
		 * @brief Champagne: a pale golden glow with golden bubbles rising from the start of the
		 *        strip to its end, 4 a second at 0.2-0.45 strip lengths a second, and random
		 *        LEDs glinting, each about every 20 s, and fading over 0.3 s.
		 * @param f The frame to draw.
		 */
		void champagne(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(CRGB(255, 170, 30), 40 + scale8(stretch(inoise8(i * 15, f.t / 10)), 30));
			}
			drops(f, 4.0f, 0.2f, 0.45f, true, [](uint8_t seed) { return scaled(CRGB(255, 230, 160), 128 + (seed >> 1)); });
			glint_layer(f, 0.05f, 300, CRGB(255, 240, 200));
		}

		/**
		 * @brief Opal: drifting pastel pink, pale blue, mint, cream and lavender, each LED
		 *        shimmering between 60% and full brightness, with random LEDs glinting white,
		 *        each about every 17 s, and fading over 0.4 s.
		 * @param f The frame to draw.
		 */
		void opal(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t index = stretch(inoise8(i * 18, f.t / 9));
				const uint8_t shine = stretch(inoise8(i * 45 + 30000, f.t / 5));
				f.leds[i] = ColorFromPalette(opal_p, index, qadd8(150, scale8(shine, 105)));
			}
			glint_layer(f, 0.06f, 400, CRGB(255, 255, 255));
		}

		/**
		 * @brief Emerald: drifting shades of green, with pale green glints.
		 * @param f The frame to draw.
		 */
		void emerald(Frame& f) {
			gemstone(f, emerald_p, CRGB(200, 255, 220));
		}

		/**
		 * @brief Sapphire: drifting shades of blue, with pale blue glints.
		 * @param f The frame to draw.
		 */
		void sapphire(Frame& f) {
			gemstone(f, sapphire_p, CRGB(200, 220, 255));
		}

		/**
		 * @brief Ruby: drifting shades of red, with pale pink glints.
		 * @param f The frame to draw.
		 */
		void ruby(Frame& f) {
			gemstone(f, ruby_p, CRGB(255, 200, 210));
		}

		/**
		 * @brief Amber: drifting shades of amber, with pale gold glints.
		 * @param f The frame to draw.
		 */
		void amber(Frame& f) {
			gemstone(f, amber_p, CRGB(255, 230, 170));
		}

		/** @brief TwinkleFOX's ice: mostly a deep blue, with a little blue and one pale blue. */
		const TProgmemRGBPalette16 fox_ice_p = {
			0x0C1040, 0x0C1040, 0x0C1040, 0x0C1040,
			0x0C1040, 0x0C1040, 0x0C1040, 0x0C1040,
			0x0C1040, 0x0C1040, 0x0C1040, 0x0C1040,
			0x182080, 0x182080, 0x182080, 0x5080C0,
		};

		/** @brief TwinkleFOX's blue and white: mostly blue, with white accents. Gray stands in for white to keep the brightness even. */
		const TProgmemRGBPalette16 fox_blue_white_p = {
			CRGB::Blue, CRGB::Blue, CRGB::Blue, CRGB::Blue,
			CRGB::Blue, CRGB::Blue, CRGB::Blue, CRGB::Blue,
			CRGB::Blue, CRGB::Blue, CRGB::Blue, CRGB::Blue,
			CRGB::Blue, CRGB::Gray, CRGB::Gray, CRGB::Gray,
		};

		/** @brief TwinkleFOX's snow: soft gray-blue flakes, with the occasional bright one. */
		const TProgmemRGBPalette16 fox_snow_p = {
			0x304048, 0x304048, 0x304048, 0x304048,
			0x304048, 0x304048, 0x304048, 0x304048,
			0x304048, 0x304048, 0x304048, 0x304048,
			0x304048, 0x304048, 0x304048, 0xE0F0FF,
		};

		/** @brief TwinkleFOX's red and white stripes. Gray stands in for white to keep the brightness even. */
		const TProgmemRGBPalette16 fox_red_white_p = {
			CRGB::Red, CRGB::Red, CRGB::Red, CRGB::Red,
			CRGB::Gray, CRGB::Gray, CRGB::Gray, CRGB::Gray,
			CRGB::Red, CRGB::Red, CRGB::Red, CRGB::Red,
			CRGB::Gray, CRGB::Gray, CRGB::Gray, CRGB::Gray,
		};

		/** @brief The Armenian flag's red, blue and apricot, at half brightness, as the old firmware had them. */
		const TProgmemRGBPalette16 fox_armenian_p = {
			0x800000, 0x800000, 0x800000, 0x800000,
			0x800000, 0x000080, 0x000080, 0x000080,
			0x000080, 0x000080, 0x804000, 0x804000,
			0x804000, 0x804000, 0x804000, 0x804000,
		};

		/** @brief TwinkleFOX's fairy lights: FastLED's warm fairy light color, some of it at half and a quarter brightness. */
		const TProgmemRGBPalette16 fox_fairy_p = {
			CRGB::FairyLight, CRGB::FairyLight, CRGB::FairyLight, CRGB::FairyLight,
			(CRGB::FairyLight & 0xFEFEFE) / 2, (CRGB::FairyLight & 0xFEFEFE) / 2, CRGB::FairyLight, CRGB::FairyLight,
			(CRGB::FairyLight & 0xFCFCFC) / 4, (CRGB::FairyLight & 0xFCFCFC) / 4, CRGB::FairyLight, CRGB::FairyLight,
			CRGB::FairyLight, CRGB::FairyLight, CRGB::FairyLight, CRGB::FairyLight,
		};

		/** @brief The palettes twinkle_fox() goes through, 10 s each, in order. */
		const TProgmemRGBPalette16* const fox_palettes[] = {
			&fox_ice_p,
			&fox_blue_white_p,
			&fox_snow_p,
			&fox_red_white_p,
			&fox_armenian_p,
			&fox_fairy_p,
		};

		/**
		 * @brief A triangle wave with a quick rise and a slow fall: up over the first third
		 *        of the cycle, down over the other two.
		 * @param i The place in the cycle, 0-255.
		 * @return The level, 0-255.
		 */
		uint8_t fox_attack_decay(uint8_t i) {
			if (i < 86) {
				return i * 3;
			}
			i -= 86;
			return 255 - (i + (i / 2));
		}

		/**
		 * @brief Reddens a color in the falling half of its twinkle, as an incandescent bulb
		 *        reddens while it dims.
		 * @param color The color, changed in place.
		 * @param phase The place in the twinkle, 0-255.
		 */
		void fox_cool(CRGB& color, uint8_t phase) {
			if (phase < 128) {
				return;
			}
			const uint8_t cooling = (phase - 128) >> 4;
			color.g = qsub8(color.g, cooling);
			color.b = qsub8(color.b, cooling * 2);
		}

		/**
		 * @brief One LED's color at a time on its own clock.
		 *
		 * The clock's low byte, in 64 ms steps, is the place in the twinkle. Its upper part
		 * decides for each twinkle whether the LED lights, 5 times in 8, and in which color of
		 * the palette, so the color holds through a twinkle.
		 * @param palette The palette.
		 * @param ms The LED's clock, in ms.
		 * @param salt The LED's own random value, 0-255.
		 * @return The color: black while the LED is not twinkling.
		 */
		CRGB fox_twinkle(const CRGBPalette16& palette, uint32_t ms, uint8_t salt) {
			const uint16_t ticks = ms >> 6;
			const uint8_t fast = ticks;
			uint16_t slow16 = (ticks >> 8) + salt;
			slow16 += sin8(slow16);
			slow16 = slow16 * 2053 + 1384;
			const uint8_t slow = (slow16 & 0xFF) + (slow16 >> 8);

			const uint8_t bright = ((slow & 0x0E) / 2) < 5 ? fox_attack_decay(fast) : 0;
			if (!bright) {
				return CRGB::Black;
			}

			CRGB color = ColorFromPalette(palette, slow - salt, bright, LINEARBLEND);
			fox_cool(color, fast);
			return color;
		}

		/** @brief The state of twinkle_fox(). */
		struct TwinkleFox {
			/** @brief The palette the twinkles show, blending toward target: black at the start, so the first one fades in. */
			CRGBPalette16 shown;

			/** @brief The palette that shown blends toward. */
			CRGBPalette16 target;

			/** @brief Which of fox_palettes target is, plus one: 0 before the first. */
			uint8_t which;
		};

		/**
		 * @brief TwinkleFOX, after Mark Kriegsman's: every LED twinkles on a clock of its own,
		 *        fading in quickly and out slowly, a little redder as it dims, about 5 in 8 of
		 *        them lit at a time. A twinkle lasts 5.7-16 s.
		 *
		 * The colors come from a palette that changes every 10 s, blending into the next: ice,
		 * blue and white, snow, red and white, the Armenian flag, and fairy lights. Each LED's
		 * clock runs at 1-2.9 times the effect time from an offset of its own, both drawn from
		 * a pseudo-random sequence that starts over every frame: the same for each LED every
		 * frame, without storing them.
		 * @param f The frame to draw.
		 */
		void twinkle_fox(Frame& f) {
			auto& s = f.state<TwinkleFox>();
			const uint8_t palettes = sizeof(fox_palettes) / sizeof(fox_palettes[0]);
			const uint8_t which = f.t / 10000 % palettes;

			if (s.which != which + 1) {
				s.which = which + 1;
				s.target = *fox_palettes[which];
			}

			// 12 changes every 10 ms, as the original
			const uint8_t changes = per_frame(f, 19);
			if (changes) {
				nblendPaletteTowardPalette(s.shown, s.target, changes);
			}

			uint16_t prng = 11337;
			for (uint16_t i = 0; i < f.count; i++) {
				prng = prng * 2053 + 1384;
				const uint16_t offset = prng;
				prng = prng * 2053 + 1384;
				const uint8_t rate = ((((prng & 0xFF) >> 4) + (prng & 0x0F)) & 0x0F) + 8;
				const uint32_t own_clock = ((f.t * rate) >> 3) + offset;
				f.leds[i] = fox_twinkle(s.shown, own_clock, prng >> 8);
			}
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
		{LIGHT_EFFECT_DOUBLE_BLINK, double_blink},
		{LIGHT_EFFECT_TRIPLE_FLASH, triple_flash},
		{LIGHT_EFFECT_LIGHTHOUSE, lighthouse},
		{LIGHT_EFFECT_RADAR, radar},
		{LIGHT_EFFECT_STACKING, stacking},
		{LIGHT_EFFECT_CURTAIN, curtain},
		{LIGHT_EFFECT_CONVERGE, converge},
		{LIGHT_EFFECT_DIVERGE, diverge},
		{LIGHT_EFFECT_BOUNCING_BAR, bouncing_bar},
		{LIGHT_EFFECT_INCHWORM, inchworm},
		{LIGHT_EFFECT_SPINNER, spinner},
		{LIGHT_EFFECT_PROGRESS, progress},
		{LIGHT_EFFECT_COUNTDOWN, countdown},
		{LIGHT_EFFECT_HEARTBEAT_WAVE, heartbeat_wave},
		{LIGHT_EFFECT_PING_PONG, ping_pong},
		{LIGHT_EFFECT_TRAIN, train},
		{LIGHT_EFFECT_SEQUENCE, sequence},
		{LIGHT_EFFECT_BLOCKS, blocks},
		{LIGHT_EFFECT_EDGE_GLOW, edge_glow},
		{LIGHT_EFFECT_CENTER_GLOW, center_glow},
		{LIGHT_EFFECT_WANDERER, wanderer},
		{LIGHT_EFFECT_STANDING_WAVE, standing_wave},
		{LIGHT_EFFECT_SONAR, sonar},
		{LIGHT_EFFECT_SHOCKWAVE, shockwave},
		{LIGHT_EFFECT_COLOR_RAIN, color_rain},
		{LIGHT_EFFECT_SOS, sos},
		{LIGHT_EFFECT_STEPS, steps},
		{LIGHT_EFFECT_COMET_BOUNCE, comet_bounce},
		{LIGHT_EFFECT_TWIN_COMETS, twin_comets},
		{LIGHT_EFFECT_SPARKLER, sparkler},
		{LIGHT_EFFECT_FUSE, fuse},
		{LIGHT_EFFECT_CHARGE, charge},
		{LIGHT_EFFECT_GLITCH, glitch},
		{LIGHT_EFFECT_STATIC, static_noise},
		{LIGHT_EFFECT_ALTERNATE, alternate},
		{LIGHT_EFFECT_WIG_WAG, wig_wag},
		{LIGHT_EFFECT_MARQUEE, marquee},
		{LIGHT_EFFECT_RANDOM_FILL, random_fill},
		{LIGHT_EFFECT_SLOW_BREATHE, slow_breathe},
		{LIGHT_EFFECT_NEON_SIGN, neon_sign},
		{LIGHT_EFFECT_SLOSH, slosh},
		{LIGHT_EFFECT_CLOCK, clock},
		{LIGHT_EFFECT_DOMINO, domino},
		{LIGHT_EFFECT_BLACKOUT, blackout},
		{LIGHT_EFFECT_TRAFFIC, traffic},
		{LIGHT_EFFECT_FLASH_CHASE, flash_chase},
		{LIGHT_EFFECT_PUDDLES, puddles},
		{LIGHT_EFFECT_ECHO, echo},
		{LIGHT_EFFECT_SPOTLIGHT, spotlight},
		{LIGHT_EFFECT_CHASE, chase},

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
		{LIGHT_EFFECT_RAINBOW_FILL, rainbow_fill},
		{LIGHT_EFFECT_RAINBOW_SPINNER, rainbow_spinner},
		{LIGHT_EFFECT_RAINBOW_BEACON, rainbow_beacon},
		{LIGHT_EFFECT_RAINBOW_CONVERGE, rainbow_converge},
		{LIGHT_EFFECT_RAINBOW_TRAIN, rainbow_train},
		{LIGHT_EFFECT_RAINBOW_SHIMMER, rainbow_shimmer},
		{LIGHT_EFFECT_RAINBOW_PULSE, rainbow_pulse},
		{LIGHT_EFFECT_RAINBOW_HEARTBEAT, rainbow_heartbeat},
		{LIGHT_EFFECT_RAINBOW_FADE, rainbow_fade},
		{LIGHT_EFFECT_RAINBOW_CENTER, rainbow_center},
		{LIGHT_EFFECT_RAINBOW_INWARD, rainbow_inward},
		{LIGHT_EFFECT_RAINBOW_STRETCH, rainbow_stretch},
		{LIGHT_EFFECT_RAINBOW_WEAVE, rainbow_weave},
		{LIGHT_EFFECT_RAINBOW_BLOCKS, rainbow_blocks},
		{LIGHT_EFFECT_RAINBOW_MARQUEE, rainbow_marquee},
		{LIGHT_EFFECT_MOOD_WAVES, mood_waves},
		{LIGHT_EFFECT_COLOR_JUMP, color_jump},
		{LIGHT_EFFECT_COLOR_FADE, color_fade},
		{LIGHT_EFFECT_COLOR_FLASH, color_flash},
		{LIGHT_EFFECT_RGB_CHASE, rgb_chase},
		{LIGHT_EFFECT_RGB_BANDS, rgb_bands},
		{LIGHT_EFFECT_KALEIDOSCOPE, kaleidoscope},
		{LIGHT_EFFECT_PRISM, prism},
		{LIGHT_EFFECT_SPECTRUM, spectrum},
		{LIGHT_EFFECT_RAINBOW_RAIN, rainbow_rain},
		{LIGHT_EFFECT_PAINT_SPLASH, paint_splash},
		{LIGHT_EFFECT_COLOR_DRIFT, color_drift},
		{LIGHT_EFFECT_COLOR_MIX, color_mix},
		{LIGHT_EFFECT_RAINBOW_FIREFLIES, rainbow_fireflies},
		{LIGHT_EFFECT_COMET_PARTY, comet_party},
		{LIGHT_EFFECT_RAINBOW_METEOR, rainbow_meteor},
		{LIGHT_EFFECT_RAINBOW_PENDULUM, rainbow_pendulum},
		{LIGHT_EFFECT_MOIRE, moire},
		{LIGHT_EFFECT_PSYCHEDELIC, psychedelic},
		{LIGHT_EFFECT_COLOR_BLOBS, color_blobs},
		{LIGHT_EFFECT_HYPNOTIC, hypnotic},
		{LIGHT_EFFECT_DISCO_BALL, disco_ball},
		{LIGHT_EFFECT_LASER_SHOW, laser_show},
		{LIGHT_EFFECT_RAVE, rave},
		{LIGHT_EFFECT_CLUB, club},
		{LIGHT_EFFECT_VU_METER, vu_meter},
		{LIGHT_EFFECT_COLOR_CHASE, color_chase},
		{LIGHT_EFFECT_RAINBOW_INCHWORM, rainbow_inchworm},
		{LIGHT_EFFECT_BOKEH, bokeh},
		{LIGHT_EFFECT_RAINBOW_SPARKLER, rainbow_sparkler},
		{LIGHT_EFFECT_RAINBOW_STACK, rainbow_stack},
		{LIGHT_EFFECT_RAINBOW_CURTAIN, rainbow_curtain},
		{LIGHT_EFFECT_PRIDE_WAVES, pride_waves},
		{LIGHT_EFFECT_RAINBOW_PING_PONG, rainbow_ping_pong},
		{LIGHT_EFFECT_CHROMATIC, chromatic},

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
		{LIGHT_EFFECT_SUNRISE, sunrise},
		{LIGHT_EFFECT_NIGHTFALL, nightfall},
		{LIGHT_EFFECT_CAMPFIRE, campfire},
		{LIGHT_EFFECT_FIREPLACE, fireplace},
		{LIGHT_EFFECT_VOLCANO, volcano},
		{LIGHT_EFFECT_WATERFALL, waterfall},
		{LIGHT_EFFECT_RIVER, river},
		{LIGHT_EFFECT_LAKE, lake},
		{LIGHT_EFFECT_DEEP_SEA, deep_sea},
		{LIGHT_EFFECT_JELLYFISH, jellyfish},
		{LIGHT_EFFECT_CORAL_REEF, coral_reef},
		{LIGHT_EFFECT_TIDE, tide},
		{LIGHT_EFFECT_WAVES, waves},
		{LIGHT_EFFECT_GALAXY, galaxy},
		{LIGHT_EFFECT_NEBULA, nebula},
		{LIGHT_EFFECT_SHOOTING_STAR, shooting_star},
		{LIGHT_EFFECT_MOONLIGHT, moonlight},
		{LIGHT_EFFECT_NIGHT_SKY, night_sky},
		{LIGHT_EFFECT_THUNDERSTORM, thunderstorm},
		{LIGHT_EFFECT_DRIZZLE, drizzle},
		{LIGHT_EFFECT_BLIZZARD, blizzard},
		{LIGHT_EFFECT_FLURRIES, flurries},
		{LIGHT_EFFECT_ICICLES, icicles},
		{LIGHT_EFFECT_FROST, frost},
		{LIGHT_EFFECT_MEADOW, meadow},
		{LIGHT_EFFECT_CHERRY_BLOSSOM, cherry_blossom},
		{LIGHT_EFFECT_FALLING_LEAVES, falling_leaves},
		{LIGHT_EFFECT_JUNGLE, jungle},
		{LIGHT_EFFECT_DESERT, desert},
		{LIGHT_EFFECT_SUNSHINE, sunshine},
		{LIGHT_EFFECT_SOLAR_FLARE, solar_flare},
		{LIGHT_EFFECT_MAGMA, magma},
		{LIGHT_EFFECT_PLANKTON, plankton},
		{LIGHT_EFFECT_TWILIGHT, twilight},
		{LIGHT_EFFECT_BLUE_SKY, blue_sky},
		{LIGHT_EFFECT_FOG, fog},
		{LIGHT_EFFECT_GLOWWORMS, glowworms},
		{LIGHT_EFFECT_WIND, wind},
		{LIGHT_EFFECT_SANDSTORM, sandstorm},
		{LIGHT_EFFECT_UNDERWATER, underwater},
		{LIGHT_EFFECT_SWAMP, swamp},
		{LIGHT_EFFECT_TEA_LIGHTS, tea_lights},
		{LIGHT_EFFECT_LANTERN, lantern},
		{LIGHT_EFFECT_PULSAR, pulsar},
		{LIGHT_EFFECT_SUPERNOVA, supernova},
		{LIGHT_EFFECT_BLACK_HOLE, black_hole},
		{LIGHT_EFFECT_ECLIPSE, eclipse},
		{LIGHT_EFFECT_HAIL, hail},
		{LIGHT_EFFECT_TORCH, torch},
		{LIGHT_EFFECT_GEYSER, geyser},

		// themes
		{LIGHT_EFFECT_POLICE, police},
		{LIGHT_EFFECT_CHRISTMAS, christmas},
		{LIGHT_EFFECT_CANDY_CANE, candy_cane},
		{LIGHT_EFFECT_HALLOWEEN, halloween},
		{LIGHT_EFFECT_FAIRY_LIGHTS, fairy_lights},
		{LIGHT_EFFECT_AMBULANCE, ambulance},
		{LIGHT_EFFECT_HAZARD_LIGHTS, hazard_lights},
		{LIGHT_EFFECT_BEACON, beacon},
		{LIGHT_EFFECT_TRAFFIC_LIGHT, traffic_light},
		{LIGHT_EFFECT_RUNWAY, runway},
		{LIGHT_EFFECT_ALARM, alarm},
		{LIGHT_EFFECT_VALENTINE, valentine},
		{LIGHT_EFFECT_EASTER, easter},
		{LIGHT_EFFECT_SAINT_PATRICK, saint_patrick},
		{LIGHT_EFFECT_ARMENIAN_FLAG, armenian_flag},
		{LIGHT_EFFECT_NEW_YEAR, new_year},
		{LIGHT_EFFECT_BIRTHDAY, birthday},
		{LIGHT_EFFECT_HANUKKAH, hanukkah},
		{LIGHT_EFFECT_DIWALI, diwali},
		{LIGHT_EFFECT_HOLI, holi},
		{LIGHT_EFFECT_WINTER, winter},
		{LIGHT_EFFECT_SPRING, spring},
		{LIGHT_EFFECT_SUMMER, summer},
		{LIGHT_EFFECT_CHRISTMAS_TREE, christmas_tree},
		{LIGHT_EFFECT_RETRO_BULBS, retro_bulbs},
		{LIGHT_EFFECT_JINGLE, jingle},
		{LIGHT_EFFECT_HOLLY, holly},
		{LIGHT_EFFECT_ROMANCE, romance},
		{LIGHT_EFFECT_RELAX, relax},
		{LIGHT_EFFECT_FOCUS, focus},
		{LIGHT_EFFECT_MEDITATION, meditation},
		{LIGHT_EFFECT_SLEEP, sleep},
		{LIGHT_EFFECT_COZY, cozy},
		{LIGHT_EFFECT_SPA, spa},
		{LIGHT_EFFECT_LOUNGE, lounge},
		{LIGHT_EFFECT_MOVIE_NIGHT, movie_night},
		{LIGHT_EFFECT_ARCADE, arcade},
		{LIGHT_EFFECT_STADIUM_WAVE, stadium_wave},
		{LIGHT_EFFECT_CHAMPAGNE, champagne},
		{LIGHT_EFFECT_TWINKLE_FOX, twinkle_fox},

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
		{LIGHT_EFFECT_TROPICAL_FLOW, [](Frame& f) { palette_flow(f, tropical_p, 8000, 256); }},
		{LIGHT_EFFECT_TROPICAL_NOISE, [](Frame& f) { palette_noise(f, tropical_p, 25, 8); }},
		{LIGHT_EFFECT_BERRY_FLOW, [](Frame& f) { palette_flow(f, berry_p, 9000, 256); }},
		{LIGHT_EFFECT_BERRY_NOISE, [](Frame& f) { palette_noise(f, berry_p, 25, 8); }},
		{LIGHT_EFFECT_MINT_FLOW, [](Frame& f) { palette_flow(f, mint_p, 8000, 256); }},
		{LIGHT_EFFECT_ROSE_NOISE, [](Frame& f) { palette_noise(f, rose_p, 22, 10); }},
		{LIGHT_EFFECT_CITRUS_FLOW, [](Frame& f) { palette_flow(f, citrus_p, 7000, 256); }},
		{LIGHT_EFFECT_PEACOCK_NOISE, [](Frame& f) { palette_noise(f, peacock_p, 25, 8); }},
		{LIGHT_EFFECT_OPAL, opal},
		{LIGHT_EFFECT_CANDY_FLOW, [](Frame& f) { palette_flow(f, candy_p, 7000, 256); }},
		{LIGHT_EFFECT_VAPOR_FLOW, [](Frame& f) { palette_flow(f, vapor_p, 6000, 256); }},
		{LIGHT_EFFECT_VAPOR_NOISE, [](Frame& f) { palette_noise(f, vapor_p, 25, 6); }},
		{LIGHT_EFFECT_EMERALD, emerald},
		{LIGHT_EFFECT_SAPPHIRE, sapphire},
		{LIGHT_EFFECT_RUBY, ruby},
		{LIGHT_EFFECT_AMBER, amber},
	};

	/** @brief How many effects the list holds. */
	const uint16_t total = sizeof(list) / sizeof(list[0]);


}
