# userland/system/hsync.c — 配備の名札・木の一覧・世代の確認

> 状態: **現行 (2026-11-18)** — 出所: TASK_H4 の契約を今のソースと照らして要約
ソース: `userland/system/hsync.c` (`man_load`・`man_parse`・`man_parse_entry`・`man_path_ok`・`man_gate`・`man_note_copy`・`copy_body`)・`tools/hostdrv_deploy.py` (`write_manifest_file`・`manifest_path_ok`・`manifest_line`・`remove_manifest`・`sync_failed`・`do_sync`)、木の一覧は `userland/system/hsync_inventory.inc`・`tools/host_tree_manifest.py` (`TreeManifest`)・`tools/serialfs_host.py` (`HostFS`)

名札は「この配備元がどの版か」を書いた平文で、ホストの配備 (`make deploy`) が書き、ゲストの `hsync` が読む。
**同じか違うかを見る名札であって、新旧の順序を表さない。** 写すかどうかの判定は同じ置き場の `hsync_compare.md`。

## 形式

置き場は配備元の `.deploy/manifest.txt` (ゲストからは `/host/.deploy/manifest.txt`)。UTF-8、LF。

```
format=2
build=9742a6b-dirty
generated=2026-09-16T21:45:19Z
kapi=1208
kapi_version=63
count=198
---
bin/cat.bin 16428 3b7f2a10 1789520013
```

- `---` までは `key=value`。鍵は上の 6 つで、全部が要る。重複・知らない鍵は形式違いとして捨てる。
- ファイルの行は **パス / サイズ (10 進) / CRC-32 (ちょうど 8 桁の小文字 16 進) / mtime (Unix 秒)** で、区切りは空白 1 つ、欄はちょうど 4 つ。
  CRC は `lib/crc32_core.inc` と同じ CRC-32 (ホストでは `zlib.crc32`)。行は並べ替えて書く。
- パスは配備元の根からの相対。絶対パス・空の要素・`.`・`..`・`\`・空白・制御文字は書かない・読まない。
- `build` は組み済み成果物の ID (`build/out/build_id.c` の `os32_build_commit`、作業木が汚れていれば `-dirty`)。読めなければ `unknown`。
- `kapi=` / `kapi_version=` は配備物の KAPI データ欄の配置と版。これを使う門 (`man_kapi_gate`) は TASK_KAPI_DATA_FIELDS の側の規則。

## 書く側 (`tools/hostdrv_deploy.py`)

- **全件の配備が成功した後にだけ書く。** 1 件でも失敗したら既にある名札 (と書きかけの一時ファイル) を**消す** — 古い名札が残ると「配備済み」と誤読される。
- `--no-manifest` と `--tag` の部分配備は名札を書かず、古い名札は消す (新しいファイル + 古い名札で `--expect-build <古い ID>` が一致してしまうため)。
- 書き方は**一時ファイル (`manifest.txt.tmp`) + `os.replace`**。最終パスを書き込みで開かない。
- 書けないパス (空白・絶対・`..`・`\`) や重複する配備先があれば名札を書かない (配備の失敗)。
- 名札に載るのは、写したものと「同一でスキップした」もの (どちらも配備元に在る)。名札自身は載らない。
- 守れるのは名札そのものの完全性だけ。**ファイル群のコピーと名札の更新は原子的ではない** — 名札を書く前にホストが落ちると
  「ファイルは新しく名札は古い (無い)」になり、`--expect-build <新 ID>` が `build_mismatch` で断る (安全側)。`make deploy` を打ち直せば戻る。

## 読む側 (`hsync`)

- 同期を始める前に 1 回だけ読む (本文はコピー用バッファ `file_buf` を借りる、上限 `HS_MAN_TEXT_CAP`)。**無ければ今までどおり動く。**
- 読めたら表示の 1 行目に `DEPLOY build=… count=… generated=… kapi=…/v…` を出す。
- **全件を先に検査し、1 件でも壊れていたら名札ごと捨てる** (半端な表を残さない、`g_man_valid = 0`・`g_man_count = 0`)。
  捨てる条件: 形式版違い・`---` が無い・鍵の欠け / 重複 / 未知・`count` と行数の不一致 (多くても少なくても)・
  重複パス・不正なパス・`NAME_CAP` (64) 以上の長さのパス・サイズ / CRC / mtime の桁の不正 (u32 の桁あふれを丸めない、CRC の大文字を通さない)・
  `HS_MAN_MAX` (640、`hsync_manifest.h`) を超える件数 (切り詰めて使わない)・本文が上限を超える・読み取りの失敗。
  捨てたら `DEPLOY manifest invalid: <理由>` (理由は固定文字列)。
- 名札の open が HostDrv の不通 (`HOSTDOWN`・`TIMEOUT`・`STALE`) で失敗したら `DEPLOY reason=hostdown|timeout|stale` で断る。

## `--expect-build <ID>` の門 (`man_gate`)

一致は**文字列の完全一致** (大小を区別、前方一致もしない)。断るときは 1 件も書かずに非ゼロ終了。

| 名札の状態 | 全体同期 | 範囲を絞った同期 (`hsync usr` など) |
|---|---|---|
| 読めて一致 | 続ける | 続ける |
| 読めて**不一致** | 断る (`build_mismatch`) | **断る** |
| 壊れている | 断る (`manifest_invalid`) | 表示だけして続ける |
| 無い | 断る (`manifest_absent`) | 表示だけして続ける |

「確かめた結果おかしい」(不一致) と「確かめられない」(壊れている・無い) は別。前者は絞り込みでも断る。
後者は、名札がルートの世代を表すもので絞った範囲の正しさを保証しないので、壊れている場合と無い場合を同じに扱う。
`--expect-build` が無ければ表示だけで同期を続ける (意図した巻き戻しもある)。

## 同期中の扱い

- **名札を信じて内容比較を省かない。** 同一判定は `hsync_compare.md` のまま。永続の CRC キャッシュも作らない。
- 名札があるとき、コピー元の実読 CRC・バイト数を先に名札の CRC・サイズと照合する。違えば `manifest path=<相対パス> expected_crc=<8桁小文字16進> expected_size=<サイズ> actual_crc=<8桁小文字16進> actual_bytes=<実読長>` を表示し、`manifest_crc_mismatch` でその 1 件を FAIL とする。一致した場合に inventory があれば続けて照合する。
- `manifest_extra=N` を集計の後に出す: 写した (dry-run では写す予定の) ファイルのうち名札に無いもの。数えるだけで拒否はしない。
  -v なら 1 件ずつ `EXTRA <path> reason=not_in_manifest`。名札が無効なら行ごと出さない。
- 名札自身 (`.deploy/manifest.txt`) も同期の列挙に現れて写る (除外しない) が、`manifest_extra` には数えない (名札は自分の CRC を載せられない)。
- `manifest_missing` (名札にあるのに配備元に無い) は数えない。名札を正とする走査が別に要る。
- 名札のパスは根からの相対なので、`--root` のときも根を除いて照合する。

## 木の一覧 (inventory)

名札とは別の物。SerialFS (シリアル・LAN・link) の `/host` では、ホストが木全体の一覧 (パス・大きさ・日時・CRC) を 1 回だけ作り、`hsync` がそれを読む。
ファイルごとの STAT・ディレクトリごとの LIST・比較のための本体の読みが要らなくなる。SFS の op・KAPI・カーネルに専用の口は無く、仮想ファイルの STAT と READ だけで通す。

### 仮想ファイル

`<開始点>/.os32-manifest/` の下に 3 つ。ホストのディスクには書かず、LIST にも一覧にも出さない。同じ名前の実体があれば実体が優先し、一覧は使えない。

| パス | 大きさ | 読んだ時 |
|---|---|---|
| `new` | 32 | 前のジョブを捨てて新しいジョブを作り、記述子を返す。先頭 (offset 0) からだけ読める。ジョブが替わる時点は下の「開いた時と読んだ時」 |
| `status/<token>` | 32 | 一覧作りを進めて記述子を返す |
| `data/<token>` | 記述子の bytes | 完成した一覧。READY の前は STAT も READ も `ERR_IO` |

- 開いた時と読んだ時: シリアルでは `new` を READ した時にジョブが替わる。LAN などの一括転送では、ホスト (`tools/host_bulk_io.py`) が開く処理の中で記述子まで読むので、**`new` を開いただけで前のジョブが捨てられ、前の token は `NOTFOUND` になる**。`status` も開いた時に一覧作りが進む。`new` を開くのは `hsync` だけで、開けば必ず読む ([LAN_STREAM](../../../decisions/network/LAN_STREAM_DESIGN.md) §4)。
- token は 16 バイト (起動ごとの乱数 8 + 通し番号 8)。パスには先頭のバイトから順に 2 桁の小文字の 16 進で書く (32 文字)。
- ジョブは `HostFS` ごとに 1 つ。次の `new`、最後に触ってから 120 秒、`HostFS.close` のどれかで捨てる。捨てた token は `NOTFOUND`。
- `new`・`status` の読み 1 回で進めるのは 500 ms が目安。64 KiB 以下の読みの前後でだけ時計を見るので、遅い読み 1 回の分は超え得る。
- 結果 (作成中・完成・失敗と誤り番号) は**記述子の欄で返す**。SFS の応答の status では返さない (ゲストの SerialFS が `ERR_FULL` を `ERR_IO` に変えるため)。

### 線の形

整数は全部リトルエンディアン。両 CPU とも 1 バイトずつ復号し、構造体に重ねない。

```text
記述子 32 バイト
  0 magic "HMD1"   4 version:u16=1   6 state:u16 (0 作成中, 1 完成, 2 失敗)
  8 token[16]     24 bytes:u32      28 error:i32 (失敗の時だけ負、ほかは 0)
一覧の頭 24 バイト
  0 magic "HMT1"   4 version:u16=1   6 header_bytes:u16=24   8 total_bytes:u32
 12 entry_count:u32   16 records_crc32:u32   20 skipped_names:u32
行 16 + path_len バイト
  0 kind:u8 (1 ファイル, 2 ディレクトリ, 3 その他)   1 flags:u8=0   2 path_len:u16
  4 size:u32   8 mtime:u32   12 crc32:u32   16 path[path_len]
```

- パスは開始点からの相対で、文字コードを変えない生のバイト。開始点自身は載せず、空のディレクトリは載せる。親が先、同じディレクトリの中は名前のバイト順、深さ優先。
- ファイルの大きさは 0x7FFFFFFF まで。ファイル以外は size も crc32 も 0。mtime は `HostFS.wire_mtime` の値 (秒、u32 に入らなければ 0 = 不明)。
- 255 バイトを超える名前と `\` を含む名前は飛ばし、`skipped_names` に数える。
- 上限は一覧 1 MiB・8192 行。超えたら `ERR_FULL` の失敗にし、切り詰めた一覧は返さない。
- ホストは各ファイルを読む前後とディレクトリを列挙する前後で実体の情報を比べ、変わっていれば `ERR_STALE` の失敗にする。木全体を一瞬で写し取る保証は無い。CRC を次の回へ持ち越す控えは持たない。

### ゲストの使い方 (`hsi_acquire`・`inventory_prepare`)

- 名札の門と KAPI の門を通った後、宛先を変える前に取る。開始点が通常ファイルの時は取らない。60 秒の期限は一覧の完成を待つ間 (`new` と `status`) だけに掛かり、完成した後の `data` の STAT と転送には掛からない。
- 使う前に、長さ・版・CRC・行の並び・親の有無を全部確かめる。
- 取れない時の扱いは 2 つ。

| 取れない理由 | 扱い |
|---|---|
| 最初の `new` が `NOTFOUND`・`NOTDIR`・`NOSYS`・`NAMETOOLONG`・`INVAL`、記述子の頭が `HMD1` でない、`ERR_FULL`、完成した記述子の bytes が 1 MiB を超える、一覧の場所を確保できない、`hsync` のパス長・深さ・名前長・1 ディレクトリの件数の上限を超える | 一覧なしの経路 (`compare=legacy`) へ戻って続ける |
| それ以外 (時間切れ・`STALE`・途中で切れた・壊れた記述子や一覧・途中で token が消えた) | 何も書かずに `io_error` で終わる |

- 取れたら `inventory_entries=<行数> skipped_names=<件数>` を出し、列挙とコピー元の STAT を一覧で置き換える。判定は同じ置き場の `hsync_compare.md`。
- コピーする時は、読んだ本体の長さと CRC を一覧の行とも照合する。違えば `source_changed` で、公開しない。
- 実機の速さ: Ra266 の LAN (82557) で、変わった物が無い 264 件の `hsync -n` が 11.8・11.9 秒 (2026-11-30、main dff3ea4、`compare=crc`)。全部の日時が違う木と、数本だけ中身が違う木では計測していない。
- 集計の後の `compare=crc|legacy local_crc_files=… local_crc_bytes=… local_crc_ms=…` で、どちらの経路だったかと手元の CRC の量が分かる。

## 検査した配備元の公開

`make all` の後、空の作業根に対する `make deploy` または `make deploy-u3` が
hostdrv_deploy.py で書いた全量目録と、その呼出しの deploy-set.json を使う。
CI 成果物では同じ run・attempt の hostdrv/ と JSON を使う。作業根への書込みを終えてから実行する。

```sh
python3 tools/prepare_hostdrv_tree.py --root "$stage" --deploy-set "$deploy_set" --publish "$generation"
```

Linux/WSL 上で deploy_source_check.py が必須パス・サイズ・SHA-256 と目録全行の
サイズ・CRC を照合し、成功時だけ同一 FS の未使用パスへ rename する。失敗時は
作業根を保持する。公開名には同じ build ID の再ビルドも区別できる名前を付ける。
公開後の木には書き込まず、配信側が使う実パスを世代ごとに選ぶ。
