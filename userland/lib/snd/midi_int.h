#ifndef SNDL_MIDI_INT_H
#define SNDL_MIDI_INT_H
#include "live.h"

enum midi_op { MIDI_PROBE, MIDI_OPEN, MIDI_SEND, MIDI_RESET, MIDI_CLOSE };
int midi_request(enum midi_op op, const u8 *data, u32 n);
int midi_release(int rc);
#endif
