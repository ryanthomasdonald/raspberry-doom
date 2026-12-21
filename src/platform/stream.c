/*
 * stream.c - recorded music (MP3, Ogg Vorbis) as a song lump: see stream.h.
 */
#include "stream.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_FLOAT_OUTPUT
#include "third_party/minimp3.h"
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_NO_STDIO
#define get_bits stbv_get_bits          /* (minimp3 has one too) */
#include "third_party/stb_vorbis.c"
#undef get_bits
#pragma GCC diagnostic pop
#ifdef RDOOM_OPUS
#include <opusfile.h>
#endif

#define BUFSAMPLES 4096         /* decoded frames held (>= an MP3 frame) */

struct rs_stream {
    int kind;
    const uint8_t *data;
    size_t len, start, pos;     /* MP3: the audio after any ID3 tag */
    int looping;
    mp3dec_t mp3;
    stb_vorbis *vorbis;
#ifdef RDOOM_OPUS
    OggOpusFile *opus;
#endif
    float buf[BUFSAMPLES * 2];  /* decoded, interleaved */
    int bufn, bufi, ch;         /* frames in buf, next one, channels */
    int in_rate, out_rate;
    int decoded_this_pass;      /* frames since the last loop (a lump
                                 * with no audio must not loop forever) */
    int ended;                  /* the source has run out (no loop) */
    int tail;                   /* zeros still to feed after the end */
    double step, t;             /* resampling: input frames per output
                                 * frame, and the position between w[1]
                                 * and w[2] */
    float w[4][2];              /* the last four input frames */
};

/* ---- detection ---- */

static size_t id3_size(const uint8_t *d, size_t len)
{
    if (len >= 10 && d[0] == 'I' && d[1] == 'D' && d[2] == '3')
        return 10 + ((size_t)(d[6] & 0x7f) << 21 | (size_t)(d[7] & 0x7f) << 14 |
                     (size_t)(d[8] & 0x7f) << 7 | (size_t)(d[9] & 0x7f)) +
               ((d[5] & 0x10) ? 10 : 0);         /* (a footer) */
    return 0;
}

/* An MPEG audio frame header: sync, a layer, a bit rate and a sample
 * rate that exist. */
static int mpeg_header(const uint8_t *d)
{
    return d[0] == 0xff && (d[1] & 0xe0) == 0xe0 && ((d[1] >> 3) & 3) != 1 &&
           ((d[1] >> 1) & 3) != 0 && (d[2] >> 4) != 15 && (d[2] >> 4) != 0 &&
           ((d[2] >> 2) & 3) != 3;
}

int rs_detect(const void *data, size_t len)
{
    const uint8_t *d = data;
    if (len >= 36 && memcmp(d, "OggS", 4) == 0 && memcmp(d + 28, "OpusHead", 8) == 0)
        return RS_OPUS;
    if (len >= 4 && memcmp(d, "OggS", 4) == 0)
        return RS_OGG;
    size_t s = id3_size(d, len);
    if (s && s + 4 <= len)
        return RS_MP3;
    if (len >= 4 && mpeg_header(d))
        return RS_MP3;
    return RS_NONE;
}

/* ---- decoding ---- */

/* Refill buf. Returns 0 when the source has no more (and doesn't loop). */
static int refill(rs_stream *s)
{
    for (int tries = 0; tries < 2; tries++) {
        if (s->kind == RS_MP3) {
            while (s->pos < s->len) {
                mp3dec_frame_info_t info;
                int n = mp3dec_decode_frame(&s->mp3, s->data + s->pos,
                                            (int)(s->len - s->pos), s->buf, &info);
                if (info.frame_bytes <= 0) {
                    s->pos = s->len;            /* no more frames */
                    break;
                }
                s->pos += (size_t)info.frame_bytes;
                if (n > 0) {
                    s->ch = info.channels;
                    s->in_rate = info.hz;
                    s->bufn = n;
                    s->bufi = 0;
                    s->decoded_this_pass += n;
                    return 1;
                }
            }
        }
#ifdef RDOOM_OPUS
        else if (s->kind == RS_OPUS) {
            int n;
            /* (a hole in the stream: skip it) */
            while ((n = op_read_float_stereo(s->opus, s->buf, BUFSAMPLES * 2)) == OP_HOLE)
                ;
            if (n > 0) {
                s->ch = 2;
                s->bufn = n;
                s->bufi = 0;
                s->decoded_this_pass += n;
                return 1;
            }
        }
#endif
        else {
            int n = stb_vorbis_get_samples_float_interleaved(s->vorbis, 2, s->buf,
                                                             BUFSAMPLES * 2);
            if (n > 0) {
                s->ch = 2;
                s->bufn = n;
                s->bufi = 0;
                s->decoded_this_pass += n;
                return 1;
            }
        }
        /* the end: loop (once per call), unless nothing at all came out */
        if (!s->looping || s->decoded_this_pass == 0)
            return 0;
        s->decoded_this_pass = 0;
        if (s->kind == RS_MP3) {
            s->pos = s->start;
            mp3dec_init(&s->mp3);
        }
#ifdef RDOOM_OPUS
        else if (s->kind == RS_OPUS) {
            if (op_pcm_seek(s->opus, 0) != 0)
                return 0;
        }
#endif
        else if (!stb_vorbis_seek_start(s->vorbis))
            return 0;
    }
    return 0;
}

/* The next input frame into w[3]. */
static void next_frame(rs_stream *s)
{
    memmove(s->w[0], s->w[1], sizeof(s->w[0]) * 3);
    if (!s->ended && s->bufi >= s->bufn && !refill(s))
        s->ended = 1;
    if (s->ended) {
        s->w[3][0] = s->w[3][1] = 0;
        if (s->tail > 0)
            s->tail--;
        return;
    }
    const float *f = s->buf + s->bufi * s->ch;
    s->w[3][0] = f[0];
    s->w[3][1] = s->ch > 1 ? f[1] : f[0];
    s->bufi++;
}

rs_stream *rs_open(const void *data, size_t len, int out_rate, int looping)
{
    int kind = rs_detect(data, len);
    if (kind == RS_NONE || out_rate <= 0)
        return NULL;
    rs_stream *s = calloc(1, sizeof(*s));
    if (!s)
        return NULL;
    s->kind = kind;
    s->data = data;
    s->len = len;
    s->looping = looping;
    s->out_rate = out_rate;
    s->tail = 3;
    if (kind == RS_MP3) {
        s->start = s->pos = id3_size(data, len);
        mp3dec_init(&s->mp3);
    } else if (kind == RS_OPUS) {
#ifdef RDOOM_OPUS
        int err = 0;
        s->opus = op_open_memory(data, len, &err);
        if (!s->opus) {
            free(s);
            return NULL;
        }
        s->in_rate = 48000;             /* (Opus always decodes at 48 kHz) */
#else
        free(s);                        /* (built without libopusfile) */
        return NULL;
#endif
    } else {
        int err = 0;
        s->vorbis = stb_vorbis_open_memory(data, (int)len, &err, NULL);
        if (!s->vorbis) {
            free(s);
            return NULL;
        }
        stb_vorbis_info vi = stb_vorbis_get_info(s->vorbis);
        s->in_rate = (int)vi.sample_rate;
    }
    /* the first audio tells the rate; prime the window with it */
    if (!refill(s) || s->in_rate <= 0) {
        rs_close(s);
        return NULL;
    }
    s->step = (double)s->in_rate / out_rate;
    next_frame(s);
    s->w[2][0] = s->w[1][0] = s->w[0][0] = s->w[3][0];
    s->w[2][1] = s->w[1][1] = s->w[0][1] = s->w[3][1];
    next_frame(s);
    return s;
}

int rs_read(rs_stream *s, float *l, float *r, int frames)
{
    int i;
    for (i = 0; i < frames; i++) {
        if (s->ended && s->tail <= 0)
            break;
        /* Catmull-Rom between w[1] and w[2] */
        float t = (float)s->t;
        for (int c = 0; c < 2; c++) {
            float xm1 = s->w[0][c], x0 = s->w[1][c], x1 = s->w[2][c], x2 = s->w[3][c];
            float y = x0 + 0.5f * t * (x1 - xm1 + t * (2 * xm1 - 5 * x0 + 4 * x1 - x2 +
                                                       t * (3 * (x0 - x1) + x2 - xm1)));
            (c ? r : l)[i] = y;
        }
        s->t += s->step;
        while (s->t >= 1.0) {
            s->t -= 1.0;
            next_frame(s);
        }
    }
    return i;
}

void rs_info(const rs_stream *s, int *rate, int *channels)
{
    *rate = s->in_rate;
    *channels = s->ch;
}

void rs_close(rs_stream *s)
{
    if (!s)
        return;
    if (s->vorbis)
        stb_vorbis_close(s->vorbis);
#ifdef RDOOM_OPUS
    if (s->opus)
        op_free(s->opus);
#endif
    free(s);
}
