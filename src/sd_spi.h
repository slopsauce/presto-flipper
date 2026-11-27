// microSD over SPI0: FatFs diskio (disk_*) plus what the rest needs.
#pragma once
#include <stdint.h>

uint32_t sd_sector_count(void); // from the CSD; 0 if the card does not answer
void sd_forget(void);           // next disk_initialize() starts from scratch
