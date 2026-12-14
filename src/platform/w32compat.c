/*
 * w32compat.c - RDOOM: see w32compat.h (Windows builds only).
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

int w32_rename (const char *from, const char *to)
{
    return MoveFileExA (from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
	? 0 : -1;
}

char* strcasestr (const char *haystack, const char *needle)
{
    size_t n = strlen (needle);

    for (; *haystack; haystack++)
	if (!_strnicmp (haystack, needle, n))
	    return (char *) haystack;
    return n ? NULL : (char *) haystack;
}

int setenv (const char *name, const char *value, int overwrite)
{
    if (!overwrite && getenv (name))
	return 0;
    return _putenv_s (name, value) ? -1 : 0;
}

int unsetenv (const char *name)
{
    return _putenv_s (name, "") ? -1 : 0;
}

long w32_cores (void)
{
    DWORD n = GetActiveProcessorCount (ALL_PROCESSOR_GROUPS);

    if (!n)
    {
	SYSTEM_INFO si;
	GetSystemInfo (&si);
	n = si.dwNumberOfProcessors;
    }
    return n ? (long) n : 1;
}

void w32_sleep_ms (unsigned ms)
{
    Sleep (ms);
}
#endif
