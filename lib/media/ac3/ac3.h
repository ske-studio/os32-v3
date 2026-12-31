#ifndef AC3_H
#define AC3_H
#include <stdint.h>

typedef struct {
    uint32_t size, hz, kbps;
    uint8_t kind, bsid, acmod, lfeon, fscod;
} Ac3Hdr;

typedef struct Ac3 Ac3;
int ac3_header(const uint8_t *p, uint32_t n, Ac3Hdr *h);
Ac3 *ac3_new(void);
void ac3_free(Ac3 *a);
void ac3_reset(Ac3 *a);
/* One complete frame, 1536 interleaved samples per output channel. */
int ac3_frame(Ac3 *a, const uint8_t *p, uint32_t size, int16_t *pcm, int out_ch);
#endif
