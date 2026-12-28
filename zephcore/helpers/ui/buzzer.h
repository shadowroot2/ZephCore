/*
 * ZephCore - PWM Buzzer with RTTTL Melody Playback
 * Copyright (c) 2025 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * Non-blocking RTTTL melody playback using Zephyr PWM API.
 * Notes scheduled via k_work_delayable on a dedicated work queue.
 */

#ifndef ZEPHCORE_BUZZER_H
#define ZEPHCORE_BUZZER_H

#include "haptic.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Predefined RTTTL melodies */

#define MELODY_STARTUP     "Startup:d=4,o=5,b=160:16c6,16e6,8g6"
#define MELODY_SHUTDOWN    "Shutdown:d=4,o=5,b=100:8g5,16e5,16c5"
/* Rising arpeggio: DFU entry must not sound like the falling shutdown. */
#define MELODY_DFU_ENTER   "dfu:d=4,o=5,b=140:8c5,8e5,8g5"
/* The hourly chime: two short high notes. */
#define MELODY_CHIME       "chime:d=16,o=6,b=180:e7,p,e7"
/* The stopwatch's full minute and the start or pause of a watch's stopwatch
 * or timer: one short beep. */
#define MELODY_PIK         "pik:d=32,o=7,b=200:e"
/* BLE OTA: a tone contour mimicking the word "Bluetooth". */
#define MELODY_OTA_ENTER   "ota:d=32,o=6,b=160:g5,d,c,8a5,p,c7,g,d,8a5,e7"
/* Tone contour mimicking the word "Navigation": Nav-i-ga-tion.
 * The tail repeats the buzz/leds-style rising and falling ending. */
#define MELODY_NAV_ON      "NAVon:d=32,o=6,b=320:16c6,16e6,16g6,16c7,8e7"
#define MELODY_NAV_OFF     "NAVof:d=32,o=6,b=320:8e7,16c7,16g6,16e6,16c6"
#define MELODY_HOME_SAVED  "hsav:d=16,o=6,b=200:8c6,8e6,8g6,8c7"
/* Sustained "Taaa daaaaa" arrival fanfare: two long tones, the second held. */
#define MELODY_ARRIVED     "tada:d=1,o=6,b=160:2g5,c6"
/* Falling "wrong way" alert. */
#define MELODY_WRONG       "wrng:d=16,o=6,b=240:8g6,8e6,8c6"
#define MELODY_MSG_CONTACT "MsgRcv3:d=4,o=6,b=200:32e,32g,32b,16c7"
#define MELODY_MSG_CHANNEL "kerplop:d=16,o=6,b=120:32g#,32c#"
#define MELODY_ACK         "ack:d=32,o=8,b=120:c"
#define MELODY_BUZZER_ON   "bon:d=16,o=7,b=200:c,p,c,p,c,p,p,8e"
#define MELODY_BUZZER_OFF  "bof:d=16,o=7,b=200:c,p,c,p,c,p,p,8g5"
/* Beep counts distinguish the toggle actions on every board: two for
 * Tracking, three for Navigate, four for LEDs, five for GPS — the T1000-E/M3 multi-tap counts —
 * six for Geo and seven for OFFGRID. */
#define MELODY_TRACKING_ON  "ton:d=16,o=7,b=200:c,p,c,p,p,8e"
#define MELODY_TRACKING_OFF "tof:d=16,o=7,b=200:c,p,c,p,p,8g5"
#define MELODY_GPS_ON       "gon:d=16,o=7,b=200:c,p,c,p,c,p,c,p,c,p,p,8e"
#define MELODY_GPS_OFF      "gof:d=16,o=7,b=200:c,p,c,p,c,p,c,p,c,p,p,8g5"
#define MELODY_LED_ON       "lon:d=16,o=7,b=200:c,p,c,p,c,p,c,p,p,8e"
#define MELODY_LED_OFF      "lof:d=16,o=7,b=200:c,p,c,p,c,p,c,p,p,8g5"
#define MELODY_GEO_ON       "geon:d=16,o=7,b=200:c,p,c,p,c,p,c,p,c,p,c,p,p,8e"
#define MELODY_GEO_OFF      "geof:d=16,o=7,b=200:c,p,c,p,c,p,c,p,c,p,c,p,p,8g5"
#define MELODY_OFFGRID_ON   "ogon:d=16,o=7,b=200:c,p,c,p,c,p,c,p,c,p,c,p,c,p,p,8e"
#define MELODY_OFFGRID_OFF  "ogof:d=16,o=7,b=200:c,p,c,p,c,p,c,p,c,p,c,p,c,p,p,8g5"
/* Any other on/off (a settings row, an alarm): the ending alone. */
#define MELODY_TOGGLE_ON    "tgon:d=16,o=7,b=200:8e"
#define MELODY_TOGGLE_OFF   "tgof:d=16,o=7,b=200:8g5"
/* Short Morse "TR" (- .-.), played after a location is queued. */
#define MELODY_TRACKING_SENT "TR:d=32,o=6,b=120:" \
	"16c6.,p,p,p,"                         /* T - */ \
	"c6,p,16c6.,p,c6"                     /* R .-. */
#define MELODY_SOS_CONFIRM "sok:d=16,o=7,b=200:c,p,e,p,g"
/* Short falling acknowledgement after a Fall alarm is cancelled. */
#define MELODY_FALL_CANCELED "fcan:d=16,o=7,b=220:g,e,c"
/* The Super Mario Bros. theme — the find-me tune: the intro, the A phrase
 * twice, then the B phrase.  Eighths at 200 bpm (150 ms, the game's pace),
 * 16 to a bar; a held note keeps its length in the rests after it.  The
 * triplet notes are sixths (200 ms), three in the time of four eighths. */
#define MELODY_FINDME      "mario:d=8,o=5,b=200:" \
	"e5,e5,p,e5,p,c5,e5,p,g5,p,p,p,g4,p,p,p," \
	"c5,p,p,g4,p,p,e4,p,p,a4,p,b4,p,a#4,a4,p," \
	"6g4,6e5,6g5,a5,p,f5,g5,p,e5,p,c5,d5,b4,p,p," \
	"c5,p,p,g4,p,p,e4,p,p,a4,p,b4,p,a#4,a4,p," \
	"6g4,6e5,6g5,a5,p,f5,g5,p,e5,p,c5,d5,b4,p,p," \
	"p,p,g5,f#5,f5,d#5,p,e5,p,g#4,a4,c5,p,a4,c5,d5," \
	"p,p,g5,f#5,f5,d#5,p,e5,p,c6,p,c6,c6,p,p,p," \
	"p,p,g5,f#5,f5,d#5,p,e5,p,g#4,a4,c5,p,a4,c5,d5," \
	"p,p,4d#5.,4d5.,1c5"
/* Morse "SOS" (... --- ...), played after the message is transmitted. */
#define MELODY_SOS         "SOS:d=32,o=6,b=120:" \
                           "c6,p,c6,p,c6,p,p,p,"              /* S ... */ \
                           "16c6.,p,16c6.,p,16c6.,p,p,p,"     /* O --- */ \
                           "c6,p,c6,p,c6"                      /* S ... */

/**
 * Initialize buzzer from devicetree ('buzzer' alias → pwm-leds).
 * Optional 'buzzer-enable' alias for amplifier power gating.
 * @return 0 on success, -ENODEV if no buzzer in DT, negative errno on failure
 */
int buzzer_init(void);

/**
 * Play an RTTTL melody string (non-blocking). Stops any current melody.
 * No-op if quiet. String must remain valid until melody completes.
 */
void buzzer_play(const char *rtttl);

/**
 * Play a melody regardless of user mute and the temporary low-battery mute.
 * Intended only for an explicitly requested physical-location alert.
 */
void buzzer_play_force(const char *rtttl);

/** As buzzer_play(), with @p effect for the vibration. */
void buzzer_play_with(const char *rtttl, enum haptic_effect effect);

/** The same for an SOS: the vibration comes in night mode too. */
void buzzer_play_sos(const char *rtttl, enum haptic_effect effect);

/** An SOS or a fall alarm is cancelled: its melody past the mute, with a long
 * vibration. */
void buzzer_play_canceled(void);

/** A new message: a long vibration, and with @p sound its melody as
 * buzzer_play(). No sound while an app is connected to show the message. */
void buzzer_play_msg(const char *rtttl, bool sound);

/** A long tune (an alarm, findme) past the mute, the motor on its beat past
 * the notification mode; with @p light the LEDs and the backlight too;
 * with @p any_key a press of any key ends it (buzzer_tune_input()) and the
 * backlight blinks at full brightness. */
void buzzer_play_tune(const char *rtttl, bool light, bool any_key);

/** The one-button on/off actions, in the order of their beep counts. */
enum buzzer_toggle {
	BUZZER_TRACKING,
	BUZZER_SOUND,
	BUZZER_LEDS,
	BUZZER_GPS,
};

/* Speech instead of beeps ("voice"); CONFIG_ZEPHCORE_UI_VOICE only. */
void buzzer_set_voice(bool on);
bool buzzer_voice_on(void);

/**
 * Confirm an on/off action by its melody, or in words when buzzer_voice_on()
 * (CONFIG_ZEPHCORE_UI_VOICE_CLOCK).
 * No-op if quiet, as buzzer_play().
 */
void buzzer_play_toggle(enum buzzer_toggle what, bool on);

/** The hourly chime: beeps, or the hour in words when buzzer_voice_on(). No-op if quiet. */
void buzzer_play_chime(int hour);

/**
 * Say the time (CONFIG_ZEPHCORE_UI_VOICE_CLOCK), past the mute: the user asked.
 * minute_of_day is local, or -1 if the clock is not set.
 */
void buzzer_say_time(int minute_of_day);

/** Say an on/off action, past the mute: buzzer_play_toggle() has checked it. */
void buzzer_say_toggle(enum buzzer_toggle what, bool on);

/**
 * Say the charge, 0..100 %. No-op with the voice off, when muted, at night and
 * over another sound; a low battery does not silence it.
 */
void buzzer_say_charge(int pct);

/** Cut a phrase short; a melody plays on. */
void buzzer_stop_voice(void);

/**
 * The UI's key events, from the input thread: a press ends findme.
 * @return true for an event the UI must ignore, as part of that press.
 */
bool buzzer_tune_input(uint16_t code, bool down);

/** Stop current melody and silence the buzzer. */
void buzzer_stop(void);

/**
 * Set quiet mode. Stops current melody and gates amplifier power.
 * When quiet, buzzer_play() becomes a no-op.
 */
void buzzer_set_quiet(bool quiet);

/** @return true if muted: by the user, for low battery or at night */
bool buzzer_is_quiet(void);

/** @return true if the user preference is muted, ignoring automatic overrides. */
bool buzzer_is_user_quiet(void);

/**
 * Temporarily silence the buzzer for low battery without changing the user's
 * persisted preference. Clearing the override restores that preference.
 */
void buzzer_set_low_battery_quiet(bool quiet);

/**
 * Set quiet mode without interrupting the current melody.
 * In-progress melody plays to completion; future plays suppressed.
 */
void buzzer_set_quiet_deferred(bool quiet);

/** @return true if a melody is currently playing */
bool buzzer_is_playing(void);

#ifdef __cplusplus
}
#endif

#endif /* ZEPHCORE_BUZZER_H */
