/*
 * webm2ogg.c - see webm2ogg.h.
 *
 * WebM is Matroska: EBML elements (an ID, a size, the data), the audio in
 * Clusters of SimpleBlocks (or BlockGroups' Blocks). Ogg Opus (RFC 7845):
 * a page with the OpusHead (Matroska's CodecPrivate), a page with
 * OpusTags, then pages of packets; each page's granule position is the
 * number of 48 kHz samples up to its last packet's end (the pre-skip
 * included).
 */
#include "webm2ogg.h"

#include <stdlib.h>
#include <string.h>

/* ---- EBML ---- */

typedef struct {
    const uint8_t *p, *end;
} rd;

/* a variable-size integer: `keep` keeps the length marker (IDs) */
static int vint(rd *r, uint64_t *v, int keep, int *unknown)
{
    if (r->p >= r->end)
        return -1;
    uint8_t b = r->p[0];
    int len = 1;
    while (len <= 8 && !(b & (0x80 >> (len - 1))))
        len++;
    if (len > 8 || r->p + len > r->end)
        return -1;
    uint64_t x = keep ? b : (b & (0xff >> len));
    int ones = (x == (uint64_t)(0xff >> len));
    for (int i = 1; i < len; i++) {
        x = x << 8 | r->p[i];
        ones = ones && r->p[i] == 0xff;
    }
    r->p += len;
    *v = x;
    if (unknown)
        *unknown = !keep && ones;
    return 0;
}

static uint64_t uint_be(const uint8_t *p, uint64_t n)
{
    uint64_t v = 0;
    for (uint64_t i = 0; i < n && i < 8; i++)
        v = v << 8 | p[i];
    return v;
}

/* ---- Ogg ---- */

typedef struct {
    uint8_t *buf;
    size_t len, cap;
    uint32_t serial, seq;
    /* the page being filled */
    uint8_t seg[255];
    int nseg;
    uint8_t body[255 * 255];
    size_t blen;
    uint64_t granule;
    int has_packet_end;
} ogg;

static uint32_t crc_table[256];

static void crc_init(void)
{
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t r = i << 24;
        for (int k = 0; k < 8; k++)
            r = r & 0x80000000u ? r << 1 ^ 0x04c11db7u : r << 1;
        crc_table[i] = r;
    }
}

static int grow(ogg *o, size_t n)
{
    if (o->len + n <= o->cap)
        return 0;
    size_t c = o->cap ? o->cap : 65536;
    while (c < o->len + n)
        c *= 2;
    uint8_t *b = realloc(o->buf, c);
    if (!b)
        return -1;
    o->buf = b;
    o->cap = c;
    return 0;
}

static int flush_page(ogg *o, int flags)
{
    if (grow(o, 27 + (size_t)o->nseg + o->blen))
        return -1;
    uint8_t *h = o->buf + o->len;
    memcpy(h, "OggS", 4);
    h[4] = 0;
    h[5] = (uint8_t)flags;
    uint64_t g = o->granule;
    for (int i = 0; i < 8; i++)
        h[6 + i] = (uint8_t)(g >> (8 * i));
    for (int i = 0; i < 4; i++) {
        h[14 + i] = (uint8_t)(o->serial >> (8 * i));
        h[18 + i] = (uint8_t)(o->seq >> (8 * i));
        h[22 + i] = 0;
    }
    h[26] = (uint8_t)o->nseg;
    memcpy(h + 27, o->seg, (size_t)o->nseg);
    memcpy(h + 27 + o->nseg, o->body, o->blen);
    size_t n = 27 + (size_t)o->nseg + o->blen;
    uint32_t crc = 0;
    for (size_t i = 0; i < n; i++)
        crc = crc << 8 ^ crc_table[(crc >> 24) ^ h[i]];
    for (int i = 0; i < 4; i++)
        h[22 + i] = (uint8_t)(crc >> (8 * i));
    o->len += n;
    o->seq++;
    o->nseg = 0;
    o->blen = 0;
    return 0;
}

/* a packet into the current page (pages hold up to ~255 segments) */
static int put_packet(ogg *o, const uint8_t *data, size_t n, uint64_t granule_after)
{
    size_t segs = n / 255 + 1;
    if (o->nseg + (int)segs > 255 && o->nseg && flush_page(o, 0))
        return -1;
    if (segs > 255)
        return -1;      /* (an Opus packet is never that large) */
    for (size_t i = 0; i < segs; i++)
        o->seg[o->nseg++] = (uint8_t)(i + 1 < segs ? 255 : n % 255);
    memcpy(o->body + o->blen, data, n);
    o->blen += n;
    o->granule = granule_after;
    return 0;
}

/* the samples (at 48 kHz) an Opus packet decodes to (RFC 6716, 3.1) */
static int opus_samples(const uint8_t *p, size_t n)
{
    static const int fs[32] = {
        480, 960, 1920, 2880, 480, 960, 1920, 2880, 480, 960, 1920, 2880,   /* SILK */
        480, 960, 480, 960,                                                 /* hybrid */
        120, 240, 480, 960, 120, 240, 480, 960, 120, 240, 480, 960,         /* CELT */
        120, 240, 480, 960 };
    if (n < 1)
        return 0;
    int per = fs[p[0] >> 3], frames;
    switch (p[0] & 3) {
      case 0: frames = 1; break;
      case 3: frames = n >= 2 ? (p[1] & 0x3f) : 0; break;
      default: frames = 2; break;
    }
    return per * frames;
}

/* ---- the conversion ---- */

#define ID_EBML         0x1a45dfa3
#define ID_SEGMENT      0x18538067
#define ID_TRACKS       0x1654ae6b
#define ID_TRACKENTRY   0xae
#define ID_TRACKNUMBER  0xd7
#define ID_CODECID      0x86
#define ID_CODECPRIVATE 0x63a2
#define ID_CLUSTER      0x1f43b675
#define ID_SIMPLEBLOCK  0xa3
#define ID_BLOCKGROUP   0xa0
#define ID_BLOCK        0xa1
#define ID_DISCARDPAD   0x75a2      /* the last block's end trim, in ns */

typedef struct {
    const uint8_t *head;
    size_t headlen;
    uint64_t track;
    ogg o;
    uint64_t samples;
    uint64_t discard;           /* samples trimmed off the end */
    int gain_q8;                /* added to the OpusHead's output gain */
    int started;
    int bad;
} conv;

static void block(conv *c, const uint8_t *p, uint64_t n)
{
    rd r = { p, p + n };
    uint64_t track;
    if (vint(&r, &track, 0, NULL) || r.end - r.p < 3 || (c->track && track != c->track))
        return;
    uint8_t flags = r.p[2];
    r.p += 3;
    if (flags & 0x06) {         /* laced: not what Opus in WebM uses */
        c->bad = 1;
        return;
    }
    size_t len = (size_t)(r.end - r.p);
    c->samples += (uint64_t)opus_samples(r.p, len);
    if (put_packet(&c->o, r.p, len, c->samples))
        c->bad = 1;
}

/* the elements in [p, end): descend into the containers that matter */
static void walk(conv *c, const uint8_t *p, const uint8_t *end, int depth)
{
    rd r = { p, end };
    uint64_t curtrack = 0;
    const char *codec = NULL;
    size_t codeclen = 0;
    const uint8_t *priv = NULL;
    size_t privlen = 0;
    while (r.p < r.end && !c->bad && depth < 8) {
        uint64_t id, size;
        int unknown;
        if (vint(&r, &id, 1, NULL) || vint(&r, &size, 0, &unknown)) {
            c->bad = 1;
            return;
        }
        const uint8_t *d = r.p;
        uint64_t left = (uint64_t)(r.end - r.p);
        if (unknown || size > left)
            size = left;        /* (an unknown size: to the end of its parent) */
        switch (id) {
          case ID_SEGMENT: case ID_TRACKS: case ID_CLUSTER: case ID_BLOCKGROUP:
            walk(c, d, d + size, depth + 1);
            break;
          case ID_TRACKENTRY:
            walk(c, d, d + size, depth + 1);
            break;
          case ID_TRACKNUMBER:
            curtrack = uint_be(d, size);
            break;
          case ID_CODECID:
            codec = (const char *)d;
            codeclen = (size_t)size;
            break;
          case ID_CODECPRIVATE:
            priv = d;
            privlen = (size_t)size;
            break;
          case ID_SIMPLEBLOCK: case ID_BLOCK:
            if (c->head)
                block(c, d, size);
            break;
          case ID_DISCARDPAD:
            if (size >= 1 && size <= 8) {
                /* (signed, big-endian) */
                int64_t ns = (int64_t)(uint_be(d, size) << (64 - 8 * size)) >> (64 - 8 * size);
                if (ns > 0)
                    c->discard = (uint64_t)((ns * 48 + 500000) / 1000000);   /* (rounded) */
            }
            break;
          default:
            break;
        }
        r.p = d + size;
    }
    /* a track entry's end: the Opus track found? */
    if (codec && codeclen == 6 && !memcmp(codec, "A_OPUS", 6) && priv
        && privlen >= 19 && !memcmp(priv, "OpusHead", 8) && !c->head) {
        c->head = priv;
        c->headlen = privlen;
        c->track = curtrack;
        /* the two header pages; the OpusHead's output gain (Q7.8 dB,
         * which decoders apply) raised by the caller's */
        uint8_t head[512];
        if (privlen > sizeof(head)) {
            c->bad = 1;
            return;
        }
        memcpy(head, priv, privlen);
        int g = (int16_t)(head[16] | head[17] << 8) + c->gain_q8;
        g = g < -32768 ? -32768 : g > 32767 ? 32767 : g;
        head[16] = (uint8_t)g, head[17] = (uint8_t)((unsigned)g >> 8);
        if (put_packet(&c->o, head, privlen, 0) || flush_page(&c->o, 0x02)) {
            c->bad = 1;
            return;
        }
        static const uint8_t tags[] = "OpusTags\x0b\0\0\0rdoom-tge\x20\x20\0\0\0\0";
        /* "OpusTags", vendor length 11, "rdoom-tge  ", no comments */
        if (put_packet(&c->o, tags, 8 + 4 + 11 + 4, 0) || flush_page(&c->o, 0)) {
            c->bad = 1;
            return;
        }
    }
}

uint8_t *webm_to_ogg_opus(const uint8_t *data, size_t len, int gain_q8, size_t *out_len)
{
    static int crc_ready;
    if (!crc_ready) {
        crc_init();
        crc_ready = 1;
    }
    conv c;
    memset(&c, 0, sizeof(c));
    c.o.serial = 0x52444f4d;    /* "RDOM" */
    c.gain_q8 = gain_q8;
    if (len < 4 || uint_be(data, 4) != ID_EBML)
        return NULL;
    walk(&c, data, data + len, 0);
    if (!c.head || c.bad || !c.samples) {
        free(c.o.buf);
        return NULL;
    }
    /* the last page: its granule leaves out the trimmed end */
    if (c.discard < c.o.granule)
        c.o.granule -= c.discard;
    if (flush_page(&c.o, 0x04)) {
        free(c.o.buf);
        return NULL;
    }
    *out_len = c.o.len;
    return c.o.buf;
}
