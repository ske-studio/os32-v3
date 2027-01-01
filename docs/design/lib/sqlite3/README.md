# lib/sqlite3/ — 設計
> 状態: **現行 (2026-10-31)** — 出所: MEMMAP_V3 (D1 で移した)
ソース: `lib/sqlite3/`

### os32_sqlite_vfs

| 段 | 内容 |
|---|---|
| 外部データ | **禁止**。`tick_count` は `ktime_ticks()` のアクセサに置き換える (`os32_sqlite_vfs.c` の 3 か所)。`mkmod.py` は外部データへの `R_386_32` を見つけたら**生成を拒否** |

| 段 | 内容 |
|---|---|
| エクスポート表 | カーネルが呼ぶ入口 (`sqlite3_open_v2` … `db_mem_used` が使う `sqlite3_memory_used`)。`kapi_db.c` / `ime_dict.c` は `os32_sqlite_vfs.h` のマクロ層で表を引く |

### VFS の約束 (`os32_sqlite_vfs.c`)

接続と FD の持ち主 (group・lease・隔離) は `docs/KAPI_SPEC.md` の「DB API」。ここはその下の VFS の口。

- 後から開く journal の持ち主は、VFS の `pAppData` が指す group から取る。その時に走っているアプリの番号は見ない。FEP の学習の journal をアプリの実行中に初めて開いても、常駐の側に入る。
- DB の本体を開けるのは、`VfsOps.sqlite` で能力を示した FS (ext2・ramfs) だけ。FAT・HostDrv・SerialFS などは、ファイルを作る前に `SQLITE_CANTOPEN`。
- 同じファイルへの 2 本目の接続は、持ち主と読み書きの別によらず断る。名前でなく (マウントの世代, inode) で比べ、隔離中の接続も数える。断る時は新しい FD だけを閉じる。`:memory:` は対象外。
- 失敗を成功にしない: truncate・sync・delete・access の失敗はそれぞれの `SQLITE_IOERR_*` で返す。delete は「無い」(`IOERR_DELETE_NOENT`) と I/O の失敗を分ける。ext2 で縮められるのは大きさ 0 だけで、ほかの大きさは中身を変えずに失敗する。
- `SQLITE_OPEN_CREATE` 無しの RW の要求は、FS が読み取り専用なら RO に落とし、実際の形を `pOutFlags` で返す。RO の接続の write・truncate は `SQLITE_READONLY`。
- 失効した FD (unlink・置き換え・umount の後) は読み書きも sync も失敗する。close だけは通る。
- 一時ファイルはメモリの上だけ (`SQLITE_TEMP_STORE` 3)。名前の無い open は `SQLITE_CANTOPEN`。WAL と ATTACH は組まない。lock の口は何もしない (シングルタスクで、1 ファイル 1 接続)。

### os32_sqlite_module

池 (DMA の池より上、無ければ KERNEL_SLACK)、CPL=0、supervisor。
**MEMSYS5 512KB**
engine stack 32KiB + NP 1頁
**モジュール init が池から取り** `SQLITE_CONFIG_HEAP` へ。stack 上端は `sqlite_engine_stack_top` 変数。

module body + MEMSYS5 512KiB + engine stack 32KiB + NP 1頁、ロード時はprefixを加算。

| 項目 | 決定 |
|---|---|
| MEMSYS5 の量 | **512KB、全機種同じ** (§4-2、§4-3)。モジュール init が池から取る (R7、owner=sqlite) |
