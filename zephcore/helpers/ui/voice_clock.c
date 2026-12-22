/*
 * ZephCore - speech on the buzzer
 * Copyright (c) 2026 ZephCore
 * SPDX-License-Identifier: MIT
 *
 * The Zephyr PWM API sets one duty at a time. Speech needs a new duty every
 * sample, so it plays from RAM by EasyDMA on pwm3, a second PWM no board
 * uses; the buzzer's pin moves there for the phrase.
 */

#include "voice_clock.h"
#include "voice_clock_data.h"

#include <zephyr/devicetree.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>
#include <hal/nrf_gpio.h>
#include <hal/nrf_pwm.h>

#define BUZZER_NODE DT_ALIAS(buzzer)
#define BUZZER_PWM  ((NRF_PWM_Type *)DT_REG_ADDR(DT_PWMS_CTLR(BUZZER_NODE)))
#define BUZZER_CH   DT_PWMS_CHANNEL(BUZZER_NODE)
#define VOICE_NODE  DT_NODELABEL(pwm3)
#define VOICE_PWM   ((NRF_PWM_Type *)DT_REG_ADDR(VOICE_NODE))

BUILD_ASSERT(ARRAY_SIZE(voice_offset) ==
	     (IS_ENABLED(CONFIG_ZEPHCORE_UI_VOICE_CLOCK) ? VOICE_WORDS : VOICE_HOUR_WORDS) + 1);

/* 16 MHz / 250 = 64 kHz, above hearing; four periods a sample = 16 kHz. */
#define TOP           250
#define SAMPLE_REPEAT 3
#define BUF_SAMPLES   256
#define GAP_SAMPLES   640	/* 40 ms between words */

static uint16_t bufs[2][BUF_SAMPLES];
static uint8_t phrase[VOICE_PHRASE_MAX];
static int phrase_len;
static int phrase_at;
static uint32_t nibble;		/* in voice_data */
static uint32_t gap;		/* silent samples left */
static struct voice_adpcm adpcm;
static int idle_bufs;		/* silent buffers since the phrase ended */
static void (*done_cb)(void);
static uint32_t buzzer_pin;
static bool running;

static int16_t next_sample(void)
{
	if (gap > 0) {
		gap--;
		return 0;
	}
	if (phrase_at >= phrase_len) {
		return 0;
	}

	uint8_t byte = voice_data[nibble / 2];
	int16_t v = voice_adpcm_step(&adpcm, (nibble & 1) ? byte >> 4 : byte & 0x0f);

	if (++nibble == voice_offset[phrase[phrase_at] + 1] * 2) {
		adpcm = (struct voice_adpcm){0};
		gap = GAP_SAMPLES;
		if (++phrase_at < phrase_len) {
			nibble = voice_offset[phrase[phrase_at]] * 2;
		}
	}
	return v;
}

static void fill(uint16_t *buf)
{
	if (phrase_at >= phrase_len && gap == 0) {
		idle_bufs++;
	}
	for (int i = 0; i < BUF_SAMPLES; i++) {
		int32_t duty = TOP / 2 + next_sample() * (TOP / 2 - 1) / 32768;

		buf[i] = (uint16_t)duty | BIT(15);	/* high for duty, as the buzzer's PWM */
	}
}

static void voice_isr(const void *arg)
{
	ARG_UNUSED(arg);

	for (int i = 0; i < 2; i++) {
		nrf_pwm_event_t ev = i == 0 ? NRF_PWM_EVENT_SEQEND0 : NRF_PWM_EVENT_SEQEND1;

		if (nrf_pwm_event_check(VOICE_PWM, ev)) {
			nrf_pwm_event_clear(VOICE_PWM, ev);
			fill(bufs[i]);
		}
	}
	/* Both buffers are silent: the last word is out. */
	if (idle_bufs >= 2) {
		nrf_pwm_int_disable(VOICE_PWM, NRF_PWM_INT_SEQEND0_MASK | NRF_PWM_INT_SEQEND1_MASK);
		done_cb();
	}
}

void voice_pwm_start(const uint8_t *words, int count, void (*done)(void))
{
	phrase_len = MIN(count, VOICE_PHRASE_MAX);
	memcpy(phrase, words, phrase_len);
	phrase_at = 0;
	nibble = voice_offset[phrase[0]] * 2;
	gap = 0;
	adpcm = (struct voice_adpcm){0};
	idle_bufs = 0;
	done_cb = done;
	fill(bufs[0]);
	fill(bufs[1]);

	buzzer_pin = nrf_pwm_pin_get(BUZZER_PWM, BUZZER_CH);
	nrf_pwm_pin_set(BUZZER_PWM, BUZZER_CH, NRF_PWM_PIN_NOT_CONNECTED);

	const uint32_t pins[NRF_PWM_CHANNEL_COUNT] = {
		buzzer_pin, NRF_PWM_PIN_NOT_CONNECTED, NRF_PWM_PIN_NOT_CONNECTED, NRF_PWM_PIN_NOT_CONNECTED,
	};

	nrf_pwm_pins_set(VOICE_PWM, pins);
	nrf_pwm_enable(VOICE_PWM);
	nrf_pwm_configure(VOICE_PWM, NRF_PWM_CLK_16MHz, NRF_PWM_MODE_UP, TOP);
	nrf_pwm_decoder_set(VOICE_PWM, NRF_PWM_LOAD_COMMON, NRF_PWM_STEP_AUTO);
	/* The two buffers in turn, 35 minutes of them: the end is ours to call. */
	nrf_pwm_loop_set(VOICE_PWM, UINT16_MAX);
	nrf_pwm_shorts_set(VOICE_PWM, 0);
	for (uint8_t i = 0; i < 2; i++) {
		const nrf_pwm_sequence_t seq = {
			.values.p_common = bufs[i],
			.length = BUF_SAMPLES,
			.repeats = SAMPLE_REPEAT,
		};

		nrf_pwm_sequence_set(VOICE_PWM, i, &seq);
	}
	nrf_pwm_event_clear(VOICE_PWM, NRF_PWM_EVENT_SEQEND0);
	nrf_pwm_event_clear(VOICE_PWM, NRF_PWM_EVENT_SEQEND1);
	nrf_pwm_event_clear(VOICE_PWM, NRF_PWM_EVENT_STOPPED);

	IRQ_CONNECT(DT_IRQN(VOICE_NODE), DT_IRQ(VOICE_NODE, priority), voice_isr, NULL, 0);
	irq_enable(DT_IRQN(VOICE_NODE));
	nrf_pwm_int_enable(VOICE_PWM, NRF_PWM_INT_SEQEND0_MASK | NRF_PWM_INT_SEQEND1_MASK);
	running = true;
	nrf_pwm_task_trigger(VOICE_PWM, NRF_PWM_TASK_SEQSTART0);
}

void voice_pwm_stop(void)
{
	if (!running) {
		return;
	}
	running = false;
	irq_disable(DT_IRQN(VOICE_NODE));
	nrf_pwm_int_disable(VOICE_PWM, NRF_PWM_INT_SEQEND0_MASK | NRF_PWM_INT_SEQEND1_MASK);
	nrf_pwm_task_trigger(VOICE_PWM, NRF_PWM_TASK_STOP);
	/* It stops at the end of a 16 us period. */
	(void)WAIT_FOR(nrf_pwm_event_check(VOICE_PWM, NRF_PWM_EVENT_STOPPED), 1000, k_busy_wait(5));
	nrf_pwm_disable(VOICE_PWM);
	nrf_pwm_pin_set(VOICE_PWM, 0, NRF_PWM_PIN_NOT_CONNECTED);
	nrf_gpio_pin_write(buzzer_pin, 0);
	nrf_pwm_pin_set(BUZZER_PWM, BUZZER_CH, buzzer_pin);
}
