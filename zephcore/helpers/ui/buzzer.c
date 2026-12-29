/*
 * ZephCore - PWM Buzzer with RTTTL Melody Playback
 * Copyright (c) 2025 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Non-blocking RTTTL parser using Zephyr PWM API.
 * Each note is scheduled via k_work_delayable on a dedicated work queue
 * so flash/BLE/filesystem operations can't delay note timing.
 *
 * RTTTL Format: "Name:d=D,o=O,b=B:note,note,..."
 *   D = default duration (1,2,4,8,16,32)
 *   O = default octave (4-7)
 *   B = tempo in BPM
 *   note = [duration]<pitch>[#][.][octave]
 *   pitch = c,d,e,f,g,a,b,p (p = pause/rest)
 */

#include "buzzer.h"
#include "haptic.h"
#include "new_year.h"
#include <helpers/tune_key.h>
#include "buzzer_gate.h"
#include "display.h"
#include "led_gate.h"
#include "ui_task.h"
#ifdef CONFIG_ZEPHCORE_UI_VOICE
#include "ui_mesh_actions.h"
#include "voice_clock.h"
#endif

#include <zephyr/device.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/regulator.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(buzzer, CONFIG_ZEPHCORE_BOARD_LOG_LEVEL);

/* Dedicated work queue — high priority prevents flash/BLE/FS delays */
#define BUZZER_WQ_STACK_SIZE 512
#define BUZZER_WQ_PRIORITY   2  /* above default wq (~10+) */

K_THREAD_STACK_DEFINE(buzzer_wq_stack, BUZZER_WQ_STACK_SIZE);
static struct k_work_q buzzer_wq;

/* Safety watchdog: auto-silence if note handler stalls */
#define BUZZER_TONE_MAX_MS  2000

/* ========== Note Frequency Table ========== */
/* Frequencies for octave 4 (middle C = C4 = 262 Hz) */
/* Index: C=0, C#=1, D=2, D#=3, E=4, F=5, F#=6, G=7, G#=8, A=9, A#=10, B=11 */
static const uint16_t note_freq_o4[] = {
	262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494
};

/* ========== Buzzer Context ========== */
struct buzzer_ctx {
	struct pwm_dt_spec pwm;
	const struct device *enable_reg; /* Optional regulator for buzzer amp */
	struct k_work_delayable note_work;
	struct k_work_delayable safety_work; /* Auto-silence watchdog */

	/* RTTTL parser state */
	const char *melody;       /* Current position in RTTTL string */
	uint16_t default_dur;     /* Default note duration (1,2,4,8,16,32) */
	uint8_t  default_oct;     /* Default octave (4-7) */
	uint16_t bpm;             /* Beats per minute */
	uint32_t whole_note_ms;   /* Duration of a whole note in ms */

	bool quiet;              /* User preference */
	bool low_battery_quiet;  /* Temporary automatic power-saving override */
	bool playing;
	bool beat;               /* The motor follows the notes */
	bool light;              /* and the LED and the backlight */
	bool any_key;            /* Any key ends it */
	bool initialized;
};

static struct buzzer_ctx ctx;

/* ========== RTTTL Parser Helpers ========== */

static int parse_number(const char **p)
{
	int num = 0;

	while (**p >= '0' && **p <= '9') {
		num = num * 10 + (**p - '0');
		(*p)++;
	}
	return num;
}

static void skip_whitespace(const char **p)
{
	while (**p == ' ' || **p == '\t') {
		(*p)++;
	}
}

/**
 * Parse the RTTTL header: "Name:d=D,o=O,b=B:"
 * Sets defaults and advances pointer past the second colon.
 */
static bool parse_header(const char *rtttl)
{
	const char *p = rtttl;

	/* Skip name (everything before first ':') */
	while (*p && *p != ':') {
		p++;
	}
	if (!*p) {
		return false;
	}
	p++; /* skip ':' */

	/* Parse default values section */
	ctx.default_dur = 4;
	ctx.default_oct = 6;
	ctx.bpm = 63;

	while (*p && *p != ':') {
		skip_whitespace(&p);
		char key = tolower((unsigned char)*p);

		p++;
		if (*p == '=') {
			p++;
		}

		int val = parse_number(&p);

		switch (key) {
		case 'd':
			ctx.default_dur = val;
			break;
		case 'o':
			ctx.default_oct = val;
			break;
		case 'b':
			ctx.bpm = val;
			break;
		}

		if (*p == ',') {
			p++;
		}
	}

	if (!*p) {
		return false;
	}
	p++; /* skip second ':' */

	ctx.melody = p;
	/* Whole note = 4 beats. At B bpm, one beat = 60000/B ms */
	ctx.whole_note_ms = (60000UL * 4) / ctx.bpm;

	return true;
}

/**
 * Parse the next note from the melody string.
 * Returns frequency in Hz (0 for rest) and duration in ms.
 * Returns false if no more notes.
 */
static bool parse_next_note(uint16_t *freq_hz, uint32_t *dur_ms)
{
	const char *p = ctx.melody;

	skip_whitespace(&p);

	if (!*p) {
		return false;
	}

	/* Parse optional duration */
	uint16_t dur = parse_number(&p);

	if (dur == 0) {
		dur = ctx.default_dur;
	}

	/* Parse note letter */
	skip_whitespace(&p);
	char note = tolower((unsigned char)*p);

	if (!note) {
		return false;
	}
	p++;

	/* Map note letter to semitone index */
	int semitone = -1;
	bool is_rest = false;

	switch (note) {
	case 'c': semitone = 0;  break;
	case 'd': semitone = 2;  break;
	case 'e': semitone = 4;  break;
	case 'f': semitone = 5;  break;
	case 'g': semitone = 7;  break;
	case 'a': semitone = 9;  break;
	case 'b': semitone = 11; break;
	case 'p': is_rest = true; break;
	default:
		/* Unknown note, skip */
		while (*p && *p != ',' && *p != ':') {
			p++;
		}
		if (*p == ',') {
			p++;
		}
		ctx.melody = p;
		*freq_hz = 0;
		*dur_ms = ctx.whole_note_ms / dur;
		return true;
	}

	/* Check for sharp (#) */
	if (*p == '#') {
		semitone++;
		p++;
	}

	/* Check for dotted note */
	bool dotted = false;

	if (*p == '.') {
		dotted = true;
		p++;
	}

	/* Parse optional octave */
	uint8_t oct = 0;
	if (*p >= '0' && *p <= '9') {
		oct = parse_number(&p);
	} else {
		oct = ctx.default_oct;
	}

	/* Check for dotted note after octave too */
	if (*p == '.') {
		dotted = true;
		p++;
	}

	/* Calculate duration */
	uint32_t note_dur = ctx.whole_note_ms / dur;

	if (dotted) {
		note_dur += note_dur / 2;
	}
	*dur_ms = note_dur;

	/* Calculate frequency */
	if (is_rest) {
		*freq_hz = 0;
	} else {
		/* Base freq from octave 4, shift by octave difference */
		uint32_t f = note_freq_o4[semitone % 12];
		int oct_diff = (int)oct - 4;

		if (oct_diff > 0) {
			f <<= oct_diff;
		} else if (oct_diff < 0) {
			f >>= (-oct_diff);
		}
		*freq_hz = (uint16_t)f;
	}

	/* Skip comma separator */
	if (*p == ',') {
		p++;
	}
	ctx.melody = p;

	return true;
}

/* ========== Amplifier Enable/Disable ========== */

static void buzzer_amp_on(void)
{
	if (ctx.enable_reg) {
		regulator_enable(ctx.enable_reg);
	}
}

static void buzzer_amp_off(void)
{
	if (ctx.enable_reg) {
		regulator_disable(ctx.enable_reg);
	}
}

/* ========== PWM Control ========== */

static void buzzer_set_tone(uint16_t freq_hz)
{
	if (!ctx.initialized) {
		return;
	}

#if DT_HAS_ALIAS(buzzer)
	if (freq_hz == 0) {
		/* Silence - set duty cycle to 0 */
		pwm_set_dt(&ctx.pwm, PWM_HZ(1000), 0);
	} else {
		/* Set PWM to desired frequency with 50% duty cycle */
		uint32_t period_ns = 1000000000UL / freq_hz;
		pwm_set_dt(&ctx.pwm, period_ns, period_ns / 2);
	}
#endif
}

static void buzzer_silence(void)
{
	buzzer_set_tone(0);
}

/* ========== Safety Watchdog ========== */

/**
 * Auto-silence handler: kills PWM if a note has been playing too long.
 * This is a safety net for crashes or workqueue stalls — the PWM hardware
 * is autonomous and keeps driving the pin until explicitly stopped.
 */
static void safety_work_handler(struct k_work *work)
{
	if (ctx.playing) {
		LOG_WRN("safety timeout — silencing stuck tone");
		ctx.playing = false;
		buzzer_silence();
		buzzer_amp_off();
	}
}

/* ========== Beat ========== */

#define BEAT_LONG_MS 500 /* a note this long holds the motor, a shorter one clicks */
#define BEAT_GAP_MS  80  /* between a held note and the next */

/* On the system workqueue: buzzer_wq has no stack for the motor's bus. */
static void beat_work_handler(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(beat_work, beat_work_handler);
static atomic_t beat_ms; /* length of the note to play, 0 to end a held one */

static void beat_work_handler(struct k_work *work)
{
	ARG_UNUSED(work);
	const int ms = (int)atomic_set(&beat_ms, 0);

	if (ms != 0 && ctx.light) {
		ui_led_beat(ms, ctx.any_key);
	}
	if (ms == 0) {
		haptic_stop();
	} else if (ms < BEAT_LONG_MS) {
		haptic_alert(HAPTIC_CLICK);
	} else {
		haptic_alert(HAPTIC_LONG);
		k_work_reschedule(&beat_work, K_MSEC(ms - BEAT_GAP_MS));
	}
}

/* ========== Note Work Handler ========== */

static void note_work_handler(struct k_work *work)
{
	uint16_t freq;
	uint32_t dur_ms;

	if (!ctx.playing) {
		buzzer_silence();
		buzzer_amp_off();
		k_work_cancel_delayable(&ctx.safety_work);
		return;
	}

	if (!parse_next_note(&freq, &dur_ms)) {
		/* Melody complete */
		buzzer_silence();
		buzzer_amp_off();
		ctx.playing = false;
		ctx.beat = false;
		k_work_cancel_delayable(&ctx.safety_work);
		return;
	}

	/* Play this note */
	buzzer_set_tone(freq);
	if (ctx.beat && freq != 0) {
		atomic_set(&beat_ms, dur_ms);
		k_work_reschedule(&beat_work, K_NO_WAIT);
	}

	/* Reset safety watchdog — if the next note_work doesn't fire
	 * within BUZZER_TONE_MAX_MS, the safety handler kills the PWM. */
	k_work_reschedule_for_queue(&buzzer_wq, &ctx.safety_work,
				    K_MSEC(BUZZER_TONE_MAX_MS));

	/* Schedule next note after this note's duration */
	k_work_reschedule_for_queue(&buzzer_wq, &ctx.note_work,
				    K_MSEC(dur_ms));
}

/* ========== Speech ========== */

#ifdef CONFIG_ZEPHCORE_UI_VOICE
/* Guards the phrase and the player: started on buzzer_wq, stopped from any
 * thread. ctx.playing is set with voice_active, so a melody stops the phrase. */
static K_MUTEX_DEFINE(voice_lock);
static bool voice_active;
static uint8_t voice_words[VOICE_PHRASE_MAX];
static int voice_count;
static bool voice_enabled = true;

static void voice_end(void)
{
	k_mutex_lock(&voice_lock, K_FOREVER);
	if (voice_active) {
		voice_active = false;
		voice_pwm_stop();
		ctx.playing = false;
		buzzer_amp_off();
	}
	k_mutex_unlock(&voice_lock);
}

static void voice_done_handler(struct k_work *work)
{
	voice_end();
}
static K_WORK_DEFINE(voice_done_work, voice_done_handler);

static void voice_done(void)
{
	k_work_submit_to_queue(&buzzer_wq, &voice_done_work);
}

static void voice_start_handler(struct k_work *work)
{
	k_mutex_lock(&voice_lock, K_FOREVER);
	if (voice_active) {
		voice_pwm_stop();
		voice_pwm_start(voice_words, voice_count, voice_done);
	}
	k_mutex_unlock(&voice_lock);
}
static K_WORK_DELAYABLE_DEFINE(voice_start_work, voice_start_handler);
#endif

/* ========== Public API ========== */

int buzzer_init(void)
{
	haptic_init();

#if DT_HAS_ALIAS(buzzer)
	/* PWM spec from the pwm-leds buzzer node. Do not assume the PWM
	 * controller is named pwm0; ESP32 LEDC boards expose it as ledc0. */
	ctx.pwm = (struct pwm_dt_spec)PWM_DT_SPEC_GET(DT_ALIAS(buzzer));

	if (!pwm_is_ready_dt(&ctx.pwm)) {
		LOG_ERR("PWM device not ready");
		return -ENODEV;
	}
#else
	/* A motor or a backlight alone: melodies run silently, for their length. */
	if (!haptic_available() && !MC_DISPLAY_HAS_BACKLIGHT) {
		return -ENODEV;
	}
#endif

	/* Check for optional buzzer enable regulator (power gate for amplifier) */
	ctx.enable_reg = NULL;
	if (DT_HAS_ALIAS(buzzer_enable)) {
		const struct device *en_dev = DEVICE_DT_GET_OR_NULL(DT_ALIAS(buzzer_enable));
		if (en_dev && device_is_ready(en_dev)) {
			ctx.enable_reg = en_dev;
			LOG_INF("buzzer enable regulator detected");
		}
	}

	/* Start dedicated buzzer work queue */
	k_work_queue_init(&buzzer_wq);
	k_work_queue_start(&buzzer_wq, buzzer_wq_stack,
			   K_THREAD_STACK_SIZEOF(buzzer_wq_stack),
			   BUZZER_WQ_PRIORITY,
			   &(const struct k_work_queue_config){ .name = "buzzer_wq" });

	k_work_init_delayable(&ctx.note_work, note_work_handler);
	k_work_init_delayable(&ctx.safety_work, safety_work_handler);

	ctx.quiet = true;  /* Start quiet like Arduino */
	ctx.playing = false;
	ctx.initialized = true;

	/* Ensure buzzer is silent and amp off on init */
	buzzer_silence();
	buzzer_amp_off();

	LOG_INF("buzzer initialized (PWM, dedicated wq)");
	return 0;
}

static void melody_stop(void);

static void melody_start(const char *rtttl, bool force, bool beat, bool light, bool any_key)
{
	if (!ctx.initialized) {
		return;
	}

	/* Stop any current melody */
	if (ctx.playing) {
		melody_stop();
	}

	if (!force && buzzer_is_quiet()) {
		return;
	}

	if (!rtttl || !*rtttl) {
		return;
	}

	/* Parse RTTTL header */
	if (!parse_header(rtttl)) {
		LOG_WRN("invalid RTTTL format");
		return;
	}

	ctx.playing = true;
	ctx.beat = beat;
	ctx.light = light;
	ctx.any_key = any_key;

	/* Enable buzzer amplifier power */
	buzzer_amp_on();

	/* Start playing first note immediately on dedicated wq */
	k_work_reschedule_for_queue(&buzzer_wq, &ctx.note_work, K_NO_WAIT);
}

static void buzzer_play_internal(const char *rtttl, bool force)
{
	melody_start(rtttl, force, false, false, false);
}

/* The motor is silent where the sound is: at a low battery and at night. */
static bool vibration_muted(void)
{
	return ctx.low_battery_quiet || zephcore_night_active();
}

static void vibrate(enum haptic_effect effect)
{
	if (!vibration_muted()) {
		haptic_pulse(effect);
	}
}

void buzzer_play(const char *rtttl)
{
	vibrate(HAPTIC_CLICK);
	buzzer_play_internal(rtttl, false);
}

void buzzer_play_force(const char *rtttl)
{
	haptic_pulse(HAPTIC_CLICK);
	buzzer_play_internal(rtttl, true);
}

void buzzer_play_with(const char *rtttl, enum haptic_effect effect)
{
	vibrate(effect);
	buzzer_play_internal(rtttl, false);
}

void buzzer_play_sos(const char *rtttl, enum haptic_effect effect)
{
	if (!ctx.low_battery_quiet) {
		haptic_pulse(effect);
	}
	buzzer_play_internal(rtttl, false);
}

void buzzer_play_canceled(void)
{
	haptic_pulse(HAPTIC_LONG);
	buzzer_play_internal(MELODY_FALL_CANCELED, true);
}

void buzzer_play_msg(const char *rtttl, bool sound)
{
	vibrate(HAPTIC_LONG);
	if (sound) {
		buzzer_play_internal(rtttl, false);
	}
}

void buzzer_play_tune(const char *rtttl, bool light, bool any_key)
{
	melody_start(rtttl, true, true, light, any_key);
}

#ifdef CONFIG_ZEPHCORE_UI_VOICE
static void voice_say(const uint8_t *words, int count)
{
	if (!ctx.initialized) {
		return;
	}
	melody_stop();

	k_mutex_lock(&voice_lock, K_FOREVER);
	memcpy(voice_words, words, count);
	voice_count = count;
	voice_active = true;
	ctx.playing = true;
	buzzer_amp_on();
	k_mutex_unlock(&voice_lock);
	/* The buzzer's PWM stops at the end of its period, under 10 ms. */
	k_work_reschedule_for_queue(&buzzer_wq, &voice_start_work, K_MSEC(10));
}

void buzzer_set_voice(bool on)
{
	voice_enabled = on;
}

bool buzzer_voice_on(void)
{
	return voice_enabled;
}

#ifdef CONFIG_ZEPHCORE_UI_VOICE_CLOCK
void buzzer_say_time(int minute_of_day)
{
	uint8_t words[VOICE_PHRASE_MAX] = {VOICE_UNSET};
	int count = minute_of_day < 0 ? 1 : voice_time(minute_of_day, words);

	voice_say(words, count);
}

void buzzer_say_toggle(enum buzzer_toggle what, bool on)
{
	const uint8_t words[] = {VOICE_TOGGLE + what, on ? VOICE_ON : VOICE_OFF};

	voice_say(words, ARRAY_SIZE(words));
}

void buzzer_say_charge(int pct)
{
	uint8_t words[VOICE_PHRASE_MAX];

	if (voice_enabled && !ctx.quiet && !zephcore_night_active() && !ctx.playing) {
		voice_say(words, voice_percent(pct, words));
	}
}

void buzzer_stop_voice(void)
{
	voice_end();
}
#endif
#endif

void buzzer_play_chime(int hour)
{
	vibrate(HAPTIC_DOUBLE);
#ifdef CONFIG_ZEPHCORE_UI_VOICE
	if (voice_enabled) {
		uint8_t words[VOICE_PHRASE_MAX];

		if (!buzzer_is_quiet()) {
			voice_say(words, voice_time(hour * 60, words));
		}
		return;
	}
#endif
	buzzer_play_internal(MELODY_CHIME, false);
}

void buzzer_play_toggle(enum buzzer_toggle what, bool on)
{
	/* As many clicks as beeps: the taps of the action, two for tracking. */
	if (!vibration_muted()) {
		haptic_pulse_toggle((int)what + 2, on);
	}
#ifdef CONFIG_ZEPHCORE_UI_VOICE_CLOCK
	if (voice_enabled) {
		if (!buzzer_is_quiet()) {
			mesh_say_toggle(what, on);
		}
		return;
	}
#endif
	static const char *const melodies[][2] = {
		[BUZZER_TRACKING] = {MELODY_TRACKING_OFF, MELODY_TRACKING_ON},
		[BUZZER_SOUND] = {MELODY_BUZZER_OFF, MELODY_BUZZER_ON},
		[BUZZER_LEDS] = {MELODY_LED_OFF, MELODY_LED_ON},
		[BUZZER_GPS] = {MELODY_GPS_OFF, MELODY_GPS_ON},
	};

	buzzer_play_internal(melodies[what][on], false);
}

/* Leaves the motor alone: the caller may have started an effect of its own. */
static void melody_stop(void)
{
	if (!ctx.initialized) {
		return;
	}

#ifdef CONFIG_ZEPHCORE_UI_VOICE
	voice_end();
#endif

	ctx.playing = false;
	ctx.beat = false;
	ctx.any_key = false;
	k_work_cancel_delayable(&beat_work);
	k_work_cancel_delayable(&ctx.note_work);
	k_work_cancel_delayable(&ctx.safety_work);
	buzzer_silence();
	buzzer_amp_off();
}

void buzzer_stop(void)
{
	const bool beat = ctx.beat;

	melody_stop();
	if (beat) {
		haptic_stop();
	}
}

bool buzzer_tune_input(uint16_t code, bool down)
{
	static struct tune_key key;
	const bool findme = ctx.playing && ctx.any_key;

	/* The GPS switch is no press. */
	if (code == INPUT_KEY_G ||
	    !tune_key_take(&key, findme || new_year_playing(), code, down, k_uptime_get_32())) {
		return false;
	}
	new_year_stop();
	if (findme) {
		buzzer_stop();
	}
	return true;
}

void buzzer_set_quiet(bool quiet)
{
	ctx.quiet = quiet;

	if (quiet) {
		if (ctx.playing) {
			buzzer_stop();
		} else {
			/* Ensure amp is off even if not playing */
			buzzer_silence();
			buzzer_amp_off();
		}
	}

	LOG_INF("buzzer %s", quiet ? "muted" : "enabled");
}

void buzzer_set_quiet_deferred(bool quiet)
{
	/* Set the flag but don't stop the current melody.
	 * The melody will play out via note_work_handler (which doesn't
	 * check quiet). Future buzzer_play() calls will check ctx.quiet
	 * and become no-ops. */
	ctx.quiet = quiet;
	LOG_INF("buzzer %s (deferred)", quiet ? "muted" : "enabled");
}

/* Strong overrides of the weak stubs in helpers/buzzer_gate.c */

void zephcore_buzzer_apply(uint8_t mode, bool deferred)
{
	bool quiet = !zephcore_buzzer_mode_audible(mode);

	if (quiet && deferred) {
		buzzer_set_quiet_deferred(true);
	} else {
		buzzer_set_quiet(quiet);
	}

	haptic_set_enabled(mode == ZEPHCORE_BUZZER_ON ||
			   mode == ZEPHCORE_BUZZER_VIBRATE, deferred);
}

bool zephcore_buzzer_has_vibrate(void)
{
	return DT_HAS_ALIAS(buzzer) && haptic_available();
}

bool buzzer_is_quiet(void)
{
	return ctx.quiet || ctx.low_battery_quiet || zephcore_night_active();
}

bool buzzer_is_user_quiet(void)
{
	return ctx.quiet;
}

void buzzer_set_low_battery_quiet(bool quiet)
{
	if (ctx.low_battery_quiet == quiet) {
		return;
	}

	ctx.low_battery_quiet = quiet;
	if (quiet && ctx.initialized) {
		/* Stop a current alert immediately: at a critically low charge it is
		 * more useful to preserve the remaining runtime than finish a melody. */
		buzzer_stop();
	}
	LOG_INF("buzzer low-battery override %s", quiet ? "enabled" : "cleared");
}

bool buzzer_is_playing(void)
{
	return ctx.playing;
}
