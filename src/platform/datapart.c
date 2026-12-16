/*
 * datapart.c - the card's data partition (datapart.h).
 */
#include "datapart.h"

#include <string.h>

static uint32_t le32(const uint8_t *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

int datapart_plan(const uint8_t mbr[512], uint64_t disk_sectors,
                  uint32_t *start, uint32_t *size)
{
    if (mbr[510] != 0x55 || mbr[511] != 0xaa)
        return DATAPART_BAD;
    /* (a GPT disk's protective MBR: not ours) */
    for (int i = 0; i < 4; i++)
        if (mbr[446 + 16 * i + 4] == 0xee)
            return DATAPART_BAD;
    const uint8_t *e3 = mbr + 446 + 32;
    if (e3[4] != 0 || le32(e3 + 12) != 0)
        return DATAPART_EXISTS;
    /* after every partition there is */
    uint64_t end = 0;
    for (int i = 0; i < 4; i++) {
        const uint8_t *e = mbr + 446 + 16 * i;
        if (!e[4])
            continue;
        uint64_t s = le32(e + 8), n = le32(e + 12);
        if (s + n > end)
            end = s + n;
    }
    uint64_t s = (end + DATAPART_ALIGN - 1) / DATAPART_ALIGN * DATAPART_ALIGN;
    if (s < DATAPART_START)
        s = DATAPART_START;
    /* to the end of the card (the MBR's limit: 2^32 - 1 sectors each) */
    if (disk_sectors > 0xffffffffull)
        disk_sectors = 0xffffffffull;
    if (s >= disk_sectors || disk_sectors - s < DATAPART_MIN)
        return DATAPART_NO_ROOM;
    uint64_t n = disk_sectors - s;
    if (s + n > 0xffffffffull)
        n = 0xffffffffull - s;
    *start = (uint32_t)s;
    *size = (uint32_t)n;
    return DATAPART_ADD;
}

void datapart_set(uint8_t mbr[512], uint32_t start, uint32_t size)
{
    uint8_t *e = mbr + 446 + 32;
    memset(e, 0, 16);
    /* no CHS address (LBA only: the "too large" values, as fdisk writes) */
    e[1] = 0xfe, e[2] = 0xff, e[3] = 0xff;
    e[4] = DATAPART_TYPE;
    e[5] = 0xfe, e[6] = 0xff, e[7] = 0xff;
    for (int k = 0; k < 4; k++) {
        e[8 + k] = (uint8_t)(start >> (8 * k));
        e[12 + k] = (uint8_t)(size >> (8 * k));
    }
}
