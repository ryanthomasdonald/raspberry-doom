/*
 * Host tests for the software mixer (src/platform/mixer.c).
 *
 *   make -C src test
 */
#include <stdio.h>
#include <string.h>

#include "../platform/audio.h"

static int failures;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; \
    printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

static int16_t out[2 * 8192];

/* expected output for a voice sum x, after the effects master level */
#define G(x) (((x) * RA_SFX_GAIN_Q8) >> 8)

int main(void)
{
    static uint8_t loud[100], ramp[2], quiet[100];
    memset(loud, 255, sizeof(loud));    /* +127 */
    memset(quiet, 128, sizeof(quiet));  /* silence */
    ramp[0] = 128; ramp[1] = 192;       /* 0 then +64 */

    /* 1. length: 100 samples at 11025 Hz last exactly 400 frames at 44.1k,
     *    full volume peaks at G(127*127) = 11403 (about -9 dBFS) */
    ra_mixer_reset();
    int h = ra_play(loud, sizeof(loud), 11025, 127, 127);
    CHECK(h > 0, "handle %d", h);
    ra_mix(out, 500);
    CHECK(out[0] == G(16129) && out[1] == G(16129), "level %d/%d", out[0], out[1]);
    CHECK(out[2 * 399] == G(16129), "frame 399 = %d", out[2 * 399]);
    CHECK(out[2 * 400] == 0, "frame 400 = %d (should have ended)",
          out[2 * 400]);
    CHECK(!ra_playing(h), "still playing after its end");

    /* 2. panning: left only */
    ra_mixer_reset();
    ra_play(loud, sizeof(loud), 11025, 127, 0);
    ra_mix(out, 4);
    CHECK(out[0] == G(16129) && out[1] == 0, "pan %d/%d", out[0], out[1]);

    /* 3. linear interpolation: 0 -> 64 over 4 output frames */
    ra_mixer_reset();
    ra_play(ramp, sizeof(ramp), 11025, 127, 127);
    ra_mix(out, 8);
    int expect[] = { 0, 16 * 127, 32 * 127, 48 * 127, 64 * 127 };
    for (int i = 0; i < 5; i++)
        CHECK(out[2 * i] == G(expect[i]), "interp frame %d = %d, want %d", i,
              out[2 * i], G(expect[i]));

    /* 4. saturation: three full-scale voices clamp instead of wrapping */
    ra_mixer_reset();
    for (int i = 0; i < 3; i++)
        ra_play(loud, sizeof(loud), 11025, 127, 127);
    ra_mix(out, 4);
    CHECK(out[0] == 32767, "saturation %d", out[0]);

    /* 5. stop, volume change, silence, voice exhaustion */
    ra_mixer_reset();
    h = ra_play(loud, sizeof(loud), 11025, 127, 127);
    ra_set_volume(h, 64, 32);
    ra_mix(out, 4);
    CHECK(out[0] == G(127 * 64) && out[1] == G(127 * 32), "volume %d/%d", out[0],
          out[1]);
    ra_stop(h);
    CHECK(!ra_playing(h), "playing after stop");
    ra_mix(out, 4);
    CHECK(out[0] == 0, "sound after stop: %d", out[0]);
    ra_play(quiet, sizeof(quiet), 11025, 127, 127);
    ra_mix(out, 4);
    CHECK(out[0] == 0 && out[1] == 0, "silence %d/%d", out[0], out[1]);
    ra_mixer_reset();
    for (int i = 0; i < RA_MAX_VOICES; i++)
        CHECK(ra_play(loud, sizeof(loud), 11025, 1, 1) > 0, "voice %d", i);
    CHECK(ra_play(loud, sizeof(loud), 11025, 1, 1) == 0,
          "more voices than RA_MAX_VOICES");

    /* 6. other source rates: 22050 Hz -> 2 output frames per sample */
    ra_mixer_reset();
    h = ra_play(loud, sizeof(loud), 22050, 127, 127);
    ra_mix(out, 201);
    CHECK(out[2 * 199] == G(16129) && out[2 * 200] == 0,
          "22050 Hz length: %d %d", out[2 * 199], out[2 * 200]);

    if (failures) {
        printf("\n%d mixer check(s) FAILED\n", failures);
        return 1;
    }
    printf("all mixer checks passed\n");
    return 0;
}
