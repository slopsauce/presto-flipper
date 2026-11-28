// Buzzer sounds shared by the screens (ui.c, gallery.c, timescreen.c).
#pragma once
#include "buzzer.h"

extern const note_t SND_CONNECTED[], SND_DISCONNECTED[], SND_PASSKEY[], SND_ERROR[], SND_CLICK[];
extern const note_t SND_REC_START[], SND_REC_STOP[], SND_SHUTTER[];
extern const note_t SND_DONE[]; // an operation succeeded (NTP sync, Flipper clock set)
