/* HID 1.11 §§6.2, 8. Short items and input bits are little endian. */
#include "sys/dev/usb/hid_report.h"
#include "sys/kern/kstring.h"

struct globals {
    u32 page, width, count, max;
    i32 min;
    u8 id;
};

static i32 signed_bits(u32 v, unsigned width)
{
    u32 sign = 1u << (width - 1);
    return (i32)((v ^ sign) - sign);
}

static int slot(const struct hid_report *r, u8 id)
{
    for (int i = 0; i < r->ids; ++i)
        if (r->id[i] == id) return i;
    return -1;
}

static int input(struct hid_report *r, const struct globals *g, u32 flags,
                 unsigned first, unsigned n)
{
    int i = slot(r, g->id);
    if (i < 0) {
        if (r->ids == HID_IDS || (r->ids && (!g->id || !r->id[0]))) return 0;
        i = r->ids++;
        r->id[i] = g->id;
    }
    unsigned bit = r->bits[i], prefix = !!g->id;
    if (!g->width || g->width > 32 || !g->count ||
        g->count > ((64 - prefix) * 8 - bit) / g->width) return 0;
    r->bits[i] = bit + g->width * g->count;
    unsigned bytes = prefix + (r->bits[i] + 7) / 8;
    if (bytes > r->length) r->length = bytes;
    if (flags & 1) return 1;
    if (!n || r->fields == 64 ||
        (g->min < 0 ? (i32)g->max < g->min : g->max < (u32)g->min)) return 0;
    r->field[r->fields++] = (struct hid_field){
        .min = g->min, .max = g->max, .flags = flags, .slot = i,
        .bit = bit, .width = g->width, .count = g->count, .first = first, .usages = n
    };
    return 1;
}

int hid_parse(struct hid_report *r, const u8 *p, u32 len, u32 app)
{
    struct globals g = {0}, saved[4];
    unsigned depth = 0, vendor = 0, sp = 0, used = 0, n = 0, inputs = 0;
    int selected = 0, found = 0, relative = 0, range = 0;
    u32 start = 0, local = 0;
    kmemset(r, 0, sizeof(*r));
    while (len) {
        u8 tag = *p++;
        unsigned size = tag & 3;
        if (size == 3) size = 4;
        if (size > --len) return 0;
        len -= size;
        u32 v = 0;
        for (unsigned i = 0; i < size; ++i) v |= (u32)*p++ << (8 * i);
        i32 s = size ? signed_bits(v, size * 8) : 0;
        tag &= 0xfc;
        switch (tag) {
        case 0x04: g.page = v << 16; break;
        case 0x14: g.min = s; break;
        case 0x24: g.max = g.min < 0 ? (u32)s : v; break;
        case 0x74: g.width = v; break;
        case 0x84:
            if (!v || v > 255 || (r->ids && !r->id[0])) return 0;
            g.id = v;
            break;
        case 0x94: g.count = v; break;
        case 0xa4:
            if (sp == 4) return 0;
            saved[sp++] = g;
            break;
        case 0xb4:
            if (!sp) return 0;
            g = saved[--sp];
            break;
        case 0x08: case 0x18: case 0x28: {
            if (size != 4) v |= g.page;
            if (range != (tag == 0x28)) return 0;
            if (!range) start = v;
            if (tag == 0x18) { range = 1; break; }
            if (start > v || (start >> 16) != (v >> 16)) return 0;
            if (!n) local = start;
            unsigned count = v - start + 1;
            /* Only commit local usages for selected Data Inputs. */
            if (selected && !vendor && count <= 512 && used + n + count <= 512)
                for (unsigned j = 0; j < count; ++j) r->usage[used + n + j] = start + j;
            n += count;
            range = 0;
            break;
        }
        case 0xa0: case 0xc0: case 0x80: case 0x90: case 0xb0:
            if (range) return 0;
            if (tag == 0xa0) {
                if (depth == 8) return 0;
                if (!depth && v == 1 && n && local == app) {
                    if (found) return 0;
                    selected = found = 1;
                }
                ++depth;
                if (v >= 0x80 && !vendor) vendor = depth;
            } else if (tag == 0xc0) {
                if (!depth) return 0;
                if (depth == vendor) vendor = 0;
                if (--depth == 0) selected = 0;
            } else if (tag == 0x80) {
                if (!selected || vendor) v |= 1;
                if (++inputs > 64 || (!(v & 1) && used + n > 512) ||
                    !input(r, &g, v, used, n)) return 0;
                if (!(v & 1)) {
                    if ((v & (HID_VARIABLE | HID_RELATIVE)) == (HID_VARIABLE | HID_RELATIVE))
                        for (unsigned j = 0; j < n && j < g.count; ++j)
                            if (r->usage[used + j] == 0x10030 || r->usage[used + j] == 0x10031)
                                relative = 1;
                    used += n;
                }
            }
            n = 0;
            break;
        case 0x34: case 0x44: case 0x54: case 0x64: /* physical units */
        case 0x38: case 0x48: case 0x58: case 0x78: case 0x88: case 0x98:
            break;
        default: return 0;
        }
    }
    return !depth && !sp && !range && r->fields && (app != HID_MOUSE || relative);
}

int hid_read(const struct hid_report *r, const u8 *p, u32 len,
             int (*emit)(void *, u32, long long, u32), void *out)
{
    if (!len) return -1;
    int id = r->id[0] ? *p++ : 0;
    int i = slot(r, id);
    if (i < 0 || len < (unsigned)(r->bits[i] + 7) / 8 + !!id) return -1;
    for (unsigned j = 0; j < r->fields; ++j) {
        const struct hid_field *f = &r->field[j];
        if (f->slot != i) continue;
        unsigned bit = f->bit;
        for (unsigned k = 0; k < f->count; ++k) {
            u32 raw = 0;
            for (unsigned b = 0; b < f->width; ++b, ++bit)
                raw |= (u32)((p[bit / 8] >> (bit & 7)) & 1) << b;
            long long value = raw, max = f->max;
            if (f->min < 0) {
                value = signed_bits(raw, f->width);
                max = (i32)f->max;
            }
            unsigned index = k < f->usages ? k : f->usages - 1u;
            if (value < f->min || value > max) {
                if ((f->flags & 64) || (!raw && !(f->flags & HID_VARIABLE))) continue;
                return -1;
            }
            if (!(f->flags & HID_VARIABLE)) {
                index = value - f->min;
                if (index >= f->usages) {
                    if (!raw || (f->flags & 64)) continue;
                    return -1;
                }
                value = 1;
            }
            if (!emit(out, r->usage[f->first + index], value,
                      (f->flags & 0x1ffu) | (u32)(f->first + index) << 16)) return -1;
        }
    }
    return i;
}
