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
 * partition that has none), the partition as large as that filesystem.
 * A new one runs to 16 MiB before the end of the card (Raspberry Pi Imager
 * on a Mac zeroes a card's last MiB before writing an image): any size,
 * up to the MBR's 2 TiB.
 */
#ifndef RDOOM_DATAPART_H
#define RDOOM_DATAPART_H

#include <stdint.h>

#define DATAPART_START  2097152u        /* sectors: 1 GiB */
#define DATAPART_ALIGN  8192u           /* sectors: 4 MiB */
#define DATAPART_MIN    131072u         /* sectors: 64 MiB at least */
#define DATAPART_TAIL   32768u          /* sectors: 16 MiB left at the end */
#define DATAPART_TYPE   0x0c            /* FAT32 (LBA) */

enum {
    DATAPART_ADD,               /* *start, *size: the partition to add */
    DATAPART_EXISTS,            /* there's a third partition already */
    DATAPART_NO_ROOM,           /* the card is too small */
    DATAPART_BAD,               /* not an MBR (MS-DOS) partition table */
};

/* What to do with a card of disk_sectors 512-byte sectors whose first
 * sector is mbr. existing: the size (sectors) of a filesystem already at
 * the place the partition goes (datapart_fs_sectors of its first sector;
 * 0: none, or not known yet): the partition is made that size, if it fits
 * on the card. */
int datapart_plan(const uint8_t mbr[512], uint64_t disk_sectors, uint64_t existing,
                  uint32_t *start, uint32_t *size);

/* The size in 512-byte sectors of the FAT (12/16/32) or exFAT filesystem
 * whose first sector is boot; 0 if it isn't one. */
uint64_t datapart_fs_sectors(const uint8_t boot[512]);

/* mbr with the third partition's entry filled in (start, size sectors) */
void datapart_set(uint8_t mbr[512], uint32_t start, uint32_t size);

#endif
