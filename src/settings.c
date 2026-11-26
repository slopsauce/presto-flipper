#include "settings.h"

#include <string.h>

#include "btstack.h"
#include "btstack_tlv.h"

#define TAG_SETTINGS 0x50464c31u // 'PFL1'

settings_t settings = {.brightness = 8, .volume = 40, .key_clicks = true};

static btstack_timer_source_t save_timer;

static void save(btstack_timer_source_t *ts) {
    const btstack_tlv_t *tlv;
    void *ctx;
    btstack_tlv_get_instance(&tlv, &ctx);
    if (tlv) tlv->store_tag(ctx, TAG_SETTINGS, (const uint8_t *)&settings, sizeof settings);
}

void settings_load(void) {
    const btstack_tlv_t *tlv;
    void *ctx;
    btstack_tlv_get_instance(&tlv, &ctx);
    if (!tlv) return;
    settings_t s;
    if (tlv->get_tag(ctx, TAG_SETTINGS, (uint8_t *)&s, sizeof s) == (int)sizeof s) {
        if (s.brightness >= 1 && s.brightness <= 10 && s.volume <= 100) settings = s;
    }
}

void settings_changed(void) {
    btstack_run_loop_remove_timer(&save_timer);
    btstack_run_loop_set_timer_handler(&save_timer, save);
    btstack_run_loop_set_timer(&save_timer, 3000);
    btstack_run_loop_add_timer(&save_timer);
}
