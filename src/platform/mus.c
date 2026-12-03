/*
 * mus.c - DOOM MUS sequencer (see mus.h).
 */
#include "mus.h"

#include <string.h>

static unsigned rd16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

int mus_detect(const void *data, size_t len)
{
    return data && len >= 16 && memcmp(data, "MUS\x1a", 4) == 0;
}

int mus_midi_channel(int c)
{
    if (c == 15)
        return 9;               /* MUS percussion -> GM percussion */
    if (c >= 9)
        return c + 1;           /* keep clear of channel 9 */
    return c;
}

int mus_open(mus_song *s, const void *data, size_t len, int looping)
{
    const uint8_t *p = data;
    memset(s, 0, sizeof(*s));
    if (!mus_detect(data, len))
        return -1;
    size_t score_len = rd16(p + 4), score_start = rd16(p + 6);
    if (score_start < 16 || score_start >= len)
        return -1;
    /* Some PWAD tools write a wrong length: trust the lump size instead. */
    if (score_len == 0 || score_start + score_len > len)
        score_len = len - score_start;
    s->score = p + score_start;
    s->len = score_len;
    s->looping = looping;
    mus_rewind(s);
    return 0;
}

void mus_rewind(mus_song *s)
{
    s->pos = 0;
    s->ended = 0;
    for (int i = 0; i < 16; i++)
        s->velocity[i] = 127;
}

static int next(mus_song *s, uint8_t *b)
{
    if (s->pos >= s->len)
        return 0;
    *b = s->score[s->pos++];
    return 1;
}

static uint8_t clamp7(int v)
{
    return v < 0 ? 0 : v > 127 ? 127 : (uint8_t)v;
}

/* MUS controller numbers 1..9 -> MIDI CCs (0 is program change) */
static const uint8_t ctrl_cc[10] = { 0, 0, 1, 7, 10, 11, 91, 93, 64, 67 };

/* MUS system events 10..14 -> MIDI channel mode CCs */
static uint8_t system_cc(int n)
{
    switch (n) {
    case 10: return 120;        /* all sounds off */
    case 11: return 123;        /* all notes off */
    case 12: return 126;        /* mono */
    case 13: return 127;        /* poly */
    case 14: return 121;        /* reset all controllers */
    }
    return 0;
}

uint32_t mus_step(mus_song *s, mus_emit_fn emit, void *ctx)
{
    int restarted = 0;
    if (s->ended)
        return 0;
    for (;;) {
        uint8_t ev, a, b;
        if (!next(s, &ev))
            ev = 0x60;          /* ran off the end: as if "end of score" */
        int type = (ev >> 4) & 7;
        int ch = mus_midi_channel(ev & 15);
        int mch = ev & 15;
        switch (type) {
        case 0:                                 /* release note */
            if (!next(s, &a))
                goto broken;
            emit(ctx, 0x80 | ch, a & 0x7f, 64);
            break;
        case 1:                                 /* play note */
            if (!next(s, &a))
                goto broken;
            if (a & 0x80) {
                if (!next(s, &b))
                    goto broken;
                s->velocity[mch] = b & 0x7f;
            }
            emit(ctx, 0x90 | ch, a & 0x7f, s->velocity[mch]);
            break;
        case 2: {                               /* pitch bend */
            if (!next(s, &a))
                goto broken;
            unsigned v = a * 64u;               /* 128 -> 8192, centre */
            emit(ctx, 0xE0 | ch, v & 0x7f, (v >> 7) & 0x7f);
            break;
        }
        case 3:                                 /* system event */
            if (!next(s, &a))
                goto broken;
            if (system_cc(a & 0x7f))
                emit(ctx, 0xB0 | ch, system_cc(a & 0x7f), 0);
            break;
        case 4:                                 /* controller */
            if (!next(s, &a) || !next(s, &b))
                goto broken;
            a &= 0x7f;
            if (a == 0)
                emit(ctx, 0xC0 | ch, clamp7(b), 0);
            else if (a < 10)
                emit(ctx, 0xB0 | ch, ctrl_cc[a], clamp7(b));
            break;
        case 5:                                 /* end of measure */
            break;
        case 6:                                 /* end of score */
            if (!s->looping || restarted) {
                /* restarted: a loop with no delay in it would spin */
                s->ended = 1;
                return 0;
            }
            mus_rewind(s);
            restarted = 1;
            continue;
        default:                                /* 7: unused */
            goto broken;
        }
        if (ev & 0x80) {
            uint32_t delay = 0;
            do {
                if (!next(s, &a))
                    goto broken;
                delay = (delay << 7) | (a & 0x7f);
            } while (a & 0x80);
            if (delay > 0)
                return delay;
        }
    }
broken:
    s->ended = 1;
    return 0;
}
