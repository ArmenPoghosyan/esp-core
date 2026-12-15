#pragma once

#include <cstdint>

/**
 * @brief The settings of SpeedMode: how fast a device goes.
 *
 * The server keeps the same numbers (App\Helpers\Modes) and gives them their names
 * for Google, so a number must never change once released: add new ones at the end.
 */
enum SpeedSetting : uint8_t {
	SPEED_SLOW = 1,
	SPEED_MEDIUM = 2,
	SPEED_FAST = 3,
};

/**
 * @brief The settings of EffectMode: the effects a light shows.
 *
 * The server keeps the same numbers (App\Helpers\Modes) and gives them their names
 * for Google, so a number must never change once released: add new ones at the end.
 * Of the palette effects, a *_FLOW one scrolls the palette along the strip and a
 * *_NOISE one lays it over drifting noise.
 */
enum LightEffect : uint8_t {
	// one color
	LIGHT_EFFECT_SOLID = 1,
	LIGHT_EFFECT_BREATHE = 2,
	LIGHT_EFFECT_PULSE = 3,
	LIGHT_EFFECT_HEARTBEAT = 4,
	LIGHT_EFFECT_BLINK = 5,
	LIGHT_EFFECT_STROBE = 6,
	LIGHT_EFFECT_FLICKER = 7,
	LIGHT_EFFECT_COLOR_WIPE = 8,
	LIGHT_EFFECT_WIPE_BOUNCE = 9,
	LIGHT_EFFECT_THEATER_CHASE = 10,
	LIGHT_EFFECT_SCANNER = 11,
	LIGHT_EFFECT_DUAL_SCANNER = 12,
	LIGHT_EFFECT_COMET = 13,
	LIGHT_EFFECT_METEOR = 14,
	LIGHT_EFFECT_RUNNING_LIGHTS = 15,
	LIGHT_EFFECT_SPARKLE = 16,
	LIGHT_EFFECT_TWINKLE = 17,
	LIGHT_EFFECT_GLITTER = 18,
	LIGHT_EFFECT_GRADIENT = 19,
	/** @brief The color and its complement, a pair every 16 LEDs, scrolling. */
	LIGHT_EFFECT_TWO_TONE = 20,
	LIGHT_EFFECT_RIPPLE = 21,
	LIGHT_EFFECT_DRIP = 22,
	LIGHT_EFFECT_BOUNCING_BALLS = 23,
	LIGHT_EFFECT_LIGHTNING = 24,
	LIGHT_EFFECT_DISSOLVE = 25,
	LIGHT_EFFECT_SHIMMER = 26,
	/** @brief Two waves of the color's brightness, moving at different rates, crossing. */
	LIGHT_EFFECT_INTERFERENCE = 27,
	LIGHT_EFFECT_JUGGLE = 28,
	/** @brief The color with a dark gap every 8 LEDs, running along. */
	LIGHT_EFFECT_INVERSE_CHASE = 29,
	LIGHT_EFFECT_STRIPES = 30,
	/** @brief The color grows from the middle to both ends and back. */
	LIGHT_EFFECT_SPLIT = 31,
	/** @brief Six dots swinging at slightly different rates: they fall in and out of step every 36 s. */
	LIGHT_EFFECT_PENDULUM = 32,
	/** @brief Sawtooth ramps of brightness, a tooth every 10 LEDs, scrolling. */
	LIGHT_EFFECT_SAW = 33,
	LIGHT_EFFECT_BREATHING_WAVE = 34,

	// rainbow
	LIGHT_EFFECT_RAINBOW = 35,
	LIGHT_EFFECT_RAINBOW_CYCLE = 36,
	LIGHT_EFFECT_RAINBOW_WAVE = 37,
	LIGHT_EFFECT_RAINBOW_GLITTER = 38,
	LIGHT_EFFECT_RAINBOW_CHASE = 39,
	LIGHT_EFFECT_RAINBOW_COMET = 40,
	LIGHT_EFFECT_RAINBOW_SCANNER = 41,
	LIGHT_EFFECT_RAINBOW_TWINKLE = 42,
	LIGHT_EFFECT_CONFETTI = 43,
	LIGHT_EFFECT_RAINBOW_WIPE = 44,
	LIGHT_EFFECT_RAINBOW_BREATHE = 45,
	LIGHT_EFFECT_RAINBOW_JUGGLE = 46,
	LIGHT_EFFECT_RAINBOW_BOUNCE = 47,
	LIGHT_EFFECT_RAINBOW_RIPPLE = 48,
	LIGHT_EFFECT_RAINBOW_NOISE = 49,
	LIGHT_EFFECT_RAINBOW_RUNNING = 50,
	LIGHT_EFFECT_RAINBOW_SPLIT = 51,
	LIGHT_EFFECT_RAINBOW_DISSOLVE = 52,
	LIGHT_EFFECT_RAINBOW_STRIPES = 53,
	LIGHT_EFFECT_RAINBOW_STROBE = 54,
	/** @brief Hue and brightness roll along the strip in waves that keep changing length. */
	LIGHT_EFFECT_PRIDE = 55,
	LIGHT_EFFECT_PLASMA = 56,
	LIGHT_EFFECT_COLOR_WAVES = 57,
	/** @brief Palette stripes pulsing at 120 beats a minute. */
	LIGHT_EFFECT_BPM = 58,
	/** @brief Every beat, each 5-LED segment glides to a new random color. */
	LIGHT_EFFECT_DISCO = 59,

	// nature
	LIGHT_EFFECT_FIRE = 60,
	LIGHT_EFFECT_FIRE_MIRROR = 61,
	LIGHT_EFFECT_BLUE_FIRE = 62,
	LIGHT_EFFECT_TOXIC_FIRE = 63,
	LIGHT_EFFECT_CANDLE = 64,
	LIGHT_EFFECT_EMBERS = 65,
	LIGHT_EFFECT_LAVA_LAMP = 66,
	LIGHT_EFFECT_OCEAN = 67,
	LIGHT_EFFECT_AURORA = 68,
	LIGHT_EFFECT_FOREST = 69,
	LIGHT_EFFECT_CLOUDS = 70,
	LIGHT_EFFECT_SUNSET = 71,
	LIGHT_EFFECT_STORM = 72,
	LIGHT_EFFECT_RAIN = 73,
	LIGHT_EFFECT_SNOW = 74,
	LIGHT_EFFECT_STARS = 75,
	LIGHT_EFFECT_METEOR_SHOWER = 76,
	LIGHT_EFFECT_FIREWORKS = 77,
	LIGHT_EFFECT_MATRIX = 78,
	LIGHT_EFFECT_BUBBLES = 79,
	LIGHT_EFFECT_HEAT_WAVE = 80,
	LIGHT_EFFECT_FIREFLIES = 81,

	// themes
	LIGHT_EFFECT_POLICE = 82,
	LIGHT_EFFECT_CHRISTMAS = 83,
	LIGHT_EFFECT_CANDY_CANE = 84,
	LIGHT_EFFECT_HALLOWEEN = 85,
	LIGHT_EFFECT_FAIRY_LIGHTS = 86,

	// palettes
	LIGHT_EFFECT_PARTY_FLOW = 87,
	LIGHT_EFFECT_PARTY_NOISE = 88,
	LIGHT_EFFECT_OCEAN_FLOW = 89,
	LIGHT_EFFECT_LAVA_FLOW = 90,
	LIGHT_EFFECT_FOREST_FLOW = 91,
	LIGHT_EFFECT_ICE_FLOW = 92,
	LIGHT_EFFECT_ICE_NOISE = 93,
	LIGHT_EFFECT_PASTEL_FLOW = 94,
	LIGHT_EFFECT_PASTEL_NOISE = 95,
	LIGHT_EFFECT_CYBER_FLOW = 96,
	LIGHT_EFFECT_CYBER_NOISE = 97,
	LIGHT_EFFECT_AUTUMN_FLOW = 98,
	LIGHT_EFFECT_AUTUMN_NOISE = 99,
	LIGHT_EFFECT_SUNSET_NOISE = 100,
};
