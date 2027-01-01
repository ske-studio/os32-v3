/* Throwaway timing build. Never merge. Each box gets its own time only:
   a nested box is subtracted from the one around it. */
#pragma once
enum { MT_OTHER, MT_AUDIO, MT_FILL, MT_READ, MT_UNIT, MT_PUT, MT_GET, MT_COPY, MT_SET, MT_PUMP, MT_IDLE, MT_COUNT };
void mt_in(int box);
void mt_out(void);
const char *mt_line(int i);
#define MT(box, e) ({ mt_in(box); __typeof__(e) mt_r = (e); mt_out(); mt_r; })
#define sndl_pump() MT(MT_PUMP, (sndl_pump)())
