// Stubs shared by the host harnesses: no USB on the PC.
#include <stdbool.h>
#include <stdint.h>
#include "usb_disk.h"
bool usbdisk_lent(void) { return false; }
bool usbdisk_host_present(void) { return false; }
usbdisk_result_t usbdisk_lend(void) { return USBDISK_NO_HOST; }
void usbdisk_take_back(void) {}
bool usbdisk_ejected_by_host(void) { return false; }
void usbdisk_stats(uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d, uint32_t *e) { *a = *b = *c = *d = *e = 0; }
#include "ff.h"
// screenshot.c has the real one (date from the clock).
__attribute__((weak)) DWORD get_fattime(void) { return (DWORD)(46u << 25 | 11u << 21 | 27u << 16); }
