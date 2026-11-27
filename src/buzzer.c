#include "buzzer.h"

#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "pico/stdlib.h"
#include "pico/time.h"

#define PIN_BUZZER PRESTO_BUZZER_PIN

static uint slice, chan;
static uint8_t volume = 50;
static const note_t *seq;
static alarm_id_t alarm;
static note_t single[2];

static void set_freq(uint16_t freq) {
    if (freq < 50 || volume == 0) {
        pwm_set_chan_level(slice, chan, 0);
        return;
    }
    uint32_t sys = clock_get_hz(clk_sys);
    uint32_t div = sys / ((uint32_t)freq * 65536u) + 1; // keeps wrap < 65536
    uint32_t wrap = sys / (div * freq) - 1;
    pwm_set_clkdiv_int_frac(slice, div, 0);
    pwm_set_wrap(slice, wrap);
    // volume 100 % = 50 % duty (loudest for a piezo)
    pwm_set_chan_level(slice, chan, (wrap * volume) / 200);
}

static int64_t step(alarm_id_t id, void *user) {
    if (!seq || seq->ms == 0) {
        pwm_set_chan_level(slice, chan, 0);
        seq = NULL;
        alarm = 0;
        return 0;
    }
    set_freq(seq->freq);
    int64_t next = (int64_t)seq->ms * 1000;
    seq++;
    return next; // reschedule
}

void buzzer_init(void) {
    gpio_set_function(PIN_BUZZER, GPIO_FUNC_PWM);
    slice = pwm_gpio_to_slice_num(PIN_BUZZER);
    chan = pwm_gpio_to_channel(PIN_BUZZER);
    pwm_config cfg = pwm_get_default_config();
    pwm_init(slice, &cfg, true);
    pwm_set_chan_level(slice, chan, 0);
}

void buzzer_volume(uint8_t percent) { volume = percent > 100 ? 100 : percent; }

void buzzer_play(const note_t *notes) {
    if (alarm) cancel_alarm(alarm);
    alarm = 0;
    seq = notes;
    if (volume == 0) { seq = NULL; return; }
    int64_t first = step(0, NULL);
    if (first > 0) alarm = add_alarm_in_us(first, step, NULL, true);
}

void buzzer_tone(uint16_t freq, uint16_t ms) {
    single[0] = (note_t){freq, ms};
    single[1] = (note_t){0, 0};
    buzzer_play(single);
}
