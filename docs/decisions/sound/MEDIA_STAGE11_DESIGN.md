# mplay の段 11・14・15 の細部 (動画の入れ物の読み手: .mp4・.mov / .mkv / .ts・.avi)

> 状態: **現行 (2027-01-01)** — 設計を確定した。11a・11b (.mp4・.mov)・14 (.mkv)・15a (.ts)・15b (.avi) は実装済み。受入 (§6) は途中。[MEDIA_DESIGN](MEDIA_DESIGN.md) (以下 MD) の段 11・14・15 の細部で、違う所はこちらが正。[段 8 の細部](MEDIA_STAGE8_DESIGN.md) (S8)・[段 10 の細部](MEDIA_STAGE10_DESIGN.md) (S10) の続き。段の状態は票 TASK_MEDIA が持つ。基点は段 10 まで入った版。
> 略号: ML = userland/lib/media、TP = lib/media/<名>。印: 【確】= コードを読んで確かめた (nestegg 767aab2 と minimp4 8396b5b は独立レビューが読んだ)、【見】= 見積もり、【未】= §8。OS32 のソースはパスと関数の名前で指す。
> 前提: 前景 1 本・協調切替、攻撃者なし、装置の故障の手当てなし (途中で切れたファイルは普通に起きる物として受ける)、前の版との互換なし、整数演算だけ、大量のデータを 1 バイトずつ読み書きしない (U204)。公開の口 (sdk/include/os32/os32_media.h)・KAPI・SDK・`MReader` の 5 つの口の形・`media_step` の順・読みの塊 32 KiB は変えない。中身のコーデックは足さない (今解ける音と絵が、別の入れ物に入っていても流れるようにするだけ)。GPL・LGPL の実装と SimpleMPEG は開かない。

## 1. 元の設計 (MEDIA_DESIGN) から変える所
| # | MD の決め | 実物【確】 | この設計 |
|---|---|---|---|
| 1 | §2: MP4・MOV は minimp4 の読む側を数行直して使う | 下の「minimp4 を使わない理由」 | **表は自前で読む** (ML/mr_mp4.c)。TP/minimp4 は取り込まない。MD §2 の表の行・§10 の「標本ごとに 12 B」・§11 の一覧から外す |
| 2 | §2: nestegg の識別の表に数行足す | 知らない識別では CodecPrivate も取れず、PCM の浮動小数点も同じ番号で返る | nestegg に口を 3 つ足し (識別の文字列・CodecPrivate・符号化の有無)、見分けは ML/mr_mkv.c の表 (§4-2) |
| 3 | §3-2: 読む位置は MP4・MKV・AVI とも流れごと | MKV・AVI は普通のソフトが時刻の順に交互に書く | **流れごとの位置と標本の表は MP4 だけ**。MKV・AVI・TS は PS と同じ「位置 1 つで順に読む」 |
| 4 | §3-2: 絵の境目は「MP4 などは印 = 1 枚」 | ML/unit.c `media_unit` の `cut` = 0 は置き場の全部を 1 単位で返す (音用)。`picture` は印の時刻が無くても絵の頭の番号と `period` から表示順の時刻を作る | **MPEG-1・2 の絵は 4 つの読み手とも `cut` = 1**。「印 = 1 枚」の枝は H.264 が要る段 13 で足す |
| 5 | §2 の表: MKV の音に Vorbis・FLAC | `md_vorbis`・`md_flac` はファイルを丸ごと引く作りで、packet を渡す口が無い | MKV の中の Vorbis・FLAC は名前を出して断る |
| 6 | §2: 片方だけ解ける時は解ける方を流す (今あるのは絵を外す側だけ) | ML/media.c `prepare` は音の行が無いと全体を NOSYS にし、`a_why` は AAC でも `MW_UNKNOWN`、`MC_OTHER` を音に数える。mplay の `unsupported` は名前が "MPEG-2" 固定 | 段 11a で直す (§3-4)。音だけ解けない時は絵だけ流す。知らない形式は `st[]` に入れない |
| 7 | §6: 旗なしの文は段 12 | mplay にまだ無い | **段 11a で入れる** (§3-4) |
| 8 | §2 の表: AVI・MOV の ADPCM、BE の PCM | `md_adpcm` は `m->rs` を `Wav` と読む。`md_pcm` の `be` = 1 は DVD の LPCM の詰め方で、素の BE と同じなのは 16 bit だけ | ADPCM は WAV だけ。BE の PCM は 16 bit だけ |
| 9 | §10: 2 時間の MP4 の索引 約 6.3 MiB | 時刻は、絵 = 絵の頭、音 = 出した標本の数で足りる | 約 4〜6 MiB (§3-3)。MKV は Cues で約 3 MB |
| 10 | §12: 行数 190・170・540、順は 11 → 14 → 15 | — | 約 495・235・520【見】。順は **11a → 14 → 15a → 11b → 15b** (§6) |
- **minimp4 を使わない理由 (U198 の記録)**。探して選んだ既製品は minimp4 8396b5b (CC0)。取り込む前に読んだ結果、合わなかった。ほかの 2 つも読んだ: ireader media-server の libmov (daffc4a、MIT) は 1 標本に約 48 B の表を持ち (2 時間で約 25 MB) 1 バイトずつ callback を呼ぶ。Parrot libmp4 (f3d0953、BSD) は 4 バイトごとに `read` を呼び、大きさが一定でも表を取り、専用の部品 (ulog・futils) が要る。minimp4 の合わない所:
  1. elst・mvex・stts の並び・`mp4a` 以外の音の 4 文字を持たず、音の stsd の版 1・2 では esds に届かない。どのみち箱を自前でたどる事になる。
  2. 大きさが一定の標本でも標本ごとに 4 B を取り (48 kHz の PCM の .mov は 10 分で約 115 MB)、4 GB 超の位置を受ける旗に定義が無く、callback は 4 バイトごとで 6 MiB の moov に約 150 万回 (U204 に合わない)。途中で切れた moov を壊れた表のまま成功で返す。
  3. avcC を詰め直した形で返すので `extra` に使えない。残る値打ちは stsz・stsc・stco・stss を読む輪と esds の約 60 行ぶんで、自前の表読みは約 115 行。箱の並びを見る手本にとどめ、コードは写さない。
- **段 11 だけで役に立つ場面**: 旗なしでは、よくある MP4 (H.264 + AAC) は理由の 1 行で終わり、何も出ない。旗つき (段 12・13) でも H.264 は Baseline の小さい絵だけ。段 11 だけで流れるのは、DVD の中身を .mp4・.mov に入れ直した物 (MPEG-2 + AC-3)、自分で MPEG-1・2 + MP3 に変換した物、PCM の音の .mov、H.264 + MP3・AC-3 の音だけ。段 11 の主な値打ちは段 12・13 の土台。旗なしで実際に役に立つのは段 14 (DVD を入れ直した MPEG-2 + AC-3 の .mkv) と段 15 の TS (SD の放送の録画。地上デジタルの TS は暗号か 1080i + AAC で対象外)。AVI は中身の大半が DivX 系 (対象外) で、音だけ鳴る場面が主になる。

## 2. データの流れ (U194。720×480・6 Mbps = 750 KB/秒、絵 30 枚/秒・音 31 枠/秒での量【見】)
| 通す所 | 1 回の量 | 単位と回数 | 写し | 置き場 |
|---|---|---|---|---|
| MP4: moov の表 (開く時) | 表 1 つを丸ごと (2 時間で 1 つ 最大 約 2 MB) | 選んだ流れ 2 本の表だけ。表ごとに `malloc` → `mio_copy` 1 回 → 32 bit ずつ並べ替え (PowerMac は並べ替えなし)。箱の頭は `mio_at` で 8〜16 バイトずつ | 0 | 表 9 本以下 (§3-3) |
| MP4: ファイル → 置き場 (`mp4_fill`) | **窓 32 KiB = `sys_read` 1 回**。窓の中で始まる両方の流れの標本を全部 | 23 回/秒。続いた標本は 1 回の `mio_copy` と印 1 つ。32 KiB を超える標本の残りは置き場へ直に (32 KiB ずつ、間に `sndl_pump`) | 1 / 0 | 置き場 (大きさは MD §1b) |
| MKV: ファイル → nestegg → 置き場 | packet 1 つ (絵 1 枚 約 25 KB、音 1〜8 枠) | nestegg が packet ごとに小さい確保 2 つ + 枠ごとに 2 つをして callback で読む (`mkv_read` = 塊から `memcpy`) → 置き場へ `memcpy`。61 packet/秒、`sys_read` は 23 回/秒。選ばない流れの packet も読んで確保する | 2 (1.5 MB/秒) | nestegg の packet (読むたびに返す) |
| AVI: ファイル → 置き場 | chunk 1 つ (頭 8 バイトは塊の上で読む) | `mx_push` 1 回。`sys_read` 23 回/秒 | 1 / 0 | 置き場 |
| TS: ファイル → 置き場 | **塊 32 KiB = 束 174 個**をまとめて | 選んだ流れの中身 (束ごとに 184 B 以下) を続けて置き場へ `memcpy`。`mq_room` と印は PES の頭ごと・塊の頭ごとに 1 回。4,000 束/秒 = 23 塊/秒 | 1 | 置き場 |
| 送り: MP4 / AVI | 0 (表の 2 分探索) / 最初の 1 回に idx1 の全部 (2 時間で約 6.9 MB = 塊 211 回、内蔵 HDD で約 2.7 秒。`mio_at` が音を補う) | AVI は塊の上で 16 B の項目を見て、鍵だけ表へ | 0 | AVI: 鍵の表 12 B × 鍵の数 |
| 送り: MKV | Cues の全部 (最初の cluster より前にあれば開く時、後ろなら最初の送りで) → 着いた cluster の頭から鍵の packet まで | nestegg の中。1 点ごとに小さい確保 8 つ・約 200 B | — | 2 時間・0.5 秒ごとで約 3 MB |
| 送り: TS | S10 §2 の PS と同じ (時刻取り 256 KiB × 最大 3 回、鍵探し 4 MiB まで) | — | — | — |
| 装置 | 32 KiB 1 回 | 交互のファイル (23 回/秒) | 音と絵が離れた MP4 (音の側への往復 約 0.75 回/秒) |
|---|---|---|---|
| 内蔵 HDD (Ra266) | 約 11〜12.5 ms (MD §1b、S8 §6) | 読みが時間の約 27 % (PS と同じ) | 往復 1 回 約 25 ms【未】→ +2 % |
| USB 2.0 / USB 1.1 | 約 3 ms / 約 36 ms | 約 7 % / 6 Mbps は間に合わず絵を飛ばす (PS と同じ) | 頭の移動が無いので同じ |
| CD | 【未】(頭の移動 0.1〜0.3 秒は一般の値) | 順に読むので足りる見込み | 往復のたびに 0.2〜0.6 秒 → 等速にならない見込み。手当てはしない |
| /host | 【未】 | — | — |

## 3. 共通の部分
### 3-1 4 つをまとめる部品は作らない
読み手の形は 2 種類: **表から引く MP4** (流れごとの位置) と、**順に読む MKV・AVI・TS** (位置 1 つ)。共通にするのは下の小さい関数だけ (新しい ML/mx.c)。TS は PS と PES の頭・送りを分け合う (§4-4)。
| 関数 (宣言は ML/media_int.h) | 仕事 |
|---|---|
| `int mx_push(Media *m, int i, u64 off, u32 n, s64 pts, u32 flags)` | `mq_room` → `mio_copy` → `mq_put`。1 = 積んだ、0 = 入らない (何も変えない)、2 = `off + n` がファイルの外 (切れた = 終わり)、負 = 読みの誤り |
| `int mx_audio_head(Media *m, MStream *s, const u8 *p, u32 n, u32 codec)` | `MC_MPA`・`MC_AC3` の最初の枠から Hz・ch・名前を入れる。ML/mr_ps.c `identify` の音の 2 枝を移した物 (PS もこれを呼ぶ)。E-AC-3 と枠が無い時は 0 |
| `int mx_known(u32 codec)` | `media_decoders[]` に行があるか |
| `void mx_other(Media *m, int video, u32 codec, u32 why, const char *name)` | その種類の `info` がまだ空の時だけ `v_codec`・`v_why`・`v_name` (音は `a_*`) を書く。`st[]` には入れない |
| `void mx_audio_at(Media *m, s64 t)` | 音の頭合わせ: `m->next_pts = t`、`m->samples = (t − st[ai].start) × ao.fmt.rate ÷ 1,000,000` |
| `static inline s64 mx_us(u64 v, u32 scale)` | v × 1,000,000 ÷ scale (64 bit) |
| `void mq_finish(MQueue *q)` (ML/mq.c) | ML/media.c の `finish_queue` を移して公開 (尻に 0 を 8 バイト、`eof` = 1)。MP4 が流れ 1 本だけを終わりにする時に呼ぶ |
### 3-2 どの読み手も守る約束
- **流れの選び方**: `st[]` に入れるのは絵 1 本 (最初の絵の流れ) と音 1 本。音は並びの順で最初の `mx_known` な物、無ければ最初の物 (旗なしの AAC・H.264 は「入っていない」になる。H.264 が映るのは設定 (`extra`・`nal_len`) つきの MP4・MOV・MKV だけで、TS・AVI は対応する音だけ。知らない物は `mx_other`)。名前は選んだ流れの分だけ書く。TS は最初の番組の流れから、PTS と要る頭が先にそろった物を種類ごとに 1 本選ぶ。
- **形式は中身で決める**: MPEG-1・2 の絵は、入れ物の 4 文字や番号でなく、最初の絵の標本の頭が列の頭 (00 00 01 B3) である事で受け、`mpv_header` が種類・大きさ・`period`・`cut` = 1 を入れる。MP3・AC-3 の Hz・ch は最初の枠から (`mx_audio_head`)。入れ物の欄は復号器を選ぶ所までに使う。
- **絵の時刻**: 印に時刻を付けるのは、MKV (block の時刻)、TS (PES の PTS)、MP4 の H.264 (elst の空き + stts の累積)。MP4 の MPEG-1・2 と AVI の印は `MP_NOPTS` で、開く時に `st[vi].disp` = 絵の流れの始まりの時刻を入れ、`picture` が表示順を作る。**ctts・DTS は読まない** (MPEG-1・2 は絵の頭で足り、H.264 は Baseline だけ = B の絵が無い)。
- **音の頭合わせ**: 読み手は `sync` (s64、無ければ `MP_NOPTS`) を 1 つ持つ。送った時 (MKV は開く時も) に入れ、その後に積む最初の音で `mx_audio_at` を呼んで消す (`media_seek` が読み手の `seek` の後に `next_pts` を書くので、次の `fill` まで遅らせる)。順に読む読み手は `sync` より前の時刻の音を積まずに捨てる (S10 の `drop` と同じ働き)。
- **送り** (`seek(m, us, back, &got)` は S10 の形のまま): `us` = 0 は頭。鍵の表がある読み手は、前へ = 時刻が `us` 以上の最初の鍵。無ければ now より後の最後の鍵、それも無ければ終わりへ着く (S10 の PS と同じ返し方、got = us)。後ろへ = `us` 以下の最後の鍵、無ければ頭。got = 鍵の時刻、絵の `shift` は 0 のまま。表が無い時は NOSYS で何も変えない。
- **途中で切れたファイル**: 順に読む 3 つは、大きさの欄がファイルの残りを超えたら残りまで、半端な頭は終わり (2)。MP4 は `mx_push` の 2 でその流れを終わりにする。長さが分からなければ `dur_ms` = 0 (`--:--`)。
### 3-3 索引のメモリと上限 (2 時間 = 絵 216,000 枚・音 225,000〜300,000 枠【見】)
| 読み手 | 持つ物 | 2 時間での量 | 上限 |
|---|---|---|---|
| MP4 | 選んだ流れごとに: 標本の大きさ (4 B/標本。大きさが一定なら数だけで表なし)・標本と塊の対応 (12 B/項目)・塊の位置 (stco は 4 B のまま、co64 は 8 B)・stts の並び (8 B/項目)・stss (4 B/鍵) | 大きさ 約 2.1 MB + 塊の位置 1.7〜3.5 MB + 鍵 72 KB = 約 4〜6 MiB。確保は計 9 本以下 | moov が 16 MiB (`MX_MOOV_MAX`、目安の定数。約 5 時間) を超えたら NOSPC (「メモリが足りないため、再生できません」) |
| MKV | nestegg の中の Cues | 約 3 MB (小さい確保の集まり) | nestegg 任せ |
| AVI | 鍵の表 {絵の番号・位置・そこまでの音の量} 12 B/鍵。最初の送りで作る | 約 173 KB | 2 倍ずつ取り直す。取れなければ送りだけ NOSYS |
| TS | 無し | 0 | — |
- 再生中に要る分だけ読む仕組みは作らない (MD §10 の決め)。
### 3-4 解けない流れの扱い (段 11a。4 つの入れ物で同じ)
- ML/media.c `prepare`: 音の行が無い・`open` が NOSYS の時は `info.a_*` を書いて次の流れへ進む。`m->adec`・`m->ad` は開けた時だけ入れる。`a_why` は `MC_AAC` で行が無い時 `MW_NOTBUILT`。最後の「`ai` も `vi` も無ければ NOSYS」は今のまま。
- mplay (userland/cmds/mplay): 文言を 1 つ足す = MD §6 の `%s は、この版には入っていません (MEDIA_PATENT=1 で組むと再生できます)`。理由が `MW_NOTBUILT` の流れはこの文 (絵と音の両方なら「H.264 と AAC は」の 1 行)、ほかの理由は今の `この形式は再生できません: %1$s (%2$s)`。`unsupported` に名前の引数を足し、**名前は理由が 0 でない流れの物だけ** (両方なら「絵の名前 + 音の名前」)。音の断りを出すのは `MEDIA_NOAUDIO` でない時だけ、絵の断りは `MEDIA_NOVIDEO` でない時だけ。音に理由があり絵が流れる時は 1 行出して絵だけ流す (音の装置は開かない)。`-i` は `v_w` = 0 の絵を名前だけで出す。
| 開いた物 (旗なしの配布物) | 出る文 | 起きる事 | 終了値 |
|---|---|---|---|
| H.264 + AAC (よくある MP4) | `H.264 と AAC は、この版には入っていません (…)` | 何も出ない。次の FILE へ | 1 |
| H.264 + MP3・AC-3・PCM | `H.264 は、この版には入っていません (…)` | 音だけ鳴る (画面は替えない、1 行の表示) | 0 |
| MPEG-1・2 + AAC | `AAC は、この版には入っていません (…)` (全画面の間は終わってから出る) | 絵だけ流れる (時計は `sys_time_now`)。`-a` では何も出ず 1 | 0 |
| MPEG-1・2 + MP3・AC-3・PCM | 無し | 音と絵 | 0 |
| HEVC・VP9・MPEG-4 など + AAC | `この形式は再生できません: a.mp4 (hvc1)` と AAC の文の 2 行 | 何も出ない | 1 |
| AAC だけ / H.264 だけ | 上の「入っていません」の文 | 何も出ない | 1 |
- 旗つき (段 12・13) では表に行が入るので、AAC は同じ道で鳴る (.ts は [段 12 の細部](MEDIA_STAGE12_DESIGN.md) §4-5、AVI は §4-4 の条件)。H.264 が映るのは avcC を持つ MP4・MOV と MKV だけで、TS・AVI は対応する音だけ流す。Main・High と大きすぎる物は MD §6 の文。
### 3-5 見分け方 (`probe` は先頭 4 KiB の中身だけ。拡張子は見ない)
| 読み手 | 条件 | 点 |
|---|---|---|
| `mr_mp4` | 4〜7 バイト目が `ftyp` = 90。`moov`・`mdat`・`wide`・`free`・`skip`・`pnot` で頭の BE32 が 1 か 8 以上 = 80 (ftyp の無い古い .mov) | 90 / 80 |
| `mr_mkv` | 頭の BE32 = 0x1A45DFA3 (DocType は nestegg が見る) | 90 |
| `mr_avi` | `RIFF` と 8〜11 バイト目 `AVI ` | 90 |
| `mr_ts` | 束の長さ P = 188・192・204 のどれかで、ずれ 0〜P−1 のどこかから 0x47 が P おきに 5 個続く (頭が束の途中で切れた録画も受ける) | 75 (PS 85 より下、MP3 の枠 60 より上) |

## 4. 読み手ごと
### 4-1 MP4・MOV (`mr_mp4`、自作。11a = 開く・流す、11b = 送り・elst)
- **開く**: `mp4_box` が箱の頭を `mio_at` でたどる (大きさ 1 = 64 bit、0 = ファイルの尻まで)。moov が無い・表がファイルの外・cmov = `開けません`。mvex がある = `mx_other` で `fMP4` と書き NOSYS。trak ごとに `mp4_track` が hdlr・mdhd の刻み・stsd を読み、選んだ 2 本だけ `mp4_table` が表を丸ごと読む (§2)。長さ = mvhd。
- **形式**: 絵 = §3-2 (`avc1`・`avc3` は `MC_H264`、`extra` = avcC の箱の中身そのまま。ほかは最初の空でない標本が列の頭なら MPEG-1・2、違えば 4 文字を名前に `mx_other`)。音 = `mp4a` + esds の種類番号 0x6B・0x69 → MP3・MP2、0x40・0x66〜0x68 → `MC_AAC` (`extra` = 設定)、0xA5 と `ac-3` → AC-3、`.mp3`・`.mp2`・`ms\0U` → MPEG 音声、`sowt` の 16 bit → PCM (LE)、`twos` の 16 bit → PCM (`be` = 1)、`raw ` の 8 bit → PCM。ほか (`ec-3`・`alac`・`lpcm`・`in24`・`ima4`・`ulaw`・`Opus`・encv・enca など) は 4 文字を名前に断る。stsd の版 1・2 は欄の分だけ頭を飛ばして esds を探す。
- **PCM**: 1 フレームのバイト数は stsd の ch × bit ÷ 8 から出し、stsz は数だけ使う (古い QuickTime は大きさ 1・数 = フレーム数と書く事がある)。標本でなくバイトの範囲で進め、窓に入る分をフレームの倍数で 1 回に積む。
- **位置**: 流れごとに `Mp4Cur` {塊の番号・塊の中の残り・次の標本の番号とファイル位置・対応の並びの番号}。`mp4_step` が 1 標本ずつ O(1) で進める。
- **`mp4_fill(m, want)`**: 1) `o` = want の次の標本の位置。ほかの使っている流れが 512 KiB 以内で手前にいれば、`o` をそこへ下げる (置き場が `MEDIA_QMAX` に届いた流れは除く。除かないと、満杯の流れを置いていった後に何も積めずに回る)。下げないと、絵が先で細かく交互の .mp4 で絵が置いていかれ、ファイルを 2 度読む。`mio_at(f, o, 1)` で窓 [塊の頭, 塊の尻) を得る。2) 使っている流れ (`used`) のうち、次の標本が窓の中で**始まる**物を、位置の小さい順に積む (同じ流れで位置が続く標本は 1 回の `mx_push` と印 1 つ。窓の尻をまたぐ標本は `mio_copy` が残りを直に読み、そこで窓は終わり)。3) 入らない時は PS と同じ: `m->full` = 入らなかった流れ、そこまでに積んだかどうかを返す (ML/media.c の `fill` が置き場を伸ばす)。相手の流れの置き場が `MEDIA_QMAX` に届いている時だけ、相手を置いていき (位置を進めない) want を続ける。4) want の標本が尽きた・ファイルの外 → `mq_finish`。ほかの流れが残っていれば 1、全部尽きたら 2。
  - 窓の中の両方の流れを積むので、1 塊 1 標本で交互のファイルでも 1 回読みになり、離れたファイルでは自然に流れごとの読みになる。
- **始まりの時刻**: elst の頭が空き (media_time = −1) の時、その長さを絵は `disp` (H.264 は印の時刻) に、音は `sync` に入れる。**編集の並びは見ず、中身を頭から尻まで流す**。頭へ送った後は音の空きは入れ直すが、MPEG-1・2 の絵の空きは消える (知っている制限)。
- **送り** (11b。11a の `mp4_seek` は「0 は頭、ほかは NOSYS」): 絵の鍵 = stss と stps (.mov の部分同期 = 開いた GOP の I) を合わせた標本番号 (どちらも無い・0 件なら全部)。時刻は `mp4_time` が stts の並びから出し、§3-2 の決めで 2 分探索 → `mp4_goto` が `Mp4Cur` をその標本へ (対応の並びをたどり、塊の中だけ大きさを足す)。got = その標本の時刻 (復号の順の時刻なので表示より 1〜2 枚早い事がある)。先に鍵が無い → は、今より後の最後の鍵へ、それも無ければ終わり。編集で切った物は中身が長いので、`dur_ms` は終わりの判定に使わない。音 = 時刻が got 以上の最初の標本へ置き、その時刻を `sync` に。絵が無ければ音の標本が鍵。
### 4-2 MKV (`mr_mkv`、nestegg 767aab2・ISC を直して使う)
- **nestegg に足す物 (約 35 行、README.OS32 に書く)**: ① 流れの CodecID の文字列を返す口 ② 知らない識別でも CodecPrivate を返す口 ③ 圧縮・頭の取り除き (ContentEncoding) が付いているかを返す口 ④ `nestegg_track_seek` が失敗した枝で読む位置を元へ戻す (今は io が壊れた印になり、次の packet が読めなくなる) ⑤ `nestegg_rewind` (開いた直後の位置へ戻す。読んだ Cues は残る)。識別の表には足さない。
- **見分け (mr_mkv.c の表、文字列で)**: `V_MPEG1`・`V_MPEG2` → 絵 (種類は CodecPrivate か最初の block の列の頭で)、`A_MPEG/L3`・`A_MPEG/L2` → MP3・MP2、`A_AC3` → AC-3、`A_PCM/INT/LIT` (8・16・24 bit)・`A_PCM/INT/BIG` (16 bit) → PCM、`V_MPEG4/ISO/AVC` → `MC_H264`、`A_AAC…` → `MC_AAC`。ほか (`A_VORBIS`・`A_FLAC`・`A_OPUS`・`A_DTS`・`A_EAC3`・`A_PCM/FLOAT…`・`V_MPEGH/ISO/HEVC` = `HEVC` など) は、前置きの 2 文字を外した 11 文字までを名前に断る。③ が付いた流れは `MKV-packed` の名前で断る (削られた頭を付け直す道は作らない)。
- **`mkv_fill`**: 位置 1 つ。`nestegg_read_packet` で 1 つ読み、選んだ流れなら中の枠を全部置き場へ写す。入らない packet は読み手が 1 つ持ったまま `m->full` を書いて返す (次の回に同じ物から)。選ばない流れ・`sync` より前の音は捨てる。packet が 0 (終わり・切れた) なら 2。`mkv_read` は塊の尻で短く返す (nestegg の 8 KiB の先読みが塊の境をまたいで 32 KiB を読み直さないように)。
- 絵: MPEG-1・2 (`cut` = 1) は、CodecPrivate があれば、開いた時と送った後の最初の絵の前に置き場へ積む。開く時に形式を決める最初の block は、読み始めの位置から 16 MiB まで探す。印の時刻 = packet の時刻 (ns ÷ 1,000)。鍵 = `nestegg_packet_has_keyframe` が「違う」でない物 (BlockGroup は「分からない」を返す)。音: 開く時に `sync` = 0。長さ = `nestegg_duration` (無ければ 0)。
- **送り**: `us` = 0 は `nestegg_rewind` の後、持っている packet を捨て `sync` = 0。ほかは `nestegg_track_seek(絵の流れ (無ければ音), us)` = 目標以下の最後の点の cluster の頭へ → packet を読み進め、前へは時刻が `us` 以上の最初の鍵、後ろへは最初の鍵を持ったままにして got = その時刻、`sync` = got。前へで終わりまで鍵が無ければ、もう 1 度同じ所へ着き直し、その点の鍵が now より後ならそれ、違えば終わりへ着く。後ろへで鍵が now 以後なら頭。Cues が無い・ファイルの外 → NOSYS (読む位置は ④ で元のまま、再生は続く)。
- 知っている制限: 最初の cluster の前に大きい添付があると、開く時に全部読む (nestegg は 8 KiB ずつ読んで飛ばす)。順番つきの章・別ファイルへの鎖・字幕は見ない。大きさ不明の cluster はそのまま流れる。
### 4-3 TS (`mr_ts`、自作。15a。PS と分け合う)
- **分け合う物 (新しい ML/mr_pes.h に型と宣言。本体は ML/mr_ps.c に置いたまま)**: `Ps` (`id` を 16 bit に広げる)・`Hit`、`pes_usec` (今の `usec`)、`pes_head(p, n, &h)` = PES の頭から「頭の長さ・PTS・暗号の印」だけを読む (束の大きさと 0xBD の副番号の読みは PS の `packet` に残す。TS は長さ 0 の絵の PES と、副番号の無い AC-3 を受けるため)、`pes_sound(m, i, pts, first)` = `fill` の中の「`drop` を解いて音の頭を合わせる」所 (字面 `pkt.pts >= ps->drop` はここに 1 か所のまま)、`pes_seek(m, us, back, got, scan)` = 今の `ps_seek` の本体で、束のたどり方だけ引数にした物 (`ps_seek` は `ps_scan` を渡す 1 行)。状態は `Ts { Ps ps; u32 size, lead; }` (`m->rs` の頭が `Ps`)。`base`・`first[]`・`st[].start` は `ts_open` が PS と同じ決めで自分で入れる。
- **開く**: `ts_sync` で P とずれ。`ts_tables` が PAT (PID 0) → 最初の番組の PMT → 種類: 0x01・0x02 = 絵、0x03・0x04 = MPEG 音声、0x81 = AC-3、0x06 は最初の中身が 0B 77 なら AC-3、0x0F = `MC_AAC` (ADTS)、0x11 は旗によらず `AAC LATM` の名前で断る、0x1B = `MC_H264` (旗つきでも絵は断る、段 12 の細部 §4-5)、0x10・0x24・0x80・0x82〜0x87・0xA1・0xA2 は `0x%02X` を名前に断り、表に無い種類は無視する。PAT・PMT は束 1 つに収まる物だけ (収まらなければ `開けません`)。先頭 4 MiB (`MEDIA_KEYSPAN`) で、絵は「PES の頭の束の中身が列の頭で始まる」最初の束、音は PTS つきの最初の PES を始まりにする。選んだ流れの束に暗号の印 (束の 4 バイト目の上位 2 bit) があれば S8 §5 と同じ断り (名前 `MPEG-TS`)。長さは尻 64 KiB の、選んだ流れの一番大きい PTS から (15 Mbps 超は 0)。
- **`ts_fill`**: 位置 1 つ、塊ごと (§2)。入らなければその束の手前で止まり `m->full`。束の途中で塊が切れたら、次の `mio_at` をその束の頭から。0x47 が外れたら `memchr` で次の 0x47 を探し、P 先も 0x47 の所から続ける (切って継いだ録画)。誤りの印 (束の 2 バイト目の最上位) の束は捨てる。`st[].pos` より手前を積まない決めは PS と同じ。
- **送り**: `pes_seek` + `ts_scan` (位置と時刻の基準は [段 10 の細部](MEDIA_STAGE10_DESIGN.md) §3-1 の 2。束の境に合わせ、流れ K の PES の頭の PTS を取る。鍵は `raw_key` をその束の中身で見る。束をまたぐ開始符号は見ない)。索引は作らない。
- 受ける物: 束 188・192 (M2TS)・204、頭と途中が半端で切れた物。番組が複数なら最初だけ。HD の絵は読めるが CPU が間に合わず絵を飛ばす【未】。
### 4-4 AVI (`mr_avi`、自作。15b)
- **開く** (`avi_headers`): `hdrl` の `strl` を順に見て、`vids` の最初と `auds` を選ぶ。音の番号: 0x0001 = PCM (8・16・24 bit)、0x0055・0x0050 = MP3・MP2、0x2000 = AC-3、0x00FF・0x706D = `MC_AAC` (旗つきで音の設定が 2 バイト以上あれば最初の空でない音の chunk を調べ、ADTS でなければ設定を `extra` に入れて chunk ごとに渡す。ADTS の形は理由を出して断る)、ほか (0x0002・0x0011 の ADPCM、0x2001、0xFFFE) は名前を出して断る。絵は `movi` の最初の空でない絵の chunk の頭で決め (§3-2、探すのは `movi` の頭から 16 MiB まで)、列の頭でなければ 4 文字 (`XVID`・`DX50`・`MJPG` …) を名前に断る。長さ = 絵の `strh` の長さ × scale ÷ rate (絵が無ければ音)。
- **`avi_fill`**: 位置 1 つ。`avi_chunk` が頭 8 バイトを読み、`RIFF`・`LIST` (`movi`・`rec `) は中へ入り、`##dc`・`##db`・`##wb` の番号が選んだ流れなら `mx_push`、ほか (`JUNK`・`ix##`・`idx1`) は大きさで飛ばす。奇数の大きさは 1 足す。録画の中断で大きさが 0 のままの `RIFF`・`LIST` は、親の終わりまでとみなす。音の今の時刻は、積んだバイト (固定の速さ) か chunk の数 (`dwSampleSize` = 0) から数える。
- **送り**: 最初の送りで `avi_index` が idx1 を 1 回読み、絵の鍵の旗 (0x10) の項目ごとに {絵の番号・位置・そこまでの音のバイトか chunk の数} を表にする。絵を使わない時は、音の項目を約 1 秒おきに同じ表へ入れる。頭へ戻すのに idx1 は要らない。位置の基準 (`movi` から / ファイルの頭から) は、絵か音の最初の項目が指す所に同じ番号の chunk がある方。どちらでも合わない・idx1 が無い → NOSYS。着いたら位置 = 鍵の chunk、got = 絵の番号 × scale ÷ rate、`sync` = got。
- 知っている制限: OpenDML (`RIFF AVIX` が続く 1 GB 超) は順に読むので流れるが、送りは idx1 の範囲 (最初の RIFF) だけで、その先への → は終わりへ着く (`indx`・`ix##` は読まない)。交互でない AVI は MD §3-5「片方の流れが来ない」で絵だけになる。大きさ 0 の絵 (コマ落ち) は飛ばすだけなので、その枚数の分だけ絵が音より先へ進み、送ると合い直す。1 つの chunk に複数の枠を入れた VBR の音は、chunk の数で数えるので時刻がずれる見込み (実物で未確認)。

## 5. ファイルごとの変更と大きさ (全部【見】)
| ファイル | 変更 | 行 | 段 |
|---|---|---|---|
| ML/mx.c (新)、ML/mq.c、ML/media_int.h | §3-1 の関数、`mq_finish`、宣言と `MX_MOOV_MAX` | +70・+3・+12 | 11a |
| ML/media.c、ML/mr_ps.c | `prepare` の音の枝、`finish_queue` → `mq_finish`。`identify` の音を `mx_audio_head` に | +12・−25 | 11a |
| userland/cmds/mplay/src_media.c・mplay.c・mplay.h | §3-4 (文言 1 つ、`unsupported` の名前、絵だけ流す時の 1 行、`-i`) | +25 | 11a |
| ML/mr_mp4.c (新)、ML/formats.c | 箱 45・表の一括読み 25・stsd と esds と avcC 45・形式 60・位置 60・`fill` 50・開閉 15 / 送り 60・elst 15・断りの残り 20 | +300 / +95、表 +1 | 11a / 11b |
| ML/mr_mkv.c (新)、TP/nestegg/ (直し 約 35 行 + README.OS32)、formats.c、LICENSES/nestegg.txt、build/libs.mk・build/sources/ownership.mk・userland/deploy.yaml・THIRD_PARTY.md | 読み手と取り込み (今の tremor と同じ形) | +200、表 +1、各 2〜6 | 14 |
| ML/mr_ts.c・ML/mr_pes.h (新)、ML/mr_ps.c | 読み手、§4-3 の切り出し | +230・+20・±30、表 +1 | 15a |
| ML/mr_avi.c (新)、formats.c | 読み手 | +260、表 +1 | 15b |
| assets/filetypes、docs/manpages/mplay.1 | .mp4・.mov・.m4v (11a)、.mkv (14)、.ts・.m2ts (15a)、.avi (15b)。.aac・.m4a は段 12 でいつも載せる | 7 行 | 各段 |
| tests/sound/media_core.py、tests/support/fixtures/media/、tests/support/mp4gen.py (新)、tests/registry.toml | §6 | mp4gen +120、場面ごと 約 30 | 各段 |
| MD §2・§3-2・§6・§10・§11・§12 | §1 の表のとおりに直す | — | 11a |
- **mplay の増える大きさ** (x86 / PowerMac): 段 11 = 約 +7 / +9 KB (読み手 約 5、共通と直し 約 2)。段 14 = 約 +25 / +32 KB (nestegg 22 + 読み手 3)。段 15 = 約 +8 / +10 KB。合わせて約 +40 / +51 KB。RAM は §3-3 の分。

## 6. 検査・受入・段
- 登録検査は足さない。`media_core` に場面を足し、`sources` に TP/nestegg と tests/support/mp4gen.py を、`expect` に文を足す。player は標準入力から読む今の形のままで、`read_file` の回数を数える 1 行を足す。値は作った時の長さ・高さ・枚数から出す (ハッシュで固定しない)。
| 段 | 動く物 | 読む節 | 新しい関数 | 触る既存の検査と固定 |
|---|---|---|---|---|
| 11a | 共通、断りの直しと旗なしの文、MP4 を開く・流す | 1・2・3 全部・4-1 | mx.c の 6 つ、`mq_finish`。mr_mp4.c = `mp4_box`・`mp4_table`・`mp4_track`・`mp4_step`・`mp4_open`・`mp4_fill`・`mp4_seek` (頭だけ) | `package_machines` (filetypes)、`docs_links`・`docs_source_refs`。固定: media.c の `late_key`・`seek_clock`・`ignore_mmx`・`clamp_video`、mr_ps.c の `first_audio`・`early_audio` の `old` の字面を変えない (`identify` を移した後も mr_ps.c に残る事を確かめる) |
| 14 | MKV | 3-2〜3-5・4-2 | mr_mkv.c = `mkv_read`・`mkv_seek_io`・`mkv_tell`・`mkv_track`・`mkv_next`・`mkv_open`・`mkv_fill`・`mkv_seek`。nestegg の口 3 つ | `third_party_licenses`、`package_machines` |
| 15a | TS | 3-2・3-5・4-3、S10 §3-1・§3-3 | mr_ts.c = `ts_sync`・`ts_tables`・`ts_scan`・`ts_open`・`ts_fill`・`ts_seek`。mr_ps.c = `pes_head`・`pes_sound`・`pes_seek` | `package_machines`。固定: `early_audio` (`pkt.pts >= ps->drop` は mr_ps.c の `pes_sound` に 1 か所)・`first_audio`。S10 の送りの場面が通り続ける事 |
| 11b | MP4 の送り・elst・残りの断り | 3-2・4-1 | mr_mp4.c = `mp4_time`・`mp4_goto`、`mp4_seek` の本体 | — |
| 15b | AVI | 3-2・3-5・4-4 | mr_avi.c = `avi_chunk`・`avi_headers`・`avi_index`・`avi_open`・`avi_fill`・`avi_seek` | `package_machines` |
| 段 | ffmpeg の実行ファイルで作る素材 (各 20 KB 前後、コマンドを README に) | 自作 (Python) で作る・変形する物 | 場面で見る事 | 変異 (段ごとに 2 本まで) |
|---|---|---|---|---|
| 11a | av.mp4 = `ffmpeg -i av.mpg -c copy` (MPEG-1 + MP2、交互、moov は尻)。av.mov = 同 `-movflags +faststart -f mov` | mp4gen.py: 今の bars.m1v の絵と MP2 の枠から、離れた配置・co64・stss なし・mvex つき・`avc1` + `mp4a` (設定だけ)・MPEG-1 + `mp4a` (AAC)・大きさ一定の PCM・尻を切った物 | 絵 30 枚の順と間隔、音のフレーム数と高さ、交互の素材で `sys_read` が 4 回以下、離れた素材が最後まで、断りの名前と理由 (`H.264`・`AAC`・`fMP4`)、絵だけ流れる、`-a` と `-v` の断り、切れた物が終わる、途中への送りが NOSYS で再生が続く | `mp4_one` = 窓の中の相手の流れを積まない → `FAIL MP4 reads`。`audio_gate` = `prepare` が音の NOSYS で戻る → `FAIL MP4 video only` |
| 14 | av.mkv = `ffmpeg -i bars.m2v -i st.ac3 -c copy`。late.mkv = 音に `-itsoffset 0.5` | 識別の文字列を書き換えた物、Cues の手前で切った物、尻を切った物 | 枚数・時刻・音の枠数、音の始まりの時刻、送り、頭への送り、**Cues の無い物で → の後も最後まで流れる**、断りの名前、切れた物が終わる | `mkv_early` = 送った後に `sync` より前の音を捨てない → `FAIL MKV seek sound`。`mkv_start` = 最初の音で `mx_audio_at` を呼ばない → `FAIL MKV start` |
| 15a | av.ts = `ffmpeg -i av.mpg -c copy -f mpegts` | 192・204 への詰め直し、頭を束の途中で切った物、途中に 5 バイトを挟んだ物、暗号の印を立てた物 | 3 つの束の長さで同じ枚数と音、同期の取り直し、暗号の断り、送り (S10 の場面と同じ見方) | `ts_resync` = 0x47 が外れた時に探し直さない → `FAIL TS resync`。もう 1 本は足さない |
| 11b | (11a の素材) | 頭の空きの elst つき、鍵の間隔が 10 秒より長い物 | 送った先が鍵で音が合う、→ が必ず先へ・← が必ず手前へ、音が 0.5 秒遅れて始まる | `mp4_key` = 前への送りで `us` 以下の鍵を採る → `FAIL MP4 seek forward` |
| 15b | av.avi = `ffmpeg -i av.mpg -c copy` | idx1 を切り落とした物、尻を切った物 | 枚数と音、奇数の chunk、送り、idx1 なしの NOSYS | `avi_pad` = 奇数の大きさに 1 足さない → `FAIL AVI frames` |
- **受入** (両機種で同じ手順、`mplay` とファイラから。長い素材はリポジトリに置かず、枚数と飛ばした枚数を MD §7 に書く): 11a = MPEG-2 + MP3 か AC-3 の .mp4 を交互の物と離れた物で最後まで。H.264 + AAC の物が理由の 1 行で断られる。14 = DVD から作った MPEG-2 + AC-3 の .mkv (10 分以上) が音とずれずに流れ、← → が効く。15a = MPEG-2 + MP2 か AC-3 の .ts。11b = .mp4 で ← → が効く。15b = .avi。
- **順は 11a → 14 → 15a → 11b → 15b**。11a の共通と断りの直しは全部の土台で、MP4 の流れごとの位置 (一番こみ入った所) を先に通して形を固める。その後は旗なしで実際に役に立つ順。MP4 の送りは段 12・13 の前で足りる。

## 7. 決まった事
- minimp4 は使わず、MP4 の表は自前で読む。nestegg は口 3 つ、送りの失敗の戻し、`nestegg_rewind` を足して使う。
- 4 つの読み手をまとめる部品は作らない。流れごとの位置は MP4 だけ。送りの口は S10 の形のまま。
- MKV の中の Vorbis・FLAC、圧縮・頭の取り除きの付いた流れは、名前を出して断る。
- 旗なしの文は段 11a で入れる。順は 11a → 14 → 15a → 11b → 15b。
- 断片化した MP4・編集の並び・OpenDML の索引・番組が複数の TS の 2 つ目以降・交互でない AVI は、断るか、効かないまま流す (§4)。

## 8. 未確認
- 行数・KB・メモリ・読みの時間は全部見積もり。CD と /host の読みの速さ、HDD の頭の移動の時間は測っていない。
- **入れ物の欄の位置と番号 (箱の中の並び、esds の種類番号、AVI の音の番号、PMT の種類、OpenDML の `strh` の長さが全体を指すか) は覚えで書いた**。規格の原文とは照合していないので、実装の時に、ffmpeg の実行ファイルで作った実物と、許諾の緩い実装 (ireader の libmov、minimp4) の欄の並びで照合する (コードは写さない)。
- 実物で見ていない物: MakeMKV・mkvmerge の .mkv で列の頭が block にあるか、ffmpeg の AVI・MP4 が MPEG-2 の鍵の旗 (idx1・stss) をどう立てるか、QuickTime の音の stsd の版 1・2 と `sowt`・`twos` の実際、AVI の idx1 の位置の基準が 2 通りで足りるか、放送の TS の PMT が束 1 つに収まる割合。
- `md_mpv`・`vout` が受ける絵の大きさの上限 (HD の TS)。nestegg の小さい確保 (packet ごと・Cues) が 2 時間の再生でヒープをどう使うか。
- H.264 (段 13) で要る「印 = 1 枚」の枝と、AVI・TS の中の H.264 の境目 (`cut` = 2) は段 13 で決める。ここでは `MC_H264`・`extra`・`nal_len` を入れる所まで。
