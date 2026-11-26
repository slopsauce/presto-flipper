// Piezo of the Presto on GPIO43 (PWM). Non-blocking note sequences.
#pragma once
#include <stdint.h>

typedef struct {
    uint16_t freq; // Hz, 0 = rest
    uint16_t ms;
} note_t;

void buzzer_init(void);
void buzzer_volume(uint8_t percent);  // 0..100 (duty up to 50 %)
// `notes` must stay valid while playing (use static arrays). Ends at ms == 0.
void buzzer_play(const note_t *notes);
void buzzer_tone(uint16_t freq, uint16_t ms);
