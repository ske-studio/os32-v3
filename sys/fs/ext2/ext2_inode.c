#include "ext2_priv.h"
#include "ext2_inode_cache.inc"
#include "ext2_inode_indirect_cache.inc"
#include "ext2_inode_write_cache.inc"
#include "ext2_inode_write_bitmap.inc"
#include "ext2_inode_write_bmap.inc"

static void reset_cache(struct Ext2ReadCache *cache)
{
    ext2_inode_cache_reset();
    if (!cache) return;
    cache->data.valid = 0;
    for (int i = 0; i < 3; i++) cache->indirect[i].valid = 0;
}

void ext2_reset_mount_cache(Ext2Ctx *ctx)
{
    reset_cache(ctx->cache);
}

void ext2_read_cache_reset(void)
{
    reset_cache(&ext2_shared_cache.cache);
}

/*  iノード読み書き — g_blk使用                                             */
/* ======================================================================== */

/* 既存ブロックを読み、他の inode を残したまま対象の位置を渡す。 */
static int ext2_read_inode_block(Ext2Ctx *ctx, u32 ino, u32 *block_num, u8 **data)
{
    u32 group, index, offset_in_block;

    if (!ctx->mounted) return EXT2_ERR_NOMOUNT;
    if (ino == 0) return EXT2_ERR_NOTFOUND;

    group = (ino - 1) / ctx->sb_info.inodes_per_group;
    index = (ino - 1) % ctx->sb_info.inodes_per_group;
    if (group >= ctx->num_groups) return EXT2_ERR_NOTFOUND;
    Ext2GroupDesc *gd = ext2_gd(ctx, group);
    if (!gd) return EXT2_ERR_IO;
    *block_num = gd->inode_table + ((index * ctx->sb_info.inode_size) >> ctx->block_shift);
    offset_in_block = (index * ctx->sb_info.inode_size) & (ctx->sb_info.block_size - 1);

    if (ext2_read_block(ctx, *block_num, ext2_block_buf(ctx)) != 0) return EXT2_ERR_IO;

    *data = &ext2_block_buf(ctx)[offset_in_block];
    return EXT2_OK;
}

int ext2_read_inode(Ext2Ctx *ctx, u32 ino, Ext2Inode *inode)
{
    u32 block_num;
    int ret;
    u8 *src;

    if (ext2_inode_cache_get(ctx, ino, inode)) return EXT2_OK;
    ret = ext2_read_inode_block(ctx, ino, &block_num, &src);
    if (ret != 0) return ret;

    ext2_inode_decode(src, inode);
    ext2_inode_cache_put(ctx, ino, inode);

    return EXT2_OK;
}

int ext2_write_inode(Ext2Ctx *ctx, u32 ino, const Ext2Inode *inode)
{
    u32 block_num;
    int ret;
    u8 *dst;

    ret = ext2_read_inode_block(ctx, ino, &block_num, &dst);
    if (ret != 0) return ret;

    if (ext2_isize(inode) > 0x7fffffff && ext2_mark_large_file(ctx)) return EXT2_ERR_IO;
    ext2_inode_encode(dst, inode);

    return ext2_write_block(ctx, block_num, ext2_block_buf(ctx));
}

/* ======================================================================== */
/*  ビットマップ管理 — g_aux使用                                            */
/* ======================================================================== */

/* 戻り値: 正 = 割り当てたブロック番号 / EXT2_ERR_NOSPC = 空きが無い /
 *         EXT2_ERR_IO = **ビットマップを読めなかった・書けなかった** /
 *         EXT2_ERR_NOMOUNT (票 B8 往復 6、レビュー非 blocker 2)。
 *
 * 以前は失敗をすべて -1 (= EXT2_ERR_IO と同じ値) で返し、呼び手はそれを NOSPC に
 * 読み替えていた。さらに**ビットマップの読み取り失敗で次のグループへ進んで**
 * いたので、エラー状態を立てたあと別のグループに割り当てて操作が最後まで走り、
 * 最後の ext2_sync が IO を返す = **完了しているのに IO** になっていた
 * (媒体は整合するが、実機の `cp` が失敗と言いつつファイルができている)。
 * 1 グループの試験ディスクでは見えず、実 NHD (25 グループ) で起きる。
 *
 * **読めない / 書けないなら次のグループへ進まず、その場で IO を返す。**
 * メタデータの I/O エラーでエラー状態に入った以上、操作は完了させない。 */
int ext2_alloc_block(Ext2Ctx *ctx)
{
    int ret, byte_idx, bit_idx;
    u32 g, block_num, max_bits;

    if (!ctx->mounted) return EXT2_ERR_NOMOUNT;

    /* 全グループを走査して空きブロックを探す */
    for (g = ctx->first_free_group; g < ctx->num_groups; g++) {
        Ext2GroupDesc *gd = ext2_gd(ctx, g);
        if (!gd) return EXT2_ERR_IO;
        if (gd->free_blocks == 0) {
            if (g == ctx->first_free_group) ctx->first_free_group++;
            continue;
        }

        ret = ext2_read_block(ctx, gd->block_bitmap, ext2_aux_buf(ctx));
        if (ret != 0) return EXT2_ERR_IO;   /* 次のグループへ進まない */

        /* 最終グループはブロック数が端数になる場合がある */
        max_bits = ctx->sb_info.blocks_per_group;
        if (g == ctx->num_groups - 1) {
            u32 remaining = ctx->sb_info.total_blocks
                            - ctx->sb_info.first_data_block
                            - g * ctx->sb_info.blocks_per_group;
            if (remaining < max_bits) max_bits = remaining;
        }

        for (byte_idx = 0; (u32)byte_idx < BITMAP_BYTES(max_bits); byte_idx++) {
            if (ext2_aux_buf(ctx)[byte_idx] == 0xFF) continue;
            for (bit_idx = 0; bit_idx < BITS_PER_BYTE; bit_idx++) {
                if ((u32)(byte_idx * BITS_PER_BYTE + bit_idx) >= max_bits) break;
                if (!(ext2_aux_buf(ctx)[byte_idx] & (1 << bit_idx))) {
                    block_num = ctx->sb_info.first_data_block
                                + g * ctx->sb_info.blocks_per_group
                                + (u32)(byte_idx * BITS_PER_BYTE + bit_idx);
                    if (block_num >= ctx->sb_info.total_blocks) return EXT2_ERR_NOSPC;
                    ext2_aux_buf(ctx)[byte_idx] |= (u8)(1 << bit_idx);
                    ret = ext2_write_block(ctx, gd->block_bitmap, ext2_aux_buf(ctx));
                    if (ret != 0) return EXT2_ERR_IO;
                    gd->free_blocks--;
                    ctx->sb_info.free_blocks_count--;
                    ext2_meta_touch(ctx, g);
                    return (int)block_num;
                }
            }
        }
    }
    return EXT2_ERR_NOSPC;
}

/* 参照を媒体から外してから返す。書けなかった分は漏れても空きに数えない。
 * group は aux_buf 上の bitmap、pending は消したがまだ書いていない数。 */
typedef struct {
    u32 group;
    u32 pending;
    u8 loaded;
} Ext2FreeRun;

static int ext2_free_run_flush(Ext2Ctx *ctx, Ext2FreeRun *run, int stop)
{
    u32 n = run->pending, g = run->group;
    run->pending = 0;
    if (n == 0) return EXT2_OK;
    run->loaded = 0;  /* 書けなければ媒体と異なる aux_buf を捨てる */
    if (stop && ctx->fs_error) return EXT2_ERR_IO;
    Ext2GroupDesc *gd = ext2_gd(ctx, g);
    if (!gd) return EXT2_ERR_IO;
    if (ext2_write_block(ctx, gd->block_bitmap, ext2_aux_buf(ctx)) != 0)
        return EXT2_ERR_IO;
    gd->free_blocks = (u16)(gd->free_blocks + n);
    ctx->sb_info.free_blocks_count += n;
    if (g < ctx->first_free_group) ctx->first_free_group = g;
    ext2_meta_touch(ctx, g);
    run->loaded = 1;
    return EXT2_OK;
}

static int ext2_free_run_add(Ext2Ctx *ctx, Ext2FreeRun *run, u32 block_num, int stop)
{
    int ret = EXT2_OK;
    u32 group, rel_bit, byte_idx, bit_idx;

    if (!ctx->mounted) return EXT2_ERR_NOMOUNT;

    /* 範囲外は壊れた参照。触らない (下の引き算が回り込む) */
    if (block_num < ctx->sb_info.first_data_block ||
        block_num >= ctx->sb_info.total_blocks) return EXT2_ERR_INVAL;

    /* ブロック番号からグループを逆算 */
    group = (block_num - ctx->sb_info.first_data_block) / ctx->sb_info.blocks_per_group;
    rel_bit = (block_num - ctx->sb_info.first_data_block) % ctx->sb_info.blocks_per_group;
    if (group >= ctx->num_groups) return EXT2_ERR_INVAL;

    byte_idx = rel_bit / BITS_PER_BYTE;
    bit_idx  = rel_bit % BITS_PER_BYTE;

    if (!run->loaded || run->group != group) {
        ret = ext2_free_run_flush(ctx, run, stop);
        run->loaded = 0;
        Ext2GroupDesc *gd = ext2_gd(ctx, group);
        if (!gd) return EXT2_ERR_IO;
        if (ext2_read_block(ctx, gd->block_bitmap, ext2_aux_buf(ctx)) != 0)
            return EXT2_ERR_IO;
        run->group = group;
        run->loaded = 1;
    }
    /* 二重解放は数えず、前のグループの書き込み失敗は伝える。 */
    if (!(ext2_aux_buf(ctx)[byte_idx] & (1 << bit_idx))) return ret;
    ext2_aux_buf(ctx)[byte_idx] &= (u8)~(1 << bit_idx);
    if (++run->pending == ext2_addresses(ctx) && ext2_free_run_flush(ctx, run, stop) != 0)
        ret = EXT2_ERR_IO;
    return ret;
}

int ext2_free_block(Ext2Ctx *ctx, u32 block_num)
{
    Ext2FreeRun run = {0};
    int ret = ext2_free_run_add(ctx, &run, block_num, 0);
    return ret != 0 ? ret : ext2_free_run_flush(ctx, &run, 0);
}

/* 戻り値は ext2_alloc_block と同じ約束 (正 = inode 番号 / NOSPC / IO / NOMOUNT)。
 * ビットマップを読めなければ次のグループへ進まない (票 B8 往復 6)。 */
int ext2_alloc_inode(Ext2Ctx *ctx)
{
    int ret, byte_idx, bit_idx;
    u32 g, ino, max_bits;

    if (!ctx->mounted) return EXT2_ERR_NOMOUNT;

    /* 全グループを走査して空きinodeを探す */
    for (g = ctx->first_free_inode_group; g < ctx->num_groups; g++) {
        Ext2GroupDesc *gd = ext2_gd(ctx, g);
        if (!gd) return EXT2_ERR_IO;
        if (gd->free_inodes == 0) {
            if (g == ctx->first_free_inode_group) ctx->first_free_inode_group++;
            continue;
        }

        ret = ext2_read_block(ctx, gd->inode_bitmap, ext2_aux_buf(ctx));
        if (ret != 0) return EXT2_ERR_IO;   /* 次のグループへ進まない */

        max_bits = ctx->sb_info.inodes_per_group;

        for (byte_idx = 0; (u32)byte_idx < BITMAP_BYTES(max_bits); byte_idx++) {
            if (ext2_aux_buf(ctx)[byte_idx] == 0xFF) continue;
            for (bit_idx = 0; bit_idx < BITS_PER_BYTE; bit_idx++) {
                if ((u32)(byte_idx * BITS_PER_BYTE + bit_idx) >= max_bits) break;
                if (!(ext2_aux_buf(ctx)[byte_idx] & (1 << bit_idx))) {
                    ino = g * ctx->sb_info.inodes_per_group
                          + (u32)(byte_idx * BITS_PER_BYTE + bit_idx) + 1;
                    if (ino > ctx->sb_info.total_inodes) return EXT2_ERR_NOSPC;
                    ext2_aux_buf(ctx)[byte_idx] |= (u8)(1 << bit_idx);
                    ret = ext2_write_block(ctx, gd->inode_bitmap, ext2_aux_buf(ctx));
                    if (ret != 0) return EXT2_ERR_IO;
                    gd->free_inodes--;
                    ctx->sb_info.free_inodes_count--;
                    ext2_meta_touch(ctx, g);
                    return (int)ino;
                }
            }
        }
    }
    return EXT2_ERR_NOSPC;
}

/* ext2_free_block と同じ形 (票 B8 往復 3): 戻り値で返せたかを伝え、
 * 空き数は書き込みが成功したときだけ動かす。 */
int ext2_free_inode(Ext2Ctx *ctx, u32 ino)
{
    int ret;
    u32 group, rel_bit, byte_idx, bit_idx;

    if (!ctx->mounted) return EXT2_ERR_NOMOUNT;
    if (ino == 0) return EXT2_ERR_INVAL;

    /* inode番号からグループを逆算 */
    group = (ino - 1) / ctx->sb_info.inodes_per_group;
    rel_bit = (ino - 1) % ctx->sb_info.inodes_per_group;
    if (group >= ctx->num_groups) return EXT2_ERR_INVAL;

    byte_idx = rel_bit / BITS_PER_BYTE;
    bit_idx  = rel_bit % BITS_PER_BYTE;

    Ext2GroupDesc *gd = ext2_gd(ctx, group);
    if (!gd) return EXT2_ERR_IO;
    ret = ext2_read_block(ctx, gd->inode_bitmap, ext2_aux_buf(ctx));
    if (ret != 0) return EXT2_ERR_IO;
    if (!(ext2_aux_buf(ctx)[byte_idx] & (1 << bit_idx))) return EXT2_OK;
    ext2_aux_buf(ctx)[byte_idx] &= (u8)~(1 << bit_idx);
    ret = ext2_write_block(ctx, gd->inode_bitmap, ext2_aux_buf(ctx));
    if (ret != 0) return EXT2_ERR_IO;
    gd->free_inodes++;
    ctx->sb_info.free_inodes_count++;
    if (group < ctx->first_free_inode_group) ctx->first_free_inode_group = group;
    ext2_meta_touch(ctx, group);
    return EXT2_OK;
}

/* ======================================================================== */
/*  間接ブロック: bmap — 専用の固定保持枠                                          */
/* ======================================================================== */

/* 「未割当 (0)」と「読めなかった (EXT2_ERR_IO)」を分けて返す。
 * 宣言の上のコメント (sys/fs/ext2/ext2_priv.h) が決め方の理由を持つ (票 B8)。 */
int ext2_bmap(Ext2Ctx *ctx, const Ext2Inode *inode, u32 file_block,
              u32 *out_phys)
{
    int ret;

    if (!out_phys) return EXT2_ERR_INVAL;
    *out_phys = 0;

    if (file_block < EXT2_NDIR_BLOCKS) {
        *out_phys = inode->block[file_block];
        return EXT2_OK;
    }

    file_block -= EXT2_NDIR_BLOCKS;
    if (file_block < ext2_addresses(ctx)) {
        if (inode->block[EXT2_IND_BLOCK] == 0) return EXT2_OK;
        return ext2_indirect_cache_read(ctx, inode->block[EXT2_IND_BLOCK],
                                         file_block, 0, out_phys);
    }

    file_block -= ext2_addresses(ctx);
    if (file_block < (1u << (2 * ctx->addr_shift))) {
        u32 ind1_idx = file_block >> ctx->addr_shift;
        u32 ind2_idx = file_block & (ext2_addresses(ctx) - 1);
        u32 ind1_block;

        if (inode->block[EXT2_DIND_BLOCK] == 0) return EXT2_OK;
        ret = ext2_indirect_cache_read(ctx, inode->block[EXT2_DIND_BLOCK],
                                       ind1_idx, 1, &ind1_block);
        if (ret != 0) return EXT2_ERR_IO;
        if (ind1_block == 0) return EXT2_OK;
        return ext2_indirect_cache_read(ctx, ind1_block, ind2_idx, 0, out_phys);
    }
    file_block -= (1u << (2 * ctx->addr_shift));
    if (file_block >= (1u << (3 * ctx->addr_shift))) return EXT2_ERR_FBIG;
    u32 block = inode->block[EXT2_TIND_BLOCK];
    for (int level = 2; level >= 0 && block; level--) {
        u32 index = (file_block >> (level * ctx->addr_shift)) & (ext2_addresses(ctx) - 1);
        ret = ext2_indirect_cache_read(ctx, block, index, level, &block);
        if (ret != 0) return ret;
    }
    *out_phys = block;
    return EXT2_OK;
}

/* 失敗時の約束 (票 B8 往復 3):
 *   EXT2_ERR_NOSPC … phys_block は**どの表にも書いていない**。呼び手は返してよい。
 *   EXT2_ERR_IO    … phys_block が**媒体上の表に載ったかもしれない**
 *                    (表の書き込みが途中で失敗すると区別できない)。呼び手は、
 *                    その表が媒体上の inode から辿れる (既存ファイル) なら
 *                    **返してはいけない** — 返すと、辿れる表が解放済みの
 *                    ブロックを指す。辿れない (作成中・切り詰め直後) なら返してよい。
 *                    表を割り当てるビットマップの I/O が落ちた場合もここに入る
 *                    (往復 6)。実際は何も載っていないが、呼び手は漏れ側に倒れる
 *                    だけなので区別しない (エラー状態に入っていて e2fsck が回収する)。
 *
 * **新しく割り当てた表は、中身を書き終えてから指させる。**以前は先に
 * inode (メモリ) や二重間接表 (媒体) へポインタを入れてから表を書いており、
 * その書き込みが失敗すると**ゴミの入った表**を指したまま戻っていた。
 * ゴミの表は任意のブロック番号を指すので、呼び手が inode を書き戻した時点で
 * 他のファイルのブロックや空きブロックへの参照が媒体に載る。
 * 指される前の表は誰からも辿れないので、失敗したらその場で返してよい。 */
int ext2_bmap_set(Ext2Ctx *ctx, Ext2Inode *inode, u32 file_block, u32 phys_block)
{
    int ret;

    if (file_block < EXT2_NDIR_BLOCKS) {
        inode->block[file_block] = phys_block;
        return EXT2_OK;
    }

    file_block -= EXT2_NDIR_BLOCKS;
    if (file_block < ext2_addresses(ctx)) {
        if (inode->block[EXT2_IND_BLOCK] == 0) {
            int ind_blk = ext2_alloc_block(ctx);
            if (ind_blk < 0) return ind_blk;   /* NOSPC / IO をそのまま (往復 6) */
            /* alloc_block は g_aux を使うので、表はその後で組む */
            ext2_mem_zero(ext2_aux_buf(ctx), ctx->sb_info.block_size);
            le32_wr(&ext2_aux_buf(ctx)[file_block * EXT2_BLOCK_PTR_SIZE], phys_block);
            ret = ext2_write_block(ctx, (u32)ind_blk, ext2_aux_buf(ctx));
            if (ret != 0) {
                /* まだ誰も指していない。返せなければ漏れるだけ */
                if (ext2_free_block(ctx, (u32)ind_blk) != 0) { /* 漏れ */ }
                return EXT2_ERR_IO;
            }
            inode->block[EXT2_IND_BLOCK] = (u32)ind_blk;
            inode->blocks += ext2_sectors(ctx);
            return EXT2_OK;
        }
        ret = ext2_read_block(ctx, inode->block[EXT2_IND_BLOCK], ext2_aux_buf(ctx));
        if (ret != 0) return EXT2_ERR_IO;
        le32_wr(&ext2_aux_buf(ctx)[file_block * EXT2_BLOCK_PTR_SIZE], phys_block);
        return ext2_write_block(ctx, inode->block[EXT2_IND_BLOCK], ext2_aux_buf(ctx)) == 0
               ? EXT2_OK : EXT2_ERR_IO;
    }

    file_block -= ext2_addresses(ctx);
    if (file_block < (1u << (2 * ctx->addr_shift))) {
        u32 ind1_idx = file_block >> ctx->addr_shift;
        u32 ind2_idx = file_block & (ext2_addresses(ctx) - 1);
        u32 ind1_block;

        if (inode->block[EXT2_DIND_BLOCK] == 0) {
            int dind_blk = ext2_alloc_block(ctx);
            if (dind_blk < 0) return dind_blk; /* NOSPC / IO をそのまま (往復 6) */
            ext2_mem_zero(ext2_aux_buf(ctx), ctx->sb_info.block_size);
            ret = ext2_write_block(ctx, (u32)dind_blk, ext2_aux_buf(ctx));
            if (ret != 0) {
                if (ext2_free_block(ctx, (u32)dind_blk) != 0) { /* 漏れ */ }
                return EXT2_ERR_IO;
            }
            /* 空の表 (全 0) なので、この先で失敗しても指したままでよい */
            inode->block[EXT2_DIND_BLOCK] = (u32)dind_blk;
            inode->blocks += ext2_sectors(ctx);
        }

        ret = ext2_read_block(ctx, inode->block[EXT2_DIND_BLOCK], ext2_aux_buf(ctx));
        if (ret != 0) return EXT2_ERR_IO;

        ind1_block = le32_rd(&ext2_aux_buf(ctx)[ind1_idx * EXT2_BLOCK_PTR_SIZE]);
        if (ind1_block == 0) {
            int ind_blk = ext2_alloc_block(ctx);      /* g_aux を上書きする */
            if (ind_blk < 0) return ind_blk;   /* NOSPC / IO をそのまま (往復 6) */

            /* 1) 中身を書く (まだ誰も指していない) */
            ext2_mem_zero(ext2_block_buf(ctx), ctx->sb_info.block_size);
            le32_wr(&ext2_block_buf(ctx)[ind2_idx * EXT2_BLOCK_PTR_SIZE], phys_block);
            ret = ext2_write_block(ctx, (u32)ind_blk, ext2_block_buf(ctx));
            if (ret != 0) {
                if (ext2_free_block(ctx, (u32)ind_blk) != 0) { /* 漏れ */ }
                return EXT2_ERR_IO;
            }

            /* 2) 二重間接表から指させる。alloc_block が g_aux を潰したので読み直す */
            ret = ext2_read_block(ctx, inode->block[EXT2_DIND_BLOCK], ext2_aux_buf(ctx));
            if (ret != 0) {
                if (ext2_free_block(ctx, (u32)ind_blk) != 0) { /* 漏れ */ }
                return EXT2_ERR_IO;
            }
            le32_wr(&ext2_aux_buf(ctx)[ind1_idx * EXT2_BLOCK_PTR_SIZE], (u32)ind_blk);
            ret = ext2_write_block(ctx, inode->block[EXT2_DIND_BLOCK], ext2_aux_buf(ctx));
            /* 失敗したら指されたかもしれない。**返さない** (漏れで止める) */
            if (ret != 0) return EXT2_ERR_IO;

            inode->blocks += ext2_sectors(ctx);
            return EXT2_OK;
        }

        ret = ext2_read_block(ctx, ind1_block, ext2_block_buf(ctx));
        if (ret != 0) return EXT2_ERR_IO;
        le32_wr(&ext2_block_buf(ctx)[ind2_idx * EXT2_BLOCK_PTR_SIZE], phys_block);
        return ext2_write_block(ctx, ind1_block, ext2_block_buf(ctx)) == 0 ? EXT2_OK : EXT2_ERR_IO;
    }
    return EXT2_ERR_NOSPC;
}

/* ======================================================================== */
/*  ブロック解放 (内部)                                                      */
/* ======================================================================== */

/* ---- 解放の順序 (票 B8 往復 3 / Codex P1-A) ----------------------------
 *
 * 守る不変条件は 1 つ:
 *
 *     **媒体上のどの参照も、解放済みのブロックを指してはならない。**
 *
 * 解放済みのブロックは次の ext2_alloc_block で別のファイルへ渡るので、
 * それを指す参照が媒体に残っていると 2 つのファイルが同じブロックを共有する
 * (2026-09-06 に踏んだ相互リンクと同じ壊れ方、gotcha §4-24)。
 *
 * 直す前 (往復 2 まで) は「下見で全部読めるのを確かめてから解放し、inode は
 * 呼び手が最後に書く」順序だった。**解放から inode の書き戻しまでの区間の
 * どこで失敗しても** (下見の後の再読、切り詰め後の新ブロックの書き込み、
 * inode の書き込みそのもの)、媒体上の inode が解放済みのブロックを指したまま
 * 残る。下見はその区間の一か所を塞いでいただけだった。
 *
 * **順序で閉じる** (ジャーナルは作らない):
 *   1. inode のブロックポインタ一式 (15 本) をメモリに写す
 *   2. inode のポインタと大きさを 0 にして **inode を先に書く**。
 *      失敗したら何も解放していないので整合している
 *   3. **その後で**、写しを辿って間接表を読み、ブロックを返す
 *
 * 3 のどこで失敗しても、媒体上の inode はもうそのブロックを指していない。
 * 起きるのは**漏れ** (ビットマップ上は使用中だが誰も指さない) だけで、
 * 別ファイルとの共有は原理的に起きない。漏れは安全側の失敗で、ホストの
 * e2fsck で回収できる (OS32 にはゲスト内の fsck が無いので、I/O 失敗を
 * 繰り返すと空き容量は減り得る)。
 *
 * **下見は不要になった**ので外した。安全性の根拠を下見に置かない。
 * ------------------------------------------------------------------------ */

/* 写し blocks[] (EXT2_N_BLOCKS 本) が指すブロックを返す。
 *
 * 呼び手の前提: **写しの参照は、もう媒体上のどこからも辿れない**。
 *
 * 表の中身を信用してよい理由: 媒体上で完成していたファイル (切り詰め・削除)
 * は当然として、作りかけのファイルの後始末でも、
 *   (1) ext2_bmap_set は**新しい表を書き終えてから指させる**ので、写しから
 *       辿れる表の中身は必ず一度は全部書かれている。
 *   (2) 書き込みが途中で落ちた表で信用できないのは、その回に足そうとした
 *       1 項目だけで、その項目のブロックは呼び手が既に返している。ここで
 *       もう一度返しても ext2_free_run_add は「既に空き」として何もしない
 *       (その間に割り当ては挟まらない)。
 * (往復 3 の途中まで「何本目まで信用するか」の limit を持っていたが、
 * (1)(2) のもとでは効いていないことを変異試験で確かめて外した。)
 *
 * 戻り値 EXT2_OK = 全部返した / EXT2_ERR_IO = **一部を返せなかった (漏れ)**。
 * 読めない表はその配下ごと漏らす (表ブロック自体も返さない)。1 つ返せなくても
 * 残りは返し続ける — 参照はもう無いので、途中で止める理由が無い。
 * D6 の未公開 builder 専用口だけは metadata IO 後の返却を止める。
 *
 * 三重間接の根は閉じた書き込みの作業域の枠 0、単間接と二重間接の外側は block_buf、内側は data_buf に置く。
 * 歩きの間、aux_buf は bitmap を持ち越す ext2_free_run_add / flush が専用する。
 * aux_buf を使う ext2_alloc_block・ext2_free_inode・ext2_bmap_set・ext2_free_block は呼ばない。 */
/* Deferred D6 builders stop cleanup writes after metadata IO. Other release
 * callers retain their existing boundary and leak accounting. */
static int ext2_release_free(Ext2Ctx *ctx, Ext2FreeRun *run, u32 block, int stop_on_error)
{
    if (stop_on_error && ctx->fs_error) return EXT2_ERR_IO;
    return ext2_free_run_add(ctx, run, block, stop_on_error);
}

static int ext2_release_double(Ext2Ctx *ctx, Ext2FreeRun *run, u32 middle, int stop_on_error)
{
    int leaked = 0;
    u32 j, k;
    if (middle != 0) {
        if (ext2_read_block(ctx, middle, ext2_block_buf(ctx)) != 0) {
            leaked = 1;
        } else {
            for (j = 0; j < ext2_addresses(ctx); j++) {
                u32 ind1 = le32_rd(&ext2_block_buf(ctx)[j * EXT2_BLOCK_PTR_SIZE]);
                if (ind1 == 0) continue;
                if (ext2_read_block(ctx, ind1, ext2_data_buf(ctx)) != 0) {
                    leaked = 1;                 /* 表ごと漏らす */
                    continue;
                }
                for (k = 0; k < ext2_addresses(ctx); k++) {
                    u32 blk = le32_rd(&ext2_data_buf(ctx)[k * EXT2_BLOCK_PTR_SIZE]);
                    if (blk != 0 && ext2_release_free(ctx, run, blk, stop_on_error) != 0) leaked = 1;
                }
                if (ext2_release_free(ctx, run, ind1, stop_on_error) != 0) leaked = 1;
            }
            if (ext2_release_free(ctx, run, middle, stop_on_error) != 0) leaked = 1;
        }
    }

    return leaked;
}

static int ext2_release_blocks_mode(Ext2Ctx *ctx, const u32 *blocks, int stop_on_error)
{
    Ext2FreeRun run = {0};
    int i;
    int leaked = 0;
    u32 j;
    Ext2WriteWork *w = ext2_write_workspace(ctx);
    if (w->active) return EXT2_ERR_IO;

    for (i = 0; i < EXT2_NDIR_BLOCKS; i++) {
        if (blocks[i] != 0 && ext2_release_free(ctx, &run, blocks[i], stop_on_error) != 0) leaked = 1;
    }

    if (blocks[EXT2_IND_BLOCK] != 0) {
        if (ext2_read_block(ctx, blocks[EXT2_IND_BLOCK], ext2_block_buf(ctx)) != 0) {
            leaked = 1;                         /* 表ごと漏らす */
        } else {
            for (j = 0; j < ext2_addresses(ctx); j++) {
                u32 blk = le32_rd(&ext2_block_buf(ctx)[j * EXT2_BLOCK_PTR_SIZE]);
                if (blk != 0 && ext2_release_free(ctx, &run, blk, stop_on_error) != 0) leaked = 1;
            }
            if (ext2_release_free(ctx, &run, blocks[EXT2_IND_BLOCK], stop_on_error) != 0) leaked = 1;
        }
    }

    leaked |= ext2_release_double(ctx, &run, blocks[EXT2_DIND_BLOCK], stop_on_error);
    u32 root = blocks[EXT2_TIND_BLOCK];
    if (root) {
        Ext2WriteTable *top = &w->table[0];
        top->valid = 0;
        if (ext2_read_block(ctx, root, ext2_table_data(ctx, top)) != 0) {
            leaked = 1;
        } else {
            for (j = 0; j < ext2_addresses(ctx); j++) {
                u32 middle = le32_rd(ext2_table_data(ctx, top) + j * EXT2_BLOCK_PTR_SIZE);
                if (middle) leaked |= ext2_release_double(ctx, &run, middle, stop_on_error);
            }
            if (ext2_release_free(ctx, &run, root, stop_on_error) != 0) leaked = 1;
        }
        top->valid = 0;
    }

    if (ext2_free_run_flush(ctx, &run, stop_on_error) != 0) leaked = 1;
    return leaked ? EXT2_ERR_IO : EXT2_OK;
}

int ext2_release_blocks(Ext2Ctx *ctx, const u32 *blocks)
{
    return ext2_release_blocks_mode(ctx, blocks, 0);
}

int ext2_write_release_blocks(Ext2Ctx *ctx, const u32 *blocks)
{
    return ext2_release_blocks_mode(ctx, blocks, 1);
}

#include "ext2_inode_xattr.inc"

/* inode ino のブロックを全部外して返す (上の順序 1〜3)。
 *
 * inode は呼び手がメモリ上で用意したもの (dtime / links_count / mtime など
 * 他の欄は呼び手が決めて渡す)。ここではブロックポインタと size を 0 に、
 * links_count が 0 なら file_acl と blocks も 0 にし、それ以外は属性分を残す。
 * inode を書いた後で外した属性とデータを返す。通常のファイルと
 * ディレクトリの外で、blocks が属性の分しか無い物 (短いシンボリックリンク・
 * デバイス) の block[] はブロック番号ではないので返さない。
 *
 * 戻り値:
 *   EXT2_OK   … 媒体上の inode は外したブロックを指していない。
 *               *leaked = 1 なら**一部を返せなかった** (漏れ。整合はしている)
 *   負値      … **inode を書けなかった。何も返していない。**
 *               *inode はポインタを元に戻してある (媒体上の inode は、書けて
 *               いれば 0、書けていなければ元のまま — どちらも使用中のブロック
 *               しか指さない)
 *
 * ブロックを持たない inode でも必ず書く — 呼び手 (unlink / rmdir) は
 * links_count / dtime の書き戻しをこの 1 回に任せている。 */
int ext2_truncate_blocks(Ext2Ctx *ctx, u32 ino, Ext2Inode *inode, int *leaked)
{
    u32 saved[EXT2_N_BLOCKS];
    u32 saved_blocks;
    u64 saved_size;
    u32 acl = inode->file_acl;
    u32 acl_blocks = acl ? ext2_sectors(ctx) : 0;
    int drop = acl && inode->links_count == 0;   /* 最後の名前が消えた */
    u16 type = inode->mode & EXT2_S_IFMT;
    int i, ret;

    if (leaked) *leaked = 0;

    for (i = 0; i < EXT2_N_BLOCKS; i++) saved[i] = inode->block[i];
    saved_blocks = inode->blocks;
    saved_size = ext2_isize(inode);

    for (i = 0; i < EXT2_N_BLOCKS; i++) inode->block[i] = 0;
    inode->blocks = drop ? 0 : acl_blocks;
    if (drop) inode->file_acl = 0;
    ext2_isize_set(inode, 0);

    /* 2. 参照を先に外す */
    ret = ext2_write_inode(ctx, ino, inode);
    if (ret != 0) {
        for (i = 0; i < EXT2_N_BLOCKS; i++) inode->block[i] = saved[i];
        inode->blocks = saved_blocks;
        inode->file_acl = acl;
        ext2_isize_set(inode, saved_size);
        return EXT2_ERR_IO;
    }

    if (drop && ext2_xattr_drop(ctx, acl) != 0 && leaked) *leaked = 1;
    if (type != EXT2_S_IFREG && type != EXT2_S_IFDIR && saved_blocks <= acl_blocks)
        return EXT2_OK;

    /* 3. 参照が無くなってから返す */
    if (ext2_release_blocks(ctx, saved) != 0) {
        if (leaked) *leaked = 1;
    }
    return EXT2_OK;
}

/* ======================================================================== */
