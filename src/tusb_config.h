// TinyUSB configuration: CDC (stdio, picotool/1200-baud reset) + MSC (the
// microSD card lent to the computer) + the Raspberry Pi vendor reset
// interface. We provide the descriptors (usb_desc.c), pico_stdio_usb keeps
// handling stdio and runs tud_task() from its background IRQ.
#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#define CFG_TUSB_RHPORT0_MODE (OPT_MODE_DEVICE)
#define CFG_TUD_ENDPOINT0_SIZE 64

#define CFG_TUD_CDC 1
#define CFG_TUD_CDC_RX_BUFSIZE 256
#define CFG_TUD_CDC_TX_BUFSIZE 256
#define CFG_TUD_CDC_EP_BUFSIZE 64

#define CFG_TUD_MSC 1
#define CFG_TUD_MSC_EP_BUFSIZE 16384 // 32 sectors per callback: fewer gaps between USB transfers

#define CFG_TUD_VENDOR 0 // the reset interface uses its own driver (pico_usb_reset)

#endif
