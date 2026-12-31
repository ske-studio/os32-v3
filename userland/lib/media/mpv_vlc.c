/* 表は pl_mpeg (MIT、Dominic Szablewski) を引き、流れは同作の plm_video_decode_slice・plm_video_decode_macroblock・plm_video_decode_motion_vector・plm_video_decode_block を手本にした。 */
#include "mpv_vlc.h"
#include "os32_gfx2_mpeg.h"

/* H.262 B-15. Each row starts at level 1 for the indicated run.
   The sign follows the code. */
static void intra_tree(MpvNode *tree)
{
    static const struct { u8 bits, len; } codes[] = {
        {2,2},{6,3},{7,4},{28,5},{29,5},{5,6},{4,6},{123,7},
        {124,7},{35,8},{34,8},{250,8},{251,8},{254,8},{255,8},
        {31,14},{30,14},{29,14},{28,14},{27,14},{26,14},{25,14},
        {24,14},{23,14},{22,14},{21,14},{20,14},{19,14},{18,14},
        {17,14},{16,14},{24,15},{23,15},{22,15},{21,15},{20,15},
        {19,15},{18,15},{17,15},{16,15},
        {2,3},{6,5},{121,7},{39,8},{32,8},{22,13},{21,13},{31,15},
        {30,15},{29,15},{28,15},{27,15},{26,15},{25,15},{19,16},
        {18,16},{17,16},{16,16},
        {5,5},{7,7},{252,8},{12,10},{20,13},
        {7,5},{38,8},{28,12},{19,13},
        {6,6},{253,8},{18,12},
        {7,6},{4,9},{18,13},
        {6,7},{30,12},{20,16},
        {4,7},{21,12},
        {5,7},{17,12},
        {120,7},{17,13},
        {122,7},{16,13},
        {33,8},{26,16},
        {37,8},{25,16},
        {36,8},{24,16},
        {5,9},{23,16},
        {7,9},{22,16},
        {13,10},{21,16},
        {31,12},{26,12},{25,12},{23,12},{22,12},{31,13},{30,13},
        {29,13},{28,13},{27,13},{31,16},{30,16},{29,16},{28,16},{27,16},
        {1,6}, /* escape */
        {6,4}  /* end */
    };
    static const u8 levels[] = {40,18,5,4,3,3,3,2,2,2,2,2,2,2,2,2,2};
    int next = 2, run = 0, level = 1;
    for (unsigned i = 0; i < sizeof(codes)/sizeof(codes[0]); i++) {
        int at = 0;
        for (int j = codes[i].len - 1; j > 0; j--) {
            MpvNode *node = tree + at + ((codes[i].bits >> j) & 1);
            if (!node->index) {
                node->index = next;
                next += 2;
            }
            at = node->index;
        }
        tree[at + (codes[i].bits & 1)].value =
            run == 32 ? -1 : run == 33 ? -2 : (run << 8) | level;
        if (++level > (run < 17 ? levels[run] : 1)) {
            run++;
            level = 1;
        }
    }
}

void mpv_expand(MpvTable *tables, MpvNode *intra)
{
    intra_tree(intra);
    for (int id = 0; id < MPV_TREES; id++) {
        MpvTable *t = tables + id;
        t->tree = id == MPV_INTRA ? intra : mpv_plm_tree(id);
        for (int k = 0; k < 256; k++) {
            MpvNode node = {0};
            int len = 0;
            do {
                int bit = (k >> (7 - len)) & 1;
                node = t->tree[node.index + bit];
                len++;
            } while (node.index > 0 && len < 8);
            if (id == MPV_COEFF && len == 1) node.value = -3; /* B-14: 1 or 1x */
            t->first[k] = node.index > 0 ? (MpvNode){0, node.index} :
                          (MpvNode){node.index ? 255 : len, node.value};
        }
    }
}

/* H.262 B-12, B-13. Beyond the short codes each extra one adds a bit. */
int mpv_dc(MpvBits *b, int chroma)
{
    static const u8 luma[] = {1, 2, 0, 3};
    int size = mpv_read(b, 2);
    if (!chroma) {
        if (size < 2) return luma[size];
        if (size == 2) return luma[2 + mpv_read(b, 1)];
        size = 4;
    } else if (size < 3) return size;
    while (size < 11 && mpv_read(b, 1)) size++;
    return size;
}

int mpv_block(MpvBits *b, const MpvTable *coeff, const u8 *scan,
              int mpeg1, int *dc, u32 *words)
{
    int n = 0, pos = 0;
    if (dc) {
        words[n++] = GFX2_MPEG_WORD(0, *dc);
        pos++;
    }
    while (!b->bad) {
        u16 code = mpv_symbol(b, coeff);
        if (!code) return 0;
        if (code == 0xfffe) break;
        if (code == 0xfffd) {
            if (n && !mpv_read(b, 1)) break;
            code = 1;
        }
        int level;
        if (code == 0xffff) {
            pos += mpv_read(b, 6);
            if (mpeg1) {
                level = mpv_read(b, 8);
                if (!level) level = mpv_read(b, 8);
                else if (level == 128) level = (int)mpv_read(b, 8) - 256;
                else if (level > 128) level -= 256;
            } else {
                level = (int)(mpv_read(b, 12) ^ 2048) - 2048;
            }
            if (!level || level == -2048) return 0;
        } else {
            pos += code >> 8;
            level = code & 255;
            if (mpv_read(b, 1)) level = -level;
        }
        if (pos >= 64) return 0;
        words[n++] = GFX2_MPEG_WORD(scan[pos], level);
        pos++;
    }
    return b->bad ? 0 : n;
}

int mpv_motion(MpvBits *b, const MpvTable *t, int fcode, int prev)
{
    int code = mpv_symbol(b, t);
    if (!code) return prev;
    if (!fcode || fcode > 9) {
        b->bad = 1;
        return 0;
    }
    int r = fcode - 1, limit = 16 << r;
    int delta = (((code < 0 ? -code : code) - 1) << r) + 1;
    if (r) delta += mpv_read(b, r);
    int v = prev + (code < 0 ? -delta : delta);
    if (v >= limit) v -= 2 * limit;
    if (v < -limit) v += 2 * limit;
    return v;
}
