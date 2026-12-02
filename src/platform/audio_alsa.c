/*
 * audio_alsa.c - audio.h backend for the device, using tinyalsa.
 *
 * Output: the Raspberry Pi 4's 3.5 mm jack (ALSA card "Headphones",
 * driver snd-bcm2835, enabled by dtparam=audio=on). RDOOM_AUDIO_CARD picks
 * another card by name or number, e.g. "vc4hdmi0" for HDMI audio, and
 * RDOOM_AUDIO=0 disables sound.
 *
 * The jack is a PWM output that hard-clips just above digital full scale
 * at 0 dB of hardware gain; its "PCM Playback Volume" control goes up to
 * +4 dB, which distorts badly. The hardware gain is therefore pinned at
 * RDOOM_AUDIO_HW_DB (default 0 dB) and all mixing headroom is digital.
 */
#define _GNU_SOURCE
#include "audio.h"

#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <tinyalsa/asoundlib.h>

#define PERIOD_FRAMES 512      /* ~11.6 ms at 44.1 kHz */
#define PERIOD_COUNT  4        /* ~46 ms of buffering */

static struct {
    struct pcm *pcm;
    int card;
    unsigned long long frames;   /* written to the device */
    int peak;                    /* loudest sample sent */
    int errors;                  /* failed writes (underruns etc.) */
    pthread_t thread;
    atomic_int running;     /* stop flag shared with the audio thread */
} A;

/* Find an ALSA card by name in /proc/asound/cards; -1 if not found. */
static int find_card(const char *want)
{
    if (want && isdigit((unsigned char)want[0]))
        return atoi(want);
    FILE *f = fopen("/proc/asound/cards", "r");
    if (!f)
        return -1;
    char line[256];
    int found = -1;
    while (found < 0 && fgets(line, sizeof(line), f)) {
        int num;
        char id[64];
        /* " 0 [Headphones     ]: bcm2835_headpho - bcm2835 Headphones" */
        if (sscanf(line, " %d [%63[^] ]", &num, id) == 2 &&
            strcasecmp(id, want) == 0)
            found = num;
    }
    fclose(f);
    return found;
}

/* Pin the hardware volume (bcm2835 headphones: "PCM Playback Volume",
 * range -10239..400 in 0.01 dB). Other cards are left alone. */
static void set_hw_volume(int card)
{
    struct mixer *m = mixer_open(card);
    if (!m)
        return;
    struct mixer_ctl *ctl = mixer_get_ctl_by_name(m, "PCM Playback Volume");
    if (ctl) {
        int lo = mixer_ctl_get_range_min(ctl);
        int hi = mixer_ctl_get_range_max(ctl);
        if (lo == -10239 && hi == 400) {
            const char *e = getenv("RDOOM_AUDIO_HW_DB");
            int v = (int)((e && *e ? atof(e) : 0.0) * 100);
            if (v > 0)
                v = 0;      /* never above 0 dB: the jack clips */
            if (v < lo)
                v = lo;
            for (unsigned i = 0; i < mixer_ctl_get_num_values(ctl); i++)
                mixer_ctl_set_value(ctl, i, v);
            fprintf(stderr, "audio: hardware volume %.2f dB\n", v / 100.0);
        }
    }
    struct mixer_ctl *sw = mixer_get_ctl_by_name(m, "PCM Playback Switch");
    if (sw)
        for (unsigned i = 0; i < mixer_ctl_get_num_values(sw); i++)
            mixer_ctl_set_value(sw, i, 1);
    mixer_close(m);
}

static void *audio_thread(void *arg)
{
    (void)arg;
    static int16_t buf[PERIOD_FRAMES * 2];
    while (atomic_load(&A.running)) {
        ra_mix(buf, PERIOD_FRAMES);
        for (int i = 0; i < PERIOD_FRAMES * 2; i++) {
            int v = buf[i] < 0 ? -buf[i] : buf[i];
            if (v > A.peak)
                A.peak = v;
        }
        if (pcm_writei(A.pcm, buf, PERIOD_FRAMES) < 0) {
            /* underrun or error: tinyalsa re-prepares on the next write */
            if (A.errors++ < 5)
                fprintf(stderr, "audio: %s\n", pcm_get_error(A.pcm));
        } else {
            A.frames += PERIOD_FRAMES;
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
    const char *want = getenv("RDOOM_AUDIO_CARD");
    if (!want || !*want)
        want = "Headphones";
    /* The driver may still be registering the card (the launcher loads
     * it just before starting us): wait up to 3 s, like the video code. */
    int card = -1;
    for (int i = 0; i < 30 && card < 0; i++) {
        card = find_card(want);
        if (card < 0)
            usleep(100 * 1000);
    }
    if (card < 0) {
        fprintf(stderr, "audio: no ALSA card \"%s\"; running silent. "
                "Cards present:\n", want);
        FILE *f = fopen("/proc/asound/cards", "r");
        char line[256];
        int any = 0;
        while (f && fgets(line, sizeof(line), f)) {
            fprintf(stderr, "audio:   %s", line);
            any = 1;
        }
        if (f)
            fclose(f);
        if (!any)
            fprintf(stderr, "audio:   (none: no sound driver is loaded)\n");
        return -1;
    }

    struct pcm_config cfg = {
        .channels = 2,
        .rate = RA_OUT_RATE,
        .period_size = PERIOD_FRAMES,
        .period_count = PERIOD_COUNT,
        .format = PCM_FORMAT_S16_LE,
        .start_threshold = PERIOD_FRAMES,
        .stop_threshold = PERIOD_FRAMES * PERIOD_COUNT,
    };
    A.pcm = pcm_open((unsigned)card, 0, PCM_OUT, &cfg);
    if (!A.pcm || !pcm_is_ready(A.pcm)) {
        fprintf(stderr, "audio: card %d (%s): %s; running silent\n", card,
                want, A.pcm ? pcm_get_error(A.pcm) : "open failed");
        if (A.pcm)
            pcm_close(A.pcm);
        A.pcm = NULL;
        return -1;
    }
    set_hw_volume(card);
    A.card = card;

    ra_mixer_reset();
    atomic_store(&A.running, 1);
    if (pthread_create(&A.thread, NULL, audio_thread, NULL) != 0) {
        atomic_store(&A.running, 0);
        pcm_close(A.pcm);
        A.pcm = NULL;
        return -1;
    }
    fprintf(stderr, "audio: card %d (%s), %d Hz stereo, %d x %d frames\n",
            card, want, RA_OUT_RATE, PERIOD_COUNT, PERIOD_FRAMES);
    return 0;
}

void ra_shutdown(void)
{
    if (!A.pcm)
        return;
    atomic_store(&A.running, 0);
    pthread_join(A.thread, NULL);
    /* One line that tells, after the fact, whether sound reached the card:
     * peak 0 means only silence was ever sent. */
    fprintf(stderr, "audio: played %.1f s to card %d, loudest sample %d "
            "(%.1f dBFS), %d write errors\n",
            A.frames / (double)RA_OUT_RATE, A.card, A.peak,
            A.peak ? 20.0 * log10(A.peak / 32768.0) : -999.0, A.errors);
    pcm_close(A.pcm);
    A.pcm = NULL;
}
