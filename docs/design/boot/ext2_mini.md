# boot/ext2_mini.c — 設計
> 状態: **現行 (2026-11-18)** — 出所: TASK_HDD_INSTALL §1-v3 N8 の契約を今のソースと照らして要約
ソース: `boot/ext2_mini.c` (`ext2m_init`・`ext2m_lookup`・`ext2m_read_file`)・宣言 `boot/boot_defs.h` (`EXT2M_ERR_TOO_BIG`・`EXT2M_ERR_SHORT`)・呼び手 `boot/boot_main.c`

HDD ローダが ext2 の `/boot/vmkernel.lz4` を読むための最小の読み手。

<a id="上限-ext2m_read_fileino-buf-max_size"></a>
## 読み先と上限

`ext2m_read_file(ino, &buf, &length)` は inode の `i_size` を `length` に返す。低位窓に収まる像は呼び手の `buf` に読み、大像は BIOS の連続 RAM 量を確認して高位集積域に切り替える。全量を読めたら `buf` に読み先を返す。[集積域の配置と寿命](../../02_memory.md)

RAM 条件を満たさなければ `EXT2M_ERR_RAM`、像が `hdd_image_capacity(LAYOUT_MEM_BOOT_STAGING_SIZE)` を超えれば読込み前に `EXT2M_ERR_TOO_BIG`。高位への各コピーの直前には A20 を確認し、無効なら `EXT2M_ERR_A20` で止まる。呼び手は理由を表示し、`boot_size_error` に長さと有効な上限を渡す。ブロックの穴で読み切れなければ `EXT2M_ERR_SHORT`。読込み後は [VK32 の検査](vk32_boot.md) に進む。

## 確かめ

`python3 -B -m tests.infra.ci run --check hdd_staging` は 2HD の実測予算とリンク値、低位・高位の読込みと展開、失敗時の停止を照合する。

当時の記録。`make check-hdd-stage2-host` (`test_hdd_stage2.py` 旧版 f26dff44ab09、`ext2_mini_host.c` 旧版 0aa26a04855e) のケース `mini` では次を確認した。
1,000B と 508KiB ちょうどは読んで後ろに書かない、508KiB + 1 と 600KiB は `EXT2M_ERR_TOO_BIG` で読み先が変わらない。
