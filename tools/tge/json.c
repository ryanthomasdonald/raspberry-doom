/*
 * json.c - see json.h.
 */
#include "json.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *s;
    const char *start;
    int depth;
    int bad;
} P;

static void ws(P *p)
{
    while (*p->s == ' ' || *p->s == '\t' || *p->s == '\n' || *p->s == '\r')
        p->s++;
}

static jnode *node(int type)
{
    jnode *n = calloc(1, sizeof(*n));
    if (n)
        n->type = type;
    return n;
}

static void put_utf8(char **o, unsigned c)
{
    char *d = *o;
    if (c < 0x80)
        *d++ = (char)c;
    else if (c < 0x800) {
        *d++ = (char)(0xc0 | c >> 6);
        *d++ = (char)(0x80 | (c & 0x3f));
    } else if (c < 0x10000) {
        *d++ = (char)(0xe0 | c >> 12);
        *d++ = (char)(0x80 | (c >> 6 & 0x3f));
        *d++ = (char)(0x80 | (c & 0x3f));
    } else {
        *d++ = (char)(0xf0 | c >> 18);
        *d++ = (char)(0x80 | (c >> 12 & 0x3f));
        *d++ = (char)(0x80 | (c >> 6 & 0x3f));
        *d++ = (char)(0x80 | (c & 0x3f));
    }
    *o = d;
}

static int hex4(const char *s, unsigned *v)
{
    *v = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i];
        *v <<= 4;
        if (c >= '0' && c <= '9') *v |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') *v |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') *v |= (unsigned)(c - 'A' + 10);
        else return -1;
    }
    return 0;
}

/* a string at p->s (after its opening quote) */
static char *string(P *p)
{
    const char *s = p->s;
    size_t n = 0;
    while (s[n] && s[n] != '"')
        n += s[n] == '\\' && s[n + 1] ? 2 : 1;
    if (s[n] != '"') {
        p->bad = 1;
        return NULL;
    }
    char *out = malloc(n + 1), *o = out;   /* (unescaping only shrinks it) */
    if (!out) {
        p->bad = 1;
        return NULL;
    }
    while (*s != '"') {
        if (*s != '\\') {
            *o++ = *s++;
            continue;
        }
        s++;
        switch (*s) {
          case 'b': *o++ = '\b'; s++; break;
          case 'f': *o++ = '\f'; s++; break;
          case 'n': *o++ = '\n'; s++; break;
          case 'r': *o++ = '\r'; s++; break;
          case 't': *o++ = '\t'; s++; break;
          case 'u': {
              unsigned c, lo;
              if (hex4(s + 1, &c)) {
                  p->bad = 1;
                  free(out);
                  return NULL;
              }
              s += 5;
              if (c >= 0xd800 && c < 0xdc00 && s[0] == '\\' && s[1] == 'u'
                  && !hex4(s + 2, &lo) && lo >= 0xdc00 && lo < 0xe000) {
                  c = 0x10000 + ((c - 0xd800) << 10) + (lo - 0xdc00);
                  s += 6;
              }
              put_utf8(&o, c);
              break;
          }
          default: *o++ = *s++; break;          /* \" \\ \/ */
        }
    }
    *o = 0;
    p->s = s + 1;
    return out;
}

static jnode *value(P *p);

static jnode *container(P *p, int type)
{
    jnode *n = node(type), **tail;
    if (!n || ++p->depth > 200) {
        p->bad = 1;
        return n;
    }
    tail = &n->child;
    ws(p);
    char close = type == J_ARR ? ']' : '}';
    if (*p->s == close) {
        p->s++;
        p->depth--;
        return n;
    }
    for (;;) {
        char *key = NULL;
        ws(p);
        if (type == J_OBJ) {
            if (*p->s != '"') {
                p->bad = 1;
                return n;
            }
            p->s++;
            key = string(p);
            ws(p);
            if (p->bad || *p->s != ':') {
                free(key);
                p->bad = 1;
                return n;
            }
            p->s++;
        }
        jnode *v = value(p);
        if (!v) {
            free(key);
            p->bad = 1;
            return n;
        }
        v->key = key;
        *tail = v;
        tail = &v->next;
        n->count++;
        if (p->bad)
            return n;
        ws(p);
        if (*p->s == ',') {
            p->s++;
            continue;
        }
        if (*p->s == close) {
            p->s++;
            p->depth--;
            return n;
        }
        p->bad = 1;
        return n;
    }
}

static jnode *value(P *p)
{
    ws(p);
    char c = *p->s;
    if (c == '{') {
        p->s++;
        return container(p, J_OBJ);
    }
    if (c == '[') {
        p->s++;
        return container(p, J_ARR);
    }
    if (c == '"') {
        p->s++;
        jnode *n = node(J_STR);
        if (n)
            n->str = string(p);
        return n;
    }
    if (!strncmp(p->s, "true", 4)) {
        p->s += 4;
        jnode *n = node(J_TRUE);
        if (n)
            n->num = 1;
        return n;
    }
    if (!strncmp(p->s, "false", 5)) {
        p->s += 5;
        return node(J_FALSE);
    }
    if (!strncmp(p->s, "null", 4)) {
        p->s += 4;
        return node(J_NULL);
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char *end;
        double d = strtod(p->s, &end);
        if (end == p->s) {
            p->bad = 1;
            return NULL;
        }
        p->s = end;
        jnode *n = node(J_NUM);
        if (n)
            n->num = d;
        return n;
    }
    p->bad = 1;
    return NULL;
}

jnode *json_parse(const char *text, size_t *err)
{
    P p = { text, text, 0, 0 };
    /* a UTF-8 byte order mark */
    if ((unsigned char)p.s[0] == 0xef && (unsigned char)p.s[1] == 0xbb
        && (unsigned char)p.s[2] == 0xbf)
        p.s += 3;
    jnode *root = value(&p);
    ws(&p);
    if (p.bad || !root || *p.s) {
        if (err)
            *err = (size_t)(p.s - text);
        json_free(root);
        return NULL;
    }
    return root;
}

void json_free(jnode *n)
{
    while (n) {
        jnode *next = n->next;
        json_free(n->child);
        free(n->str);
        free(n->key);
        free(n);
        n = next;
    }
}

jnode *json_get(const jnode *obj, const char *key)
{
    if (!obj || obj->type != J_OBJ)
        return NULL;
    for (jnode *c = obj->child; c; c = c->next)
        if (c->key && !strcmp(c->key, key))
            return c;
    return NULL;
}

jnode *json_at(const jnode *arr, int i)
{
    if (!arr || (arr->type != J_ARR && arr->type != J_OBJ) || i < 0)
        return NULL;
    jnode *c = arr->child;
    while (c && i--)
        c = c->next;
    return c;
}

double json_num(const jnode *n, double dflt)
{
    return n && (n->type == J_NUM || n->type == J_TRUE || n->type == J_FALSE) ? n->num : dflt;
}

const char *json_str(const jnode *n, const char *dflt)
{
    return n && n->type == J_STR && n->str ? n->str : dflt;
}

int json_bool(const jnode *n, int dflt)
{
    return n && n->type == J_TRUE ? 1 : n && n->type == J_FALSE ? 0 : dflt;
}

double json_getnum(const jnode *obj, const char *key, double dflt)
{
    return json_num(json_get(obj, key), dflt);
}

const char *json_getstr(const jnode *obj, const char *key, const char *dflt)
{
    return json_str(json_get(obj, key), dflt);
}
