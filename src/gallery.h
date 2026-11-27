// Gallery screen: browses /FlipperScreens on the microSD card (date folders,
// then files, newest first), shows the PNG screenshots and plays the GIF
// recordings, with previous/next, play/pause, restart and delete.
#pragma once
#include <stdbool.h>
#include <stdint.h>

void gallery_open(void);   // lists the date folders and draws the screen
void gallery_redraw(void);
void gallery_close(void);  // closes any open file
// Touch transition (down or up). Returns false when the user leaves.
bool gallery_touch(bool down, int x, int y, uint32_t now_ms);
void gallery_tick(uint32_t now_ms); // GIF playback
