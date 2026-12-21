/*
 * sha256.h - SHA-256 (FIPS 180-4), for checking TGE's files.
 */
#ifndef TGE_SHA256_H
#define TGE_SHA256_H

#include <stddef.h>
#include <stdint.h>

/* The digest of data[0..len) as 64 lower-case hex digits (+ NUL). */
void sha256_hex(const void *data, size_t len, char out[65]);

#endif
