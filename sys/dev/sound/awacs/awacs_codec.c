#include "awacs.h"
#include "endian_dma.h"

/* §5. Keep the open-time selection across mute/unmute. */
static u32 output, codec1;

static void write_codec(struct awacs_context *c, u32 value)
{
    mmio_wr32_le(c->reg + CODEC_CTRL, value);
    while (mmio_rd32_le(c->reg + CODEC_CTRL) & CODEC_BUSY) {}
}

/* §4-1. The second write to codec 1 is part of Screamer initialization. */
void awacs_codec_open(struct awacs_context *c, u32 rate)
{
    mmio_wr32_le(c->reg + SOUND_CTRL, rate == 22050 ? 0x211 : 0x11);
    mmio_wr32_le(c->reg + BYTE_SWAP, 0);
    write_codec(c, 0x02BB);
    output = (mmio_rd32_le(c->reg + CODEC_STATUS) & HEADPHONE) ? PHONE_OUT : SPEAKER_OUT;
    codec1 = output;
    write_codec(c, codec1);
    write_codec(c, 0x6000);
    write_codec(c, 0x53CF);
    write_codec(c, codec1);
    write_codec(c, 0x7000);
    awacs_volume(c, 100, 100);
}

static u32 attenuation(u32 v)
{
    return (100 - v) * 15 / 100;
}

int awacs_volume(void *ctx, u32 left, u32 right)
{
    u32 select = (!left && !right) ? MUTE : output;
    u32 level = (attenuation(left) << 6) | attenuation(right);
    if (select != codec1) {
        codec1 = select;
        write_codec(ctx, codec1);
    }
    write_codec(ctx, 0x2000 | level);
    write_codec(ctx, 0x4000 | level);
    return 0;
}
