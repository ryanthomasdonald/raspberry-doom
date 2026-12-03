/*
 * mus.h - DOOM MUS music lump sequencer.
 *
 * MUS is DMX's compact MIDI variant used for all of DOOM's music. This
 * module only parses and sequences: it turns the score into standard MIDI
 * channel messages through a callback, one MUS tick (1/140 s) at a time.
 * The synthesiser is elsewhere (music.c), so this is unit tested on its
 * own (src/tests/test_mus.c).
 *
 * Format: "MUS\x1a", u16 score length, u16 score offset, u16 primary
 * channels, u16 secondary channels, u16 instrument count, u16 reserved,
 * u16 instruments[count], then the score: events of
 *   byte: bit 7 = a delay follows the event, bits 4-6 type, bits 0-3 channel
 *   type 0 release note (key), 1 play note (key | 0x80 => velocity byte
 *   follows), 2 pitch bend (0..255, 128 = centre), 3 system event,
 *   4 controller (number, value), 5 end of measure, 6 end of score
 * and the delay is a big-endian base-128 number of ticks.
 */
#ifndef RDOOM_MUS_H
#define RDOOM_MUS_H

#include <stddef.h>
#include <stdint.h>

#define MUS_TICK_RATE 140      /* ticks per second */

/* A MIDI channel message: status (0x80..0xEF) and data bytes. */
typedef void (*mus_emit_fn)(void *ctx, uint8_t status, uint8_t d1,
                            uint8_t d2);

typedef struct {
    const uint8_t *score;   /* first event */
    size_t len;             /* score bytes */
    size_t pos;
    uint8_t velocity[16];   /* last note-on velocity per MUS channel */
    int looping;
    int ended;
} mus_song;

/* Is this a MUS lump? (checks the magic) */
int mus_detect(const void *data, size_t len);

/* Validate the header and start at the beginning. Returns 0, or -1 if the
 * data is not a usable MUS lump. `data` must stay valid. */
int mus_open(mus_song *s, const void *data, size_t len, int looping);

/* Back to the start of the score (velocities reset). */
void mus_rewind(mus_song *s);

/* Play every event due now. Returns the number of ticks until the next
 * event (>= 1), or 0 when the song has ended (not looping, or broken). */
uint32_t mus_step(mus_song *s, mus_emit_fn emit, void *ctx);

/* The MIDI channel a MUS channel plays on: 15 (percussion) -> 9,
 * 9..14 -> 10..15, others unchanged. */
int mus_midi_channel(int mus_channel);

#endif
