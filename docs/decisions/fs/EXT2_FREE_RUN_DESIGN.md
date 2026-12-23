# ext2 の解放のまとめ書き (EXT2_FREE_RUN)

> 状態: **計画** — 2026-12-24 確定 (fable 起草 → Opus と sol の並列レビュー → PM が畳んだ)。実装は未着手。読んだ版: wt next-1223 の c78f254bf。計測の版 2369e5d から `sys/fs/ext2`・`sys/hal/block`・`sys/dev/ata` は差分 0。
> 範囲: 削除・切り詰め・置き換えでのブロックの解放。割り当て・FAT・装置は触らない。KAPI・文言・戻り値は両機種で不変。

## 1 実物の確認 (見立てとの食い違い)

見立ては**合っている**。1 ブロックごとに bitmap を装置から読み、1 ビット消して装置へ書いている。

| 確かめた点 | 実物 | 場所 |
|---|---|---|
| ブロックの大きさ | 1 KiB 固定。1 グループ 8,192 ブロック | `ext2.h`、`ext2_fmt.c`、`ext2_super.c` |
| 解放 1 回の I/O | 読み 1 + 書き 1。既に空きなら読みだけ | `ext2_inode.c` `ext2_free_block` |
| read のキャッシュ | **無い**。`ext2_read_block` → `ext2_raw_read_blocks` → `dev_blk_read_lba` → `ide_request` (状態を持たない) | `ext2_super_block_io.inc`、`dev.c`、`ide_request.inc` |
| write が装置まで行くか | **毎回行く**。2 セクタを 1 要求で出す | `ext2_super_block_io.inc` |
| `ext2_meta_touch` | I/O 無し。`meta_dirty = 1` と、インストール中だけ `install_dirty_begin` (`aux_buf` は使わない)。SB・GD は最後の `ext2_sync` が 1 回書く | `ext2_super.c`、`ext2_file.c` |
| 呼ぶ道 | `ext2_truncate_blocks` (inode を先に書いてから返す) → `ext2_release_blocks_mode` → `ext2_release_free` → `ext2_free_block` | `ext2_inode.c` |

食い違いと足し:
- 回数は 65,536 でなく **65,793** (データ 65,536 + 単間接 1 + 二重間接 1 + 内側の表 255)。
- 「書きは十数回」は、今の返す順だとグループの入れ替えだけで **26〜29 回** (§3)。内側の表を配下のデータの後に返すので、グループの境目で行き来する。
- `ext2_priv.h` の註「セクタ 0 → 1 の 2 回に分けて書く」は古い。今は 2 セクタ 1 要求 (CHS でトラックの端をまたぐ時だけ `ide_request.inc` が割る)。この設計では直さない。
- 同じ道を通る呼び手: `ext2_unlink` (`ext2_file.c`)、上書き・切り詰め `ext2_write` (`ext2_file.c`、`ext2_vfs.c`)、rename の置き換え `ext2_drop_replaced` (`ext2_dir_rename.inc`)、`ext2_rmdir` (`ext2_dir_directory.inc`)、作りかけの後始末 (`ext2_file.c`、`ext2_file_write_batch.inc`)。全部に効く。loop の上の ext2 は bitmap の書き 1 回が背後のファイルへの書き込みになるので、もっと効く。

## 2 形

同じグループのビットを `ctx->aux_buf` の上でため、グループが変わる時・256 個たまった時・最後に書く。256 個で切るのは、電源が落ちた時の漏れの増えを 256 KiB までに抑えるため (PM 決定)。新しいメモリは取らない (スタックに 12 バイト)。`ext2_free_block` も同じ 2 関数で組み直し、ビットの扱いを 1 か所にする (I/O の列は今と同じ読み 1・書き 1)。
```c
/* 新設 (ext2_inode.c、static)。group = aux_buf に載っているグループ、pending = 消してまだ書いていない数 */
typedef struct { u32 group; u32 pending; u8 loaded; } Ext2FreeRun;

static int ext2_free_run_flush(Ext2Ctx *ctx, Ext2FreeRun *run, int stop)   /* 新設。書けた時だけ空き数を足す */
{
    u32 n = run->pending, g = run->group;
    run->pending = 0;
    if (n == 0) return EXT2_OK;                              /* 消した物が無ければ書かない */
    run->loaded = 0;                                         /* 書けなければ aux_buf を捨てる (媒体と食い違う) */
    if (stop && ctx->fs_error) return EXT2_ERR_IO;           /* D6: metadata IO の後は書かない */
    if (ext2_write_block(ctx, ctx->gd_table[g].block_bitmap, ctx->aux_buf) != 0) return EXT2_ERR_IO;
    ctx->gd_table[g].free_blocks = (u16)(ctx->gd_table[g].free_blocks + n);
    ctx->sb_info.free_blocks_count += n;
    ext2_meta_touch(ctx);
    run->loaded = 1;                                         /* aux_buf は媒体と同じ。読み直さない */
    return EXT2_OK;
}
static int ext2_free_run_add(Ext2Ctx *ctx, Ext2FreeRun *run, u32 block_num, int stop)   /* 新設 */
{
    int ret = EXT2_OK;   /* 負 = このブロックか、直前のグループの分が漏れた */
    /* NOMOUNT・範囲外 INVAL・group / byte_idx / bit_idx の計算は今の `ext2_free_block` と同じ */
    if (!run->loaded || run->group != group) {
        ret = ext2_free_run_flush(ctx, run, stop);           /* 前のグループを書く */
        run->loaded = 0;
        if (ext2_read_block(ctx, ctx->gd_table[group].block_bitmap, ctx->aux_buf) != 0) return EXT2_ERR_IO;
        run->group = group; run->loaded = 1;
    }
    if (!(ctx->aux_buf[byte_idx] & (1 << bit_idx))) return ret;   /* 二重解放: 数えない */
    ctx->aux_buf[byte_idx] &= (u8)~(1 << bit_idx);
    if (++run->pending == EXT2_ADDR_PER_BLOCK && ext2_free_run_flush(ctx, run, stop) != 0) ret = EXT2_ERR_IO;
    return ret;
}
int ext2_free_block(Ext2Ctx *ctx, u32 block_num)             /* 宣言は不変 (ext2_priv.h) */
{
    Ext2FreeRun run = {0};
    int ret = ext2_free_run_add(ctx, &run, block_num, 0);
    return ret != 0 ? ret : ext2_free_run_flush(ctx, &run, 0);
}
```
`ext2_release_blocks_mode` の直しは 3 点で、歩く順は変えない。(1) 先頭に `Ext2FreeRun run = {0};`。(2) `ext2_release_free(ctx, &run, blk, stop_on_error)` に替え、中は の形のまま `ext2_free_block` を `ext2_free_run_add` にする。(3) `return` の前に `if (ext2_free_run_flush(ctx, &run, stop_on_error) != 0) leaked = 1;`。

バッファの使い分け (`ext2_release_blocks_mode` の上の註を書き直す):
- `aux_buf`: 今のグループの bitmap。**歩きの最初から最後まで持ち越す**。触るのは `ext2_free_run_add`・`_flush` だけ。
- `block_buf`: 単間接の表・二重間接の外側の表 (今と同じ)。`data_buf`: 二重間接の内側の表 (今と同じ)。
- 歩きの中から `ext2_alloc_block`・`ext2_free_inode`・`ext2_bmap_set`・`ext2_free_block` を呼ばない (全部 `aux_buf` を使う)。今も呼んでいない。註に 1 行で書く。
- `ext2_fs_error` は `error_sector` だけを使う (`ext2_super.c`)。loop の書きは別の ctx に入る (`ext2_ctx.h`、`ext2_priv.h`)。どちらも `aux_buf` を化かさない。
- 前景 1 本なので、歩きの間に割り当ても他の解放も挟まらない。鍵・世代・持ち主の印は要らない。

誤りの返し方 (利用者に見える戻り値は今と同じ。漏れは `leaked` → `EXT2_ERR_IO`、空き数は書けた時だけ動く):

| 起きた事 | 戻り | 今との差 |
|---|---|---|
| ブロック番号が範囲外 | `INVAL` → 漏れ | 無し |
| bitmap が読めない | `IO` → そのブロックは漏れ。次のブロックでまた読みを試す | 無し |
| bitmap が書けない | `IO` → そのグループの pending 個が漏れ。`stop` で無ければ次へ続ける | 漏れが 1 個から最大 256 個 |
| `stop_on_error` で `fs_error` が立った後 | 書かずに `IO` (読みはあり得る) | pending の分だけ漏れが増える |
| 既に空きのビット (二重解放) | `OK`、pending に数えない | 無し |

守る約束:
- **参照を先に外す・漏れるだけ**: `ext2_truncate_blocks` の順 に触らない。媒体のビットが消えるのは、今も後も inode を書いた後だけ。ためたビットは RAM の上だけで、書けなければ媒体では使用中のまま。「空きなのに誰かが指す」向きには倒れない。
- **二重解放**: `ext2_release_blocks_mode` の上の註の (2) は「呼び手が先に返したブロックを表がもう一度指す」場合。run は毎回 `loaded = 0` から始まり媒体を読むので、先に返した分は空きに見えて数えない。同じ歩きの中で 2 度出ても、1 度目で `aux_buf` のビットが消えている。
- **途中で電源が落ちた時**: 今も後も残るのは漏れだけ (inode は何も指さず、bitmap は使用中)。SB・GD の空き数は、今も最後の sync まで媒体に出ない。違いは量で、まだ書いていない pending の分 (最大 256 ブロック = 256 KiB) が今より多く漏れ得る。落ちると困る時間は約 60 秒から数秒に縮む (§7)。

## 3 効き目の見積もり (64 MiB、解放 65,793 ブロック。G = またぐグループの数 = 9〜10)

| | 今 | 後 | 根拠 |
|---|---|---|---|
| bitmap の読み | 65,793 | 3G − 1 = 26〜29 | グループの入れ替えごとに 1 回 |
| bitmap の書き | 65,793 | 286 以下 | 入れ替え + 256 個ごと (65,793 ÷ 256 = 257) |
| 表の読み | 257 | 257 | 変えない |
| その他 (名前・inode・inode の bitmap・SB/GD) | 約 12 | 約 12 | 変えない |
| 装置への要求の合計 | 約 131,860 | 約 590 | 約 1/220 |

- 3G − 1 の内訳: 前へ進む入れ替え G 回、境目ごとに「内側の表だけ前のグループに在る」行き来が 2 回 × (G − 1)、最後に二重間接の外側の表で 1 回。書き手は表をデータの直後に割り当てる (`ext2_file_write_batch.inc`)。「表を配下より先に返す」順にすれば 10 回になるが、差は 0.1 秒に満たない見込みなので採らない。
- 断片化したファイルは入れ替えが増える。上限は今と同じ (1 ブロックにつき読み 1・書き 1) で、今より増えない。
- 時間は**推測**: 今は 59.8 秒 ÷ 131,860 ≒ 0.45 ミリ秒/要求。後は 590 要求で、同じ単価なら 0.27 秒、表の読みにシークが付いて 1 回 10 ミリ秒でも 3 秒。**0.3〜4 秒**の見込み。

範囲の外:
- **割り当て (後の候補)**: ファイルの書きは既にまとめてある。RAM で予約し、64 ブロックの窓ごとに書く (`ext2_inode_write_bitmap.inc`、`ext2_priv.h`)。64 MiB で bitmap の書きは約 1,024 回。
- 1 個ずつの `ext2_alloc_block` (`ext2_inode.c`) はディレクトリの伸びと mkdir だけ (`ext2_dir.c`、`ext2_dir_directory.inc`)。同じ道具は要らない。
- 候補が在るとすれば予約の探し方 (毎回ビット 0 から、`ext2_inode_write_bitmap.inc`) の CPU 時間。別の道具で、先に kdebug で測ってから。
- **FAT**: 当てはまらない。FatFs は FAT の 1 セクタを窓に持ち、窓が動く時だけ書く (`ff.c put_fat`・`move_window`・`sync_window`)。
- **PowerMac**: 同じ `sys/fs/ext2` を使う (`sys/platform/powermac/root_boot.c`) ので同じ形で遅く、この直しがそのまま効く。機種ごとのコードは無い。

## 4 触るファイルと行数・常駐の増え

| ファイル | 直し | 行 (見込み) |
|---|---|---|
| `sys/fs/ext2/ext2_inode.c` | `Ext2FreeRun`・`ext2_free_run_add`・`_flush` (新設)、`ext2_free_block` の本体、`ext2_release_free`、`ext2_release_blocks_mode`、註 | +50 / −25 |
| `sys/fs/ext2/ext2_priv.h` | `ext2_free_block` の註に 1〜2 行。宣言は不変 | +2 |
| `docs/design/fs/ext2/ext2_inode.md` | 落とし穴「解放中の scratch」を書き直し、節「解放のまとめ書き」を新設 (検査の出所) | +12 |
| `tests/fs/ext2_free_run.py`・`tests/support/fixtures/ext2_free_run/free.c` (新設)、`tests/registry.toml` | §5 の検査 1 本・変異 2 本 | +165 |

常駐: `.text` が +200〜300 バイトの見込み (実装者が `size` で前後を報告)。`.data`・`.bss`・ヒープは 0、`Ext2Ctx` の大きさは不変。KAPI は v109 のまま。整数演算だけ。計測の処理は入れない。

## 5 触る既存の検査と固定、新しい検査

`touched_checks.py` の結果: 直接 = `pc98_loop_mount`・`install_replace`・`input_exec_command`・`gfx2_draw_abi`・`gfx2_ext2d_entry`・`gfx2_r1_retired`・`third_party_licenses`。週次専用 = `pc98_loop_mount_regress`・`hdprep_pc98`・`ppc_common_compile`。既存の固定 (どれも不変の見込み):
- **HD の要求の列 `hd-io.txt`** (120 行、"HD request sequence"、`tests/fs/pc98_loop_mount.py`): 追う区間 (`fixtures/loop_mount/mount.c`) は format → 新規作成 → 再 mount → 読みで、解放を呼ばない。変わったら像を作り直さず、止めて報告する。
- **ヒープが 1 KiB 未満でも `vfs_rm` が通る** (段 19、`fixtures/loop_mount/mount.c`): 解放で kmalloc しない事がこの設計の条件。
- **変異 `reserve_resident_bitmaps`・`truncate_before_workspace`** (`pc98_loop_mount`): `Ext2Ctx` の大きさと `ext2_write` の順に触らない。

今、大きいファイルの削除を見る登録検査は無い (ext2 の解放への変異 0 本)。新しい検査 **`ext2_free_run`** (新設、L2、ホスト、pc98 の構成。出所は `ext2_inode.md` の新しい節):
- 模型の円盤 24 MiB (3 グループ) を format し、bitmap 3 枚・SB・GD を写す。9 MiB のファイル (直接 + 単間接 + 二重間接、2 グループにまたがる) を作り、`vfs_rm` で消す。同じ照合を `O_TRUNC` の上書きと `vfs_rename` の置き換えでも行う (最後に残ったファイルも `vfs_rm` してから写しと比べる)。
- 配置の条件: 途中までビットをためた状態 (1〜255 個) でグループをまたぐ事を、fixture が作ったファイルのブロック番号で確かめてから消す。
- 失敗の名前: `FAIL("bitmap after rm")` 媒体の bitmap 3 枚が作る前の写しと違う / `FAIL("free count after rm")` `vfs_fs_info` の空きと媒体の SB・GD の空き数が作る前と違う / `FAIL("bitmap write count")` rm の間の bitmap への書きが 48 回を超える (正しい形で約 41 回) / `FAIL("bitmap read count")` 読みが 8 回を超える / `FAIL("bitmap batch size")` 書き 1 回で消えたビットが 256 個を超える。
- 1 ブロックのファイルの rm は bitmap の読み 1・書き 1 (`ext2_free_block` と同じ形)。変異 2 本: `free_run_drop_on_switch` (グループが変わる時の flush を外す → "bitmap after rm")、`free_run_flush_each` (add のたびに flush → "bitmap write count")。
- 二重解放と書きの失敗の検査は足さない。利用者の入口から起こすには故障の注入が要る (U71)。

## 6 段分けと受入

- **段 1** (半日〜1 日): §2 の実装、§5 の検査と変異、`ext2_inode.md`。完了条件 = `make all` と `make ARCH=ppc PLATFORM=powermac all`、`ext2_free_run` (`--mutate` 付き)・`pc98_loop_mount`・`install_replace`・`input_exec_command`、層の検査 4 本 (src_owner・build_sources・include_layers・link_layers)、§5 の直接の残り (gfx2_draw_abi・gfx2_ext2d_entry・gfx2_r1_retired・third_party_licenses) は CI に任せ、報告に書く。`size` の前後。**段 2** (半日、PM・pc98emu・ノート): 下の受入。

受入 (両機種で同じ手順、シェルから):
1. ext2 の HDD で `df` を控え、64 MiB のファイルを置く (`cp /host/...`)。
2. `time rm <ファイル>`。終了値 0、文言は出ない。`df` の空きが 1 の値に戻る。
3. 16 MiB のファイルに `cp` で上書き、`mv` で上書き。中身が新しい方で、`df` の差が合う。
4. 止めた後、像をホストの `e2fsck -fn` に掛けて誤り 0 (NP21/W と PowerMac のエミュレータ)。
5. 実機 Ra266: 64 MiB の `rm` を 1 回、`time` で (前は 59.8 秒)。目安は 5 秒以下 (推測)。物理操作は個別の承認。

## 7 決めた事 (PM、2026-12-24)

1. 途中で電源が落ちた時の漏れの増えは 256 KiB まで。`pending` が 256 個になったら書く。1 グループ分 (8 MiB) までためる形は、速さの差が小さいので採らない。
2. レビューの指摘 (Opus 6 件・sol 7 件) は全部この版に入れた。`_add` の中の早い return は、`_flush` が書きを止めるので外した。
