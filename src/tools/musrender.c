/*
 * musrender - render a DOOM music lump to a WAV file through the same
 * code the game uses (mus.c + music.c + the mixer), on a PC.
 *
 *   musrender doom1.wad D_E1M1 60 e1m1.wav [volume 0..120]
 *   musrender sigil2mp3.wad D_E6M1 0 - 120   the whole song once, no file
 *
 * The soundfont is chosen exactly as on the device (RDOOM_SOUNDFONT,
 * RDOOM_SOUNDFONT_DIR, default ./SoundFonts here). Handy for comparing
 * soundfonts and for checking levels; it prints the peak and RMS.
 */
#include "audio.h"
#include "music.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *load_lump(const char *wad, const char *name, size_t *len)
{
    FILE *f = fopen(wad, "rb");
    uint8_t h[12];
    if (!f || fread(h, 1, 12, f) != 12)
        return NULL;
    uint32_t n = h[4] | h[5] << 8 | h[6] << 16 | (uint32_t)h[7] << 24;
    uint32_t dir = h[8] | h[9] << 8 | h[10] << 16 | (uint32_t)h[11] << 24;
    fseek(f, dir, SEEK_SET);
    for (uint32_t i = 0; i < n; i++) {
        uint8_t e[16];
        if (fread(e, 1, 16, f) != 16)
            break;
        if (strncasecmp((char *)e + 8, name, 8) == 0) {
            uint32_t pos = e[0] | e[1] << 8 | e[2] << 16 | (uint32_t)e[3] << 24;
            uint32_t sz = e[4] | e[5] << 8 | e[6] << 16 | (uint32_t)e[7] << 24;
            uint8_t *d = malloc(sz ? sz : 1);
            fseek(f, pos, SEEK_SET);
            if (fread(d, 1, sz, f) != sz)
                return NULL;
            fclose(f);
            *len = sz;
            return d;
        }
    }
    fclose(f);
    return NULL;
}

static void put16(FILE *f, unsigned v) { fputc(v & 255, f); fputc((v >> 8) & 255, f); }
static void put32(FILE *f, uint32_t v) { put16(f, v & 0xffff); put16(f, v >> 16); }

int main(int argc, char **argv)
{
    if (argc < 5) {
        fprintf(stderr, "usage: %s file.wad LUMP seconds out.wav [volume]\n",
                argv[0]);
        return 2;
    }
    if (!getenv("RDOOM_SOUNDFONT_DIR"))
        setenv("RDOOM_SOUNDFONT_DIR", "SoundFonts", 1);
    size_t len;
    uint8_t *song = load_lump(argv[1], argv[2], &len);
    if (!song) {
        fprintf(stderr, "no lump %s in %s\n", argv[2], argv[1]);
        return 1;
    }
    ra_mixer_reset();
    if (rm_init() != 0)
        return 1;
    rm_set_volume(argc > 5 ? atoi(argv[5]) : 120);
    /* 0 seconds: the whole song, once */
    int whole = atof(argv[3]) <= 0;
    if (rm_play(song, len, !whole) != 0)
        return 1;

    uint32_t frames = whole ? 0xffffffffu : (uint32_t)(atof(argv[3]) * RA_OUT_RATE);
    FILE *f = strcmp(argv[4], "-") ? fopen(argv[4], "wb") : fopen("/dev/null", "wb");
    if (!f)
        return 1;
    fwrite("RIFF", 1, 4, f); put32(f, 36 + frames * 4);
    fwrite("WAVEfmt ", 1, 8, f); put32(f, 16);
    put16(f, 1); put16(f, 2); put32(f, RA_OUT_RATE);
    put32(f, RA_OUT_RATE * 4); put16(f, 4); put16(f, 16);
    fwrite("data", 1, 4, f); put32(f, frames * 4);

    static int16_t buf[1024 * 2];
    int peak = 0, clipped = 0;
    double sum = 0;
    uint32_t done;
    for (done = 0; done < frames; ) {
        if (whole && !rm_playing())
            break;
        int n = frames - done > 1024 ? 1024 : (int)(frames - done);
        ra_mix(buf, n);
        for (int i = 0; i < 2 * n; i++) {
            int v = abs(buf[i]);
            if (v > peak)
                peak = v;
            if (v >= 32767)
                clipped++;
            sum += (double)buf[i] * buf[i];
            put16(f, (uint16_t)buf[i]);
        }
        done += (uint32_t)n;
    }
    frames = done;
    /* (the header's sizes, now that the length is known) */
    fseek(f, 4, SEEK_SET);
    put32(f, 36 + frames * 4);
    fseek(f, 40, SEEK_SET);
    put32(f, frames * 4);
    fclose(f);
    double rms = sqrt(sum / (2.0 * (frames ? frames : 1)));
    printf("%s: %.0f s, peak %d (%.1f dBFS), rms %.0f (%.1f dBFS), "
           "%d clipped samples\n", argv[2], frames / (double)RA_OUT_RATE,
           peak, 20 * log10(peak / 32768.0 + 1e-9), rms,
           20 * log10(rms / 32768.0 + 1e-9), clipped);
    rm_shutdown();
    return 0;
}
