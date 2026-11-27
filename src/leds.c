#include "leds.h"

#include <stdbool.h>

#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "ms_since.h"
#include "ws2812.pio.h"

#define N_LEDS 7
#define MAX_LEVEL 40 // out of 255: they light the wall behind, keep them soft

static PIO pio;
static uint sm;
static bool ok;
static leds_mode_t mode = LEDS_OFF;
static uint32_t flash_rgb, flash_until;

void leds_init(void) {
    uint offset;
    // GPIO33: picks a PIO whose GPIO window (0-31 or 16-47) covers the pin.
    if (!pio_claim_free_sm_and_add_program_for_gpio_range(&ws2812_program, &pio, &sm, &offset,
                                                          PRESTO_LED_DAT_PIN, 1, true))
        return;
    pio_gpio_init(pio, PRESTO_LED_DAT_PIN);
    pio_sm_set_consecutive_pindirs(pio, sm, PRESTO_LED_DAT_PIN, 1, true);
    pio_sm_config c = ws2812_program_get_default_config(offset);
    sm_config_set_sideset_pins(&c, PRESTO_LED_DAT_PIN);
    sm_config_set_out_shift(&c, false, true, 24);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    const int cycles = ws2812_T1 + ws2812_T2 + ws2812_T3;
    sm_config_set_clkdiv(&c, (float)clock_get_hz(clk_sys) / (800000.0f * cycles));
    pio_sm_init(pio, sm, offset, &c);
    pio_sm_set_enabled(pio, sm, true);
    ok = true;
}

void leds_set(leds_mode_t m) { mode = m; }

void leds_flash(uint32_t rgb, uint32_t now) {
    flash_rgb = rgb;
    flash_until = now + 150;
}

// Triangle wave 0..255 with the given period.
static uint32_t wave(uint32_t now, uint32_t period) {
    uint32_t p = now % period;
    return p < period / 2 ? p * 510 / period : (period - p) * 510 / period;
}

void leds_tick(uint32_t now, uint8_t level) {
    if (!ok || pio_sm_get_tx_fifo_level(pio, sm) > 0) return; // previous frame still going out
    uint32_t rgb = 0, k = 255;
    switch (mode) {
    case LEDS_SCANNING: rgb = 0x0040ff; k = 40 + wave(now, 3000) * 215 / 255; break;
    case LEDS_CONNECTING: rgb = 0x0040ff; k = (now / 250) & 1 ? 255 : 30; break;
    case LEDS_PASSKEY: rgb = 0xff6000; k = (now / 400) & 1 ? 255 : 0; break;
    case LEDS_READY: rgb = 0x00ff30; k = 120; break;
    case LEDS_RECORDING: rgb = 0xff0000; k = 60 + wave(now, 1000) * 195 / 255; break;
    case LEDS_USB: rgb = 0xa000ff; k = 200; break;
    default: rgb = 0; break;
    }
    if (flash_until && ms_since(flash_until, now) > 0) {
        rgb = flash_rgb;
        k = 255;
    } else {
        flash_until = 0;
    }
    uint32_t scale = k * level / 255 * MAX_LEVEL / 255; // 0..MAX_LEVEL
    uint32_t r = ((rgb >> 16) & 0xff) * scale / 255, g = ((rgb >> 8) & 0xff) * scale / 255, b = (rgb & 0xff) * scale / 255;
    uint32_t grb = (g << 16) | (r << 8) | b;
    for (int i = 0; i < N_LEDS; i++) pio_sm_put(pio, sm, grb << 8u);
}
