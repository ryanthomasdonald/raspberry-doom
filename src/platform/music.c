/*
 * music.c - see music.h.
 */
#define _GNU_SOURCE
#include "music.h"
#include "stream.h"
#include "audio.h"
#include "mus.h"
#include "sflevel.h"

#include <assert.h>
#include <dirent.h>
#include <fluidsynth.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define BUNDLED_SF2     SF_BUNDLED      /* (sflevel.h) */
#define MAX_RENDER      4096    /* frames per synth call (mixer chunk) */
#define SAMPLES_PER_TICK (RA_OUT_RATE / MUS_TICK_RATE)    /* 315 */

/*
 * Output level, calibrated on the device's FluidSynth (2.5.7) with the
 * bundled TimGM6mb: at the top of the music slider the loudest shareware
 * song (D_E1M2) peaks around -2 dBFS; one sound effect peaks at -9 dBFS.
 * RDOOM_MUSIC_GAIN adjusts from there for louder or quieter soundfonts;
 * TimGM6mb itself now starts 4 dB down (sflevel.h), matched to the SC-55
 * the game's balance was tuned with.
 * (FluidSynth 2.3's reverb is ~8 dB louder than 2.5's, so host builds
 * with an older library sound wetter and louder than the Pi.)
 */
#define MUSIC_SCALE     100000.0f

/*
 * Recorded music (MP3/OGG, stream.c): decoded samples are -1..1, so full
 * scale is 32767. STREAM_DB is its level at the top of the music slider,
 * from a scan of SIGIL II's MP3 edition (musrender, whole songs). At -6
 * dB the peaks were -5.6 dBFS at most and the average loudness -18 to -21
 * dBFS, as MIDI music's (SIGIL II's MIDI edition, E6M1: -18.0, the MP3:
 * -18.4); it sounded right on the Pi, and is set 1 dB lower for a little
 * more headroom (peaks -6.6 dBFS at most). The Audio page's MP3/OGG LEVEL
 * (RDOOM_STREAM_GAIN, dB) adjusts from there.
 */
#define STREAM_DB       (-7.0f)

static_assert(RA_OUT_RATE % MUS_TICK_RATE == 0, "tick must be whole samples");

static struct {
    pthread_mutex_t lock;
    fluid_settings_t *settings;
    fluid_synth_t *synth;
    fluid_player_t *player;     /* MIDI lumps */
    mus_song mus;
    int mus_active;             /* sequencing a MUS song */
    uint32_t until_event;       /* samples until the next MUS event */
    int paused;
    int idle_frames;            /* silent frames since the last song ended */
    float base_gain;            /* MUSIC_SCALE * RDOOM_MUSIC_GAIN */
    float gain;                 /* base_gain * volume curve */
    rs_stream *stream;          /* recorded music (MP3/OGG) playing */
    float stream_base;          /* 32767 * STREAM_DB * RDOOM_STREAM_GAIN */
    float stream_gain;          /* stream_base * volume curve */
    char sf_name[256];
} R = { .lock = PTHREAD_MUTEX_INITIALIZER };

/* ---- soundfont choice ---- */

static int has_sf2_ext(const char *n)
{
    size_t l = strlen(n);
    return l > 4 && strcasecmp(n + l - 4, ".sf2") == 0;
}

static int cmp_str(const void *a, const void *b)
{
    return strcasecmp(*(char *const *)a, *(char *const *)b);
}

static int try_load(const char *path)
{
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int id = fluid_synth_sfload(R.synth, path, 1);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    if (id == FLUID_FAILED) {
        fprintf(stderr, "music: can't load soundfont %s\n", path);
        return -1;
    }
    const char *base = strrchr(path, '/');
    snprintf(R.sf_name, sizeof(R.sf_name), "%s", base ? base + 1 : path);
    fprintf(stderr, "music: soundfont %s (loaded in %.2f s)\n", path,
            (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9);
    return 0;
}

/* RDOOM_SOUNDFONT first, then the folder's soundfonts with the bundled
 * one last. */
static int load_soundfont(void)
{
    const char *dir = getenv("RDOOM_SOUNDFONT_DIR");
    if (!dir || !*dir)
        dir = "/boot/SoundFonts";
    char path[1024];

    const char *want = getenv("RDOOM_SOUNDFONT");
    if (want && *want) {
        if (strchr(want, '/'))
            snprintf(path, sizeof(path), "%s", want);
        else
            snprintf(path, sizeof(path), "%s/%s", dir, want);
        if (try_load(path) == 0)
            return 0;
        fprintf(stderr, "music: RDOOM_SOUNDFONT unusable, "
                "looking in %s instead\n", dir);
    }

    DIR *d = opendir(dir);
    if (!d) {
        fprintf(stderr, "music: no soundfont folder %s\n", dir);
        return -1;
    }
    char *names[64];
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < 64) {
        /* skip hidden files, including macOS "._name.sf2" companions */
        if (e->d_name[0] == '.' || !has_sf2_ext(e->d_name))
            continue;
        names[n++] = strdup(e->d_name);
    }
    closedir(d);
    qsort(names, (size_t)n, sizeof(names[0]), cmp_str);

    int ok = -1;
    for (int pass = 0; pass < 2 && ok; pass++)
        for (int i = 0; i < n && ok; i++) {
            int bundled = strcasecmp(names[i], BUNDLED_SF2) == 0;
            if (bundled != pass)
                continue;   /* pass 0: the user's; pass 1: the bundled one */
            snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
            ok = try_load(path);
        }
    for (int i = 0; i < n; i++)
        free(names[i]);
    if (ok)
        fprintf(stderr, "music: no usable .sf2 in %s\n", dir);
    return ok;
}

/* ---- sequencing (all under R.lock) ---- */

static void emit(void *ctx, uint8_t status, uint8_t d1, uint8_t d2)
{
    fluid_synth_t *s = ctx;
    int ch = status & 15;
    switch (status & 0xf0) {
    case 0x80: fluid_synth_noteoff(s, ch, d1); break;
    case 0x90:
        if (d2)
            fluid_synth_noteon(s, ch, d1, d2);
        else
            fluid_synth_noteoff(s, ch, d1);
        break;
    case 0xB0: fluid_synth_cc(s, ch, d1, d2); break;
    case 0xC0: fluid_synth_program_change(s, ch, d1); break;
    case 0xE0: fluid_synth_pitch_bend(s, ch, d1 | (d2 << 7)); break;
    }
}

/* Channel state for a new song, like a GS reset (reverb send 40, chorus
 * 0, as on the Sound Canvas), without cutting off the previous song's
 * release tails the way fluid_synth_system_reset() would. */
static void reset_channels(void)
{
    for (int ch = 0; ch < 16; ch++) {
        fluid_synth_cc(R.synth, ch, 121, 0);    /* reset controllers */
        fluid_synth_cc(R.synth, ch, 0, 0);      /* bank 0 */
        fluid_synth_program_change(R.synth, ch, 0);
        fluid_synth_cc(R.synth, ch, 7, 100);
        fluid_synth_cc(R.synth, ch, 10, 64);
        fluid_synth_cc(R.synth, ch, 91, 40);
        fluid_synth_cc(R.synth, ch, 93, 0);
    }
}

static void stop_locked(void)
{
    if (R.player) {
        fluid_player_stop(R.player);
        delete_fluid_player(R.player);
        R.player = NULL;
    }
    R.mus_active = 0;
    if (R.stream) {
        rs_close(R.stream);
        R.stream = NULL;
    }
    fluid_synth_all_notes_off(R.synth, -1);     /* let notes release */
    R.idle_frames = 0;
}

/* The synth's load (stats): thread CPU time spent in render, and frames
 * rendered; read from the game thread. */
static uint64_t load_cpu_ns, load_frames;

static uint64_t thread_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

void rm_load(double *cpu_seconds, double *audio_seconds)
{
    *cpu_seconds = __atomic_load_n(&load_cpu_ns, __ATOMIC_RELAXED) / 1e9;
    *audio_seconds = (double)__atomic_load_n(&load_frames, __ATOMIC_RELAXED) / RA_OUT_RATE;
}

static void render_synth(int32_t *acc, int frames);

/* Mixer source: render the synth into the mix (audio thread), timed. */
static void render(int32_t *acc, int frames)
{
    uint64_t t0 = thread_ns();
    render_synth(acc, frames);
    __atomic_add_fetch(&load_cpu_ns, thread_ns() - t0, __ATOMIC_RELAXED);
    __atomic_add_fetch(&load_frames, (uint64_t)frames, __ATOMIC_RELAXED);
}

static void render_synth(int32_t *acc, int frames)
{
    static float l[MAX_RENDER], r[MAX_RENDER];
    pthread_mutex_lock(&R.lock);
    if (!R.synth || R.paused) {
        pthread_mutex_unlock(&R.lock);
        return;
    }
    if (R.stream) {
        /* recorded music: decoded straight into the mix */
        while (frames > 0) {
            int n = frames > MAX_RENDER ? MAX_RENDER : frames;
            int got = rs_read(R.stream, l, r, n);
            float g = R.stream_gain;
            for (int i = 0; i < got; i++) {
                acc[2 * i]     += (int32_t)lrintf(l[i] * g);
                acc[2 * i + 1] += (int32_t)lrintf(r[i] * g);
            }
            if (got < n) {              /* the end (not looping) */
                rs_close(R.stream);
                R.stream = NULL;
                break;
            }
            acc += 2 * n;
            frames -= n;
        }
        pthread_mutex_unlock(&R.lock);
        return;
    }
    int song = R.mus_active ||
        (R.player && fluid_player_get_status(R.player) == FLUID_PLAYER_PLAYING);
    if (!song) {
        /* After a song: render until the release and reverb tails are
         * done (3 s), then stop spending CPU on silence. */
        if (R.idle_frames > 3 * RA_OUT_RATE) {
            pthread_mutex_unlock(&R.lock);
            return;
        }
        R.idle_frames += frames;
    }
    while (frames > 0) {
        if (R.mus_active && R.until_event == 0) {
            uint32_t ticks = mus_step(&R.mus, emit, R.synth);
            if (ticks == 0) {
                R.mus_active = 0;       /* song over (not looping) */
                fluid_synth_all_notes_off(R.synth, -1);
                R.idle_frames = 0;
            } else {
                R.until_event = ticks * SAMPLES_PER_TICK;
            }
        }
        int n = frames > MAX_RENDER ? MAX_RENDER : frames;
        if (R.mus_active && (uint32_t)n > R.until_event)
            n = (int)R.until_event;
        fluid_synth_write_float(R.synth, n, l, 0, 1, r, 0, 1);
        float g = R.gain;
        for (int i = 0; i < n; i++) {
            acc[2 * i]     += (int32_t)lrintf(l[i] * g);
            acc[2 * i + 1] += (int32_t)lrintf(r[i] * g);
        }
        acc += 2 * n;
        frames -= n;
        if (R.mus_active)
            R.until_event -= (uint32_t)n;
    }
    pthread_mutex_unlock(&R.lock);
}

/* ---- API ---- */

int rm_init(void)
{
    const char *e = getenv("RDOOM_MUSIC");
    if (e && *e && atoi(e) == 0) {
        fprintf(stderr, "music: disabled (RDOOM_MUSIC=0)\n");
        return -1;
    }
    /* FluidSynth chats on stdout at info level; keep warnings/errors */
    fluid_set_log_function(FLUID_DBG, NULL, NULL);
    fluid_set_log_function(FLUID_INFO, NULL, NULL);

    const char *rv = getenv("RDOOM_MUSIC_REVERB");
    int fx = !(rv && *rv && atoi(rv) == 0);

    R.settings = new_fluid_settings();
    if (!R.settings)
        return -1;
    fluid_settings_setnum(R.settings, "synth.sample-rate", RA_OUT_RATE);
    fluid_settings_setint(R.settings, "synth.polyphony", 128);
    fluid_settings_setint(R.settings, "synth.reverb.active", fx);
    fluid_settings_setint(R.settings, "synth.chorus.active", fx);
    /* a medium hall, closer to the Sound Canvas than FluidSynth's small
     * default room */
    fluid_settings_setnum(R.settings, "synth.reverb.room-size", 0.6);
    fluid_settings_setnum(R.settings, "synth.reverb.damp", 0.4);
    fluid_settings_setnum(R.settings, "synth.reverb.width", 1.0);
    /* RDOOM_MUSIC_REVERB_LEVEL: percent of FluidSynth's 0..1 range,
     * default 50 (0.5; the first tuning was 0.7, which made heavy tracks
     * sound "cavey", then 0.525 was approved by ear) */
    const char *rl = getenv("RDOOM_MUSIC_REVERB_LEVEL");
    double level = (rl && *rl ? atof(rl) : 50.0) / 100.0;
    if (level < 0.0) level = 0.0;
    if (level > 1.0) level = 1.0;
    fluid_settings_setnum(R.settings, "synth.reverb.level", level);
    fluid_settings_setstr(R.settings, "synth.midi-bank-select", "gs");
    /* the MIDI player is clocked by rendered samples, not a timer thread */
    fluid_settings_setstr(R.settings, "player.timing-source", "sample");

    R.synth = new_fluid_synth(R.settings);
    if (!R.synth || load_soundfont() != 0) {
        if (R.synth)
            delete_fluid_synth(R.synth);
        delete_fluid_settings(R.settings);
        R.synth = NULL;
        R.settings = NULL;
        fprintf(stderr, "music: off\n");
        return -1;
    }

    /* the soundfont's reverb under CC 91 (sflevel.h): a drier one gets
     * more, so all sound alike under the same reverb */
    int amount = sf_reverb_cc_amount(R.sf_name);
    if (amount != SF_REVERB_CC_DEFAULT) {
        fluid_mod_t *mod = new_fluid_mod();
        if (mod) {
            fluid_mod_set_source1(mod, 91, FLUID_MOD_CC | FLUID_MOD_LINEAR |
                                           FLUID_MOD_UNIPOLAR | FLUID_MOD_POSITIVE);
            fluid_mod_set_source2(mod, 0, 0);
            fluid_mod_set_dest(mod, GEN_REVERBSEND);
            fluid_mod_set_amount(mod, amount);
            fluid_synth_add_default_mod(R.synth, mod, FLUID_SYNTH_OVERWRITE);
            delete_fluid_mod(mod);
            fprintf(stderr, "music: reverb send under CC 91 up to %d%%\n",
                    amount / 10);
        }
    }

    /* RDOOM_MUSIC_GAIN: the Audio page's MUSIC LEVEL for this soundfont;
     * none given (the browser, or rdoom.env's empty default without the
     * menu): the soundfont's own default (sflevel.h) */
    const char *g = getenv("RDOOM_MUSIC_GAIN");
    float level_db = g && *g ? (float)atof(g) : (float)sf_default_level(R.sf_name);
    R.base_gain = MUSIC_SCALE * powf(10.0f, level_db / 20.0f);
    /* RDOOM_STREAM_GAIN: the Audio page's MP3/OGG LEVEL, in dB */
    const char *sg = getenv("RDOOM_STREAM_GAIN");
    R.stream_base = 32767.0f * powf(10.0f, (STREAM_DB + (sg && *sg ? (float)atof(sg) : 0.0f)) / 20.0f);
    R.idle_frames = 3 * RA_OUT_RATE + 1;        /* nothing to render yet */
    rm_set_volume(64);
    ra_set_source(render);
    return 0;
}

void rm_shutdown(void)
{
    if (!R.synth)
        return;
    ra_set_source(NULL);
    pthread_mutex_lock(&R.lock);
    stop_locked();
    delete_fluid_synth(R.synth);
    delete_fluid_settings(R.settings);
    R.synth = NULL;
    R.settings = NULL;
    pthread_mutex_unlock(&R.lock);
}

int rm_play(const void *data, size_t len, int looping)
{
    int ok = -1;
    pthread_mutex_lock(&R.lock);
    if (R.synth) {
        stop_locked();
        reset_channels();
        if (rs_detect(data, len)) {
            R.stream = rs_open(data, len, RA_OUT_RATE, looping);
            if (R.stream) {
                int rate, ch;
                rs_info(R.stream, &rate, &ch);
                fprintf(stderr, "music: %s, %d Hz, %d channel%s\n",
                        rs_detect(data, len) == RS_MP3 ? "MP3"
                        : rs_detect(data, len) == RS_OPUS ? "Ogg Opus" : "Ogg Vorbis",
                        rate, ch, ch == 1 ? "" : "s");
                ok = 0;
            }
        } else if (mus_detect(data, len)) {
            if (mus_open(&R.mus, data, len, looping) == 0) {
                R.mus_active = 1;
                R.until_event = 0;
                ok = 0;
            }
        } else if (len >= 4 && memcmp(data, "MThd", 4) == 0) {
            R.player = new_fluid_player(R.synth);
            if (R.player &&
                fluid_player_add_mem(R.player, data, len) == FLUID_OK) {
                fluid_player_set_loop(R.player, looping ? -1 : 1);
                ok = fluid_player_play(R.player) == FLUID_OK ? 0 : -1;
            }
            if (ok && R.player) {
                delete_fluid_player(R.player);
                R.player = NULL;
            }
        }
        R.paused = 0;
        if (ok)
            fprintf(stderr, "music: unplayable song lump\n");
    }
    pthread_mutex_unlock(&R.lock);
    return ok;
}

void rm_stop(void)
{
    pthread_mutex_lock(&R.lock);
    if (R.synth)
        stop_locked();
    R.paused = 0;
    pthread_mutex_unlock(&R.lock);
}

/* Pausing freezes the synth where it is (notes, reverb and all), as the
 * game itself freezes; resuming carries on seamlessly. */
void rm_pause(int paused)
{
    pthread_mutex_lock(&R.lock);
    R.paused = paused;
    pthread_mutex_unlock(&R.lock);
}

/* The slider scales loudness like the MIDI volume controller does
 * (square law), so its steps sound even. */
void rm_set_volume(int volume)
{
    float v = volume < 0 ? 0.0f : volume > 120 ? 1.0f : volume / 120.0f;
    pthread_mutex_lock(&R.lock);
    R.gain = R.base_gain * v * v;
    R.stream_gain = R.stream_base * v * v;
    pthread_mutex_unlock(&R.lock);
}

int rm_playing(void)
{
    pthread_mutex_lock(&R.lock);
    int p = R.mus_active || R.stream ||
        (R.player && fluid_player_get_status(R.player) == FLUID_PLAYER_PLAYING);
    pthread_mutex_unlock(&R.lock);
    return p;
}
