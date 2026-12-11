// RDOOM: zlib inflate for ZDoom's compressed nodes (ZNOD), kept apart
// from DOOM's headers (zlib's pull in unistd.h, whose close() collides
// with p_spec.h's door type "close").
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "m_inflate.h"

// Returns a malloc'd buffer and its length, or NULL (*err says why:
// 1 damaged, 2 out of memory)
unsigned char* M_Inflate (const unsigned char* in, int inlen,
			  size_t* outlen, int* err)
{
    z_stream		zs;
    size_t		cap = (size_t)inlen * 4 + 65536;
    unsigned char*	out = malloc (cap);
    int			r;

    *err = 0;
    memset (&zs, 0, sizeof(zs));
    if (!out || inflateInit (&zs) != Z_OK)
    {
	free (out);
	*err = 2;
	return NULL;
    }
    zs.next_in = (unsigned char*)in;
    zs.avail_in = inlen;
    for (;;)
    {
	zs.next_out = out + zs.total_out;
	zs.avail_out = cap - zs.total_out;
	r = inflate (&zs, Z_NO_FLUSH);
	if (r == Z_STREAM_END)
	    break;
	if ((r != Z_OK && r != Z_BUF_ERROR) || zs.avail_out)
	{
	    *err = 1;			// damaged or cut short
	    break;
	}
	{
	    unsigned char*	n = realloc (out, cap * 2);

	    if (!n)
	    {
		*err = 2;
		break;
	    }
	    out = n;
	    cap *= 2;
	}
    }
    inflateEnd (&zs);
    if (*err)
    {
	free (out);
	return NULL;
    }
    *outlen = zs.total_out;
    return out;
}
