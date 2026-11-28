// Buzzer sounds shared by the screens (see sounds.h).
#include "sounds.h"

const note_t SND_CONNECTED[] = {{1319, 60}, {1760, 90}, {0, 0}};
const note_t SND_DISCONNECTED[] = {{880, 80}, {659, 120}, {0, 0}};
const note_t SND_PASSKEY[] = {{1047, 50}, {0, 40}, {1047, 50}, {0, 0}};
const note_t SND_ERROR[] = {{220, 220}, {0, 0}};
const note_t SND_CLICK[] = {{3000, 4}, {0, 0}};
const note_t SND_REC_START[] = {{880, 60}, {0, 30}, {1320, 90}, {0, 0}};
const note_t SND_REC_STOP[] = {{1320, 60}, {0, 30}, {880, 90}, {0, 0}};
const note_t SND_SHUTTER[] = {{2400, 12}, {0, 25}, {1400, 30}, {0, 0}};
const note_t SND_DONE[] = {{1047, 50}, {1568, 80}, {0, 0}};
