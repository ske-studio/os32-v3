# boot/ext2_mini.c — 設計
> 状態: **現行 (2026-11-18)** — 出所: TASK_HDD_INSTALL §1-v3 N8 の契約を今のソースと照らして要約
ソース: `boot/ext2_mini.c` (`ext2m_init`・`ext2m_lookup`・`ext2m_read_file`)・宣言 `boot/boot_defs.h` (`EXT2M_ERR_TOO_BIG`・`EXT2M_ERR_SHORT`)・呼び手 `boot/boot_main.c`

HDD ローダが ext2 の `/boot/vmkernel.lz4` と救済用の `/boot/rescue.img` を読むための最小の読み手。起動中の印があれば `boot_main` は直接救済の像を読み、通常の像の読込み・検査に失敗した時も一度試す。救済も失敗すれば止まる。

<a id="上限-ext2m_read_fileino-buf-max_size"></a>
## 読み先と上限

`ext2m_read_file(ino, &buf, &length)` は inode の `i_size` を `length` に返す。常に集積域へ読み、全量を読めたら `buf` に読み先を返す。[集積域の配置と寿命](../../02_memory.md)

像が `LAYOUT_MEM_BOOT_STAGING_SIZE` を超えれば読込み前に `EXT2M_ERR_TOO_BIG`。高位への各コピーの直前には A20 を確認し、無効なら `EXT2M_ERR_A20` で止まる。呼び手は理由を表示し、`boot_size_error` に長さと有効な上限を渡す。ブロックの穴で読み切れなければ `EXT2M_ERR_SHORT`。読込み後は [VK32 の検査](vk32_boot.md) に進む。

## 確かめ

`python3 -B -m tests.infra.ci run --check hdd_staging` は FD 生成時の予算と HDD の 1 MiB 境界、集積域への読込みと展開、失敗時の停止を照合する。
