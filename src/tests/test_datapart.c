/*
 * test_datapart.c - the card's data partition (platform/datapart.h): where
 * it goes on cards of every size, and that it's left alone once there.
 */
#include "../platform/datapart.h"

#include <stdio.h>
#include <string.h>

static int failures;

/* the image's table: RDOOMBOOT (FAT32) at 1 MiB, 512 MiB; the root
 * filesystem after it, root_mib long */
static void image_mbr(uint8_t mbr[512], uint32_t root_mib)
{
    memset(mbr, 0, 512);
    uint32_t p[2][3] = { { 0x0c, 2048, 512 * 2048 }, { 0x83, 2048 + 512 * 2048, root_mib * 2048 } };
    for (int i = 0; i < 2; i++) {
        uint8_t *e = mbr + 446 + 16 * i;
        e[4] = (uint8_t)p[i][0];
        for (int k = 0; k < 4; k++) {
            e[8 + k] = (uint8_t)(p[i][1] >> (8 * k));
            e[12 + k] = (uint8_t)(p[i][2] >> (8 * k));
        }
    }
    mbr[0] = 0xfa;                      /* (boot code: must be kept) */
    mbr[510] = 0x55, mbr[511] = 0xaa;
}

static void expect(const char *what, int got, int want, uint32_t start, uint32_t size,
                   uint32_t want_start, uint64_t want_end)
{
    int ok = got == want && (want != DATAPART_ADD
                             || (start == want_start && (uint64_t)start + size == want_end
                                 && start % DATAPART_ALIGN == 0));
    printf("  %-34s %s%s\n", what,
           got == DATAPART_ADD ? "add" : got == DATAPART_EXISTS ? "exists"
           : got == DATAPART_NO_ROOM ? "no room" : "bad", ok ? "" : "   FAIL");
    if (!ok)
        failures++;
}

int main(void)
{
    uint8_t mbr[512];
    uint32_t s = 0, n = 0;
    int r;
    const uint64_t GiB = 2097152;       /* sectors */
    /* cards from 2 GB to 2 TB and past it: one partition to the end each,
     * at 1 GiB */
    static const struct { const char *name; uint64_t sectors; } cards[] = {
        { "2 GB card", 3906250 }, { "8 GB card", 15523840 }, { "16 GB card", 31116288 },
        { "32 GB card (the Pi 4's)", 62333952 }, { "64 GB card (the Pi 5's)", 124735488 },
        { "128 GB card", 249737216 }, { "512 GB card", 1000341504 },
        { "1 TB card", 1953525168 },
    };
    for (size_t i = 0; i < sizeof(cards) / sizeof(*cards); i++) {
        image_mbr(mbr, 200);
        r = datapart_plan(mbr, cards[i].sectors, 0, &s, &n);
        expect(cards[i].name, r, DATAPART_ADD, s, n, DATAPART_START, cards[i].sectors - DATAPART_TAIL);
    }
    /* past the MBR's 2 TiB: as much as it can say */
    image_mbr(mbr, 200);
    r = datapart_plan(mbr, 7814037168ull, 0, &s, &n);
    expect("4 TB card (up to 2 TiB)", r, DATAPART_ADD, s, n, DATAPART_START, 0xffffffffull - DATAPART_TAIL);
    /* too small: 1 GiB + 32 MiB */
    image_mbr(mbr, 200);
    r = datapart_plan(mbr, GiB + 65536, 0, &s, &n);
    expect("1 GiB + 32 MiB card", r, DATAPART_NO_ROOM, s, n, 0, 0);
    r = datapart_plan(mbr, GiB / 2, 0, &s, &n);
    expect("512 MiB card", r, DATAPART_NO_ROOM, s, n, 0, 0);
    /* an image grown past 1 GiB: after it, at a 4 MiB boundary */
    image_mbr(mbr, 700);                /* (ends at 1 MiB + 1212 MiB) */
    r = datapart_plan(mbr, cards[3].sectors, 0, &s, &n);
    expect("image past 1 GiB", r, DATAPART_ADD, s, n, 1216 * 2048, cards[3].sectors - DATAPART_TAIL);
    /* added: then left alone, the rest of the sector as it was */
    image_mbr(mbr, 200);
    uint8_t before[512];
    memcpy(before, mbr, 512);
    datapart_plan(mbr, cards[3].sectors, 0, &s, &n);
    datapart_set(mbr, s, n);
    int kept = memcmp(mbr, before, 446 + 32) == 0 && memcmp(mbr + 446 + 48, before + 446 + 48,
                                                             512 - 446 - 48) == 0
               && mbr[446 + 32 + 4] == DATAPART_TYPE;
    printf("  %-34s %s\n", "only the third entry written", kept ? "yes" : "no   FAIL");
    failures += !kept;
    r = datapart_plan(mbr, cards[3].sectors, 0, &s, &n);
    expect("a card that has it", r, DATAPART_EXISTS, s, n, 0, 0);
    /* the same image written again: the same partition (its files kept) */
    uint32_t s1 = s, n1 = n;
    image_mbr(mbr, 200);
    datapart_plan(mbr, cards[3].sectors, 0, &s, &n);
    int same = s == s1 && n == n1;
    printf("  %-34s %s\n", "rewritten card: the same place", same ? "yes" : "no   FAIL");
    failures += !same;
    /* a card written again whose data partition ran to its very end (as
     * before the tail was left): as large as its filesystem, still there */
    image_mbr(mbr, 200);
    r = datapart_plan(mbr, cards[3].sectors, cards[3].sectors - DATAPART_START, &s, &n);
    expect("re-attached at its filesystem's size", r, DATAPART_ADD, s, n, DATAPART_START,
           cards[3].sectors);
    /* ...but not one larger than the card */
    r = datapart_plan(mbr, cards[3].sectors, cards[3].sectors, &s, &n);
    expect("a filesystem larger than the card", r, DATAPART_ADD, s, n, DATAPART_START,
           cards[3].sectors - DATAPART_TAIL);
    /* the filesystems' sizes, from their first sectors */
    {
        uint8_t b[512];
        memset(b, 0, 512);
        b[11] = 0x00, b[12] = 0x02;                 /* 512 bytes a sector */
        b[32] = 0x00, b[33] = 0x20, b[34] = 0x96, b[35] = 0x03;    /* 60170240 */
        memcpy(b + 82, "FAT32   ", 8);
        b[510] = 0x55, b[511] = 0xaa;
        int ok = datapart_fs_sectors(b) == 60170240;
        memset(b, 0, 512);
        memcpy(b + 3, "EXFAT   ", 8);
        b[72] = 0x00, b[73] = 0x00, b[74] = 0x10;  /* 1048576 sectors */
        b[108] = 9;
        b[510] = 0x55, b[511] = 0xaa;
        ok &= datapart_fs_sectors(b) == 1048576;
        b[108] = 12;                                /* 4096-byte sectors */
        ok &= datapart_fs_sectors(b) == 8388608;
        memset(b, 0, 512);
        ok &= datapart_fs_sectors(b) == 0;          /* nothing */
        printf("  %-34s %s\n", "FAT32/exFAT sizes read", ok ? "yes" : "no   FAIL");
        failures += !ok;
    }
    /* not an MBR, a GPT disk */
    memset(mbr, 0, 512);
    r = datapart_plan(mbr, cards[3].sectors, 0, &s, &n);
    expect("no table", r, DATAPART_BAD, s, n, 0, 0);
    image_mbr(mbr, 200);
    mbr[446 + 4] = 0xee;
    r = datapart_plan(mbr, cards[3].sectors, 0, &s, &n);
    expect("GPT (protective MBR)", r, DATAPART_BAD, s, n, 0, 0);

    printf(failures ? "test_datapart: %d FAILED\n" : "test_datapart: all passed\n", failures);
    return failures != 0;
}
