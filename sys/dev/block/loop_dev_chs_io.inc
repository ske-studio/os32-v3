/* D88 セクタ検索・ID 取得と全フォーマットの CHS 入出力。 */

/* ======================================================================== */
/*  CHS コア API                                                            */
/* ======================================================================== */

typedef struct {
    LoopSlot *slot;
    u32 next;
    u16 spt, remaining, length;
    unsigned slot_index;
    NfdRow row;
    u8 header[D88_SECT_HDR_SIZE];
} D88TrackReader;

static int d88_track_open(D88TrackReader *reader, int slot, u8 cyl, u8 head)
{
    if (slot < 0 || slot >= LOOP_MAX_SLOTS) return -1;
    LoopSlot *s = &loop_slots[slot];
    u32 track = (u32)cyl * s->heads + head;
    if (!s->in_use) return -1;
    reader->spt = 0;
    if (s->fmt == LOOP_FMT_NFD) {
        track = 2u * cyl + head;
        if (head >= s->heads || track >= NFD_TRACKS || !s->track_offset[track] ||
            nfd_read_row(s->fd, track, reader->row)) return -1;
        reader->slot_index = 0;
        for (unsigned i = 0; i < NFD_SLOTS; ++i)
            if (reader->row[i][0] != 0xff) ++reader->spt;
    } else if (s->fmt != LOOP_FMT_D88 || track >= D88_MAX_TRACKS)
        return -1;
    reader->slot = s;
    reader->next = s->track_offset[track];
    return reader->next && reader->next < s->file_size ? 0 : -1;
}

/* Return the payload offset. READ ID consumes even a zero-length record. */
static u32 d88_track_next(D88TrackReader *reader)
{
    LoopSlot *s = reader->slot;
    u32 pos = reader->next;
    if (s->fmt == LOOP_FMT_NFD) {
        while (reader->slot_index < NFD_SLOTS) {
            const u8 *id = reader->row[reader->slot_index++];
            if (id[0] == 0xff) continue;
            if (id[3] > 3) return 0;
            memcpy(reader->header, id, 4);
            reader->length = 128u << id[3];
            if (reader->length > s->file_size - pos) return 0;
            reader->next += reader->length;
            return pos;
        }
        return 0;
    }
    if ((reader->spt && !reader->remaining) || pos > s->file_size ||
        s->file_size - pos < D88_SECT_HDR_SIZE || vfs_seek(s->fd, pos, 0) < 0 ||
        vfs_read_fd(s->fd, reader->header, D88_SECT_HDR_SIZE) != D88_SECT_HDR_SIZE)
        return 0;
    if (!reader->spt) {
        u16 spt = le_read16(reader->header + D88_SH_SPT_OFF);
        if (!spt || spt > LOOP_FDD_SPT_MAX) return 0;
        reader->spt = reader->remaining = spt;
    }
    --reader->remaining;
    pos += D88_SECT_HDR_SIZE;
    reader->length = le_read16(reader->header + D88_SH_DATA_LEN_OFF);
    if (reader->length > s->file_size - pos) reader->remaining = 0;
    reader->next = pos + reader->length;
    return pos;
}

int loop_dev_index_d88(int slot, u8 cyl, u8 head, u8 id_c, u8 id_h,
                       u8 first_r, unsigned sectors, D88TrackIndex *index)
{
    D88TrackReader reader;
    zero_fill((u8 *)index, sizeof *index);
    if (d88_track_open(&reader, slot, cyl, head) < 0) return -1;
    unsigned missing = sectors;
    u32 pos;
    while ((pos = d88_track_next(&reader)) != 0) {
        u8 r = reader.header[D88_SH_R_OFF];
        if (reader.length && reader.header[0] == id_c && reader.header[1] == id_h &&
            !index->offset[r]) {
            index->offset[r] = pos;
            index->length[r] = reader.length;
            if (r >= first_r && (unsigned)(r - first_r) < sectors && !--missing)
                break;
        }
    }
    index->spt = reader.spt;
    return reader.spt ? 0 : -1;
}

/* ------------------------------------------------------------------------ */
/*  loop_dev_seek_d88 — D88 FDCエミュレーション用 CHS セクタ検索            */
/*                                                                          */
/*  トラック選択 (trk_cyl/trk_head) とセクタID照合 (id_c/id_h/id_r) を分離。*/
/*  Ys 等のコピープロテクション対応:                                         */
/*    SEEK cyl=1 → READ C=0, H=1 のように物理トラックと論理IDが異なる。     */
/*                                                                          */
/*  戻り値: セクタデータのファイルオフセット (0=未発見)                       */
/* ------------------------------------------------------------------------ */
u32 loop_dev_seek_d88(int slot,
                      u8 trk_cyl, u8 trk_head,
                      u8 id_c, u8 id_h, u8 id_r,
                      u32 *out_data_len, u16 *out_spt)
{
    D88TrackReader reader;
    if (d88_track_open(&reader, slot, trk_cyl, trk_head) < 0) return 0;
    u32 pos;
    while ((pos = d88_track_next(&reader)) != 0) {
        if (out_spt) *out_spt = reader.spt;
        if (reader.length && reader.header[0] == id_c && reader.header[1] == id_h &&
            reader.header[D88_SH_R_OFF] == id_r) {
            if (out_data_len) *out_data_len = reader.length;
            return pos;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------------ */
/*  loop_dev_track_id_d88 — D88 の物理トラック上の index 番目のセクタ ID     */
/*                                                                          */
/*  FDC の READ ID コマンド用。ヘッドの下を通る順にセクタ ID が並んでいて、  */
/*  READ ID はそれを 1 つずつ返す。ゲストはこれでフォーマットを判定する。    */
/*  (np21w-src/src/diskimage/fd/fdd_d88.c `fdd_readid_d88()` と同じ走査)     */
/*                                                                          */
/*  戻り値: 0=成功, -1=トラック/セクタ不在                                   */
/* ------------------------------------------------------------------------ */
int loop_dev_track_id_d88(int slot, u8 trk_cyl, u8 trk_head, u16 index,
                          u8 *out_c, u8 *out_h, u8 *out_r, u8 *out_n,
                          u16 *out_spt)
{
    D88TrackReader reader;
    if (d88_track_open(&reader, slot, trk_cyl, trk_head) < 0) return -1;
    for (unsigned i = 0; d88_track_next(&reader); ++i) {
        if (out_spt) *out_spt = reader.spt;
        if (index >= reader.spt) return -1;
        if (i == index) {
            if (out_c) *out_c = reader.header[0];
            if (out_h) *out_h = reader.header[1];
            if (out_r) *out_r = reader.header[D88_SH_R_OFF];
            if (out_n) *out_n = reader.header[D88_SH_N_OFF];
            return 0;
        }
    }
    return -1;
}

/* ------------------------------------------------------------------------ */
/*  loop_dev_read_chs — CHS セクタ読み出し (全フォーマット共通)              */
/*                                                                          */
/*  D88: loop_dev_seek_d88 → vfs_read                                      */
/*  FDI/RAW: オフセット計算 → vfs_read                                     */
/*  sect は 1-based (ATA/FDC 準拠)                                          */
/* ------------------------------------------------------------------------ */
/* FDI/HDI/RAW のオフセット計算に入れてよい CHS か。
 *
 * **sect は 1 起算。0 を素通ししてはいけない。**
 * オフセット計算の `(u32)(sect - 1)` が 0xFFFFFFFF に化け、
 * セクタ長を掛けた時点で桁溢れしてイメージ先頭付近へ回り込む。
 * 「offset + セクタ長 がファイル末尾を超えないか」の境界チェックも
 * 通ってしまうので、**範囲外の要求に無関係なセクタを返して成功と
 * 答える**という、いちばん質の悪い壊れ方になる。
 *
 * 実測: MS-DOS 5 が SASI 規約で投げた C=0/H=0/R=0 の読みに対して、
 * FAT 領域の中身を「成功」として返していた。
 * → docs/archive/v21/v86v2/08_dos5.md §2 */
static int raw_chs_ok(const LoopSlot *s, u16 cyl, u8 head, u8 sect)
{
    if (sect == 0 || (u32)sect > (u32)s->spt)   return 0;
    if ((u32)head >= (u32)s->heads)             return 0;
    if ((u32)cyl  >= (u32)s->cyls)              return 0;
    return 1;
}

int loop_dev_read_chs(int slot, u16 cyl, u8 head, u8 sect, void *buf)
{
    LoopSlot *s;
    int rd;

    if (slot < 0 || slot >= LOOP_MAX_SLOTS) return -1;
    s = &loop_slots[slot];
    if (!s->in_use) return -1;

    if (s->fmt == LOOP_FMT_NFD && (cyl >= s->cyls || head >= s->heads)) return -1;
    if (loop_fmt_has_ids(s->fmt)) {
        /* D88: 標準 CHS アクセス (物理=論理) */
        u32 data_len = 0;
        u32 off;
        u32 to_read;

        off = loop_dev_seek_d88(slot,
            (u8)cyl, head, (u8)cyl, head, sect,
            &data_len, 0);
        if (off == 0) return -1;
        to_read = data_len;
        if (to_read > (u32)s->lba_sect_size)
            to_read = (u32)s->lba_sect_size;
        if (vfs_seek(s->fd, (int)off, 0) < 0) return -1;
        rd = vfs_read_fd(s->fd, buf, to_read);
        if (rd < (int)to_read) return -1;
        /* BPS に満たない場合はゼロ埋め */
        if (to_read < (u32)s->lba_sect_size)
            zero_fill((u8 *)buf + to_read,
                      (u32)s->lba_sect_size - to_read);
        return 0;
    } else {
        /* FDI/HDI/RAW: オフセット計算 */
        u32 offset;

        if (!raw_chs_ok(s, cyl, head, sect)) return -1;

        offset = s->data_offset
            + (((u32)cyl * (u32)s->heads + (u32)head)
               * (u32)s->spt + (u32)(sect - 1))
            * (u32)s->lba_sect_size;
        if (offset + (u32)s->lba_sect_size > s->file_size)
            return -1;
        if (vfs_seek(s->fd, (int)offset, 0) < 0) return -1;
        rd = vfs_read_fd(s->fd, buf, (u32)s->lba_sect_size);
        if (rd < (int)s->lba_sect_size) return -1;
        return 0;
    }
}

/* ------------------------------------------------------------------------ */
/*  loop_dev_write_chs — CHS セクタ書き込み (全フォーマット共通)             */
/*                                                                          */
/*  D88: loop_dev_seek_d88 → vfs_write                                     */
/*  FDI/HDI/RAW: オフセット計算 → vfs_write                                */
/*  sect は 1-based (ATA/FDC 準拠)                                          */
/* ------------------------------------------------------------------------ */
int loop_dev_write_chs(int slot, u16 cyl, u8 head, u8 sect,
                        const void *buf)
{
    LoopSlot *s;
    int wr;

    if (slot < 0 || slot >= LOOP_MAX_SLOTS) return -1;
    s = &loop_slots[slot];
    if (!s->in_use) return -1;

    if (s->fmt == LOOP_FMT_NFD) return LOOP_ERR_WRITE_PROTECTED;
    if (s->fmt == LOOP_FMT_D88) {
        /* D88: seek_d88 でセクタデータ位置を取得 → 書き込み */
        u32 data_len = 0;
        u32 off;
        u32 to_write;

        off = loop_dev_seek_d88(slot,
            (u8)cyl, head, (u8)cyl, head, sect,
            &data_len, 0);
        if (off == 0) return -1;
        to_write = data_len;
        if (to_write > (u32)s->lba_sect_size)
            to_write = (u32)s->lba_sect_size;
        vfs_seek(s->fd, (int)off, 0);
        wr = vfs_write_fd(s->fd, buf, to_write);
        if (wr < (int)to_write) return -1;
        return 0;
    } else {
        /* FDI/HDI/RAW: オフセット計算 */
        u32 offset;

        if (!raw_chs_ok(s, cyl, head, sect)) return -1;

        offset = s->data_offset
            + (((u32)cyl * (u32)s->heads + (u32)head)
               * (u32)s->spt + (u32)(sect - 1))
            * (u32)s->lba_sect_size;
        if (offset + (u32)s->lba_sect_size > s->file_size)
            return -1;
        if (vfs_seek(s->fd, (int)offset, 0) < 0) return -1;
        wr = vfs_write_fd(s->fd, buf, (u32)s->lba_sect_size);
        if (wr < (int)s->lba_sect_size) return -1;
        return 0;
    }
}

