/*
 * json.h - a small JSON reader (RFC 8259), for TGE's Construct 3 project
 * files. The whole document is parsed into one block of nodes.
 */
#ifndef TGE_JSON_H
#define TGE_JSON_H

#include <stddef.h>

enum { J_NULL, J_FALSE, J_TRUE, J_NUM, J_STR, J_ARR, J_OBJ };

typedef struct jnode {
    int type;
    double num;                 /* J_NUM (also J_TRUE 1, J_FALSE 0) */
    char *str;                  /* J_STR (UTF-8, unescaped) */
    char *key;                  /* when it's an object's member */
    struct jnode *child;        /* J_ARR, J_OBJ: the first element */
    struct jnode *next;         /* the next element */
    int count;                  /* J_ARR, J_OBJ: how many */
} jnode;

/* Parse text (NUL-terminated); NULL on a syntax error (*err set to its
 * offset). Free with json_free. */
jnode *json_parse(const char *text, size_t *err);
void   json_free(jnode *root);

/* An object's member (NULL if absent or not an object). */
jnode *json_get(const jnode *obj, const char *key);
/* An array's element (NULL if out of range). */
jnode *json_at(const jnode *arr, int i);
/* Values with a fallback when the node is missing or of another type. */
double      json_num(const jnode *n, double dflt);
const char *json_str(const jnode *n, const char *dflt);
int         json_bool(const jnode *n, int dflt);

/* Shorthand: json_num(json_get(obj, key), dflt), and so on. */
double      json_getnum(const jnode *obj, const char *key, double dflt);
const char *json_getstr(const jnode *obj, const char *key, const char *dflt);

#endif
