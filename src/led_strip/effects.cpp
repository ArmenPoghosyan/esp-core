#include "led_strip/effects.h"

#include "device/modes.h"

#include <algorithm>
#include <cmath>

namespace effects {

	namespace {

		// ================================================================== helpers

		CRGB scaled(CRGB color, uint8_t level) {
			color.nscale8(level);
			return color;
		}

		CRGB complement(CRGB color) {
			CHSV hsv = rgb2hsv_approximate(color);
			hsv.hue += 128;
			return hsv;
		}

		// Where `t` is within a cycle of `period` ms, as 0-65535.
		uint16_t phase16(uint32_t t, uint32_t period) {
			return (uint64_t)(t % period) * 65536 / period;
		}

		uint8_t phase8(uint32_t t, uint32_t period) {
			return phase16(t, period) >> 8;
		}

		// A position in 1/256 LED that swings from one end of the strip to the other and
		// back once per `period`, easing at the ends.
		uint32_t swing(const Frame& f, uint32_t period, uint16_t offset = 0) {
			const uint32_t s = sin16(phase16(f.t, period) + offset) + 32767;   // 0-65534
			return (uint64_t)s * (f.count - 1) * 256 / 65534;
		}

		// A position in 1/256 LED that runs from the start of the strip to its end once per `period`.
		uint32_t sweep(const Frame& f, uint32_t period) {
			return (uint64_t)phase16(f.t, period) * f.count * 256 / 65536;
		}

		// Adds `color` at `pos` (1/256 LED), spread over the two nearest LEDs so that motion is smooth.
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

		// `amount` per 1/60 s of effect time, as a whole number for this frame: the fraction is
		// rounded at random, so slow changes still move at high frame rates.
		uint8_t per_frame(const Frame& f, uint32_t amount) {
			const uint32_t q = amount * f.dt;   // 16 x this frame's share
			uint32_t by = q / 16;
			if (random8(16) < q % 16) {
				by++;
			}
			return std::min<uint32_t>(by, 255);
		}

		// Fades the whole frame toward black by `amount` per 1/60 s of effect time.
		void fade(Frame& f, uint8_t amount) {
			const uint8_t by = per_frame(f, amount);
			if (by) {
				fadeToBlackBy(f.leds, f.count, by);
			}
		}

		// How far a 0-255 ramp moves this frame when the whole ramp takes `ms` of effect time.
		uint8_t step8(const Frame& f, uint32_t ms) {
			return per_frame(f, 256 * 16 / std::max<uint32_t>(ms / 16, 1) / 16);
		}

		// Odds, out of 65536, of something that happens `per_second` times a second of effect time.
		uint16_t odds(const Frame& f, float per_second) {
			const float p = per_second * f.dt * 65.536f;
			return p >= 65535 ? 65535 : (uint16_t)p;
		}

		bool chance(const Frame& f, float per_second) {
			return random16() < odds(f, per_second);
		}

		// How many times something that happens `per_second` times a second does so this frame.
		uint16_t how_many(const Frame& f, float per_second) {
			const float expected = per_second * f.dt / 1000;
			uint16_t n = expected;
			if (random16() < (expected - n) * 65535) {
				n++;
			}
			return n;
		}

		// How much of the LED spanning [q, q + 256) lies below `edge`, all in 1/256 LED.
		uint8_t below(uint32_t q, uint32_t edge) {
			if (edge >= q + 256) {
				return 255;
			}
			return edge <= q ? 0 : edge - q;
		}

		// How much of the LED starting at `q` falls on the first half of a repeating `period`,
		// both in 1/256 LED: stripes with soft edges.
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

		// Noise gathers around the middle of 0-255: spread it over the whole range.
		uint8_t stretch(uint8_t n) {
			if (n < 40) {
				return 0;
			}
			if (n > 215) {
				return 255;
			}
			return (uint16_t)(n - 40) * 255 / 175;
		}

		// The upper half of a wave, rescaled: soft-edged dots instead of a smooth wave.
		uint8_t peaks(uint8_t wave) {
			return wave > 128 ? (wave - 128) * 2 : 0;
		}

		// ================================================================== palettes

		DEFINE_GRADIENT_PALETTE(sunset_gp) {
			0, 40, 0, 40,
			60, 180, 20, 40,
			120, 255, 90, 0,
			180, 255, 180, 40,
			220, 120, 30, 60,
			255, 40, 0, 40,
		};

		DEFINE_GRADIENT_PALETTE(aurora_gp) {
			0, 0, 5, 20,
			60, 0, 120, 60,
			110, 20, 255, 110,
			160, 0, 160, 140,
			210, 80, 30, 200,
			255, 0, 5, 20,
		};

		DEFINE_GRADIENT_PALETTE(ice_gp) {
			0, 0, 10, 60,
			90, 0, 80, 200,
			170, 90, 190, 255,
			220, 220, 245, 255,
			255, 0, 10, 60,
		};

		DEFINE_GRADIENT_PALETTE(pastel_gp) {
			0, 255, 140, 160,
			64, 255, 210, 140,
			128, 150, 255, 180,
			192, 150, 170, 255,
			255, 255, 140, 160,
		};

		DEFINE_GRADIENT_PALETTE(cyber_gp) {
			0, 255, 0, 150,
			85, 110, 0, 255,
			170, 0, 220, 255,
			255, 255, 0, 150,
		};

		DEFINE_GRADIENT_PALETTE(autumn_gp) {
			0, 120, 15, 0,
			70, 220, 70, 0,
			130, 255, 170, 10,
			190, 170, 30, 0,
			255, 120, 15, 0,
		};

		DEFINE_GRADIENT_PALETTE(blue_fire_gp) {
			0, 0, 0, 0,
			80, 0, 0, 100,
			160, 0, 90, 255,
			220, 120, 200, 255,
			255, 230, 245, 255,
		};

		DEFINE_GRADIENT_PALETTE(toxic_fire_gp) {
			0, 0, 0, 0,
			80, 0, 70, 0,
			160, 50, 220, 0,
			220, 160, 255, 60,
			255, 230, 255, 180,
		};

		DEFINE_GRADIENT_PALETTE(halloween_gp) {
			0, 255, 50, 0,
			90, 255, 110, 0,
			150, 120, 0, 170,
			210, 60, 0, 120,
			255, 255, 50, 0,
		};

		const CRGBPalette16 heat_p = HeatColors_p;
		const CRGBPalette16 party_p = PartyColors_p;
		const CRGBPalette16 ocean_p = OceanColors_p;
		const CRGBPalette16 lava_p = LavaColors_p;
		const CRGBPalette16 forest_p = ForestColors_p;
		const CRGBPalette16 cloud_p = CloudColors_p;
		const CRGBPalette16 rainbow_stripe_p = RainbowStripeColors_p;
		const CRGBPalette16 sunset_p = sunset_gp;
		const CRGBPalette16 aurora_p = aurora_gp;
		const CRGBPalette16 ice_p = ice_gp;
		const CRGBPalette16 pastel_p = pastel_gp;
		const CRGBPalette16 cyber_p = cyber_gp;
		const CRGBPalette16 autumn_p = autumn_gp;
		const CRGBPalette16 blue_fire_p = blue_fire_gp;
		const CRGBPalette16 toxic_fire_p = toxic_fire_gp;
		const CRGBPalette16 halloween_p = halloween_gp;

		// The palette across the strip (`spread` = how much of it, 256 = all of it once), scrolling.
		void palette_flow(Frame& f, const CRGBPalette16& palette, uint32_t period, uint16_t spread) {
			const uint8_t shift = phase8(f.t, period);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = ColorFromPalette(palette, shift + (uint32_t)i * spread / f.count);
			}
		}

		// The palette laid over drifting noise: `scale` sets the size of the blobs, `slow` their pace.
		void palette_noise(Frame& f, const CRGBPalette16& palette, uint16_t scale, uint16_t slow) {
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = ColorFromPalette(palette, stretch(inoise8(i * scale, f.t / slow)));
			}
		}

		// ================================================================== building blocks

		// Random LEDs rise and fall over `ms`; each idle one starts `per_second` times a second on
		// average. paint(level, seed) gives the color, `seed` being random per twinkle.
		template<typename Paint>
		void twinkles(Frame& f, float per_second, uint32_t ms, Paint paint) {
			uint8_t* phase = f.bytes;   // 0 = idle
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

		struct Ripples {
			struct {
				uint16_t center;
				uint16_t age;
				uint8_t hue;
				bool on;
			} ring[4];
		};

		// Rings spreading from random points.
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

				const uint32_t radius = (uint32_t)r.age * 256 * 18 / 1000;   // 18 LEDs a second
				const uint8_t level = 255 - r.age * 255 / life;
				const CRGB color = scaled(rainbow ? CRGB(CHSV(r.hue, 220, 255)) : f.color, scale8(level, level));
				dot(f, (int32_t)r.center * 256 + radius, color);
				dot(f, (int32_t)r.center * 256 - radius, color);
				r.age = std::min<uint32_t>(life, r.age + f.dt);
			}
		}

		struct Balls {
			float height[3];
			float speed[3];
			bool started;
		};

		// Balls bouncing off the start of the strip, kicked up again once they tire.
		void balls(Frame& f, bool rainbow) {
			auto& s = f.state<Balls>();
			const float gravity = 2.0f;             // strip lengths per second²
			const float kick = sqrtf(2 * gravity);  // just reaches the far end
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

		struct Bolt {
			uint16_t start;
			uint16_t length;
			int16_t timer;
			uint8_t flashes;
			uint8_t level;
		};

		// Flickering strikes of `color` over whatever is in the frame.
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

		// Random LEDs fade in until the strip is full, then fade out again at random.
		void dissolve(Frame& f, bool rainbow) {
			uint8_t* level = f.bytes;
			uint8_t* target = f.bytes + f.count;   // bit 0: on; the rest: hue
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

		// Grows from the middle to both ends and back; paint(i, lit) gives the color.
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

		struct Drops {
			struct {
				float pos;
				float speed;
				uint8_t seed;
				bool on;
			} drop[8];
		};

		// Drops running down the strip (up when `up`) at random speeds between `slowest` and
		// `fastest` strip lengths a second; paint(seed) gives the color of each.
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

		struct Fire {
			uint32_t clock;
		};

		// Rising flames (Fire2012). `mirror` burns from both ends toward the middle.
		void fire(Frame& f, const CRGBPalette16& palette, bool mirror) {
			uint8_t* heat = f.bytes;
			const uint16_t n = mirror ? (f.count + 1) / 2 : f.count;
			const uint8_t cooling = std::min<uint16_t>(255, 550 / n + 2);
			auto& s = f.state<Fire>();

			// The simulation steps 60 times a second of effect time.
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

		// ================================================================== one color

		void solid(Frame& f) {
			fill_solid(f.leds, f.count, f.color);
		}

		void breathe(Frame& f) {
			fill_solid(f.leds, f.count, scaled(f.color, 24 + scale8(cubicwave8(phase8(f.t, 4000)), 231)));
		}

		void pulse(Frame& f) {
			// A quick rise and a long fall.
			const uint16_t p = phase16(f.t, 1500);
			const uint8_t level = p < 8192 ? p / 32 : 255 - (uint32_t)(p - 8192) * 255 / 57343;
			fill_solid(f.leds, f.count, scaled(f.color, qadd8(12, scale8(level, level))));
		}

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

		void blink(Frame& f) {
			// On for the first half of each second, with soft edges.
			const uint32_t t = f.t % 1000;
			uint8_t level = t < 500 ? 255 : 0;
			if (t < 60) {
				level = t * 255 / 60;
			} else if (t >= 500 && t < 560) {
				level = 255 - (t - 500) * 255 / 60;
			}
			fill_solid(f.leds, f.count, scaled(f.color, level));
		}

		void strobe(Frame& f) {
			fill_solid(f.leds, f.count, f.t % 140 < 25 ? f.color : CRGB(CRGB::Black));
		}

		void flicker(Frame& f) {
			fill_solid(f.leds, f.count, scaled(f.color, qadd8(110, scale8(stretch(inoise8(f.t * 2)), 145))));
		}

		void color_wipe(Frame& f) {
			// Fills from the start over half the cycle, then empties from the start.
			const uint16_t p = phase16(f.t, 5000);
			const uint32_t edge = (uint32_t)(p & 0x7FFF) * f.count * 256 / 32768;
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t lit = below(i * 256, edge);
				f.leds[i] = scaled(f.color, p < 32768 ? lit : 255 - lit);
			}
		}

		void wipe_bounce(Frame& f) {
			const uint16_t p = phase16(f.t, 5000);
			const uint32_t edge = (uint32_t)(p < 32768 ? p : 65535 - p) * f.count * 256 / 32768;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, below(i * 256, edge));
			}
		}

		void theater_chase(Frame& f) {
			const uint8_t shift = phase8(f.t, 600);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, peaks(cubicwave8(i * 85 - shift)));   // every 3rd LED
			}
		}

		void scanner(Frame& f) {
			fade(f, 24);
			dot(f, swing(f, 2500), f.color);
		}

		void dual_scanner(Frame& f) {
			fade(f, 24);
			const uint32_t pos = swing(f, 3000);
			dot(f, pos, f.color);
			dot(f, (f.count - 1) * 256 - pos, f.color);
		}

		void comet(Frame& f) {
			fade(f, 14);
			dot(f, sweep(f, 2500), f.color, true);
		}

		void meteor(Frame& f) {
			// The tail breaks up as it decays.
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

		void running_lights(Frame& f) {
			const uint8_t shift = phase8(f.t, 1800);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t wave = sin8(i * 21 - shift);   // a wave every 12 LEDs
				f.leds[i] = scaled(f.color, scale8(wave, wave));
			}
		}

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

		void twinkle(Frame& f) {
			twinkles(f, 0.25f, 1500, [&](uint8_t level, uint8_t) { return scaled(f.color, level); });
		}

		void glitter(Frame& f) {
			fill_solid(f.leds, f.count, f.color);
			for (uint16_t n = how_many(f, f.count / 6.0f + 2); n; n--) {
				f.leds[random16(f.count)] = CRGB::White;
			}
		}

		void gradient(Frame& f) {
			const CRGB other = complement(f.color);
			const uint8_t shift = phase8(f.t, 6000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = blend(f.color, other, cubicwave8(i * 256 / f.count + shift));
			}
		}

		void two_tone(Frame& f) {
			const CRGB other = complement(f.color);
			const uint8_t shift = phase8(f.t, 2000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = blend(f.color, other, ease8InOutCubic(cubicwave8(i * 16 - shift)));   // 16 LEDs a pair
			}
		}

		void ripple(Frame& f) {
			ripples(f, false);
		}

		struct Drip {
			float pos;
			float speed;
			uint16_t timer;
			uint8_t stage;
		};

		void drip(Frame& f) {
			auto& s = f.state<Drip>();
			const float top = f.count - 1;
			const float gravity = f.count * 2.0f;   // LEDs per second²

			fade(f, 50);
			switch (s.stage) {
				case 0:   // a drop swells at the top
					s.timer += f.dt;
					dot(f, top * 256, scaled(f.color, std::min<uint32_t>(255, s.timer * 255 / 1500)));
					if (s.timer >= 1500) {
						s.stage = 1;
						s.pos = top;
						s.speed = 0;
					}
					break;

				case 1:   // and falls
					s.speed += gravity * f.dt / 1000;
					s.pos -= s.speed * f.dt / 1000;
					if (s.pos <= 0) {
						s.pos = 0;
						s.stage = 2;
						s.timer = 0;
					}
					dot(f, s.pos * 256, f.color);
					break;

				default:   // and splashes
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

		void bouncing_balls(Frame& f) {
			balls(f, false);
		}

		void lightning_strikes(Frame& f) {
			fill_solid(f.leds, f.count, CRGB::Black);
			lightning(f, f.state<Bolt>(), f.color, 0.5f);
		}

		void dissolve_color(Frame& f) {
			dissolve(f, false);
		}

		void shimmer(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, qadd8(50, scale8(stretch(inoise8(i * 45, f.t / 2)), 205)));
			}
		}

		void interference(Frame& f) {
			const uint8_t s1 = phase8(f.t, 3000);
			const uint8_t s2 = phase8(f.t, 4300);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, scale8(sin8(i * 7 + s1), sin8(i * 11 - s2)));
			}
		}

		void juggle(Frame& f) {
			fade(f, 20);
			const CHSV base = rgb2hsv_approximate(f.color);
			for (uint8_t k = 0; k < 4; k++) {
				dot(f, swing(f, 2200 + k * 600), CHSV(base.hue + k * 10, base.sat, 255));
			}
		}

		void inverse_chase(Frame& f) {
			const uint8_t shift = phase8(f.t, 1200);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, 255 - peaks(cubicwave8(i * 32 - shift)));   // a gap every 8 LEDs
			}
		}

		void stripes(Frame& f) {
			const int32_t shift = (uint32_t)phase16(f.t, 1500) * 2048 / 65536;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, stripe(i * 256 - shift, 2048));   // 4 on, 4 off
			}
		}

		void split_color(Frame& f) {
			split(f, [&](uint16_t, uint8_t lit) { return scaled(f.color, lit); });
		}

		void pendulum(Frame& f) {
			// Six dots swinging at slightly different rates: they fall in and out of step every 36 s.
			fade(f, 40);
			const CHSV base = rgb2hsv_approximate(f.color);
			for (uint8_t k = 0; k < 6; k++) {
				dot(f, swing(f, 36000 / (18 + k)), CHSV(base.hue + k * 6, base.sat, 255));
			}
		}

		void saw(Frame& f) {
			const uint8_t shift = phase8(f.t, 1500);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t ramp = i * 25 - shift;   // a tooth every 10 LEDs
				f.leds[i] = scaled(f.color, scale8(ramp, ramp));
			}
		}

		void breathing_wave(Frame& f) {
			const uint8_t shift = phase8(f.t, 4000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = scaled(f.color, qadd8(16, scale8(cubicwave8(i * 128 / f.count - shift), 239)));
			}
		}

		// ================================================================== rainbow

		void rainbow(Frame& f) {
			const uint8_t shift = phase8(f.t, 5000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CHSV(shift + i * 256 / f.count, 255, 255);
			}
		}

		void rainbow_cycle(Frame& f) {
			fill_solid(f.leds, f.count, CHSV(phase8(f.t, 10000), 255, 255));
		}

		void rainbow_wave(Frame& f) {
			const uint8_t shift = phase8(f.t, 6000);
			const uint8_t wobble = phase8(f.t, 2300);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CHSV(shift + i * 2 + (sin8(i * 8 + wobble) >> 2), 255, 255);
			}
		}

		void rainbow_glitter(Frame& f) {
			rainbow(f);
			for (uint16_t n = how_many(f, f.count / 6.0f + 2); n; n--) {
				f.leds[random16(f.count)] = CRGB::White;
			}
		}

		void rainbow_chase(Frame& f) {
			const uint8_t shift = phase8(f.t, 600);
			const uint8_t hue = phase8(f.t, 8000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CHSV(hue + i * 4, 255, peaks(cubicwave8(i * 85 - shift)));
			}
		}

		void rainbow_comet(Frame& f) {
			fade(f, 14);
			dot(f, sweep(f, 2500), CHSV(phase8(f.t, 7000), 255, 255), true);
		}

		void rainbow_scanner(Frame& f) {
			fade(f, 24);
			dot(f, swing(f, 2500), CHSV(phase8(f.t, 9000), 255, 255));
		}

		void rainbow_twinkle(Frame& f) {
			twinkles(f, 0.25f, 1500, [](uint8_t level, uint8_t seed) { return CRGB(CHSV(seed, 230, level)); });
		}

		void confetti(Frame& f) {
			fade(f, 10);
			const uint8_t hue = phase8(f.t, 15000);
			for (uint16_t n = how_many(f, f.count / 3.0f + 2); n; n--) {
				f.leds[random16(f.count)] += CHSV(hue + random8(64), 200, 255);
			}
		}

		void rainbow_wipe(Frame& f) {
			// Each pass paints the next hue over the previous one.
			const uint32_t pass = f.t / 3000;
			const uint32_t edge = sweep(f, 3000);
			const CRGB now = CHSV(pass * 40, 255, 255);
			const CRGB before = CHSV(pass * 40 - 40, 255, 255);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = blend(before, now, below(i * 256, edge));
			}
		}

		void rainbow_breathe(Frame& f) {
			fill_solid(f.leds, f.count, CHSV(phase8(f.t, 20000), 255, 24 + scale8(cubicwave8(phase8(f.t, 4000)), 231)));
		}

		void rainbow_juggle(Frame& f) {
			fade(f, 20);
			const uint8_t hue = phase8(f.t, 10000);
			for (uint8_t k = 0; k < 8; k++) {
				dot(f, swing(f, 1500 + k * 320), CHSV(hue + k * 32, 200, 255));
			}
		}

		void rainbow_bounce(Frame& f) {
			balls(f, true);
		}

		void rainbow_ripple(Frame& f) {
			ripples(f, true);
		}

		void rainbow_noise(Frame& f) {
			const uint8_t shift = phase8(f.t, 20000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CHSV(shift + stretch(inoise8(i * 20, f.t / 6)), 255, 255);
			}
		}

		void rainbow_running(Frame& f) {
			const uint8_t shift = phase8(f.t, 1800);
			const uint8_t hue = phase8(f.t, 9000);
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t wave = sin8(i * 21 - shift);
				f.leds[i] = CHSV(hue + i * 3, 255, scale8(wave, wave));
			}
		}

		void rainbow_split(Frame& f) {
			const uint8_t hue = phase8(f.t, 8000);
			split(f, [&](uint16_t i, uint8_t lit) {
				const uint8_t away = abs((int32_t)i * 2 - f.count) * 128 / f.count;   // from the middle
				return CRGB(CHSV(hue + away, 255, lit));
			});
		}

		void rainbow_dissolve(Frame& f) {
			dissolve(f, true);
		}

		void rainbow_stripes(Frame& f) {
			palette_flow(f, rainbow_stripe_p, 4000, 512);
		}

		void rainbow_strobe(Frame& f) {
			fill_solid(f.leds, f.count, f.t % 140 < 25 ? CRGB(CHSV((f.t / 140) * 37, 255, 255)) : CRGB(CRGB::Black));
		}

		void pride(Frame& f) {
			// Hue and brightness both roll along the strip in waves that keep changing length.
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

		void color_waves(Frame& f) {
			const uint8_t index = phase8(f.t, 8000);
			const uint8_t shift = phase8(f.t, 1500);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = ColorFromPalette(party_p, index + i * 3, qadd8(40, scale8(cubicwave8(i * 12 - shift), 215)));
			}
		}

		void bpm(Frame& f) {
			// Palette stripes pulsing at 120 beats a minute.
			const uint8_t beat = sin8(phase8(f.t, 500));
			const uint8_t hue = phase8(f.t, 10000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = ColorFromPalette(party_p, hue + i * 2, beat - hue + i * 10);
			}
		}

		struct Disco {
			uint32_t beat;
			bool started;
		};

		void disco(Frame& f) {
			// Every beat, each 5-LED segment glides to a new random color.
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

		// ================================================================== nature

		void candle(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t fast = scale8(stretch(inoise8(i * 12, f.t / 2)), 110);
				const uint8_t slow = scale8(stretch(inoise8(i * 4 + 9000, f.t / 5)), 145);
				const uint8_t level = qadd8(fast, slow);
				f.leds[i] = scaled(blend(CRGB(255, 50, 0), CRGB(255, 160, 50), level), qadd8(40, level));
			}
		}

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
					color += CRGB(30, 50, 50);   // whitecaps
				}
				f.leds[i] = color;
			}
		}

		void aurora(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t index = stretch(inoise8(i * 18, f.t / 12));
				const uint8_t level = stretch(inoise8(i * 10 + 20000, f.t / 9));
				f.leds[i] = ColorFromPalette(aurora_p, index, qadd8(20, scale8(level, level)));
			}
		}

		void storm(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = CRGB(0, 2, 6 + scale8(stretch(inoise8(i * 15, f.t / 8)), 26));
			}
			lightning(f, f.state<Bolt>(), CRGB(200, 200, 255), 0.35f);
		}

		void rain(Frame& f) {
			fade(f, 45);
			drops(f, 2.5f, 0.6f, 1.0f, false, [](uint8_t) { return CRGB(40, 90, 255); });
		}

		void snow(Frame& f) {
			twinkles(f, 0.15f, 2500, [](uint8_t level, uint8_t) { return CRGB(0, 2, 10) + CRGB(level, level, level); });
		}

		void stars(Frame& f) {
			twinkles(f, 0.2f, 2000, [](uint8_t level, uint8_t seed) {
				return scaled(blend(CRGB(255, 220, 180), CRGB(180, 200, 255), seed), scale8(level, 128 + (seed >> 1)));
			});
		}

		void meteor_shower(Frame& f) {
			const uint8_t by = per_frame(f, 40);
			for (uint16_t i = 0; i < f.count; i++) {
				if (random8() < 110) {
					f.leds[i].fadeToBlackBy(by);
				}
			}
			drops(f, 1.5f, 0.5f, 1.2f, true, [](uint8_t hue) { return CRGB(CHSV(hue, 60, 255)); });
		}

		struct Fireworks {
			struct {
				float pos;
				float speed;
			} spark[12];
			float pos;
			float speed;
			int32_t wait;
			uint16_t age;
			uint8_t stage;
			uint8_t hue;
		};

		void fireworks(Frame& f) {
			auto& s = f.state<Fireworks>();
			const float gravity = f.count * 1.2f;   // LEDs per second²
			const float dt = f.dt / 1000.0f;
			const uint16_t life = 1400;

			fade(f, 40);
			switch (s.stage) {
				case 0:   // waiting for the next rocket
					s.wait -= (int32_t)f.dt;
					if (s.wait <= 0) {
						s.stage = 1;
						s.pos = 0;
						s.speed = sqrtf(2 * gravity * f.count * (0.45f + random8(45) / 100.0f));
						s.hue = random8();
					}
					break;

				case 1:   // the rocket climbs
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

				default: {   // the burst spreads and fades
					s.age = std::min<uint32_t>(life, s.age + f.dt);
					const uint8_t level = 255 - s.age * 255 / life;
					for (auto& p : s.spark) {
						p.speed *= 1 - 1.5f * dt;   // air drag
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

		void matrix(Frame& f) {
			fade(f, 18);
			drops(f, 3.0f, 0.3f, 0.6f, false, [](uint8_t) { return CRGB(60, 255, 40); });
		}

		void bubbles(Frame& f) {
			fade(f, 30);
			drops(f, 2.0f, 0.15f, 0.35f, true, [](uint8_t seed) { return blend(CRGB(0, 120, 255), CRGB(140, 255, 255), seed); });
		}

		void fireflies(Frame& f) {
			twinkles(f, 0.06f, 3000, [](uint8_t level, uint8_t) { return scaled(CRGB(170, 255, 20), scale8(level, level)); });
		}

		// ================================================================== themes

		void police(Frame& f) {
			// Red on one half, then blue on the other, each with a double flash.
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

		void christmas(Frame& f) {
			const uint8_t shift = phase8(f.t, 3000);
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = blend(CRGB(255, 0, 0), CRGB(0, 200, 0), ease8InOutCubic(cubicwave8(i * 20 - shift)));
			}
		}

		void candy_cane(Frame& f) {
			const int32_t shift = (uint32_t)phase16(f.t, 2000) * 2048 / 65536;
			for (uint16_t i = 0; i < f.count; i++) {
				f.leds[i] = blend(CRGB(255, 255, 255), CRGB(255, 0, 0), stripe(i * 256 - shift, 2048));
			}
		}

		void halloween(Frame& f) {
			for (uint16_t i = 0; i < f.count; i++) {
				const uint8_t index = stretch(inoise8(i * 25, f.t / 5));
				const uint8_t level = stretch(inoise8(i * 9 + 7000, f.t / 3));
				f.leds[i] = ColorFromPalette(halloween_p, index, qadd8(80, scale8(level, 175)));
			}
		}

		void fairy_lights(Frame& f) {
			twinkles(f, 0.3f, 2000, [](uint8_t level, uint8_t) { return blend(CRGB(25, 10, 0), CRGB(255, 150, 40), level); });
		}

	}

	// ====================================================================== the list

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

	const uint8_t total = sizeof(list) / sizeof(list[0]);

	static_assert(sizeof(list) / sizeof(list[0]) <= 255, "a mode is a uint8_t");

}
