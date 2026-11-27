// FatFs disk I/O for the Presto microSD slot in SPI mode (SPI0, SCK 34,
// MOSI 35, MISO 36, CS 39). Single-block reads/writes, SDSC and SDHC/SDXC.
#include <stdbool.h>
#include <string.h>

#include "ff.h"
#include "diskio.h"
#include "sd_spi.h"
#include "hardware/gpio.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"

#define SD_SPI SPI_INSTANCE(PRESTO_SD_SPI)
#define PIN_SCK PRESTO_SD_SCK_PIN
#define PIN_MOSI PRESTO_SD_MOSI_PIN
#define PIN_MISO PRESTO_SD_MISO_PIN
#define PIN_CS PRESTO_SD_CS_PIN

#define SD_INIT_HZ 400000
#define SD_FAST_HZ 25000000 // SD default-speed max in SPI mode (150 MHz / 6)

static DSTATUS status = STA_NOINIT;
static bool block_addressing; // SDHC/SDXC: LBA, SDSC: byte offset

static inline void cs(bool active) { gpio_put(PIN_CS, !active); }

static uint8_t xfer(uint8_t b) {
    uint8_t r;
    spi_write_read_blocking(SD_SPI, &b, &r, 1);
    return r;
}

static bool wait_ready(uint32_t timeout_ms) {
    absolute_time_t until = make_timeout_time_ms(timeout_ms);
    do {
        if (xfer(0xff) == 0xff) return true;
    } while (!time_reached(until));
    return false;
}

static void deselect(void) {
    cs(false);
    xfer(0xff); // release MISO
}

static bool select(void) {
    cs(true);
    xfer(0xff);
    if (wait_ready(500)) return true;
    deselect();
    return false;
}

static uint8_t send_cmd(uint8_t cmd, uint32_t arg) {
    if (cmd & 0x80) { // ACMD = CMD55 + CMD
        cmd &= 0x7f;
        uint8_t r = send_cmd(55, 0);
        if (r > 1) return r;
    }
    if (cmd != 12) {
        deselect();
        if (!select()) return 0xff;
    }
    uint8_t frame[6] = {(uint8_t)(0x40 | cmd), (uint8_t)(arg >> 24), (uint8_t)(arg >> 16), (uint8_t)(arg >> 8),
                        (uint8_t)arg, 0x01};
    if (cmd == 0) frame[5] = 0x95;
    if (cmd == 8) frame[5] = 0x87;
    spi_write_blocking(SD_SPI, frame, 6);
    if (cmd == 12) xfer(0xff);
    uint8_t r;
    int n = 10;
    do r = xfer(0xff); while ((r & 0x80) && --n);
    return r;
}

static bool rx_block(uint8_t *buf, size_t len) {
    absolute_time_t until = make_timeout_time_ms(200);
    uint8_t token;
    do token = xfer(0xff); while (token == 0xff && !time_reached(until));
    if (token != 0xfe) return false;
    memset(buf, 0xff, len);
    spi_write_read_blocking(SD_SPI, buf, buf, len);
    xfer(0xff); // CRC
    xfer(0xff);
    return true;
}

static bool tx_block(const uint8_t *buf, uint8_t token) {
    if (!wait_ready(500)) return false;
    xfer(token);
    spi_write_blocking(SD_SPI, buf, 512);
    xfer(0xff); // dummy CRC
    xfer(0xff);
    return (xfer(0xff) & 0x1f) == 0x05; // data accepted
}

DSTATUS disk_initialize(BYTE pdrv) {
    if (pdrv) return STA_NOINIT;
    spi_init(SD_SPI, SD_INIT_HZ);
    spi_set_format(SD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_MOSI, GPIO_FUNC_SPI);
    gpio_set_function(PIN_MISO, GPIO_FUNC_SPI);
    gpio_pull_up(PIN_MISO);
    // DAT1/DAT2 are wired too (4-bit SD possible); SPI mode wants them high.
    gpio_pull_up(PRESTO_SD_DAT1_PIN);
    gpio_pull_up(PRESTO_SD_DAT2_PIN);
    gpio_init(PIN_CS);
    gpio_set_dir(PIN_CS, GPIO_OUT);
    cs(false);

    for (int i = 0; i < 10; i++) xfer(0xff); // >= 74 clocks with CS high

    status = STA_NOINIT;
    if (send_cmd(0, 0) == 1) { // GO_IDLE_STATE
        absolute_time_t until = make_timeout_time_ms(1000);
        if (send_cmd(8, 0x1aa) == 1) { // SD v2
            uint8_t ocr[4];
            for (int i = 0; i < 4; i++) ocr[i] = xfer(0xff);
            if (ocr[2] == 0x01 && ocr[3] == 0xaa) {
                while (!time_reached(until) && send_cmd(0x80 | 41, 1u << 30)) {}
                if (!time_reached(until) && send_cmd(58, 0) == 0) {
                    for (int i = 0; i < 4; i++) ocr[i] = xfer(0xff);
                    block_addressing = (ocr[0] & 0x40) != 0;
                    status = 0;
                }
            }
        } else { // SD v1 (MMC not supported)
            while (!time_reached(until) && send_cmd(0x80 | 41, 0)) {}
            if (!time_reached(until) && send_cmd(16, 512) == 0) {
                block_addressing = false;
                status = 0;
            }
        }
    }
    deselect();
    if (status == 0) spi_set_baudrate(SD_SPI, SD_FAST_HZ);
    return status;
}

DSTATUS disk_status(BYTE pdrv) { return pdrv ? STA_NOINIT : status; }

// Multi-block transfers (CMD18 / CMD25): one command for the whole run
// instead of one per sector. Needed for USB mass storage: macOS runs fsck on
// the FAT before mounting and gives up if the card is too slow.
DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv || !count) return RES_PARERR;
    if (status & STA_NOINIT) return RES_NOTRDY;
    uint32_t addr = block_addressing ? (uint32_t)sector : (uint32_t)sector * 512;
    bool ok;
    if (count == 1) {
        ok = send_cmd(17, addr) == 0 && rx_block(buff, 512);
    } else {
        ok = send_cmd(18, addr) == 0;
        for (; ok && count; count--, buff += 512) ok = rx_block(buff, 512);
        send_cmd(12, 0); // STOP_TRANSMISSION
    }
    deselect();
    return ok ? RES_OK : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv || !count) return RES_PARERR;
    if (status & STA_NOINIT) return RES_NOTRDY;
    uint32_t addr = block_addressing ? (uint32_t)sector : (uint32_t)sector * 512;
    bool ok;
    if (count == 1) {
        ok = send_cmd(24, addr) == 0 && tx_block(buff, 0xfe);
    } else {
        ok = send_cmd(25, addr) == 0;
        for (; ok && count; count--, buff += 512) ok = tx_block(buff, 0xfc);
        if (wait_ready(500)) xfer(0xfd); // stop token
        else ok = false;
    }
    ok = wait_ready(500) && ok;
    deselect();
    return ok ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
    if (pdrv) return RES_PARERR;
    if (status & STA_NOINIT) return RES_NOTRDY;
    switch (cmd) {
    case CTRL_SYNC: {
        bool ok = select();
        deselect();
        return ok ? RES_OK : RES_ERROR;
    }
    case GET_BLOCK_SIZE:
        *(DWORD *)buff = 1;
        return RES_OK;
    default:
        return RES_PARERR; // GET_SECTOR_COUNT only needed by f_mkfs
    }
}

void sd_forget(void) { status = STA_NOINIT; } // card removed: re-init next time

// Card size in 512-byte sectors, from the CSD register (CMD9). 0 on error.
uint32_t sd_sector_count(void) {
    if (status & STA_NOINIT) return 0;
    uint8_t csd[16];
    uint32_t n = 0;
    if (send_cmd(9, 0) == 0 && rx_block(csd, 16)) {
        if ((csd[0] >> 6) == 1) { // CSD v2 (SDHC/SDXC): (C_SIZE + 1) x 512 KiB
            uint32_t c_size = ((uint32_t)(csd[7] & 0x3f) << 16) | ((uint32_t)csd[8] << 8) | csd[9];
            n = (c_size + 1) * 1024;
        } else { // CSD v1 (SDSC)
            uint32_t read_bl_len = csd[5] & 0x0f;
            uint32_t c_size = ((uint32_t)(csd[6] & 0x03) << 10) | ((uint32_t)csd[7] << 2) | (csd[8] >> 6);
            uint32_t mult = ((uint32_t)(csd[9] & 0x03) << 1) | (csd[10] >> 7);
            n = ((c_size + 1) << (mult + 2)) << read_bl_len >> 9;
        }
    }
    deselect();
    return n;
}
