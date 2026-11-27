#include "usb_disk.h"

#include <string.h>

#include "ff.h"
#include "diskio.h"
#include "screenshot.h"
#include "tusb.h"
#include "device/usbd_pvt.h" // usbd_defer_func

uint32_t sd_sector_count(void);

// Written from the async context (UI), read from the USB background IRQ.
// Both run at low priority on core 0 and never preempt each other.
static volatile bool lent;
static volatile bool ejected;
static volatile bool media_changed; // report UNIT ATTENTION once after lending
static uint32_t sectors;
static volatile uint32_t read_sectors, written_sectors, io_errors, prefetch_hits;

// Read-ahead. TinyUSB asks for 4 KiB, then sends it: the USB IRQ copies the
// packets while the task context is idle. We use that time to read the next
// 4 KiB from the card (deferred function, run by tud_task), so SD and USB
// overlap instead of alternating. macOS (FSKit msdos) reads the whole FAT
// before mounting, with a 20 s timeout: ~15 MB on a 64 GB FAT32 card.
#define PF_SECTORS (CFG_TUD_MSC_EP_BUFSIZE / 512)
static uint8_t pf_buf[CFG_TUD_MSC_EP_BUFSIZE] __attribute__((aligned(4)));
static uint32_t pf_lba, pf_next;
static bool pf_valid, pf_pending;

static void prefetch_task(void *param) {
    (void)param;
    pf_pending = false;
    pf_valid = false;
    if (!lent || pf_next + PF_SECTORS > sectors) return;
    if (disk_read(0, pf_buf, pf_next, PF_SECTORS) == RES_OK) {
        pf_lba = pf_next;
        pf_valid = true;
    }
}

usbdisk_result_t usbdisk_lend(void) {
    if (!tud_mounted()) return USBDISK_NO_HOST;
    capture_release(); // f_mount(NULL): no more FatFs state on our side
    if (disk_initialize(0) & STA_NOINIT) return USBDISK_NO_CARD;
    sectors = sd_sector_count();
    if (!sectors) return USBDISK_NO_CARD;
    ejected = false;
    media_changed = true;
    read_sectors = written_sectors = io_errors = prefetch_hits = 0;
    pf_valid = false;
    lent = true;
    return USBDISK_OK;
}

void usbdisk_take_back(void) {
    lent = false;
    pf_valid = false;
    capture_release(); // the computer may have changed anything: remount fresh
}

bool usbdisk_lent(void) { return lent; }

void usbdisk_stats(uint32_t *size_mb, uint32_t *read_kb, uint32_t *written_kb, uint32_t *errors,
                   uint32_t *hit_pct) {
    *size_mb = sectors / 2048;
    uint32_t chunks = read_sectors / PF_SECTORS;
    *hit_pct = chunks ? prefetch_hits * 100 / chunks : 0;
    *read_kb = read_sectors / 2;
    *written_kb = written_sectors / 2;
    *errors = io_errors;
}
bool usbdisk_host_present(void) { return tud_mounted(); }

bool usbdisk_ejected_by_host(void) {
    if (!ejected) return false;
    ejected = false;
    return true;
}

// ------------------------------------------------------------- TinyUSB MSC

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8], uint8_t product_id[16], uint8_t product_rev[4]) {
    (void)lun;
    memcpy(vendor_id, "Presto  ", 8);
    memcpy(product_id, "Flipper captures", 16);
    memcpy(product_rev, "1.0 ", 4);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun) {
    (void)lun;
    if (!lent) {
        tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3a, 0x00); // medium not present
        return false;
    }
    if (media_changed) {
        // "Not ready to ready change, medium may have changed": makes the
        // host re-read the capacity and the partition table, then mount.
        media_changed = false;
        tud_msc_set_sense(lun, SCSI_SENSE_UNIT_ATTENTION, 0x28, 0x00);
        return false;
    }
    return true;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t *block_count, uint16_t *block_size) {
    (void)lun;
    *block_count = lent ? sectors : 0;
    *block_size = 512;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject) {
    (void)lun;
    (void)power_condition;
    if (load_eject && !start && lent) { // "Eject" in the Finder
        disk_ioctl(0, CTRL_SYNC, NULL);
        lent = false;
        ejected = true;
    }
    return true;
}

bool tud_msc_prevent_allow_medium_removal_cb(uint8_t lun, uint8_t prohibit_removal, uint8_t control) {
    (void)lun;
    (void)prohibit_removal;
    (void)control;
    return true;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void *buffer, uint32_t bufsize) {
    (void)lun;
    if (!lent || offset || bufsize % 512) return -1;
    uint32_t n = bufsize / 512;
    if (pf_valid && lba == pf_lba && n <= PF_SECTORS) {
        memcpy(buffer, pf_buf, bufsize);
        prefetch_hits++;
    } else if (disk_read(0, buffer, lba, n) != RES_OK) {
        io_errors++;
        pf_valid = false;
        return -1;
    }
    read_sectors += n;
    // Sequential reads (FAT scan, file copies): fetch what comes next while
    // this buffer goes out over USB.
    pf_valid = false;
    pf_next = lba + n;
    if (!pf_pending) {
        pf_pending = true;
        usbd_defer_func(prefetch_task, NULL, false);
    }
    return (int32_t)bufsize;
}

bool tud_msc_is_writable_cb(uint8_t lun) {
    (void)lun;
    return true;
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t bufsize) {
    (void)lun;
    if (!lent || offset || bufsize % 512) return -1;
    pf_valid = false; // may overlap the read-ahead buffer
    if (disk_write(0, buffer, lba, bufsize / 512) != RES_OK) {
        io_errors++;
        return -1;
    }
    written_sectors += bufsize / 512;
    return (int32_t)bufsize;
}

int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16], void *buffer, uint16_t bufsize) {
    (void)buffer;
    (void)bufsize;
    switch (scsi_cmd[0]) {
    case 0x35: // SYNCHRONIZE CACHE (10)
        if (lent) disk_ioctl(0, CTRL_SYNC, NULL);
        return 0;
    default:
        tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00); // invalid command
        return -1;
    }
}
