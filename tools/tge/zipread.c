/*
 * zipread.c - see zipread.h.
 */
#include "zipread.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static uint32_t u16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

int zip_open(zip_t *z, const uint8_t *data, size_t len)
{
    memset(z, 0, sizeof(*z));
    z->data = data;
    z->len = len;
    /* the end of central directory record: within the last 64 KiB + 22 */
    if (len < 22)
        return -1;
    size_t i = len - 22, stop = len > 65557 ? len - 65557 : 0;
    for (;; i--) {
        if (u32(data + i) == 0x06054b50)
            break;
        if (i == stop)
            return -1;
    }
    z->count = (int)u16(data + i + 10);
    z->cdir = u32(data + i + 16);
    if (z->cdir >= len)
        return -1;
    return 0;
}

/* Walk the central directory; the callback gets each entry's name (not
 * NUL-terminated) and its central header. */
static const uint8_t *find(const zip_t *z, const char *suffix)
{
    size_t p = z->cdir, sl = strlen(suffix);
    for (int k = 0; k < z->count; k++) {
        if (p + 46 > z->len || u32(z->data + p) != 0x02014b50)
            return NULL;
        size_t nl = u16(z->data + p + 28), xl = u16(z->data + p + 30),
               cl = u16(z->data + p + 32);
        const char *name = (const char *)z->data + p + 46;
        /* "doom_tge-<commit>/layouts/level.json": the part after the
         * top folder */
        const char *slash = memchr(name, '/', nl);
        if (slash) {
            size_t rest = nl - (size_t)(slash + 1 - name);
            if (rest == sl && memcmp(slash + 1, suffix, sl) == 0)
                return z->data + p;
        }
        p += 46 + nl + xl + cl;
    }
    return NULL;
}

uint8_t *zip_read(const zip_t *z, const char *path, size_t *out_len)
{
    const uint8_t *c = find(z, path);
    if (!c)
        return NULL;
    uint32_t method = u16(c + 10), csize = u32(c + 20), usize = u32(c + 24),
             lofs = u32(c + 42);
    if (lofs + 30 > z->len || u32(z->data + lofs) != 0x04034b50)
        return NULL;
    size_t start = lofs + 30 + u16(z->data + lofs + 26) + u16(z->data + lofs + 28);
    if (start + csize > z->len)
        return NULL;
    uint8_t *out = malloc(usize + 1);
    if (!out)
        return NULL;
    if (method == 0) {
        if (csize != usize) {
            free(out);
            return NULL;
        }
        memcpy(out, z->data + start, usize);
    } else if (method == 8) {
        z_stream s;
        memset(&s, 0, sizeof(s));
        if (inflateInit2(&s, -15) != Z_OK) {
            free(out);
            return NULL;
        }
        s.next_in = (Bytef *)(z->data + start);
        s.avail_in = csize;
        s.next_out = out;
        s.avail_out = usize;
        int r = inflate(&s, Z_FINISH);
        inflateEnd(&s);
        if (r != Z_STREAM_END || s.total_out != usize) {
            free(out);
            return NULL;
        }
    } else {
        free(out);
        return NULL;
    }
    out[usize] = 0;     /* (text files can be used as strings) */
    *out_len = usize;
    return out;
}
