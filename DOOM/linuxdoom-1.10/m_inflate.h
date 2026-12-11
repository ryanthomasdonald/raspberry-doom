#ifndef __M_INFLATE__
#define __M_INFLATE__
#include <stddef.h>
unsigned char* M_Inflate (const unsigned char* in, int inlen,
			  size_t* outlen, int* err);
#endif
