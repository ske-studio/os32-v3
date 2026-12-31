/* 生の CD は先頭と次の同期で区画の間隔を決める。 */
static int cd_sniff(int fd, u64 fsize, OS32_LoopCdMap *m)
{
    static const u8 sync[12] = {
        0, 0xff, 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0
    };
    u8 hdr[16], next[12];

    if (loop_seek(fd, 0) < 0 ||
        vfs_read_fd(fd, hdr, sizeof(hdr)) != sizeof(hdr) ||
        memcmp(hdr, sync, sizeof(sync))) return -1;

    for (u32 stride = 2352; stride <= 2448; stride += 96) {
        if (loop_seek(fd, stride) < 0 ||
            vfs_read_fd(fd, next, sizeof(next)) != sizeof(next) ||
            memcmp(next, sync, sizeof(sync))) continue;

        m->n = 1;
        m->e[0] = (OS32_LoopCdExtent){
            0, fsize / stride, {hdr[15] == 2 ? 24 : 16, 0}, stride
        };
        return 0;
    }
    return -1;
}

static int cd_blk_read(Device *self, int lba, int count, void *buf)
{
    LoopSlot *s = self->priv;
    u32 x = lba, left = count;
    u8 *dst = buf;

    if (!s || !s->in_use || lba < 0 || count <= 0 ||
        x >= s->total_lba || left > s->total_lba - x) return -1;

    while (left) {
        const OS32_LoopCdExtent *r = s->cd.e;
        while (r < s->cd.e + s->cd.n && x - r->lba >= r->count) r++;
        if (r == s->cd.e + s->cd.n) return -1;  /* 音の曲または穴 */

        u32 index = x - r->lba;
        u32 n = r->count - index;
        if (n > left) n = left;
        /* 出力の残りに収まる分を直接読み、区画の間の余分な部分を詰める。 */
        u32 k = (n - 1) * 2048 / r->stride + 1;
        u32 bytes = (k - 1) * r->stride + 2048;
        u64 off = ((u64)r->off.hi << 32) | r->off.lo;
        if (loop_seek(s->fd, off + (u64)index * r->stride) < 0 ||
            vfs_read_fd(s->fd, dst, bytes) != (int)bytes) return -1;
        if (r->stride != 2048) {
            for (u32 i = 1; i < k; i++)
                memmove(dst + i * 2048, dst + i * r->stride, 2048);
        }
        dst += k * 2048;
        x += k;
        left -= k;
    }
    return 0;
}

static int attach_cd(LoopSlot *s, u64 fsize, const OS32_LoopCdMap *m)
{
    u32 end = 0;

    if (!m->n || m->n > 8) return LOOP_ERR_FORMAT;
    for (u32 i = 0; i < m->n; i++) {
        const OS32_LoopCdExtent *r = &m->e[i];
        u64 off = ((u64)r->off.hi << 32) | r->off.lo;
        if (!r->count || r->stride < 2048 || r->lba < end ||
            r->count > U32_MAX - r->lba || off > fsize ||
            (u64)(r->count - 1) * r->stride + 2048 > fsize - off)
            return LOOP_ERR_FORMAT;
        end = r->lba + r->count;
    }

    s->cd = *m;
    s->writable = 0;
    s->fmt = LOOP_FMT_CD;
    s->lba_sect_size = 2048;
    s->total_lba = end;
    s->data_offset = s->cyls = s->heads = s->spt = 0;
    s->dev.blk_read = cd_blk_read;
    s->dev.capacity_unverified = 1;
    return 0;
}
