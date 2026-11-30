/* Only guest-visible bus state lives here. Playback changes address, FIFO
 * occupancy and IRQ causes in userland, which snapshots them before entry. */
static u8 v86_fm_transfer(struct v86_fm_shadow *fm, int writing, u8 data)
{
    OS32_OpnaSnapshot *s = &fm->chip;
    u32 offset = (s->address >> 4) & 0x3ffff;
    u8 value = 0;
    if (!fm->planar) {
        if (writing) fm->ram[offset] = data;
        else value = fm->ram[offset];
    } else {
        unsigned bit = (s->address >> 1) & 7;
        for (unsigned plane = 0; plane < 8; ++plane) {
            u8 *cell = &fm->ram[(offset & 0x7fff) + plane * 0x8000];
            if (writing) *cell = (*cell & ~(1u << bit)) | (((data >> plane) & 1) << bit);
            else value |= ((*cell >> bit) & 1) << plane;
        }
    }
    s->address += fm->planar ? 2 : 16;
    if (s->address == fm->stop) {
        s->status |= 4 & fm->mask;
        s->pending = 4;
        s->address &= 0x3fffff;
    }
    if (s->address == fm->limit) s->address = 0;
    if (writing || s->address < fm->stop) s->status |= 8 & fm->mask;
    return value;
}

static u32 v86_fm_address(u32 current, unsigned high, u8 data)
{
    unsigned shift = high ? 8 : 0;
    return (((current >> 6) & ~(255u << shift)) | ((u32)data << shift)) << 6;
}

static void v86_fm_data_out(struct v86_fm_shadow *fm, unsigned reg, u8 data)
{
    OS32_OpnaSnapshot *s = &fm->chip;
    switch (reg) {
    case 0x27: s->flags &= ~((data >> 4) & 3); break;
    case 0x29: fm->irq_mask = data; break;
    case 0x100:
        if ((data & 0x80) && !s->playing) {
            s->playing = 1;
            s->cpu_stream = (data & 0xe0) == 0x80;
            if (s->cpu_stream) s->fifo_count = 0;
            else s->address = fm->start;
        }
        if (data & 1) s->playing = s->cpu_stream = s->fifo_count = 0;
        fm->control = data;
        break;
    case 0x101: fm->planar = data & 2; break;
    case 0x102: case 0x103:
        s->address = fm->start = v86_fm_address(fm->start, reg & 1, data);
        break;
    case 0x104: case 0x105:
    case 0x10c: case 0x10d: {
        unsigned shift = (reg & 1) * 8;
        u16 *word = reg <= 0x105 ? &fm->stop_word : &fm->limit_word;
        *word = (*word & ~(255u << shift)) | ((u32)data << shift);
        u32 limit = ((u32)*word + 1) << 6;
        if (reg <= 0x105) fm->stop = limit;
        else fm->limit = limit;
        break;
    }
    case 0x108:
        if ((fm->control & 0x60) == 0x60) v86_fm_transfer(fm, 1, data);
        else if ((fm->control & 0xe0) == 0x80 && s->fifo_count < 65536) ++s->fifo_count;
        break;
    case 0x110:
        if (data & 0x80) s->flags = s->status = 0;
        else fm->mask = ~(data & 31);
        break;
    }
}

static int v86_fm_batch_byte(u16 port, int writing, u8 *byte)
{
    struct v86_fm_shadow *fm = &v86_session.fm;
    OS32_OpnaSnapshot *s = &fm->chip;
    unsigned bank = (port >> 2) & 1;
    unsigned reg = bank * 256 + v86_session.fm_index[bank];
    if (port & 1) { *byte = 255; return 1; }
    int extended_status = port == 0x18c;
    int ram_data = port == 0x18e && reg == 0x108;
    if (writing || extended_status || ram_data) {
        if (v86_session.fm_count == V86S_BATCH_MAX) return -1;
        V86_PortWrite *event = &v86_session.fm_writes[v86_session.fm_count++];
        event->port = (port - 0x188) | (writing ? 0 : V86S_PORT_READ);
        event->value = *byte;
    }
    if (writing) {
        if (!(port & 2)) v86_session.fm_index[bank] = *byte;
        else if (reg < 16) v86_session.fm_psg[reg] = *byte;
        else v86_fm_data_out(fm, reg, *byte);
    } else if (extended_status) {
        u8 ready = !s->cpu_stream || s->fifo_count < 65536 - 16 ? 8 : 0;
        *byte = ((s->flags | s->status | ready) & fm->mask) | (s->playing << 5);
        s->status |= s->pending;
        s->pending = 0;
    } else if (ram_data) {
        *byte = fm->pipeline;
        fm->pipeline >>= 8;
        if ((fm->control & 0x60) == 0x20)
            fm->pipeline |= (u32)v86_fm_transfer(fm, 0, 0) << 8;
    } else if (!(port & 2)) *byte = s->flags;
    else if (reg == 14) *byte = 255;
    else if (reg < 16) *byte = v86_session.fm_psg[reg];
    else *byte = reg == 255 ? 1 : (u8)reg;

    unsigned causes = (s->flags | s->status) & fm->mask & fm->irq_mask;
    if (causes && !s->irq) v86_pic_soft_sound(1);
    s->irq = !!causes;
    return 1;
}
