/*
 * test_mus.c - MUS sequencer tests: exact MIDI translation of hand-made
 * scores, looping and broken data, then every song in the shareware IWAD
 * played through to the end.
 */
#include "mus.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, \
                          __LINE__, #c); failures++; } } while (0)

typedef struct { uint8_t st, d1, d2; } msg;
static msg log_[100000];
static int nlog;
static int notes_on;            /* sounding notes, from on/off pairs */
static uint8_t sounding[16][128];

static void rec(void *ctx, uint8_t st, uint8_t d1, uint8_t d2)
{
    (void)ctx;
    if (nlog < 100000)
        log_[nlog++] = (msg){ st, d1, d2 };
    int ch = st & 15;
    if ((st & 0xf0) == 0x90 && d2) {
        if (!sounding[ch][d1]++)
            notes_on++;
    } else if ((st & 0xf0) == 0x80 || (st & 0xf0) == 0x90) {
        if (sounding[ch][d1]) {
            sounding[ch][d1] = 0;
            notes_on--;
        }
    } else if ((st & 0xf0) == 0xB0 && (d1 == 123 || d1 == 120)) {
        for (int k = 0; k < 128; k++)
            if (sounding[ch][k]) {
                sounding[ch][k] = 0;
                notes_on--;
            }
    }
}

static void reset_log(void)
{
    nlog = 0;
    notes_on = 0;
    memset(sounding, 0, sizeof(sounding));
}

/* Wrap a score in a MUS header. */
static size_t make_mus(uint8_t *out, const uint8_t *score, size_t n)
{
    memset(out, 0, 16);
    memcpy(out, "MUS\x1a", 4);
    out[4] = n & 255; out[5] = n >> 8;
    out[6] = 16;                      /* score starts right after */
    memcpy(out + 16, score, n);
    return 16 + n;
}

static int has(int i, int st, int d1, int d2)
{
    return i < nlog && log_[i].st == st && log_[i].d1 == d1 &&
           (d2 < 0 || log_[i].d2 == d2);
}

static void test_translation(void)
{
    static const uint8_t score[] = {
        0x10, 0x80 | 60, 100,         /* ch0 play 60, velocity 100 */
        0x80 | 0x40, 0x00, 5,         /* ch0 program 5, then delay: */
        0x81, 0x00,                   /*   (2-byte delay 0x81 0x00 = 128) */
        0x00, 60,                     /* ch0 release 60 */
        0x10 | 0x80, 62, 10,          /* ch0 play 62 (velocity 100 kept), delay 10 */
        0x4f, 0x00, 7,                /* ch15 (percussion) program 7 */
        0x29, 128,                    /* ch9 pitch bend centre */
        0x29, 255,                    /* ch9 pitch bend max */
        0x31, 11,                     /* ch1 system 11 = all notes off */
        0x40, 3, 200,                 /* ch0 volume 200 -> 127 */
        0x40, 6, 40,                  /* ch0 reverb */
        0x1f, 36,                     /* ch15 play 36 (default velocity 127) */
        0x50,                         /* measure end */
        0x60,                         /* score end */
    };
    uint8_t lump[256];
    mus_song s;
    size_t len = make_mus(lump, score, sizeof(score));
    reset_log();
    CHECK(mus_open(&s, lump, len, 0) == 0);
    /* program change, then the delay of 0x81 0x00 = 128 ticks */
    CHECK(mus_step(&s, rec, NULL) == 128);
    CHECK(nlog == 2 && has(0, 0x90, 60, 100) && has(1, 0xC0, 5, -1));
    CHECK(mus_step(&s, rec, NULL) == 10);
    CHECK(has(2, 0x80, 60, -1) && has(3, 0x90, 62, 100));
    CHECK(mus_step(&s, rec, NULL) == 0);
    CHECK(has(4, 0xC9, 7, -1));                 /* MUS 15 -> MIDI 9 */
    CHECK(has(5, 0xEA, 0, 64));                 /* 8192: MUS 9 -> MIDI 10 */
    CHECK(has(6, 0xEA, 0x40, 0x7f));            /* 255*64 = 16320 */
    CHECK(has(7, 0xB1, 123, 0));
    CHECK(has(8, 0xB0, 7, 127));
    CHECK(has(9, 0xB0, 91, 40));
    CHECK(has(10, 0x99, 36, 127));
    CHECK(nlog == 11);
    CHECK(s.ended && mus_step(&s, rec, NULL) == 0 && nlog == 11);
    CHECK(mus_midi_channel(0) == 0 && mus_midi_channel(8) == 8 &&
          mus_midi_channel(9) == 10 && mus_midi_channel(14) == 15 &&
          mus_midi_channel(15) == 9);
}

static void test_loop_and_errors(void)
{
    uint8_t lump[64];
    mus_song s;
    static const uint8_t loop[] = { 0x90, 60, 5, 0x60 };    /* play, wait 5, end */
    size_t len = make_mus(lump, loop, sizeof(loop));
    reset_log();
    CHECK(mus_open(&s, lump, len, 1) == 0);
    for (int i = 0; i < 4; i++)
        CHECK(mus_step(&s, rec, NULL) == 5);
    CHECK(nlog == 4);                       /* the note, once per pass */

    /* a looping score with no delay at all must end, not spin */
    static const uint8_t spin[] = { 0x10, 60, 0x60 };
    len = make_mus(lump, spin, sizeof(spin));
    CHECK(mus_open(&s, lump, len, 1) == 0);
    CHECK(mus_step(&s, rec, NULL) == 0 && s.ended);

    /* truncated mid-event */
    static const uint8_t cut[] = { 0x40, 3 };
    len = make_mus(lump, cut, sizeof(cut));
    CHECK(mus_open(&s, lump, len, 1) == 0);
    CHECK(mus_step(&s, rec, NULL) == 0 && s.ended);

    /* bad magic / offsets */
    memcpy(lump, "MUS\x1b", 4);
    CHECK(mus_open(&s, lump, len, 0) == -1);
    len = make_mus(lump, loop, sizeof(loop));
    lump[6] = 200;
    CHECK(mus_open(&s, lump, len, 0) == -1);
    CHECK(mus_open(&s, lump, 10, 0) == -1);
}

/* Every D_* lump of doom1.wad: play to the end, check that it ends
 * cleanly with all notes released, and print its length. */
static void test_wad(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        printf("(skipping IWAD songs: no %s)\n", path);
        return;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    uint8_t *wad = malloc((size_t)size);
    CHECK(fread(wad, 1, (size_t)size, f) == (size_t)size);
    fclose(f);
    uint32_t n = *(uint32_t *)(wad + 4), dir = *(uint32_t *)(wad + 8);
    int songs = 0;
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t *e = wad + dir + 16 * i;
        if (strncmp((const char *)e + 8, "D_", 2) != 0)
            continue;
        char name[9] = { 0 };
        memcpy(name, e + 8, 8);
        uint32_t pos = *(uint32_t *)e, len = *(uint32_t *)(e + 4);
        mus_song s;
        reset_log();
        CHECK(mus_open(&s, wad + pos, len, 0) == 0);
        uint64_t ticks = 0;
        uint32_t d;
        while ((d = mus_step(&s, rec, NULL)) > 0)
            ticks += d;
        int clean = s.pos <= s.len && s.score[s.pos - 1] == 0x60;
        printf("  %-8s %3llu:%02llu  %6d events, %s\n", name,
               (unsigned long long)(ticks / MUS_TICK_RATE / 60),
               (unsigned long long)(ticks / MUS_TICK_RATE % 60), nlog,
               clean ? "ends cleanly" : "ENDS BROKEN");
        CHECK(clean);
        CHECK(ticks > 3 * MUS_TICK_RATE && ticks < 10 * 60 * MUS_TICK_RATE);
        CHECK(notes_on == 0);               /* nothing left hanging */
        songs++;
    }
    CHECK(songs == 13);          /* E1M1-9, INTER, INTRO, INTROA, VICTOR */
    free(wad);
}

int main(int argc, char **argv)
{
    test_translation();
    test_loop_and_errors();
    test_wad(argc > 1 ? argv[1] : "../WADs/doom1.wad");
    if (failures) {
        printf("test_mus: %d FAILED\n", failures);
        return 1;
    }
    printf("test_mus: all passed\n");
    return 0;
}
