#include <stdio.h>
#include "ff.h"
#include "diskio.h"
static FILE *img;
void sd_forget(void) {}
DSTATUS disk_initialize(BYTE p) { img = fopen("sd.img", "r+b"); return img ? 0 : STA_NOINIT; }
DSTATUS disk_status(BYTE p) { return img ? 0 : STA_NOINIT; }
DRESULT disk_read(BYTE p, BYTE *b, LBA_t s, UINT c) { fseek(img, (long)s * 512, SEEK_SET); return fread(b, 512, c, img) == c ? RES_OK : RES_ERROR; }
DRESULT disk_write(BYTE p, const BYTE *b, LBA_t s, UINT c) { fseek(img, (long)s * 512, SEEK_SET); return fwrite(b, 512, c, img) == c ? RES_OK : RES_ERROR; }
DRESULT disk_ioctl(BYTE p, BYTE cmd, void *b) { if (cmd == CTRL_SYNC) { fflush(img); return RES_OK; } return RES_PARERR; }
