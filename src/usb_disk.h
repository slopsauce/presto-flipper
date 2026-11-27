// Lends the microSD card to the computer as a USB mass-storage device.
// Exclusive: while lent, the Presto does not touch the card (captures and
// gallery are refused); the computer sees "no medium" otherwise.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { USBDISK_OK, USBDISK_NO_HOST, USBDISK_NO_CARD } usbdisk_result_t;

usbdisk_result_t usbdisk_lend(void); // unmounts our FatFs, exposes the card
void usbdisk_take_back(void);        // the computer should have ejected it
bool usbdisk_lent(void);
// Card size and traffic since it was lent (for the gallery's USB screen).
void usbdisk_stats(uint32_t *size_mb, uint32_t *read_kb, uint32_t *written_kb, uint32_t *errors,
                   uint32_t *prefetch_hit_pct);
bool usbdisk_host_present(void);     // USB configured by a host
// True once after the computer ejected the card (it is ours again).
bool usbdisk_ejected_by_host(void);
