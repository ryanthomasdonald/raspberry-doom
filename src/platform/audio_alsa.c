/*
 * audio_alsa.c - audio.h backend for the device, using alsa-lib.
 *
 * Output: the Raspberry Pi 4's 3.5 mm jack (ALSA card "Headphones",
 * driver snd-bcm2835, enabled by dtparam=audio=on). Settings:
 *   RDOOM_AUDIO=0          no sound
 *   RDOOM_AUDIO_CARD=name  another card by name or number, e.g. "vc4hdmi0"
 *   RDOOM_AUDIO_DEVICE=dev any ALSA device string instead (e.g. "null")
 *   RDOOM_AUDIO_HW_DB=dB   the jack's hardware level (default 0, the max)
 *   RDOOM_AUDIO_LATENCY_MS output buffering (default 60)
 *
 * Why alsa-lib and not tinyalsa: with tinyalsa, snd-bcm2835 accepted audio
 * about 70x faster than real time and the jack stayed silent (see
 * docs/DEVELOPMENT.md). With the same card, kernel and firmware, alsa-lib's
 * aplay and speaker-test play correctly, so the device is driven the same
 * way they drive it.
 *
 * The jack is a PWM output that hard-clips just above digital full scale
 * at 0 dB of hardware gain; its "PCM" control goes up to +4 dB, which
 * distorts badly. The hardware gain is therefore pinned at RDOOM_AUDIO_HW_DB
 * (never above 0 dB) and all mixing headroom is digital.
 */
#define _GNU_SOURCE
#include "audio.h"

#include <alsa/asoundlib.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHUNK_FRAMES 512        /* mixed and written per loop (~11.6 ms) */

static struct {
    snd_pcm_t *pcm;
    char name[64];
    unsigned long long frames;  /* written to the device */
    int peak;                   /* loudest sample sent */
    int errors;                 /* underruns / write errors recovered */
    pthread_t thread;
    atomic_int running;         /* stop flag shared with the audio thread */
} A;

/* Wait up to 3 s for an ALSA card to appear (the launcher loads the
 * driver just before starting us). Returns its index, or -1. */
static int wait_for_card(const char *card)
{
    for (int i = 0; i < 30; i++) {
        int idx = snd_card_get_index(card);
        if (idx >= 0)
            return idx;
        usleep(100 * 1000);
    }
    return -1;
}

static void list_cards(void)
{
    int card = -1, any = 0;
    while (snd_card_next(&card) == 0 && card >= 0) {
        char *name = NULL, *longname = NULL;
        snd_card_get_name(card, &name);
        snd_card_get_longname(card, &longname);
        fprintf(stderr, "audio:   card %d: %s (%s)\n", card,
                name ? name : "?", longname ? longname : "?");
        free(name);
        free(longname);
        any = 1;
    }
    if (!any)
        fprintf(stderr, "audio:   (none: no sound driver is loaded)\n");
}

/* Pin the hardware volume. bcm2835 headphones: simple control "PCM",
 * -102.39..+4.00 dB. Other cards are left alone. */
static void set_hw_volume(int card)
{
    snd_mixer_t *m = NULL;
    char hw[16];
    snprintf(hw, sizeof(hw), "hw:%d", card);
    if (snd_mixer_open(&m, 0) < 0)
        return;
    if (snd_mixer_attach(m, hw) < 0 ||
        snd_mixer_selem_register(m, NULL, NULL) < 0 ||
        snd_mixer_load(m) < 0) {
        snd_mixer_close(m);
        return;
    }
    snd_mixer_selem_id_t *sid;
    snd_mixer_selem_id_alloca(&sid);
    snd_mixer_selem_id_set_name(sid, "PCM");
    snd_mixer_elem_t *e = snd_mixer_find_selem(m, sid);
    long lo, hi;
    if (e && snd_mixer_selem_has_playback_volume(e) &&
        snd_mixer_selem_get_playback_dB_range(e, &lo, &hi) == 0 &&
        lo == -10239 && hi == 400) {
        const char *env = getenv("RDOOM_AUDIO_HW_DB");
        long v = (long)((env && *env ? atof(env) : 0.0) * 100);
        if (v > 0)
            v = 0;      /* never above 0 dB: the jack clips */
        if (v < lo)
            v = lo;
        snd_mixer_selem_set_playback_dB_all(e, v, 0);
        if (snd_mixer_selem_has_playback_switch(e))
            snd_mixer_selem_set_playback_switch_all(e, 1);
        fprintf(stderr, "audio: hardware volume %.2f dB\n", v / 100.0);
    }
    snd_mixer_close(m);
}

static void *audio_thread(void *arg)
{
    (void)arg;
    static int16_t buf[CHUNK_FRAMES * 2];
    while (atomic_load(&A.running)) {
        ra_mix(buf, CHUNK_FRAMES);
        for (int i = 0; i < CHUNK_FRAMES * 2; i++) {
            int v = buf[i] < 0 ? -buf[i] : buf[i];
            if (v > A.peak)
                A.peak = v;
        }
        const int16_t *p = buf;
        snd_pcm_uframes_t left = CHUNK_FRAMES;
        while (left > 0 && atomic_load(&A.running)) {
            snd_pcm_sframes_t n = snd_pcm_writei(A.pcm, p, left);
            if (n < 0) {
                /* underrun (EPIPE) or suspend: recover and carry on */
                if (__atomic_fetch_add(&A.errors, 1, __ATOMIC_RELAXED) < 5)
                    fprintf(stderr, "audio: %s\n", snd_strerror((int)n));
                if (snd_pcm_recover(A.pcm, (int)n, 1) < 0)
                    break;
                continue;
            }
            p += n * 2;
            left -= (snd_pcm_uframes_t)n;
            A.frames += (unsigned long long)n;
        }
    }
    return NULL;
}

int ra_init(void)
{
    const char *e = getenv("RDOOM_AUDIO");
    if (e && *e && atoi(e) == 0) {
        fprintf(stderr, "audio: disabled (RDOOM_AUDIO=0)\n");
        return -1;
    }

    int card = -1;
    const char *dev = getenv("RDOOM_AUDIO_DEVICE");
    if (dev && *dev) {
        snprintf(A.name, sizeof(A.name), "%s", dev);
    } else {
        const char *want = getenv("RDOOM_AUDIO_CARD");
        if (!want || !*want)
            want = "Headphones";
        card = wait_for_card(want);
        if (card < 0) {
            fprintf(stderr, "audio: no ALSA card \"%s\"; running silent. "
                    "Cards present:\n", want);
            list_cards();
            return -1;
        }
        /* hw: talk to the card directly: no software mixing/resampling */
        snprintf(A.name, sizeof(A.name), "hw:%d,0", card);
    }

    int err = snd_pcm_open(&A.pcm, A.name, SND_PCM_STREAM_PLAYBACK, 0);
    if (err < 0) {
        fprintf(stderr, "audio: %s: %s; running silent\n", A.name,
                snd_strerror(err));
        A.pcm = NULL;
        return -1;
    }
    const char *l = getenv("RDOOM_AUDIO_LATENCY_MS");
    unsigned latency_us = (unsigned)((l && *l ? atoi(l) : 60) * 1000);
    err = snd_pcm_set_params(A.pcm, SND_PCM_FORMAT_S16_LE,
                             SND_PCM_ACCESS_RW_INTERLEAVED, 2, RA_OUT_RATE,
                             0 /* no resampling */, latency_us);
    if (err < 0) {
        fprintf(stderr, "audio: %s: %s; running silent\n", A.name,
                snd_strerror(err));
        snd_pcm_close(A.pcm);
        A.pcm = NULL;
        return -1;
    }
    if (card >= 0)
        set_hw_volume(card);

    snd_pcm_uframes_t buffer = 0, period = 0;
    snd_pcm_get_params(A.pcm, &buffer, &period);

    ra_mixer_reset();
    atomic_store(&A.running, 1);
    if (pthread_create(&A.thread, NULL, audio_thread, NULL) != 0) {
        atomic_store(&A.running, 0);
        snd_pcm_close(A.pcm);
        A.pcm = NULL;
        return -1;
    }
    fprintf(stderr, "audio: %s, %d Hz stereo, buffer %lu frames "
            "(%.0f ms), period %lu\n", A.name, RA_OUT_RATE,
            (unsigned long)buffer, buffer * 1000.0 / RA_OUT_RATE,
            (unsigned long)period);
    return 0;
}

void ra_shutdown(void)
{
    if (!A.pcm)
        return;
    atomic_store(&A.running, 0);
    pthread_join(A.thread, NULL);
    /* One line that tells, after the fact, whether sound was clocked out
     * in real time: "played" should match how long the game ran. */
    fprintf(stderr, "audio: played %.1f s to %s, loudest sample %d "
            "(%.1f dBFS), %d underruns/errors\n",
            A.frames / (double)RA_OUT_RATE, A.name, A.peak,
            A.peak ? 20.0 * log10(A.peak / 32768.0) : -999.0, A.errors);
    snd_pcm_drop(A.pcm);
    snd_pcm_close(A.pcm);
    A.pcm = NULL;
}

int ra_underruns(void)
{
    return __atomic_load_n(&A.errors, __ATOMIC_RELAXED);
}
