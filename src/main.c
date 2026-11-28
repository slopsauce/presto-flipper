// Presto <> Flipper Zero: mirrors the Flipper screen over BLE and drives it
// from the Presto touch screen. pico-sdk + BTstack (+ lwIP for a manual NTP
// sync over Wi-Fi), no PSRAM.
#include <stdio.h>

#include "btstack.h"
#include "buzzer.h"
#include "clock.h"
#include "config.h"
#include "display.h"
#include "flipper_ble.h"
#include "gfx.h"
#include "leds.h"
#include "hardware/sync.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"
#include "settings.h"
#include "touch.h"
#include "ui.h"

int main(void) {
    stdio_init_all();
    display_init(); // core 1: panel + scanout, backlight off
    touch_init();
    buzzer_init();

    // The settings file may give the Wi-Fi country (radio channels allowed);
    // it is only read here, at boot.
    config_t cfg;
    config_load(&cfg);
    tz_t tz;
    tz_parse(cfg.tz, &tz);
    clock_set_tz(&tz);
    uint32_t country = cfg.wifi_country[0] && cfg.wifi_country[1]
                           ? CYW43_COUNTRY(cfg.wifi_country[0], cfg.wifi_country[1], 0)
                           : CYW43_COUNTRY_WORLDWIDE;

    // Starts the CYW43 and BTstack (TLV flash bank, le_device_db).
    if (cyw43_arch_init_with_country(country)) {
        display_set_palette(0, 0x000000);
        display_set_palette(1, 0xe5484d);
        gfx_text_centered(0, 220, 480, "CYW43: échec d'initialisation", 2, 1, 0);
        display_set_backlight(200);
        for (;;) sleep_ms(1000);
    }

    leds_init(); // after the CYW43 has taken its PIO state machine
    settings_load();
    ui_init();
    fble_init(ui_ble_callbacks());
    printf("presto-flipper started\n");

    // BTstack and the UI timer run from the async context (low priority IRQ).
    for (;;) __wfi();
}
