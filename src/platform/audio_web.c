/*
 * audio_web.c - the browser's sound output (Emscripten): audio.h's
 * device half. The mixer (mixer.c) is the Pi's.
 *
 * First milestone: silent. Next: an AudioWorklet fed blocks of ra_mix
 * from the frame callback (no SharedArrayBuffer, so the worklet can't
 * call into the game itself), started by the page's first click.
 */
#include "audio.h"

int ra_init(void) { return -1; }
void ra_shutdown(void) {}
int ra_underruns(void) { return 0; }
