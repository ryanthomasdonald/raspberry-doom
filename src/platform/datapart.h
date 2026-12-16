/*
 * datapart.h - the card's data partition (v1.9.0): the room left on the SD
 * card after the image's two partitions (RDOOMBOOT, the root filesystem),
 * made the card's third partition on its first boot, for the user's WADs
 * and soundfonts (FAT32, RDOOMDATA: formatted by the boot script).
 *
 * It starts at a fixed place, DATAPART_START (or the next 4 MiB boundary
 * after the image's partitions, if they ever grow past it), so that
 * writing a newer image onto the same card makes the same partition again:
 * the filesystem still there in it is kept (the boot script formats only a
 * partition that has none). It runs to the end of the card: any size, up
 * to the MBR's 2 TiB.
 */
#ifndef RDOOM_DATAPART_H
#define RDOOM_DATAPART_H

#include <stdint.h>

#define DATAPART_START  2097152u        /* sectors: 1 GiB */
#define DATAPART_ALIGN  8192u           /* sectors: 4 MiB */
#define DATAPART_MIN    131072u         /* sectors: 64 MiB at least */
#define DATAPART_TYPE   0x0c            /* FAT32 (LBA) */

enum {
    DATAPART_ADD,               /* *start, *size: the partition to add */
    DATAPART_EXISTS,            /* there's a third partition already */
    DATAPART_NO_ROOM,           /* the card is too small */
    DATAPART_BAD,               /* not an MBR (MS-DOS) partition table */
};

/* What to do with a card of disk_sectors 512-byte sectors whose first
 * sector is mbr. */
int datapart_plan(const uint8_t mbr[512], uint64_t disk_sectors,
                  uint32_t *start, uint32_t *size);

/* mbr with the third partition's entry filled in (start, size sectors) */
void datapart_set(uint8_t mbr[512], uint32_t start, uint32_t size);

#endif
