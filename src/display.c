// C port of the palette (P8) path of Pimoroni's ST7701 driver
// (github.com/pimoroni/presto drivers/st7701, MIT, Michael Bell, Phil Howard,
// palette idea by Dmitry GR). Only 480x480 P8 is kept.
//
// Pipeline per pixel: DMA0 feeds framebuffer bytes to the palette SM, which
// turns each index into the address of its palette entry; DMA3/DMA4 fetch that
// entry and push it to the parallel SM. DMA1 reloads DMA0 for each line from
// next_line_addr (0 = null trigger at end of frame). The timing SM generates
// HSYNC/VSYNC/DOTCLK and is fed by an ISR.

#include "display.h"

#include <stdio.h>
#include <string.h>

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "hardware/pwm.h"
#include "hardware/spi.h"
#include "pico/time.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

#include "st7701_palette.pio.h"
#include "st7701_parallel.pio.h"
#include "st7701_timing.pio.h"

// Presto wiring, from the SDK board header (boards/pimoroni_presto.h)
#define PIN_D0 PRESTO_LCD_D0_PIN // D0..D17 consecutive
#define PIN_HSYNC PRESTO_LCD_HSYNC_PIN
#define PIN_VSYNC PRESTO_LCD_VSYNC_PIN
#define PIN_DE PRESTO_LCD_DE_PIN
#define PIN_DOTCLK PRESTO_LCD_DOT_CLK_PIN
#define PIN_LCD_CLK PRESTO_LCD_CLK_PIN
#define PIN_LCD_DAT PRESTO_LCD_DAT_PIN
#define PIN_LCD_CS PRESTO_LCD_CS_PIN
#define PIN_LCD_RESET PRESTO_LCD_RESET_PIN
#define PIN_BACKLIGHT PRESTO_BACKLIGHT_PIN // CTRL of the AP3031 LED boost converter
#define LCD_SPI SPI_INSTANCE(PRESTO_LCD_SPI)
_Static_assert(PRESTO_LCD_D17_PIN == PRESTO_LCD_D0_PIN + 17, "LCD data pins must be consecutive");
_Static_assert(PRESTO_LCD_HSYNC_PIN + 3 == PRESTO_LCD_DOT_CLK_PIN, "HSYNC, VSYNC, DE, DOTCLK must be consecutive");

#define SPI_BAUD 8000000
#define BACKLIGHT_PWM_TOP 6200 // 150 MHz / 6201 = 24 kHz PWM

#define TIMING_V_PULSE 8
#define TIMING_V_BACK (5 + TIMING_V_PULSE)
#define TIMING_V_DISPLAY (DISP_H + TIMING_V_BACK)
#define TIMING_V_FRONT (5 + TIMING_V_DISPLAY)
#define TIMING_H_FRONT 4
#define TIMING_H_PULSE 16
#define TIMING_H_BACK 30
#define TIMING_H_DISPLAY 480

static uint8_t framebuffer[DISP_W * DISP_H] __attribute__((aligned(4)));
static uint32_t palette[256] __attribute__((aligned(1024)));

static PIO const st_pio = pio1;
static uint parallel_sm, timing_sm, palette_sm;
static uint parallel_offset, timing_offset, palette_offset;
static uint st_dma, st_dma2, st_dma3, st_dma4;

static uint16_t timing_row, timing_phase;
static volatile bool waiting_for_vsync;
static volatile int display_row;
// Read by DMA channel st_dma2 as a 32-bit word.
static const uint8_t *volatile next_line_addr;

// ---------------------------------------------------------------- ISRs (RAM)

static void __isr __not_in_flash_func(timing_isr)(void) {
    while (!pio_sm_is_tx_fifo_full(st_pio, timing_sm)) {
        uint32_t instr;
        switch (timing_phase) {
        case 0: // front porch
            instr = 0x4000B042u;
            if (timing_row >= TIMING_V_PULSE) instr |= 0x80000000u;
            instr |= (TIMING_H_FRONT - 3) << 16;
            break;
        case 1: // HSYNC
            instr = 0x0000B042u;
            if (timing_row >= TIMING_V_PULSE) instr |= 0x80000000u;
            instr |= (TIMING_H_PULSE - 3) << 16;
            break;
        case 2: // back porch, IRQ 4 starts the pixel SM in the display window
            instr = 0x40000000u;
            if (timing_row >= TIMING_V_PULSE) instr |= 0x80000000u;
            if (timing_row >= TIMING_V_BACK && timing_row < TIMING_V_DISPLAY) instr |= 0xD004u;
            else instr |= 0xB042u;
            instr |= (TIMING_H_BACK - 3) << 16;
            break;
        default: // display: irq 0 = next line, irq 1 = new frame
            instr = 0x40000000u;
            if (timing_row == TIMING_V_DISPLAY) instr |= 0xD001u;
            else if (timing_row >= TIMING_V_BACK - 1 && timing_row < TIMING_V_DISPLAY) instr |= 0xD000u;
            else instr |= 0xB042u;
            if (timing_row >= TIMING_V_PULSE) instr |= 0x80000000u;
            instr |= (TIMING_H_DISPLAY - 3) << 16;
            if (++timing_row >= TIMING_V_FRONT) timing_row = 0;
            break;
        }
        pio_sm_put(st_pio, timing_sm, instr);
        timing_phase = (timing_phase + 1) & 3;
    }
}

static void __not_in_flash_func(start_line_xfer)(void) {
    hw_clear_bits(&st_pio->irq, 0x1);
    ++display_row;
    if (display_row == DISP_H) next_line_addr = 0;
    else next_line_addr = &framebuffer[DISP_W * display_row];
}

static void __not_in_flash_func(start_frame_xfer)(void) {
    hw_clear_bits(&st_pio->irq, 0x2);
    next_line_addr = 0;
    dma_channel_abort(st_dma);
    dma_channel_wait_for_finish_blocking(st_dma);
    pio_sm_set_enabled(st_pio, parallel_sm, false);
    pio_sm_clear_fifos(st_pio, parallel_sm);
    // See the Pimoroni driver: restart instead of exec'ing a stallable `out`.
    pio_sm_restart(st_pio, parallel_sm);
    pio_sm_exec(st_pio, parallel_sm, pio_encode_jmp(parallel_offset));
    pio_sm_set_enabled(st_pio, parallel_sm, true);
    display_row = 0;
    next_line_addr = framebuffer;
    dma_channel_set_read_addr(st_dma, framebuffer, true);
    waiting_for_vsync = false;
    __sev();
}

static void __isr __not_in_flash_func(end_of_line_isr)(void) {
    if (st_pio->irq & 0x2) start_frame_xfer();
    else start_line_xfer();
}

// ------------------------------------------------------------- panel control

static void lcd_command(uint8_t cmd, size_t len, const char *data) {
    uint16_t buf[20];
    gpio_put(PIN_LCD_CS, 0);
    uint16_t c = cmd; // 9th bit (D/CX) = 0: command
    spi_write16_blocking(LCD_SPI, &c, 1);
    if (data) {
        for (size_t i = 0; i < len; i++) buf[i] = 0x100 | (uint8_t)data[i];
        spi_write16_blocking(LCD_SPI, buf, len);
    }
    gpio_put(PIN_LCD_CS, 1);
}

static const char CN2BKxDIS[] = {0x77, 0x01, 0x00, 0x00, 0x00};
static const char CN2BK0SEL[] = {0x77, 0x01, 0x00, 0x00, 0x10};
static const char CN2BK1SEL[] = {0x77, 0x01, 0x00, 0x00, 0x11};
static const char CN2BK3SEL[] = {0x77, 0x01, 0x00, 0x00, 0x13};

static void panel_init(void) {
    pwm_config cfg = pwm_get_default_config();
    pwm_config_set_wrap(&cfg, BACKLIGHT_PWM_TOP);
    pwm_init(pwm_gpio_to_slice_num(PIN_BACKLIGHT), &cfg, true);
    gpio_set_function(PIN_BACKLIGHT, GPIO_FUNC_PWM);
    display_set_backlight(0);

    // Hardware reset (the Pimoroni driver leaves it to the pull-up; the SDK
    // board header exposes the pin, so pulse it: >= 10 us low, 120 ms wait).
    gpio_init(PIN_LCD_RESET);
    gpio_set_dir(PIN_LCD_RESET, GPIO_OUT);
    gpio_put(PIN_LCD_RESET, 0);
    sleep_ms(1);
    gpio_put(PIN_LCD_RESET, 1);
    sleep_ms(120);

    lcd_command(0x01, 0, NULL); // SWRESET
    sleep_ms(150);

    lcd_command(0xFF, 5, CN2BK0SEL);
    lcd_command(0xC0, 2, "\x3b\x00"); // LNESET: 480 lines
    lcd_command(0xC1, 2, "\x0d\x02"); // PORCTRL
    lcd_command(0xC2, 2, "\x31\x01"); // INVSET
    lcd_command(0xCD, 1, "\x08");     // COLCTRL
    lcd_command(0xB0, 16, "\x00\x11\x18\x0e\x11\x06\x07\x08\x07\x22\x04\x12\x0f\xaa\x31\x18");
    lcd_command(0xB1, 16, "\x00\x11\x19\x0e\x12\x07\x08\x08\x08\x22\x04\x11\x11\xa9\x32\x18");
    lcd_command(0xC3, 3, "\x80\x2e\x0e"); // RGBCTRL: HV mode

    lcd_command(0xFF, 5, CN2BK1SEL);
    lcd_command(0xB0, 1, "\x60");
    lcd_command(0xB1, 1, "\x32");
    lcd_command(0xB2, 1, "\x07");
    lcd_command(0xB3, 1, "\x80");
    lcd_command(0xB5, 1, "\x49");
    lcd_command(0xB7, 1, "\x85");
    lcd_command(0xB8, 1, "\x21");
    lcd_command(0xC1, 1, "\x78");
    lcd_command(0xC2, 1, "\x78");

    // Undocumented sequence for the TL040WVS03 glass (see Pimoroni driver).
    lcd_command(0xE0, 3, "\x00\x1b\x02");
    lcd_command(0xE1, 11, "\x08\xa0\x00\x00\x07\xa0\x00\x00\x00\x44\x44");
    lcd_command(0xE2, 12, "\x11\x11\x44\x44\xed\xa0\x00\x00\xec\xa0\x00\x00");
    lcd_command(0xE3, 4, "\x00\x00\x11\x11");
    lcd_command(0xE4, 2, "\x44\x44");
    lcd_command(0xE5, 16, "\x0a\xe9\xd8\xa0\x0c\xeb\xd8\xa0\x0e\xed\xd8\xa0\x10\xef\xd8\xa0");
    lcd_command(0xE6, 4, "\x00\x00\x11\x11");
    lcd_command(0xE7, 2, "\x44\x44");
    lcd_command(0xE8, 16, "\x09\xe8\xd8\xa0\x0b\xea\xd8\xa0\x0d\xec\xd8\xa0\x0f\xee\xd8\xa0");
    lcd_command(0xEB, 7, "\x02\x00\xe4\xe4\x88\x00\x40");
    lcd_command(0xEC, 2, "\x3c\x00");
    lcd_command(0xED, 16, "\xab\x89\x76\x54\x02\xff\xff\xff\xff\xff\xff\x20\x45\x67\x98\xba");
    lcd_command(0x36, 1, "\x00");
    lcd_command(0xFF, 5, CN2BK3SEL);
    lcd_command(0xE5, 1, "\xe4");

    lcd_command(0xFF, 5, CN2BKxDIS);
    lcd_command(0x3A, 1, "\x66"); // COLMOD: 18 bpp

    // Rotation 0: MADCTL 0, SDIR 0
    lcd_command(0x36, 1, "\x00");
    lcd_command(0xFF, 5, CN2BK0SEL);
    lcd_command(0xC7, 1, "\x00");
    lcd_command(0xFF, 5, CN2BKxDIS);

    lcd_command(0x21, 0, NULL); // INVON
    sleep_ms(1);
    lcd_command(0x11, 0, NULL); // SLPOUT
    sleep_ms(120);
    lcd_command(0x29, 0, NULL); // DISPON
    sleep_ms(50);
}

static void scanout_init(void) {
    parallel_sm = pio_claim_unused_sm(st_pio, true);
    timing_sm = pio_claim_unused_sm(st_pio, true);
    palette_sm = pio_claim_unused_sm(st_pio, true);
    timing_offset = pio_add_program(st_pio, &st7701_timing_program);
    parallel_offset = pio_add_program(st_pio, &st7701_parallel_18bpp_program);
    palette_offset = pio_add_program(st_pio, &st7701_palette_program);

    spi_init(LCD_SPI, SPI_BAUD);
    gpio_init(PIN_LCD_CS);
    gpio_set_dir(PIN_LCD_CS, GPIO_OUT);
    gpio_put(PIN_LCD_CS, 1);
    gpio_set_function(PIN_LCD_DAT, GPIO_FUNC_SPI);
    gpio_set_function(PIN_LCD_CLK, GPIO_FUNC_SPI);
    spi_set_format(LCD_SPI, 9, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);

    pio_gpio_init(st_pio, PIN_HSYNC);
    pio_gpio_init(st_pio, PIN_VSYNC);
    pio_gpio_init(st_pio, PIN_DE);
    pio_gpio_init(st_pio, PIN_DOTCLK);
    for (uint i = 0; i < 18; i++) pio_gpio_init(st_pio, PIN_D0 + i);

    pio_sm_set_consecutive_pindirs(st_pio, parallel_sm, PIN_D0, 18, true);
    pio_sm_set_consecutive_pindirs(st_pio, parallel_sm, PIN_HSYNC, 4, true);

    pio_sm_config c = st7701_parallel_18bpp_program_get_default_config(parallel_offset);
    sm_config_set_out_pins(&c, PIN_D0, 18);
    sm_config_set_sideset_pins(&c, PIN_DE);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_out_shift(&c, true, true, 32);
    sm_config_set_in_shift(&c, false, false, 32);

    const uint32_t max_pio_clk = 34 * MHZ;
    uint32_t clk_div = (clock_get_hz(clk_sys) + max_pio_clk - 1) / max_pio_clk;
    if (clk_div < 8) clk_div = 8; // time for the palette decode at 480 wide
    if (clk_div & 1) clk_div += 1;
    sm_config_set_clkdiv_int_frac(&c, clk_div >> 1, 0); // pixel SM at 2x timing SM

    pio_sm_init(st_pio, parallel_sm, parallel_offset, &c);
    pio_sm_exec(st_pio, parallel_sm, pio_encode_out(pio_y, 32));
    pio_sm_put(st_pio, parallel_sm, (DISP_W >> 1) - 1);
    pio_sm_set_enabled(st_pio, parallel_sm, true);

    c = st7701_timing_program_get_default_config(timing_offset);
    sm_config_set_out_pins(&c, PIN_HSYNC, 2);
    sm_config_set_sideset_pins(&c, PIN_DOTCLK);
    sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
    sm_config_set_out_shift(&c, false, true, 32);
    sm_config_set_clkdiv_int_frac(&c, clk_div, 0);
    pio_sm_init(st_pio, timing_sm, timing_offset, &c);
    pio_sm_set_enabled(st_pio, timing_sm, true);

    c = st7701_palette_program_get_default_config(palette_offset);
    sm_config_set_out_shift(&c, false, true, 32);
    sm_config_set_in_shift(&c, true, true, 30);
    pio_sm_init(st_pio, palette_sm, palette_offset, &c);
    pio_sm_exec(st_pio, palette_sm, pio_encode_out(pio_x, 32));
    pio_sm_put(st_pio, palette_sm, ((uintptr_t)palette) >> 10);
    pio_sm_set_enabled(st_pio, palette_sm, true);

    st_dma = dma_claim_unused_channel(true);
    st_dma2 = dma_claim_unused_channel(true);
    st_dma3 = dma_claim_unused_channel(true);
    st_dma4 = dma_claim_unused_channel(true);

    dma_channel_config cfg = dma_channel_get_default_config(st_dma);
    channel_config_set_transfer_data_size(&cfg, DMA_SIZE_32);
    channel_config_set_dreq(&cfg, pio_get_dreq(st_pio, palette_sm, true));
    channel_config_set_bswap(&cfg, true);
    channel_config_set_chain_to(&cfg, st_dma2);
    dma_channel_configure(st_dma, &cfg, &st_pio->txf[palette_sm], NULL, DISP_W >> 2, false);

    cfg = dma_channel_get_default_config(st_dma2);
    channel_config_set_transfer_data_size(&cfg, DMA_SIZE_32);
    channel_config_set_read_increment(&cfg, false);
    dma_channel_configure(st_dma2, &cfg, &dma_hw->ch[st_dma].al3_read_addr_trig, &next_line_addr, 1, false);

    cfg = dma_channel_get_default_config(st_dma3);
    channel_config_set_transfer_data_size(&cfg, DMA_SIZE_32);
    channel_config_set_dreq(&cfg, pio_get_dreq(st_pio, parallel_sm, true));
    channel_config_set_read_increment(&cfg, false);
    channel_config_set_chain_to(&cfg, st_dma4);
    dma_channel_configure(st_dma3, &cfg, &st_pio->txf[parallel_sm], NULL, 1, false);

    cfg = dma_channel_get_default_config(st_dma4);
    channel_config_set_transfer_data_size(&cfg, DMA_SIZE_32);
    channel_config_set_dreq(&cfg, pio_get_dreq(st_pio, palette_sm, false));
    channel_config_set_read_increment(&cfg, false);
    dma_channel_configure(st_dma4, &cfg, &dma_hw->ch[st_dma3].al3_read_addr_trig, &st_pio->rxf[palette_sm], 1, true);

    panel_init();

    hw_set_bits(&st_pio->inte1, 0x010 << timing_sm); // timing SM TX not full
    irq_set_exclusive_handler(pio_get_irq_num(st_pio, 1), timing_isr);
    irq_set_priority(pio_get_irq_num(st_pio, 1), 0x40);
    irq_set_enabled(pio_get_irq_num(st_pio, 1), true);

    hw_set_bits(&st_pio->inte0, 0x300); // SM IRQ flags 0 and 1
    irq_set_exclusive_handler(pio_get_irq_num(st_pio, 0), end_of_line_isr);
    irq_set_priority(pio_get_irq_num(st_pio, 0), 0x40);
    irq_set_enabled(pio_get_irq_num(st_pio, 0), true);
}

// ------------------------------------------------------------------- core 1

// After scanout_init() core 1 only runs RAM code (this idle loop and the two
// PIO ISRs above, checked in the disassembly: no call out of RAM). Flash
// writes from core 0 (BTstack bonding keys, settings) therefore need no
// multicore lockout: PICO_FLASH_ASSUME_CORE1_SAFE=1 in CMakeLists.txt. The
// scanout keeps running during the writes.
static void __no_inline_not_in_flash_func(core1_idle)(void) {
    for (;;) __wfe();
}

static void core1_entry(void) {
    scanout_init();
    multicore_fifo_push_blocking(0);
    core1_idle();
}

// --------------------------------------------------------------------- API

void display_init(void) {
    memset(framebuffer, 0, sizeof(framebuffer));
    for (int i = 0; i < 256; i++) display_set_palette(i, 0);
    multicore_launch_core1(core1_entry);
    (void)multicore_fifo_pop_blocking();
}

uint8_t *display_fb(void) { return framebuffer; }

void display_set_palette(uint8_t entry, uint32_t c) {
    // RGB566 + low red bit, MSB aligned; bit reversal is done by the PIO.
    palette[entry] = ((c << 8) & 0xF8000000u) | ((c << 11) & 0x07E00000u) |
                     ((c << 13) & 0x001F8000u) | ((c >> 4) & 0x00004000u);
}

void display_set_backlight(uint8_t level) {
    uint16_t v;
    if (level == 0) v = 0;
    else if (level == 255) v = BACKLIGHT_PWM_TOP;
    else v = 181 + (level * level) / 85;
    pwm_set_gpio_level(PIN_BACKLIGHT, v);
}

void __not_in_flash_func(display_wait_vsync)(void) {
    waiting_for_vsync = true;
    while (waiting_for_vsync) __wfe();
}

// Rows y0..y1-1 are about to be redrawn top to bottom, faster than the scanout
// (~57 us per line at 35 Hz). That is tear-free as long as the scanout is not
// inside the band when we start: either it has not reached it yet (we stay
// ahead of it) or it has left it (we finish long before it comes back).
void display_wait_scan_outside(int y0, int y1) {
    absolute_time_t limit = make_timeout_time_ms(40);
    for (;;) {
        int r = display_row; // DISP_H during the vertical blanking
        if (r < y0 - 2 || r >= y1) return;
        if (time_reached(limit)) return; // scanout stopped: never block the UI
        tight_loop_contents();
    }
}
