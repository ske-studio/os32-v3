# メディア再生 (コンテナ → デコーダー → 時計と出口) の設計

> 状態: **確定・実装中 (2026-12-31)** — 段 1 は実装済み。段の状態は票 TASK_MEDIA が持つ。
> 略号: ML = userland/lib/media/ (新設)、TP = lib/media/ (新設、第三者の物)、GV = userland/lib/gfx/v2/、DS = docs/decisions/gui/DVD_SHADER_DESIGN.md、CDD = [CD_IMAGE_DESIGN](../fs/CD_IMAGE_DESIGN.md)、TD = [THREADS_DESIGN](../exec/THREADS_DESIGN.md) (確定・未着手)。
> ユーザーの指示: 「あとマルチメディアデコーダーが無いことに気が付きました。いわゆるdirectshow的なやつです。」「divxを排除」「自分で組むときだけ」(H.264 と AAC)、「ベースライン」、「MMXやFPUがない機種は非対応でいい」。MP3 は minimp3 (C)。
> 前提: 前景 1 本・協調切替、攻撃者なし、装置の故障の手当てなし (U71)、前の版との互換は考えない (U152)、両機種で同じ口・動き・文言、大きい単位でまとめて処理 (U194)、MIT 系の部品を先に (U198)、機能を先送りしない (U161)、登録検査は 1 つ (U156)。
> 書き方: 測っていない数字は「見積もり」。まだ無い物は「新設」。OS32 のソースはパスと関数名で、版を固定した外部の手本は行番号で指す。

## 0. ユーザーに必ず伝える 3 つ
1. **DVD の大きさ (720×480 の MPEG-2 + AC-3) の速さは、Ra266 では置き場で決まる** (見積もり: USB 2.0 で約 27〜28 枚/秒、内蔵 HDD で約 23 枚/秒。等速は 29.97、映画の素材は 23.98)。**G4 はコマ落ちする見込み** (10〜14 枚/秒)。音は切れずに流れ、絵の動きが粗くなる (§7)。
2. **配布物の mplay は、よくある MP4 (H.264 + AAC) を開けない**。理由の文を出して断る。`MEDIA_PATENT=1` で自分で組んだ時だけ流れ、H.264 は Baseline だけ (§6)。
3. **MMX か FPU の無い PC-98 では、CD の像の音楽のほかは、WAV も含めて全部断る** (`media_open` の頭で CPU を確かめるため、§6)。
## 1. 決めた事と要約
- ファイルを渡すと、種類を見分け、音と絵を取り出し、音に合わせて流すライブラリ `libos32media` (アプリに静的に入れる) と、コマンド `mplay` を作る。両機種で同じ口・同じ鍵・同じ文言。KAPI は足さない。
- 形は 1 本道: **ファイル → コンテナの読み手 → デコーダー (音 1 つ・絵 1 つ) → 出口 (音は sndl の声、絵は gfx2 の面)**。グラフは作らない。形式を足す時は、ファイルを 1 つ置いて ML/formats.c の表に 1 行。
- アプリは `media_step` を繰り返し呼ぶ。1 回は「音を 1 枚ぶん解く・絵を 1 枚出す・絵を 1 枚解く・32 KiB 読む」のどれか 1 つで、70 ms を超えなければ音は切れない (§5)。時計は「音が今どこまで鳴ったか」。絵はそれを待って出す。遅れたら B の絵から解かずに捨て、1 秒を超えたら絵だけ次の鍵の絵まで捨てる。音は切らない。
- MPEG-2 の絵は、可変長符号を解く所までを自作のデコーダーがして、絵 1 枚ぶんを今ある `gfx2_mpeg_items` に 1 回で渡す (GeForce は専用回路かシェーダー、無ければ CPU)。MPEG-1 と H.264 は CPU。
- 既製品は 10 本 (§2)。浮動小数点を使うのは MP3 と AC-3 と FLAC の送り (二分探索) と pl_mpeg の時刻だけ。x86 は MMX と FPU が要る (無ければ `この CPU では再生できません (MMX と FPU が必要です)` で断る)。PowerMac は今の対象のまま。
- 配布物の mplay は H.264 と AAC を解かず、よくある MP4 (H.264 + AAC) は理由の文を出して断る。大きさ (見積もり): mplay.bin は x86 約 340 KB・PowerMac 約 430 KB (旗つきは 525・665 KB)。RAM は音だけで約 0.8 MB、720×480 の動画で 3〜5 MB。FD・MINIMAL には入れない。
- **等速に届かない物** (見積もり、§7): Ra266 の DVD 級 (720×480 の MPEG-2 + AC-3) は USB 2.0 から約 27〜28 枚/秒、内蔵 HDD から約 23 枚/秒、G4 は 10〜14 枚/秒。H.264 は両機種とも 320×240 が境目、640×480 は届かない。届かない時は、音はそのまま流れて絵がコマ落ちする。
- CD: 再生は `mplay` に 1 本化する (U202、§8)。`cdp_*`・cd_flac.c は変えず、mplay が呼ぶ。`cdplay` は再生を外して `cdimg` (一覧・書き出し・losetup の下請け) に改名する。cue の中の MP3・Ogg は、最後の段で小さい口 (`mpcm_*`) を足す。DVD のディスクそのもの (IFO・章・メニュー) は v4 のまま。VOB のファイルは流せる。GUI の窓の中の動画は作らない (全画面だけ)。段は 17 (段 3 は 3a・3b に割る。本線 10 + 足す段 7)。自作 約 6,400 行 (見積もり)。登録検査は `media_core` の 1 つで、段ごとに場面を足す。
## 1b. データの流れ (U194)
| 通す所 | 1 回の量 | 単位と回数 | 写し | 置き場 |
|---|---|---|---|---|
| ファイル → 塊 | 32 KiB | `sys_read` 1 回。Ra266 の HDD で約 11 ms、USB 1.1 で約 36 ms (見積もり)。アプリの読みの目安 32〜128 KiB (sdk/APP_POLICY.md §2) の内 | 0 | 塊 32 KiB を 1 つ (FLAC・Ogg のファイルは既製品が callback で引くので、ここから写し 1 回) |
| 塊 → 流れの置き場 (PS・TS は pack の中身、MP4・MKV・AVI は標本) | 塊にある分を全部 | `mio_copy` が塊から `memcpy` 1 回。32 KiB を超える標本の残りと、流れが 1 本のファイル (WAV・MP3・AC-3・.m2v) は、置き場へ直に読む | 1 / 0 | 絵 512 KiB・音 64 KiB から始め、進めない時だけ 2 倍に取り直す。印は各 256 件 |
| 置き場 → デコーダー | 音: 続いている分を全部、絵: 1 枚 | その場で読む。pl_mpeg だけは自分の控えへ写す (既製品の作り) | 0 (MPEG-1 は 1) | — |
| 音のデコーダー → PCM → 声 | 8,192 フレーム (約 186 ms、48 kHz で 171 ms) 以上たまるまで同じ枚に続けて解く → 枚 1 つ | デコーダーが枚へ直に書く。`sndl_voice_submit` 1 回 (番地を渡す、sdk/include/os32/sndl.h) | 0 (声は両機種とも 16 bit LE を受ける。並びが違う枚だけ `aout_push` が 1 回で入れ替える = PowerMac でデコーダーが出した枚。WAV の 16 bit は元から LE なので、どちらの機種でも触らない。§3-2 の `le`) | 枚 16,384 フレーム (64 KiB) × 3 |
| 絵 (MPEG-2) → 項目と係数 → 面 | 絵 1 枚 (720×480 で項目 1,350 個) | 可変長符号は 1 符号ずつ (前の符号が決まらないと次へ進めない)。`gfx2_mpeg_items` 1 回 (場の絵は場ごと) | 0 | 項目 (w/16)×(h/16) 個、係数 512 KiB (足りない絵が来たら最悪の大きさに 1 回取り直す)。面 NV12・VRAM × 4 |
| 同、CPU の道 / MPEG-1 / H.264 → 面 | 絵 1 枚 | 主記憶の面に解き、表示用の VRAM の面を `kapi->gfx2_lock` して行ごとに直に書く (NV12 の色は MMX で 8 + 8 → 16 バイト) | 1 | I420・主記憶 × 4 (MPEG-2)、デコーダーの中 (ほか)。VRAM × 2 を交互 |
| 面 → 画面 | 絵 1 枚 | 重ね合わせの差し替え 1 回。無ければ、元の幅の行を画面の形式まで変換 → 横の対応表で拾って出力の枚へ → `kapi->gfx2_submit` の HOSTDATA 1 件 + `gfx2_draw_present` | 0 / 2 | 出力の枚 = 的の幅 × 高さ × 1・2・4 バイト |
## 2. 既製品 (U198) と、開ける組
| 部品 | 使う物 (版は固定) | 許諾 | 入れ方 | 大きさ (x86、見積もり) |
|---|---|---|---|---|
| MP1・MP2・MP3 | minimp3 928adbc (`MINIMP3_NO_SIMD`) | CC0 | そのまま (頭 1 つ、1,957 行) | 28 KB |
| MPEG-1 の絵 | pl_mpeg c871f2b の動画の口 (`PLM_NO_STDIO`、音と分離は使わない) | MIT | そのまま + 包み 80 行。確保の失敗を見ていないので、足りなければアプリが落ちる (手当てはしない)。`<stddef.h>` を先に include する | 20 KB |
| MPEG-2 の絵の読み解き | ML/md_mpv.c。**SimpleMPEG の読み解きは移さない・手本にしない** (U203)。出所 (pl_mpeg の MPEG-1 と共通の所、使ってよい許諾の既製品、規格の値) は段 7 の細部で決める。要件: 32 bit をまとめて読んで位置だけを進める、係数・動き・cbp・飛びは表を 1 回引く、開始符号は 4 バイトずつ飛ばす。1 バイトずつの形にしない | 段 7 の細部で決める | 自作か取り込み | 22 KB |
| H.264 Baseline (旗) | h264bsd 42bcb5d。PowerPC の直しは h264-classic の MIT の分が手本 (`avcdeclib/` は LGPL なので開かない) | Apache-2.0、包みは MIT | 直して入れる | 75 KB |
| AC-3 | oxideav-ac3 c0e5a95 (v0.0.15、Rust) | MIT | 復号の道だけを **C に書き直す** (約 1,230 行)。上流は追わない。範囲は [段 4 の細部](MEDIA_STAGE4_DESIGN.md) | 約 22 KB |
| AAC-LC (旗) | PacketVideo aacdec (AOSP 4.1.2_r1)。SBR・PS は除く | Apache-2.0 | **C に直す**。版は固定 | 110 KB |
| Vorbis + Ogg | Tremor 820fb32 + libogg 06a5e02 | BSD-3 | そのまま | 60 KB |
| FLAC | dr_flac 113db5a (lib/dr_flac/) | PD / MIT-0 | そのまま | 20 KB |
| MP4・MOV | minimp4 8396b5b の読む側。`minimp4_read` を 1 回の読みに直す (minimp4.h:2696-2724 は 1 バイトずつ callback を呼ぶ) | CC0 | 数行直す | 8 KB |
| MKV | nestegg 767aab2。識別に `V_MPEG1`・`V_MPEG2`・`A_AC3`・`A_MPEG/L2` を足す (nestegg.c:207-220 に無い) | ISC | 数行直す | 22 KB |
| PCM・ADPCM (IMA・MS)・LPCM、WAV・PS・TS・AVI・生の流れ (ID3・Xing・ADTS)、枠 | 自作 | — | 自作 | 43 KB |
- **受ける範囲の決め** (全部の段): 表に無い形式・ビット数・ch 数は、混ぜたり近い物に直したりせず断る。デコーダーの `open` が NOSYS・`why` = `MW_UNKNOWN` を返し、`MediaInfo` には読めた値 (元の ch 数・Hz) を残す。文は §6 の「この形式は再生できません」。2 ch へ混ぜるのは段 4 の AC-3 だけ。
- **音の Hz の上限** (ユーザー 2026-12-31「48kまででいい。ダウンサンプリング側に」): 声へ渡すのは 48 kHz まで。元が 48 kHz を超え 192 kHz までなら、`skip` = 元の Hz ÷ 48,000 の切り上げ (2〜4) 本ずつを ch ごとに平均して 1 本にし、Hz ÷ `skip` で鳴らす (96 → 48、88.2 → 44.1、192 → 48、176.4 → 44.1)。192 kHz を超える物は断る。枚の大きさは Hz で変えない (混ぜは約 93 ms 先行するので、枚は 170 ms より短くしない)。`aout_open` が `skip` を決めて `MPcmOut.skip` で渡し、デコーダーは枚の続きに元の Hz で書いてから `aout_reduce(pcm, frames, ch, skip)` を 1 回呼ぶ (その場で縮めてフレーム数を返す。32 bit の和、枚 1 回に 1 回)。`MPcmOut.hz`・`frames`・時計は縮めた後の値、`MediaInfo` と表示は元の Hz。`eof` で `skip` 本に満たない端数は捨てる (食べた事にする)。
- **装置の Hz は順に下げて開く** (ユーザー 2026-12-31「48kもデバイスが44.1kまでの事があるので順次フォールダウン」): mplay.c の `int out_open(unsigned long hz)` が、表 {48000, 7}・{44100, 7}・{22050, 3} (Hz と `lead`、period は 512) を上から `sndl_open` で試し、開けた物を使う。元の音が 44.1 kHz 以下なら 44,100 から始める (CD や 44.1 kHz の曲を 48 kHz に作り直さない)。22,050 の `lead` は 3 (先行を約 93 ms にそろえる)。全部開けなければ「装置が無い」。声の Hz は変えず、装置との差は今の混ぜが合わせる。呼ぶのは開く側: CD は音の曲がある事を見た後に 44,100、ほかは `media_open` で元の Hz が分かった後に `skip` で割った Hz。FILE が替わって始める段が変わる時だけ、DRAIN で閉じて開き直す。`sndl_voice_new` は開く前でも成功するので、この順でよい。装置が無い時、音だけの FILE は文を出して 1、絵のある FILE (段 5) は閉じて `MEDIA_NOAUDIO` で開き直す。今のドライバ (CS4231・86・AWACS) は 44.1 と 22.05 kHz だけなので、48 kHz の曲も 44.1 kHz で鳴る。
- **WAV の範囲**: PCM は 1・2 ch、整数の 8 (符号なし)・16・24 bit、Hz は 1〜192,000 (上の決め)。`fmt ` の形は 1、中の形が整数 PCM の 0xFFFE (WAVE_FORMAT_EXTENSIBLE)、4 bit の ADPCM の 0x0011 (IMA)・0x0002 (MS、[段 3 の細部](MEDIA_STAGE3_DESIGN.md) §3)。32 bit・浮動小数点・3 ch 以上・ほかの形は断る。8・24 bit は 16 bit に直して出す。塊は並びの順に読み、知らない塊は飛ばす (奇数の大きさは 1 足す)。`data` の大きさがファイルの残りを超える時・0xFFFFFFFF の時は、残りまで (録音の途中で切れたファイル)。フレームの端数は捨てる。`data` が 0 フレームなら、鳴らさずに終わって 0。`fmt ` が `data` より前に無い・`data` が無い時は IO (`開けません`)。RF64 は断る。
- **MP3 の範囲** (段 2、`mr_raw` と `md_mpa`): MPEG-1・2・2.5 の Layer I・II・III、8〜48 kHz、1・2 ch、固定・可変のビットレート。`mr_raw` は段 2 では MP1・MP2・MP3 だけを見る。
  - 見分け (`probe`): 頭が「ID3」= 90。先頭のバイトから枠が続いて見つかる (`mp3dec_decode_frame` に pcm = 0 を渡し、`frame_offset` = 0) = 60。4 KiB の中のどこかで見つかり、拡張子が .mp1・.mp2・.mp3 = 40。
  - 開く: ID3v2 (大きさ + 10、足の印があれば + 20) を位置の足し算で飛ばす (続けて 2 つ以上あれば全部)。尻は ID3v1 (128 バイト) → APEv2 (尻の 32 バイトの欄の大きさ、印の bit 31 が立っていれば + 32) の順に終わりから外す (手本 minimp3_ex.h の `mp3dec_skip_id3v1`)。次に窓 1 つ (32 KiB と「終わり − 位置」の小さい方) の中で最初の枠を探し、無ければ IO。「見つかった」は `mp3dec_decode_frame` の戻り値 > 0 (0 の時、Hz と `frame_offset` は書かれない)。`s->pos` は最初の枠。
  - 札 (Layer III の最初の枠だけ): `Xing`・`Info` は枠の頭から 4 + (MPEG-1 は 2 ch 32・1 ch 17、MPEG-2・2.5 は 17・9)、CRC 付きの枠は + 2 の位置も見る。札 + 4 の BE32 の bit 0 があれば札 + 8 の BE32 が枠の数。`VBRI` は枠の頭から 36、枠の数は札 + 14 の BE32。札の枠は丸ごと飛ばし、次の枠から鳴らす。目次 (TOC) は送りを作る段 3 で読む。頭と尻の詰め物 (encoder delay) は切らない。
  - 長さ (ms): 札に 0 でない枠の数があれば、枠の数 × 1 枠の標本数 × 1,000 ÷ Hz、ビットレート (bps) = バイト × 8,000 ÷ 長さ。無ければ、最初の枠のビットレートで バイト × 8,000 ÷ bps (可変で札の無い物は長さがずれる)。その枠のビットレートが 0 (free format) なら (`frame_bytes` − `frame_offset`) × 8 × Hz ÷ 1 枠の標本数。どれも掛ける前に 64 bit。表示の kbps は四捨五入 (全形式)。
  - 解く: `audio` 1 回で、枚が 8,192 フレームに届くか、渡された分が 16 KiB を切るまで (eof なら使い切るまで) 枠を続けて解く。minimp3 は続きの枠で同期を確かめるので、eof でない時に 16 KiB 未満は 0 (もっと要る) を返す。枚の続きへ直に書く (`le` = 0)。返った `frame_bytes` の分だけ食べ、標本が 0 の枠 (壊れた所、溜めが足りない最初の枠) は飛ばして続ける。`skip` はいつも 1 なので `aout_reduce` は呼ばない。
  - 途中で Hz か ch が最初の枠と変わる枠は、鳴らさずに飛ばす。
  - 名前は `MP1`・`MP2`・`MP3`、`container` は `MPEG`。中が MP3 の WAV (形 0x55) は段 2 では断る。
  - minimp3.h は直さず、`lib/media/minimp3/` に README.OS32 (版 928adbc、SHA-256、切った旗) と置く。実装は md_mpa.c の中だけに `MINIMP3_NO_SIMD` で展開する。状態 (約 7 KB) は `open` で確保、作業場 (約 16 KB) はスタック (アプリは 256 KB)。
- 解かない物: MPEG-4 Part 2 (ユーザー決定)、H.264 の Main・High、HE-AAC、DTS、Theora・VP8・VP9・Opus、MPEG-1 の D の絵、字幕。片方の流れだけ解ける時は、解ける方を流して、もう片方の理由を 1 行出す。開ける組:

| コンテナ (読み手、段) | 音 | 絵 |
|---|---|---|
| .wav (`mr_wav`、1・3) | PCM 8・16・24 bit、IMA・MS ADPCM | — |
| .mp3・.mp2・.ac3・.aac・.m1v・.m2v (`mr_raw`、2・4・5・7・12) | MP1/2/3、AC-3、AAC (旗) | MPEG-1、MPEG-2 |
| .flac・.ogg (`mr_pull`、3) | FLAC、Vorbis | — |
| .mpg・.vob (`mr_ps`、6・8) | MP1/2/3、AC-3、LPCM | MPEG-1、MPEG-2 |
| .mp4・.mov・.m4a (`mr_mp4`、11〜13) | MP3、AC-3、PCM (続いた標本は 1 つの印にまとめる)、AAC (旗) | MPEG-1・2、H.264 (旗) |
| .mkv (`mr_mkv`、14) | MP3、AC-3、Vorbis、FLAC、PCM、AAC (旗) | MPEG-1・2、H.264 (旗) |
| .avi・.ts (`mr_avi`・`mr_ts`、15) | MP1/2/3、AC-3、PCM (AVI)、AAC (旗) | MPEG-1・2、H.264 (旗) |
## 3. 境目
### 3-1 公開の口 (sdk/include/os32/os32_media.h、新設、C89)
```c
#include "os32_gfx2_draw.h"                             /* GX */
#define MEDIA_NOAUDIO 1
#define MEDIA_NOVIDEO 2
enum { MC_NONE, MC_PCM, MC_ADPCM, MC_MPA, MC_AC3, MC_AAC, MC_VORBIS, MC_FLAC, MC_MPEG1, MC_MPEG2, MC_H264, MC_OTHER };
enum { MW_OK, MW_UNKNOWN, MW_NOTBUILT, MW_PROFILE };   /* 流れを解けない理由: 知らない形式、この版に入っていない、Baseline でない */
typedef struct { unsigned long size, dur_ms, bitrate, frames;                 /* frames = 絵の総数。0 = 分からない */
                 unsigned long a_codec, a_why, a_hz, a_ch, v_codec, v_why, v_w, v_h, v_fps1000, shown, dropped, how, cpu_ok;
                 char container[8], a_name[12], v_name[12]; } MediaInfo;      /* how = GFX2_HOW_HW・SW、3 = 圧縮のまま */
typedef struct Media Media;
int media_open(const char *path, unsigned long flags, Media **m);  /* 見分け → 流れを選ぶ → デコーダーを用意。音の声もここで作る */
int media_info(Media *m, MediaInfo *o);
int media_video(Media *m, GX *g);                       /* 絵を全画面の g に出す。media_play の前に 1 回。呼ばなければ絵は解かない */
int media_play(Media *m);  int media_pause(Media *m, int on);
int media_seek(Media *m, unsigned long ms, unsigned long *got_ms);
int media_pos(Media *m, unsigned long *ms);
int media_step(Media *m, unsigned long *wait_ms);
int media_volume(Media *m, long vol_cb);                /* sndl_voice_set と同じ単位 */
int media_close(Media *m);
```
| 口 | 戻り値 (0 = 成功。名前は OS32_ERR_*) |
|---|---|
| `media_open` | NOTFOUND・IO = 無い・読めない・頭が合わない (`*m` = 0)。NOSYS = どの流れも解けない、または x86 で MMX か FPU が無い (**`*m` は返る**。`media_info` で形式名と理由が引け、`media_close` で片付ける)。INVAL = 引数が 0、NOAUDIO と NOVIDEO の両方。NOSPC = メモリが取れない (`*m` = 0、取った物は返してある) |
| `media_info` | INVAL = 引数が 0、`size` が違う |
| `media_video` | INVAL = `g` が 0・絵の流れが無い・再生を始めた後。NOSPC・装置の誤り = 面が取れない (絵なしで `media_play` してよい) |
| `media_play`・`media_pause`・`media_volume` | INVAL = 開けなかった Media、音量が範囲の外・音の流れが無い |
| `media_seek` | INVAL。NOSYS = 送れない (索引の無い AVI、長さの分からない MP3、動かせない FLAC・Ogg)。mplay はそのまま再生を続ける。`got_ms` は 0 でよい。終わった後に呼ぶと再生中に戻る (繰り返しは呼び手がこれで頭へ送る) |
| `media_pos` | INVAL = `ms` が 0 |
| `media_step` | 0 = 1 つ進めた (すぐまた呼ぶ)、2 = 今は仕事が無い (`*wait_ms` 後に。`wait_ms` は 0 でよい)、1 = 終わった、負 = 読みの誤り・メモリ。負の後は `media_close` だけ呼べる |
| `media_close` | いつも 0。`m` = 0 でもよい。途中まで開いた物も同じ関数で片付く |
- `sndl_init`・`sndl_open`・`sndl_close` と `gfx2_draw_enter`・`gfx2_draw_close` は呼び手の仕事 (CDD §5 と同じ約束)。装置が開けない時、呼び手は `MEDIA_NOAUDIO` で開き直す (絵だけ流れる。音だけのファイルは NOSYS)。`sndl_voice_new` は sndl が開いていなくても成功するので、ライブラリは確かめない。
### 3-2 中の型と宣言 (ML/media_int.h、新設)
`prepare` は元の ch 数を `MediaInfo.a_ch` に残し、3 ch 以上を受けるデコーダーは 2 ch に混ぜるので `aout_open` に 2 を渡す。
```c
typedef struct { int fd; u64 size, base; u32 len; u8 buf[32768]; u8 pump; } Mio;                 /* 塊 1 つ */
const u8 *mio_at(Mio *f, u64 off, u32 n);              /* 頭を読む用。n ≤ 32 KiB が続いて見える。端にかかれば off から 32 KiB 読み直す。0 = ファイルの外・読めない */
int       mio_copy(Mio *f, u64 off, void *dst, u32 n); /* 中身を運ぶ用。塊にある分は写し、残りは 32 KiB ずつ dst へ直に読む (pump が 1 の時だけ間に sndl_pump。prepare が ai ≥ 0 の時に 1 にする)。0 / OS32_ERR_IO。数を読むのは mio_be32 など、バイトから組む関数 (整列を仮定しない) */
typedef struct { u32 off, len; s64 pts; u8 key, ref, more, rsv; } MMark;                /* pts は µs、無ければ MP_NOPTS。more = 次の印へ続く (PS・TS の集め) */
typedef struct { u8 *base; u32 cap, r, w; MMark *mk; u32 mcap, mr, mw; u8 eof; } MQueue;  /* 続いたバイト列 + 印。尻に入らない時は残りを頭へ詰める */
u8  *mq_room(MQueue *q, u32 n);                        /* 続いた n バイトの書き先。0 = 満杯 (バイトか印のどちらかが尽きた) */
int  mq_grow(MQueue *q);                               /* 尽きた方 (バイトか印) を 2 倍に取り直す。0 / OS32_ERR_NOSPC */
#define MEDIA_QMAX (4u << 20)                          /* 片方の流れが来ない時に、もう片方の置き場を伸ばす上限 (目安の定数、§3-4 F) */
void mq_put(MQueue *q, u32 n, s64 pts, u32 flags);  void mq_eat(MQueue *q, u32 bytes);   /* 直前の mq_room の分を確定 / 頭から返す (印も進む。途中まで食べた印の pts は残す) */
typedef struct { u32 codec, why, hz, ch, bits, w, h, par_n, par_d, fps1000, extra_len, nal_len;
                 const u8 *extra;                       /* avcC・esds など。読み手が malloc し、Media が閉じるまで持つ */
                 s64 start, period, gop_base; u64 pos; u32 gop_n;            /* start = 最初の時刻 (読み手が 0 に直す元)、pos = この流れの読む位置 */
                 MQueue q; u8 used, pull, cut; } MStream;   /* cut = 絵の境目の探し方: 0 印のまま、1 MPEG の開始符号、2 H.264 の NAL */
typedef struct { const u8 *p; u32 n, eat; s64 pts; u8 key, ref; } MUnit;                /* 復号単位。絵は 1 枚 (場 2 つ・スライス全部)、音は続いたバイト。eat = 置き場の頭からこの単位の終わりまで (mq_eat に渡す数) */
int media_unit(MStream *s, MUnit *u);                  /* 1 = ある、0 = もっと要る、2 = 終わり。置き場からは取り除かない (使った後に枠が mq_eat) */
typedef struct MReader { const char *name;              /* コンテナの読み手 */
    int  (*probe)(const u8 *head, u32 n, const char *ext);   /* 先頭 4 KiB と拡張子。0〜100 点。一番高い読み手が開く */
    int  (*open)(Media *m);                             /* st[] を埋める。0 / 負。失敗しても close が呼ばれる */
    int  (*fill)(Media *m, int want);                   /* want = 足りない流れ。1 = 積んだ、0 = 置き場に入らない (入らなかった流れを m->full に書く)、2 = 終わり、負 = 誤り */
    int  (*seek)(Media *m, s64 us, int back, s64 *got); /* 鍵の位置へ。置き場を空にするのは枠。NOSYS = 送れない */
    void (*close)(Media *m);
} MReader;
typedef struct { s16 *pcm; u32 cap, frames, hz, ch, skip; u8 le; } MPcmOut;   /* 1 か 2 ch・16 bit。frames = 枚にもう入っている数 (続きはその後ろへ書く)。le: 1 = 中身は LE のバイト列 (WAV の 16 bit を写しただけの時)、0 = ネイティブの並び (デコーダーが計算した値) */
typedef struct MFrame { const u8 *pl[3]; u32 pitch[3]; s64 pts; } MFrame;  /* Y・Cb・Cr。主記憶。次の get まで有効。段 7 で a と hold を足す (md_mpv が参照を持つため) */
typedef struct MDecoder { u32 codec; u8 video;          /* デコーダー (表の 1 行) */
    int  (*open)(Media *m, MStream *s, void **d);       /* 0 / NOSYS (s->why を書く) / NOSPC */
    int  (*audio)(void *d, const u8 *p, u32 n, int eof, MPcmOut *o);  /* o->frames の後ろへ足す。枚が 8,192 フレームに届いたら戻る。使ったバイト数。0 = もっと要る、負 = 誤り。pull の流れは p = 0 で、mpull_read で読み、1 = 進んだ、0 = 終わり */
    int  (*put)(void *d, const MUnit *u);               /* 絵 1 枚を渡す (読み解きまで)。u = 0 は終わり。0 = 受けた、1 = 先に get を、負 = 誤り */
    int  (*get)(void *d, MFrame **o);                   /* 復元して、表示順の 1 枚。1 = ある、0 = 無い、負 = 誤り */
    int  (*seek)(void *d, s64 us, s64 *got);            /* pull の流れ (FLAC・Ogg のファイル) だけ */
    void (*flush)(void *d);  void (*close)(void *d);    /* close は持っている面の hold を下ろす */
} MDecoder;
typedef struct { s16 *pcm; unsigned long id; u32 frames, hz; s64 pts; u8 lent, le; } MSheet;  typedef struct { unsigned long voice; SND2_Fmt fmt; MSheet sh[3]; u32 skip; s64 last; u8 started, done, paused; } MAout;  /* 音の出口 (ML/aout.c)。lent = 声に貸している */
int  aout_open(MAout *a, u32 hz, u32 ch);              /* sndl_voice_new(&fmt, &voice) と枚 3 つ。NOSPC。sndl が開いているかは見ない (呼び手が NOAUDIO を渡す) */
int  aout_room(MAout *a, MPcmOut *o);                  /* sndl_voice_done で返った枚を空きにし、1 枚貸す (作りかけの枚があればその続き)。0 = もう 3 枚積んである (3 枚目も先に作るので、読みに使える時間は約 250 ms) */
int  aout_push(MAout *a, const MPcmOut *o, s64 pts, int eof);  /* 8,192 フレーム未満で eof でなければ、数を控えるだけで出さない (pts は枚が空の時の物を使う)。出す時: 並びが違えば入れ替え → sndl_voice_submit。2 枚たまるか eof で sndl_voice_play (paused の間は呼ばない) */
int  aout_clock(MAout *a, s64 *us);                    /* sndl_voice_pos の枚の番号を sh[] で引く。無ければ last のまま。1 = 全部返った (音の終わり) */
void aout_pause(MAout *a, int on);                     /* on: sndl_voice_stop。off: 鳴らし始めの条件 (2 枚か eof) を満たしていれば sndl_voice_play */
void aout_reset(MAout *a, s64 got);                    /* sndl_voice_reset → 枚を全部回収 (作りかけも捨てる)、last = got、started = done = 0。paused はそのまま */
void aout_close(MAout *a);
typedef struct MVout { GX *g; u32 a, ag, sid, sgen, sw, sh, fmt, cpp, w, h;        /* 画面の番号・大きさ・形式 (GFX2_FMT_*)、絵の大きさ (偶数に切り捨て) */
                       GXRect target; GFX2_VideoAllocation up[2]; u8 up_i, hw;   /* hw = 1: 重ね合わせ。形式 (NV12 か I420) は up[].frame.fmt */
                       u8 *line; u16 *xmap; u8 *out; } MVout;                      /* CPU の道: 画面の形式の 1 行 (w × cpp)、横の対応表、出力の枚 */
int  vout_open(MVout *v, GX *g, const MStream *s);   /* 0 / NOSYS (16 色の画面) / NOSPC / 装置の誤り */
int  vout_show(MVout *v, const MFrame *f);           /* 絵 1 枚を出す (細部 §3-4) */
void vout_close(MVout *v);                           /* OVERLAY_OFF → gfx2_video_free × 2 → free。GX は閉じない */
/* pl_mpeg・h264bsd の面は指すだけ。fr[4]・vout_get・vout_drop は段 7 で足す */
struct Media { Mio f; const MReader *rd; void *rs; MStream st[8]; u32 nst; int ai, vi, full;   /* ai・vi = 選んだ流れ (無ければ -1)。full = fill が 0 を返した時に入らなかった流れ */
    const MDecoder *adec, *vdec; void *ad, *vd; MAout ao; MVout vo; u8 has_ao, has_vo;
    MFrame *wait; s64 next_pts, base_pts, base_time, now; u8 clock;   /* wait = 出し待ちの 1 枚、next_pts = その次の絵の時刻。clock: 0 止めてある、1 音、2 sys_time_now */
    u8 state, paused, a_end, v_end, skip_key;           /* state: 0 開けなかった (情報だけ)、1 開いた、2 再生中、3 終わった。v_end: 1 = put(0) を渡した、2 = 残りも出し終えた */
    u32 flags, shown, dropped; MediaInfo info; };
/* ML/formats.c: 形式を足す時に触る 1 か所。MEDIA_PATENT_ROWS は旗つきの時だけ `&md_h264, &md_aac,` (§6) */
const MReader  *const media_readers[]  = { &mr_mp4, &mr_mkv, &mr_avi, &mr_ps, &mr_ts, &mr_wav, &mr_pull, &mr_raw, 0 };  const MDecoder *const media_decoders[] = { &md_mpv, &md_plm, &md_mpa, &md_ac3, &md_vorbis, &md_flac, &md_adpcm, &md_pcm, MEDIA_PATENT_ROWS 0 };
```
- 宣言はここに全部あるが、コードは使う段で足す (NOSYS のスタブは置かない)。**読む位置** (MP4・MKV・AVI): `fill` は `want` の流れの次の標本から始め、その流れの標本のうち塊の中にある物を全部積む。始めるのは、その置き場に 32 KiB 以上の空きがある時だけ。音と絵が離れて置かれたファイルでも、読んだ塊は使い切ってから替わる。PS・TS の位置は 1 つで、入らない時はその pack の手前で止まり 0 を返す。eof の付いた流れの中身は、積まずに飛ばす。
- **絵の境目** は `media_unit` だけが決める。MP4 などは印 = 1 枚。PS・TS・生の流れは開始符号を 32 bit ずつ探し、時刻は「印の位置から後で最初に始まる絵」に付く。絵の `media_unit` が、使った印の pts を消す (2 度使わない)。GOP の頭で表示番号の基準を進める (`MStream` の `gop_base`・`gop_n`)。時刻の無い絵は、時刻のある絵からの表示番号 (temporal_reference) の差 × 周期で補う。鍵か・参照されるかも、絵の頭を見て `media_unit` が書く。最後の 1 枚は終わりの印で確定する。
- **PCM の並び**: 声が受けるのは両機種とも 16 bit LE (userland/lib/snd/mix.c の `sample` がバイトから組む)。x86 は `le` が 0 でも 1 でも中身が LE なので入れ替えは起きない。G4 は `le` = 1 (WAV) をそのまま渡し、`le` = 0 (ネイティブ = BE) だけ `aout_push` が入れ替える。どちらの機種でも声に渡る時は LE。
### 3-3 持ち主と解放の順
| 物 | 取る所 | 持ち主 | `media_close` での順 |
|---|---|---|---|
| 声と PCM の枚 | `aout_open` (`media_open` の中) | MAout。声に積んだ枚は返るまで触らない | ① `sndl_voice_reset` → `sndl_voice_done` で全部回収 → `sndl_voice_delete` → 枚を free |
| デコーダーの状態 | `open` | デコーダー。面は hold で借りるだけ (段 7 から) | ② `close` (hold を下ろす) |
| 表示用の面 2 枚か出力の枚・重ね合わせ (段 7 から参照の 4 枚も) | `vout_open` (`media_video` の中) | MVout | ③ `vout_close` |
| 読み手の状態 (索引の表)・`extra`・置き場 | 読み手の `open`。置き場は枠 | 読み手 / Media | ④ `rd->close` → 置き場と extra を free |
| ファイル | `media_open` | Mio | ⑤ `sys_close` → Media を free |
| `MUnit` の中身 | `media_unit` | 置き場。絵は `put` が戻るまで有効で、枠はすぐ `mq_eat` する (デコーダーは要る分を `put` の中で写すか読み解く)。音は `audio` が戻ったらすぐ `mq_eat` | — |
| sndl の流れ、GX と画面 | 呼び手 | 呼び手 | `sndl_close` は `media_close` の後。`gfx2_draw_close` は mplay の終わりに 1 回 (FILE ごとには閉じない) |
### 3-4 `media_step` の 1 回 (上から順。進んだ所で 0 を返す)
```
  ai ≥ 0 なら sndl_pump()                       数えない。スレッドの後もそのまま (する事が無ければすぐ戻る) (装置を開いていないと INVAL が返るので、音が無い時は呼ばない)
A 音: aout_room が枚を貸す (作りかけがあればその続き) → media_unit(音) が 1 → adec->audio が n > 0 → mq_eat(n) → aout_push → 0
      media_unit か audio が 0 (もっと要る。半端なバイトが残っていても同じ) → F へ (want = ai。絵より先に読む)
      media_unit が 2 → aout_push(eof) で作りかけの枚を出し、a_end = 1
      pull の流れ (FLAC・Ogg) は media_unit と F を通らない ([段 3 の細部](MEDIA_STAGE3_DESIGN.md) §1)
B 出す: wait があり now ≥ その pts → vout_show → 0
C 絵: wait が無い時だけ。
      ① vdec->get が 1 → wait にして 0
      ② media_unit(絵) が 1 → 遅れの決め (§3-5)。捨てる絵は mq_eat(u.eat) して 0。vdec->put が 0 → mq_eat(u.eat) して 0 (put が 1 なら食べずに 0。次の回に ① から)
         media_unit が 0 → F へ (want = vi)。2 → v_end が 0 なら put(0) して v_end = 1 で 0、1 なら (① で残りが出尽くしたので) v_end = 2
F 読む (want = 「もっと要る」と返った流れ): rd->fill(m, want)。1 → 0。2 → 終わった流れ (PS・TS は全部、ほかは want) に eof を付けて 0
      0 (m->full の置き場に入らない) → full が want 自身か、full の置き場が MEDIA_QMAX 未満 → mq_grow(full) して 0 (取れなければ負)
                                      → そうでなければ want に eof を付けて 0 (片方が来ないファイル、§3-5)
G 全体の終わり (§3-5) なら 1。そうでなければ 2 (wait_ms = 次の絵まで、最長 10)
```
- `put` と `get` は別の回になり、間に頭の `sndl_pump` が入る。F に来るのは want がある時だけなので、置き場が空かどうかは見ない (半端な数バイトが残った音も、途中まで入って満杯になった PS の鍵の絵も、ここで読み足すか伸ばす)。
- **止まらない事の確かめ** (読みだけ): ① 絵 1 枚が 4 MiB を超える → want = 絵で full も絵なので、上限なしで伸びる。② 音が待たれていて、絵の置き場が作りかけの 1 枚で 4 MiB に届いた → 音を終わりにする → 次の回から want = 絵になり ① で進む。③ 絵が待たれていて音の置き場が 4 MiB → 絵を終わりにして音だけ続く。④ どちらも待たれていない (枚が 3 枚積んである・wait が時刻待ち) → F に来ないで G の 2。
### 3-5 時計・終わり・遅れ (決めはこの表だけ)
| 場面 | 決め |
|---|---|
| 時刻の形 | µs の 64 bit。掛ける前に 64 bit にする。**読み手が「最初を 0、跳びは詰める」に直してから渡す** (PS は SCR、TS は PCR が後ろへ戻るか 1 秒を超えて跳んだ所で差を足し引き)。後ろの段に跳びの扱いは無い |
| 音がある | `aout_clock`: `sndl_voice_pos` (userland/lib/snd/pump.c) の枚の番号を表で引き、枚の pts + 位置 × 1,000,000 / hz。番号が表に無ければ直前の値のまま (返却済みの枚・送る前の枚・読みの詰まりがこれで済む)。混ぜ終えて先行している分 (最大約 93 ms) は初めから引かれている |
| 鳴らし始め | 2 枚たまるか、流れの終わり。端数は端数のまま 1 枚で出す (短い音も鳴る)。一時停止の間は鳴らし始めない |
| 読みの詰まり | 何もしない。声は再生中のままなので (userland/lib/snd/mix.c の `sndl_voice_play`。止めるのは `sndl_voice_stop` と `sndl_voice_reset` だけ)、次の枚で自然に続く。その間、時計も絵も止まる |
| 音が先に終わる | 復号の終わり + 枚が全部返った時に、最後の枚の終わりの時刻から `sys_time_now` の時計へ移る |
| 音が無い・音の装置が無い・`-v` | 最初の絵が出し待ちになるまで時計は止めたまま (`clock` = 0)。出し待ちにした時に、その pts と今の時刻を基準にして `sys_time_now` の時計へ。頭へ送った後も同じ。音に触る関数の枝は [段 5・6 の細部](MEDIA_STAGE5_DESIGN.md) §4-5 |
| 絵を出す | 時計 ≥ pts。**出し待ちの絵は遅れていても必ず出す**。垂直同期は待たない |
| 遅れ (解く前に見る) | ① 参照されない絵で、次の絵の時刻も過ぎている → 解かずに捨てる。② 1 秒を超えて遅れた → **絵だけ**控えを空にし、次の鍵の絵まで捨てる。控えから消えた絵も `dropped` に数える。1 枚出すまで控えを空にし直さない。音の流れと読む位置には触らない |
| 鍵の絵から始める時 (②・送る・段 6 からは再生の始め) | 鍵の後、次の参照される絵までに来る参照されない絵も捨てる (前の区間を参照するため) |
| 一時停止 | `aout_pause` (`sndl_voice_stop`)。混ぜ終えた分は鳴り、絵もそこまで進んで止まる。止めている間は枚を積むだけで `sndl_voice_play` を呼ばず (`MAout.paused`)、再開で呼ぶ。音なしの時計は、止める時に `clock` = 0、再開で基準を取り直す |
| 送る | 前へは目標より後の最初の鍵、後ろへは目標より前の最後の鍵 (鍵の間隔が 10 秒より長くても必ず進む)。置き場を空にし (eof も消す)、`flush`、`aout_reset(a, got)` (時計は次の枚が鳴るまで got を返す)。wait を 0、a_end = v_end = 0 に戻し、終わっていたら再生中に戻す。音はその鍵の時刻より手前を捨てる。隠して解く処理は作らない |
| 片方の流れが来ない | 待たれている流れが来ないまま、もう片方の置き場が `MEDIA_QMAX` (4 MiB) に届いたら、待たれている流れを終わりとして扱う (音なら「音が先に終わる」の行、絵なら音だけ続く)。届くまでの読みの間、絵は進まない (4 MiB で 1〜2 秒、見積もり)。送ると元に戻る。待たれている流れ自身の置き場に上限は無い |
| 全体の終わり | 選んだ流れが全部: 入力の終わり → `put(0)` で残りを出す → 枚が全部返る → 最後の絵を 1 周期ぶん見せた。その後 1 を返す。繰り返しは呼び手が `media_seek(m, 0, 0)` で頭へ送る (ライブラリに繰り返しの旗は無い) |
## 4. 絵の道
- **口の事実**: `gfx2_mpeg_items` (sdk/include/os32/os32_gfx2_mpeg.h) が受けるのは逆量子化の**前**の係数で、逆量子化はライブラリがする (GV/mpeg_words.c の `mpeg_iq_words`)。`md_mpv` は逆量子化をしない。
- **道を決める** (`vout_open`、面を取る前に 1 回。途中で替えない): MPEG-2 の時、16×16 の NV12・VRAM の面 1 枚と intra の項目 1 個で `gfx2_mpeg_items` を呼ぶ。`GFX2_HOW_HW` なら装置の道 (面は NV12・VRAM × 4)、そうでなければ CPU の道 (I420・主記憶 × 4)。MPEG-1・H.264 はいつも主記憶。
- **MPEG-2** (`md_mpv`): `put` で絵 1 枚を `GFX2_MpegHead` + 項目 + 係数にする。項目は全部のマクロブロックを並びの順に (飛ばされた物も項目にする。シェーダーの道が絵の全部を求めるため、GV/mpeg_block.c の `gfx2_mpeg_items` の `full`)。`get` で `gfx2_mpeg_items` を 1 回 (場の絵は場ごと) 呼び、表示順に 1 枚返す。参照の 2 枚は hold で持つ。専用回路が断る場の絵は同じ面のままシェーダーが受ける (どちらも `head->dst`・`src` をそのまま使う、GV/mpeg_run.c の `mpeg_run`、GV/mpeg_planes.c の `mpeg_planes`)。シェーダーが断るのは「1 つの項目の 2 口が同じ参照」かつ「絵の中で参照を 2 枚とも使う」時だけ (GV/mpeg_planes.c の `sources`) で、規格の内の絵では当たらない: 2 枚目の場の dual prime は前のこまと今のこまの 1 枚目の場 (別の参照) を指し、同じ参照を指すのは P のこまの絵と 1 枚目の場で、その絵が使う参照は 1 枚。
- **MPEG-1** (`md_plm`): `put` = `plm_buffer_write`、`get` = `plm_video_decode` の面を `MFrame` で指すだけ (写し 0。Cr が先なので cb・cr の順に入れる)。pl_mpeg は表示順で返し、次の絵の開始符号が来るまで出さない (3 枚目を渡した時に 1 枚目)。終わりは包みが補う: `put(0)` で終わりの符号 8 バイトを足し、流れが B で終わる時は最後の参照を包みが返す (細部 §2-3。補わないと最後の絵の下が崩れ、1 枚足りない)。中の時刻は枚数の数えなので使わず、包みが渡した絵の pts を小さい順に付ける。捨てる絵は渡さないだけ。Ra266 で等速に届かなければ MPEG-1 も `md_mpv` に載せる (その時は GV/mpeg_words.c の `mpeg_iq_words` の末尾、空のブロックの扱いの直しが要る)。
- **H.264** (`md_h264`、旗): 長さ欄の幅を avcC から取り (`nal_len`)、NAL の本体だけを `h264bsdDecode` に順に渡す (書き換えない)。出た面を `MFrame` で指す。avcC の profile が 66 でなければ `open` が NOSYS・`MW_PROFILE`。
- **CPU の道** (GV/mpeg_cpu.c、新設 約 320 行。口は変えない): 今は 1 画素ごとに関数を呼ぶ (GV/mpeg_block.c の `restore`)。行ごとに「予測 → 残差の足し → 飽和 → 格納」をまとめる。x86 は MMX で 8 バイトずつ、PowerMac は 32 bit の C (IDCT も、GV/ppc/mpeg_idct_fast.c は今は 0 を返すだけ)。ほかのアプリのための MMX 無しの退避は触らない。
- **出し方**: 重ね合わせ (`GFX2_EXT_OVERLAY_SET`、手本 userland/system/gfxdiag_overlay.h の `overlay_set`) を `check = 1` で NV12 → I420 の順に問う。GeForce は NV12、Rage 128 は VRAM の I420 (主記憶の面は読めない。番地は 16、pitch は 32 と 16 の倍数、sys/dev/video/rage128/r128_overlay.c の `r128_overlay_check`)。352×240 は Y 352・色 192 で満たす。面を替える時に装置が帰線を待つ (平均 約 8 ms)。無ければ自作の行変換 (x86 は MMX で 8 画素ずつ) で出力の枚を作り、画面へ HOSTDATA 1 件 → `gfx2_draw_present` (カーネルのソフトの blit は 1 画素ごとの関数呼び出しなので使わない。細部 §3-4)。主記憶の面は表示用の VRAM 2 枚へ交互に、lock して直に書く (出している面の lock は BUSY になるので必ず 2 枚)。8 bit の画面は固定 216 色 (番号 16〜231) + 4×4 の並びの dither (自作、位相は元の画素の位置)。拡大は画面に収まる最大で、縦横比は `par_n/par_d`。交互走査はこまのまま出す。面が STALE になったら誤りで終わる (全画面の前景 1 本で装置の世代が変わるのは装置の停止だけ)。
- **圧縮のまま渡す道** (段 16、今は NP21/W だけ): `put` = BUFFER の面へ写して `GFX2_VIDEO_INPUT`、`get` = `OUTPUT` を「入力が要る」まで、`put(0)` = `DRAIN`、`flush` = `RESET` (sys/hal/gfx/v2/video_ext.c の `gfx2_ext_video_decode`)。
## 5. スレッドとの関係
- libos32media はスレッドの口を 1 つも知らない。スレッド機能が入ったら、mplay が `sndl_open` の後に `sndl_auto(1)` (TD §9) を呼ぶ 1 行だけ。どちらが先に入っても作り直しは無い。`sys_time_now` は TD でも門の外で、待たずに呼べる。音の余裕は、mplay の開き方 (§2: 周期 512、先行は 48・44.1 kHz で 7、22.05 kHz で 3) で順に約 85・93・93 ms (sys/hal/sound/snd2_caps.c の `snd2_validate_open`)。補充の刻みを引いて約 70 ms (見積もり)。

| スレッド無しで | 場面 (1 回の長さ。実測と書いた物以外は見積もり) |
|---|---|
| 切れない | 音だけの全形式 (20〜40 ms)、HDD と USB 1.1 の読み (11・36 ms)、MPEG-1 352×240、専用回路の MPEG-2 720×480 (1 枚 約 25 ms、読みを除く。出所 §7)、H.264 320×240 |
| 境目 | G4 の CPU の MPEG-2 720×480 (復元 60〜80 ms) |
| 切れる | シェーダーの道の重い絵 (145 ms、実測)、H.264 640×480 (120〜250 ms)、フロッピー・シリアルの大きいファイル。計算が長い物は `sndl_auto` で消え、媒体が遅い物は消えない |
## 6. 既定で組まない部品と文言
| 事 | 決め |
|---|---|
| 切り替え | `MEDIA_PATENT=1` の 1 つ (既定 0 = 入れない)。効くのは `MEDIA_PATENT_ROWS` (formats.c の 2 行)・リンクする物・assets/filetypes の .aac と .m4a だけ。デコーダーや mplay に `#ifdef` を散らさない。表に行が無い `MC_H264`・`MC_AAC` は `MW_NOTBUILT`、ほかは `MW_UNKNOWN` (デコーダーの行に特許の印は持たない)。旗ごとに .o の名前を分ける |
| 腐らせない | ソースは TP/h264bsd・TP/aacdec に置く。両機種の `make all` は 2 本を .o まで組み、`libos32media.a` にも mplay にも入れない。ホストの `media_core` は両方入りで回す。既存の `package_machines` に「旗なしの mplay に 2 本の名前が無い」を 1 行足す |
| CPU の確かめ | `media_open` の頭で `os32_cpu_caps` (sdk/include/os32/os32_cpu.h) を 1 回。x86 で FPU か MMX が無ければ NOSYS (`cpu_ok` = 0)。PowerMac には掛けない |

| 場面 | 文言 (両機種同じ) | 終了値 |
|---|---|---|
| 無い・読めない・種類が分からない / 種類は分かるが解けない | `開けません: %s` / `この形式は再生できません: %1$s (%2$s)` | 1 |
| 旗なしで当たった | `H.264 は、この版には入っていません (MEDIA_PATENT=1 で組むと再生できます)` (AAC も同じ形。両方なら「H.264 と AAC は」) | 1。片方が解ければ流して 0 |
| Main・High | `H.264 は Baseline だけ再生できます` | 同上 |
| MMX か FPU が無い | `この CPU では再生できません (MMX と FPU が必要です)` | 1 |
| 音だけのファイル・CD の像で装置が無い / CD の像に音の曲が無い | `音の装置がありません` / `音の曲がありません。.cue などの記述ファイルがあれば、そちらを指定してください` | 1 |
| 画面が開けない・`media_video` が失敗 | `この画面では動画を表示できません` | 1。音があれば音だけ流す |
| `-v` で音だけの FILE | `絵の流れがありません: %s` | 1 |
| `-a` で絵だけの FILE | `音の流れがありません: %s` | 1 |
| 終わった時 (飛ばした絵がある) | `絵を %u 枚飛ばしました (全 %u 枚)` | 0 |
## 7. 速さ
実測 (Ra266 = Pentium II 266 + GeForce 6200。出所 DS §8):
| 物 | 値 |
|---|---|
| **720×480 の MPEG-2 の動画を 640×480 の画面に、音なし**、I と P だけ、899 枚 (SimpleMPEG、DS §8。動画の大きさは SimpleMPEG の README) | 等速 (899 枚で 29,996 ms、2026-12-30 の SimpleMPEG 3b2d492)。1 枚 = 読み解き 7.7 + 提出 11.5 (最大 30.7) + 表示 5.4 ms。16 MiB を先に読んでから時計を始めたので、続けて読む時間は入っていない |
| 同じ動画を読みながら再生 (先読み 1 MiB、2026-12-31、各 2 回) | **USB 2.0 の USB メモリ: 29,996 ms (等速)**、1 枚 = 読み 3.1 + 読み解き 8.0 + 提出 12.0 + 表示 5.5 = 28.5 ms。**内蔵 HDD: 32,850 ms (27.4 枚/秒)**、1 枚 = 読み 9.2 + 7.8 + 12.0 + 7.3 = 36.3 ms (内訳の和)。ファイルの読みは、再生中の 32 KiB ずつで USB 約 7.8 MB/s・HDD 約 2.6 MB/s、始めに 16 MiB をまとめて読むと USB 約 15 MB/s・HDD 約 2.7 MB/s |
| 720×480 の絵 1 枚の復元だけ (全部に係数 / 予測だけ) | 専用回路 29.9 / 9.1 ms、シェーダー 144.9 / 21.5 ms、今の CPU の道 (面は VRAM) 4,827 / 4,716 ms (DS §8) |
| G4 の絵・NP21/W・音の復号だけの時間・MPEG-1・H.264 | **実測は 1 つも無い**。音の再生全体の時間 (int-1231i、Ra266 / G4) は WAV 10.5 / 10.5 秒、MP3 180.4 / 180.2 秒、CD 10.4 / 10.4 秒 |
- 見積もり (測っていない。各段の受入で実測に書き換える):

| 形式 | Ra266 | G4 400 + Rage 128 (復元は全部 CPU。表示は I420 の重ね合わせ) | 根拠 |
|---|---|---|---|
| 音の全形式 | 届く (CPU の 5〜20 %。AC-3 5.1 は約 2 割) | 届く | ほかの CPU の公開値からの推算 |
| MPEG-1 + MP2、MPEG-2、352×240 | MPEG-1 は境目 (解く 17〜25 + 出す 3〜8 + 音 2〜3 = 23〜36 ms/枚。CPU の道は 33〜49 で届かない見込み)。MPEG-2 は届く | MPEG-1 は境目 (23〜30。帰線待ち 平均 8 を含む)。MPEG-2 は届く | 画素の数の比 |
| MPEG-2 720×480 + AC-3 (DVD 級) | **USB 2.0 は約 27〜28 枚/秒** (実測の 28.5 + AC-3 約 6.7 + 混ぜ 1〜2 = 約 36〜37 ms。まとめて読めば 35 ms)。**内蔵 HDD は約 23 枚/秒** (実測の経過の平均 36.5 + 同じ = 約 44 ms)。23.98 枚/秒の映画は USB 2.0 なら届く。B の絵は未計測。表示の 5.4 は重ね合わせにすると減る見込み | **届かない、10〜14 枚/秒** (読み解き 約 15 + 復元 60〜80 ms) | 実測への足し算 / 推算 |
| H.264 320×240 (旗) | 境目 (15〜25 枚/秒) | 境目 | 公開値: G3 500 MHz でほぼ等速 (別の実装、h264-classic) |
| H.264 640×480 (旗) | 届かない (4〜8 枚/秒) | 届かない | 同上 (G3 500 MHz で 9〜12 枚/秒) |
- NP21/W は段 16 まで CPU の道なので、MPEG-2 は遅い (値は出さない)。届かない時の見え方: 音は切れずに流れ、絵は B の絵が抜けて動きが粗くなる。H.264 は 1 秒を超えて遅れると、次の鍵の絵 (数秒先の事がある) まで絵が止まる。終わった時に飛ばした枚数が出る。
## 8. コマンドと GUI
```
mplay [-i] [-r] [-t 分:秒] [-n 曲[-曲]] FILE...     (userland/cmds/mplay/、新設。build/app.conf は `userland/cmds/mplay 130 524288 gfx`)
  -i 情報だけ出して終わる   -r 繰り返す (並びの最後の次は最初の FILE を開き直す。FILE が CD の像 1 つだけの時は CDP_REPEAT で継ぎ目なし)   -t 始める位置   -n CD の像で鳴らす曲の範囲 (無ければ音の曲を全部。CD の像でない FILE が 1 つでもあれば、鳴らす前に使い方の誤り)。FILE を並べると順に流す
鍵:   空白 = 一時停止・再開   ← → = 10 秒戻る・送る   ↑ ↓ = 音量 ±2 dB   n・p = 次・前 (CD の像では範囲の中の曲。端を越える n は次のファイルか終わり、最初の曲の p はその曲の頭。ほかのファイルでは次・前のファイル、最初のファイルの p は頭から)   q・ESC = 終わる
表示: 音だけ = 1 行を 1 秒ごとに書き換え「名前  01:23 / 04:56  MP3 44.1kHz 2ch 192kbps」。CD の像は名前の後に「曲 05/29」。止めている間は行の頭に「[停止]」。名前はパスの最後の部分だけで、行が 79 桁に収まるように切る (全角は 2 桁)。動画 = 全画面で絵だけ。mplay が最初の動画で画面を開き、同じ大きさの 16 → 32 bit のモードへ替え (取れなければ今のまま)、mplay の終わりまで閉じない。動画の後の音だけの曲の間は画面は黒く、行は出さない。16 色の画面は絵を断り、音があれば音だけ流す (細部 §3-2・§6)
      -i = FILE ごとに 1 行。音だけ「名前  長さ 03:25  MP3 44.1kHz 2ch 192kbps」、CD の像「名前  長さ 52:10  CD 音の曲 28 / 29」(長さは音の曲の和)。名前は 79 桁に収まるように切る。装置は開かない: mplay.h の `int src_media_info(const char *path);` (`media_open` → `media_info` → `media_close`) と `int src_cd_info(const char *path);` (`cd_open` → `cd_toc` → `cd_close`) を使い、失敗の文は開く側と同じ関数で出す。音の曲が無い CD の像は §6 の文で 1。解けない・開けない物は §6 の文を出して次へ進み、1 つでもあれば終了値 1。`-r`・`-n`・`-t` と一緒なら使い方の誤り (終了値 2)。絵の欄 (形式・大きさ・枚数・道) は段 5 で足す
      -a (音だけ、画面は替えない)・-v (絵だけ、音の装置は開かない) は段 5b で足す。-a と -v の両方、-i との組、-v と CD の像は使い方の誤り (細部 §6)
終了値: 0 = 最後まで流れた・q で止めた   1 = §6 の表   2 = 使い方の誤り
輪:   step → 鍵を見る (0 でも 2 でも毎回) → 0 なら続けて呼ぶ → 2 なら表示を直し、sys_yield → sys_halt (CDD §5)
```
- 今ある物: `mucom` (MML から音を作る)・`sndl_test`・`gfxdiag overlay` は変えない。段 17 で cue の MP3・Ogg だけ足す (`mpcm_open/read/seek/close` = 音を PCM で引く口 ML/mpcm.c を、userland/lib/cd/cd_media.c が呼ぶ。`cdimg` に入れる表は `md_mpa` と `md_vorbis` だけ。dr_flac の実装は 1 つの .o にだけ置き、cd_flac.c と段 3 の `md_flac` は宣言を使う。旗は cd_flac.c と共通の lib/dr_flac/dr_flac_os32.h で、CRC は有効 ([段 3 の細部](MEDIA_STAGE3_DESIGN.md) §0・§1))。`cdimg -l` は MP3・Ogg の曲の長さを知るために同じ口を使う。SimpleMPEG は触らない・つながない (`mplay` が .m2v も流す)。
- **CD の像 (U202)**: 拡張子が .cue・.toc・.ccd・.mds・.nrg・.cdi・.gdi と、単独の .bin・.img・.iso・.mdf・.cdr・.toast の FILE は、`media_open` でなく `cd_open` と `cdp_*` (libos32cd) に渡す。単独の像は音の曲を持たないので、上の「音の曲がありません」になる。libos32media は CD を知らない。CD の道は MMX・FPU を使わず CPU も確かめないので、どの機種でも今までどおり鳴る。境目は 1 つ:
```c
/* userland/cmds/mplay/mplay.h。開く側は失敗の文を自分で出して 1、使い方の誤りは 2、成功は 0 */
typedef struct {
    int  (*step)(unsigned long *wait_ms);      /* media_step と同じ戻り値。CD は cdp_pump → sndl_pump。再生中は 2 (wait 0)、終わりは 1、誤りは負 */
    int  (*pause)(int on);
    int  (*skip)(int dir);                     /* +1・-1。1 = 中で移った、0 = 端 (mplay がファイルを替える)、負 = 誤り */
    int  (*seek)(int relative, long ms);       /* 1 = 続行、0 = 次の FILE、負 = 誤り ([段 3 の細部](MEDIA_STAGE3_DESIGN.md) §4) */
    int  (*line)(char *buf, unsigned cap);     /* 表示の「曲 05/29  01:23 / 04:11」か「01:23 / 04:56  PCM …」。毎回書く。前の行と比べて出し直すのは mplay.c */
    int  (*volume)(long cb);
    void (*close)(void);
} Source;
int src_media_open(const char *path, unsigned long flags, Source *s);
int src_cd_open(const char *path, unsigned first, unsigned last, int repeat, Source *s);
```
  `volume` は、CD は `cdp_volume`、ほかは `media_volume`。mplay.c が音量を 0 から −6000 (1/100 dB) の範囲で持ち、↑ ↓ で 200 ずつ動かし、FILE を開くたびに `volume` を呼ぶ (次の曲にも効く)。0 でない時だけ行の尻に「 音量 -4dB」を足す (前の行との比べに含める = 止めている間も変わる)。`sndl_voice_set` の Hz には `ao.fmt.rate` を渡す。鍵の値は less.c と同じ (↑ 0x1E、↓ 0x1F)。`sndl_init` は mplay.c が最初に 1 回、`sndl_open` は `out_open` (§2) だけが呼ぶ。開けなければ、CD と音だけのファイルは `音の装置がありません` で 1。`sndl_close` は開けた時だけ。並びの FILE が開けない時は文を出して次へ進み、1 つでも失敗があれば終了値は 1。続けて開けなかった数が FILE の数に届いたら、`-r` でも 1 で終わる (開けた時に数を 0 に戻す。n・p で移る時も同じ数え方)。止めている間に n・p で FILE が替わったら、再生から始める。終わりは、最後まで流れたら `sndl_close(SND2_CLOSE_DRAIN)`、q・ESC と誤りは ABORT。再生中に失敗した時は `読み出せません: %s` で 1。
- **`cdimg`** (userland/cmds/cdimg.c、cdplay.c を改名): `-l <像>`・`-x <像> <出力.iso>`・`-a <像> <スロット>` だけ。書式・表示・終了値は CDD §4 のまま。sndl と cd_play.c はリンクしない (曲の長さを知るための cd_flac.c は残る)。シェルの `losetup` は `/bin/cdimg.bin` を呼ぶ。`cdplay` の名前は残さない。
- **GUI**: CUI のファイラは assets/filetypes に拡張子の行を足す (.aac・.m4a は旗つきの時だけ)。GUI の端末から起動すると、動画は全画面に切り替わり、終わると GUI に戻る (全画面のアプリの今の形、docs/09_exec.md「実行方式」)。音だけのファイルは端末の中に 1 行。音を持ったままでは別の窓へ移れないのは `mucom` と同じ (docs/09_exec.md「GUI アプリのスロットと譲り合い」)。窓の中の動画は作らない。
## 9. 特許の事実と許諾 (調べた出典の範囲。法律の判断は書かない)
| 形式 | 既定で入るか | 出典にある状況 (地域・日付) |
|---|---|---|
| MP3 / AC-3 / MPEG-2 (絵・PS・TS) | 入る | MP3: 許諾の事業は 2017-04-23 に終了 (Fraunhofer)。AC-3: 2017-03-20 に最後が切れたとの報道。MPEG-2: 米国は 2018-02 に切れ、マレーシアに Systems の 2 件が残る (2026-01 の一覧) |
| H.264 | 入らない (旗) | 日本と欧州は 2025 年に切れ、米国は 2031-05・ブラジルは 2030-11 まで残る見込み (2026-12-19 の一覧)。Baseline だけの状況は未確認。Cisco の肩代わりは Cisco のバイナリだけ |
| AAC-LC | 入らない (旗) | 公式の確認は見つからない。未確認 |
- ソース: TP/<名>/ に置き、README.OS32 に版・SHA-256・切った旗・直した所。build/sources/ownership.mk に「第三者の物」。許諾文は由来ごとに LICENSES/<名>.txt (Apache-2.0 の 2 本は NOTICE も。h264bsd の包みは MIT。pl_mpeg は LICENSE が無いので頭の SPDX の行と作者名を写す)、userland/deploy.yaml で /sys/licenses/ へ。THIRD_PARTY.md の行と合わせて、その部品を入れる段で足す。
## 10. 大きさと RAM (全部見積もり。PowerMac は x86 の約 1.27 倍)
| 物 | x86 | PowerMac | 注 |
|---|---|---|---|
| mplay.bin (既定) / 旗つき | 約 340 / 525 KB | 約 430 / 665 KB | §2 の合計 251 KB (旗の 2 本を除く) + libos32gfx2 の使う分 約 50 KB + sndl の入口・newlib・libm・文言 約 40 KB |
| RAM: 音だけ | 約 0.8 MB | 同じ | 像 + 塊 32 KiB + 置き場 64 KiB (WAV・MPEG 音声の初めの大きさ、印 256 件。FLAC・Vorbis は置き場を取らず、32 KiB の塊から読む) + PCM 192 KiB + デコーダー 200 KiB まで |
| RAM: MPEG-2 720×480、装置の道 | 約 2.8 MB + VRAM 2.1 MB | — | 置き場 576 KiB + 項目と係数 0.6 MiB + gfx2 の中の控え 1 MiB (GV/mpeg_run.c の `RUN_BYTES`) |
| RAM: 同、CPU の道 | 約 3.9 MB + VRAM 1.0 MB | 約 4.1 MB + VRAM 1.0 MB | 主記憶の面 2.1 MB |
| RAM: H.264 320×240 (旗) | 約 3.3 MB | 約 3.5 MB | h264bsd の中の面 約 2 MB |
- ヒープは実行中に `mem_map` で伸びるので (docs/09_exec.md 冒頭の表の「ヒープ」の行)、app.conf の値は初めの分だけでよい。大きい確保は 1 つが領域 1 本で、上限は AS ごとに 32 本 (sys/include/appmem_types.h の `APPMEM_EXTENT_MAX`)。この設計の大きい確保は 15 本前後 (見積もり)。2 時間の MP4 は索引の表が約 6.3 MiB 増える (minimp4 は標本ごとに 12 B 以上)。片方の流れが来ないファイルでは、置き場が 1 つ 4 MiB まで伸びる。必要な分だけ展開する仕組みは作らない (対象は 32 MB 以上の機体)。
## 11. ファイル (自作 計 約 6,400 行、見積もり)
- 新設: sdk/include/os32/os32_media.h、ML/ (media_int.h・media.c・mio.c・mq.c・unit.c・aout.c・vout.c・formats.c・mpcm.c、読み手 `mr_*.c` 8 本、デコーダーと包み `md_*.c` 11 本・mpv_tab.c)、TP/ (minimp3・pl_mpeg・tremor・ogg・ac3・minimp4・nestegg・h264bsd・aacdec。dr_flac は CD が入れる lib/dr_flac/、無ければ段 3 で置く)、GV/mpeg_cpu.c、userland/cmds/mplay/ (mplay.c = 引数・鍵・表示・輪、src_media.c、src_cd.c、mplay.h)、userland/lib/cd/cd_media.c、build/media.mk、LICENSES/<名>.txt、tests/media/media_core.py と tests/support/fixtures/media/、docs/manpages/mplay.1、docs/design/userland/lib/media.md (この設計を畳む先)。段 5・6 で足すのは md_plm.c・vout.c・mr_ps.c (行は細部 §8-1)。
- 既存に足す: GV/mpeg_block.c の `execute`・GV/ppc/mpeg_idct_fast.c (段 9)、build/libs.mk・apps.mk・app.conf、userland/deploy.yaml、build/sources/ownership.mk、assets/filetypes、THIRD_PARTY.md、tests/registry.toml、sdk/README.md。どのファイルをどの段で書くかは §12 の「中身」。
- 検査 `ring3_instructions` の `MMX` の表: MMX を使う関数と、cpuid を展開する `media_open` を名前で足す。MMX の変換は noinline の固有の名前の関数に置く (例 `md_pcm_convert`)。後の段でも MMX の関数を足したら同じ。
- 段 2 で変える所: 新設 lib/media/minimp3/ (minimp3.h・README.OS32)、LICENSES/minimp3.txt、ML/mr_raw.c・md_mpa.c。直す THIRD_PARTY.md、build/sources/ownership.mk、userland/deploy.yaml (/sys/licenses/minimp3.txt)、build/libs.mk の `INC_libos32media`、os32_media.h (`media_volume`)、formats.c、mplay の 3 本と mplay.h、assets/i18n の 2 本、assets/filetypes、docs/manpages/mplay.1、tests/registry.toml の `media_core` の sources。
- 段 4 は lib/media/ac3/ を libac3.a に組み、ML/mr_raw.c と ML/md_ac3.c から使う。許諾文は LICENSES/oxideav-ac3.txt。検査は tests/sound/media_core.py ([段 4 の細部](MEDIA_STAGE4_DESIGN.md) §6)。
- `cdplay` → `cdimg` の改名で追う所 (段 1): build/apps.mk・app.conf、userland/deploy.yaml、userland/shell/cmd_mnt.c、assets/i18n/ja.po・en.po (losetup の文も)、docs/manpages/cdplay.1・losetup.1、docs/06_filesystem.md・07_shell.md・INDEX.md、README.md、THIRD_PARTY.md、sdk/README.md、持越し台帳、CD の票。
## 12. 段 (1 段は半日〜1 日。どの段も両機種の `make all` と、両機種で同じ手順の受入。`media_core` は毎段、場面を足して回す)
| 段 | 動く物 | 中身 (行) | 受入 | 触る検査 (`media_core` のほか) | 読む節 |
|---|---|---|---|---|---|
| 1 | `mplay a.wav`、`mplay a.cue` (CD の像)、`cdimg` | CD の再生を cdplay から移す (src_cd.c)、鍵 (空白・n・p・q)、`-r`・`-n`、改名 (250)。`mio`・置き場 (`mq`)・音の `media_unit`・`aout`・時計・`media_open`・`media_info`・`media_play`・`media_pause`・`media_pos`・`media_step`・`media_close`、WAV と PCM、CPU の確かめ、ビルドと配備、検査の初め (1,150) | 0.1 秒の音と 10 秒の音が最後まで鳴り `echo $?` が 0。無いファイルは文言と 1。CD は CDD §11 の手順 1〜4 (再生は `mplay`、ほかは `cdimg`) | `build_sources`・`src_owner`、`include_layers`・`link_layers`、`package_machines` | 1b・3・6 |
| 2 | `mplay a.mp3` | minimp3、ID3・Xing・VBRI、鍵 (音量)、`-i`、assets/filetypes に .wav・.mp3・.mp2・.cue・.toc・.ccd・.mds・.nrg・.cdi・.gdi (320) | 3 分の MP3 が切れない。止める・再開・次の曲・音量。`-i` の長さが合う | `third_party_licenses`、`c_dialect` | 2・3・8 |
| 3a | 音の送り・ADPCM の WAV | `media_seek`・← →・`-t`・IMA/MS、CD は `cdp_seek_to(lba)` (350)。細部は [段 3 の細部](MEDIA_STAGE3_DESIGN.md) | → で 10 秒進み、位置の表示と音が合う | `media_core` | 段 3 の細部 §3〜§6 |
| 3b | .flac・.ogg | dr_flac・Tremor・pull の道 (300) | .flac・.ogg が鳴り、← → で送れる | `third_party_licenses` | 段 3 の細部 §0〜§2・§4〜§6 |
| 4 | .ac3 | oxideav-ac3 の復号の道を C に、2 ch へ混ぜる (1,230 + 170)。細部は [段 4 の細部](MEDIA_STAGE4_DESIGN.md) | 5.1 ch の素材が 2 ch で鳴る | `third_party_licenses`、`c_dialect` | 2 |
| 5 | .m1v の動画 (音なし) | 5a: pl_mpeg、絵の `media_unit`、絵の出口の CPU の道 (600 + 検査 150)。5b: 画面のモード、重ね合わせ (NV12・I420)、-a・-v (230 + 検査 40)。細部は [段 5・6 の細部](MEDIA_STAGE5_DESIGN.md) | 両機種で全画面に出て、終わると元の画面。1 枚の時間を外から測る | `third_party_licenses` | 細部 §8-5 |
| 6 | .mpg (MPEG-1 + MP2) | PS、音と絵の合わせ、遅れ、終わり (330 + 検査 110)。細部は同じ文書 | 1 秒ごとに光って鳴る素材でずれない。音が短い素材・絵が短い素材が終わる | — | 3-4・3-5、細部 §8-5 |
| 7 | .m2v と、こまの絵の .mpg | `md_mpv` (I・P・B、こまの絵) → 専用回路 (900) | Ra266 で 720×480 が出る。飛ばした枚数の表示 | `gfx2_mpeg_sdk` | 1b・4 |
| 8 | .vob | 場の絵・16x8・dual prime・交互走査、0xBD の AC-3・LPCM (460) | VOB のファイルが音つきで流れ、つなぎ目で止まらない | `gfx2_mpeg_sdk` | 3-5・4 |
| 9 | G4 の MPEG-2 | CPU の道 (GV/mpeg_cpu.c)、主記憶の I420 の面 (340) | G4 で 352×240 が等速。720×480 は枚数を記録 | `gfx2_mpeg_sdk`、`ring3_instructions` (MMX を使う関数の名前、tests/infra/ring3_instructions.py の `MMX`) | 4・7 |
| 10 | 動画の送り・ファイラから開く | PS と生の流れの送り、filetypes、man、§7 の表を実測に (230) | → で必ず先へ進む。GUI の端末から開いて戻る | `package_machines`、`docs_links`・`docs_source_refs` | 3-5・8 |
| 11 | .mp4・.mov | minimp4、流れごとの位置 (190) | 音と絵が交互の物・離れた物の両方 (MPEG-2 + MP3 で) | `third_party_licenses` | 3-2 |
| 12 旗 | .aac・.m4a | aacdec を C に、ADTS (110 + 直し) | 旗つきで鳴る。旗なしは断る文言 | `third_party_licenses`、`package_machines` | 2・6 |
| 13 旗 | H.264 の .mp4 | h264bsd、`md_h264` (170) | 320×240 の Baseline。Main・High は断る文言 | 同上 | 4・6 |
| 14 | .mkv | nestegg + 識別の数行 (170) | MPEG-2 + AC-3、旗つきで H.264 + AAC | `third_party_licenses` | 2・3-2 |
| 15 | .avi・.ts | 自作の読み手 2 つ (540) | MPEG-2 + AC-3 か MP3 | — | 3-2・3-5 |
| 16 | NP21/W で装置に解かせる | `md_hw` (120) | NP21/W で .mpg | — | 4 |
| 17 | CD の cue の中の MP3・Ogg | `mpcm_*`、cd_media.c (120) | `mplay` で cue の MP3 の曲が鳴る | CD の票の検査 | 8 |
- 順: 1 → 2 → 5 → 6 → 7 → 8・9 → 10。3・4 は 2 の後いつでも並列。8 の AC-3 は 4 の後。11〜15 は 10 の後で互いに独立 (12 は 2、13 は 11 の後)。16 は 6 の後、スレッドの実装を待つ段は無い。
## 13. 検査と受入
- **`media_core`** (ホスト、新しい登録検査はこの 1 つ。U156): ライブラリを sndl と gfx2 の代役 (`mucom88_player` と同じ置き方) で組み、試験のファイルを `media_open` → `media_step` で最後まで回す。見る事: 出た PCM のフレーム数と音の高さ (0 を横切る回数)、絵の枚数・時刻の順・色の縞の平均、短い音が鳴って終わる事、音が先に終わるファイルが終わる事、遅らせた時に参照されない絵だけが捨てられ解いた絵は出る事、送った先が鍵の絵である事、開けない時に形式名と理由が引ける事。値は作った時の長さ・高さ・色から出し、ハッシュで固定しない。
- **試験のファイルは自作**: 1 kHz の音と色の縞 64×48 の絵を、PM の機械で形式ごとに作って置く (各 20 KB 以下、作ったコマンドを README に)。WAV・ADPCM と MPEG-1 の I の絵だけの流れは Python で直に書く。段 2 の `media_core` の場面: 1 kHz の MP3 3 本 (固定 + Info + ID3v2・v1、可変 + Xing、札なしの 22.05 kHz 1 ch) で、札の枠を除いた標本の数・高さ (上昇交差)・長さ・名前を見る。受入の長い素材 (3 分の MP3、720×480 の MPEG-2、VOB) はリポジトリに置かない。受入は §12 の列で、利用者の入口 (`mplay`、ファイラ) を通し、枚数と 1 枚の時間は外から測って §7 に書く。
## 14. 未決
無い。設計の途中の問い 5 つは決まった: 言語 = C だけ (MP3 は minimp3)、H.264・AAC = ソースは置き、自分で組む時だけ入る、H.264 = Baseline だけ、MMX・FPU の無い機体 = 断る (CD の像の音楽は鳴る) (以上ユーザー)、窓の中の動画 = 作らない (PM)。
## 15. 確かめた事と、残った未確認
段 4 のホスト照合では AC-3 の素材 4 本と実物 3,003 枠の PCM 数が ffmpeg と一致し、差の RMS は相手の 0.04 % 未満。短い塊は 256 点の定義式で照合した。実物には blksw・dba・dynrng が無く、これらを含む流れと両機種での実音・速さは未確認。

| 設計の時に確かめた事 | 結果 (読んだだけ。組んでいない) |
|---|---|
| mplay のヒープが 8 MiB を超えて伸びるか | 伸びる (`mem_map`、docs/09_exec.md 冒頭の表の「ヒープ」の行)。領域の表 32 本の内に収まるかは見積もり (§10) |
| 場の絵が専用回路からシェーダーへ移る時に同じ面で続くか | 続く (§4) |
| pl_mpeg に 1 枚ずつ渡した時の表示順と時刻 | §4 のとおり。出るのは 2 枚遅れ。終わりの 2 つは包みで補う (PC で 30 枚の素材が 30 枚出た) |
- 残った未確認: G4・NP21/W・音・MPEG-1・H.264 の速さ (実測なし)。h264bsd の PowerPC での動き。aacdec を C に直す手間。nestegg に足す識別の値。AAC-LC と H.264 Baseline の特許の状況。Rage 128 以外の G4 のカード。シェーダーが断る絵は規格の内の流れでは来ない、という §4 の判断はコードの読みと絵の種類の場合分けによる物で、**規格の原文とは照合していない**。
## 16. 確定 (2026-12-31)
確かめで出た直し 11 件を入れて確定した:
1. §3-4 F: 置き場を伸ばす条件を「空の流れがある」から「`media_unit` か `audio` が『もっと要る』と返した流れ (want) がある」に替えた。
2. §3-4 C・§3-3: 順を「`get` → 0 なら渡し済みの絵を `mq_eat` → 次の `media_unit` → `put`」にし、`Media.fed` (渡し済みの印) と `MUnit.eat` を足した。
3. §3-2・§1b: `MPcmOut.le` を足し、並びが違う時だけ `aout_push` が入れ替える。x86 と G4 の両方で声に渡る時は LE。
4. §3-4 A: 8,192 フレーム未満で終わりでなければ枚を出さず、次の `aout_room` が同じ枚の続きを貸す。
5. §3-4 F・§3-5: もう片方の置き場が `MEDIA_QMAX` (4 MiB) に届いたら、待たれている流れを終わりとして扱う。絵 1 枚が 4 MiB を超えても止まらない事を §3-4 に書いた。
6. §3-2・§3-5: `aout_reset(a, got)` が last = got にし、送る時に wait・eof・a_end・v_end・fed を戻す。
7. §3-2・§3-5: `MAout.paused` を足し、止めている間は `sndl_voice_play` を呼ばない。
8. §12: 置き場と音の `media_unit` を段 1 へ (1,150 行・段 2 は 340 行)、VRAM の I420 への送りを段 5 へ (620 行・段 9 は 340 行)。合計は約 6,400 行のまま。段 5 は 5a・5b に割った (細部 §0-12)。
9. cdplay (今は cdimg と mplay、U202) の表を `md_mpa` と `md_vorbis` だけにする (§8) と、鍵の後の参照されない絵を捨てる (§3-5) を入れた。シェーダーが断る絵は規格の内では来ないと判断し (§4 に理由)、段 8 は普通の受入にした (未確認に 1 行)。
10. 削った物: `MDecoder.patent`、`mq_grow` の `need` (いつも 2 倍)、`MEDIA_LOOP` (mplay が終わりで `media_seek(m, 0, 0)`)。
11. 冒頭 (§0) に、ユーザーに必ず伝える 3 つを置いた。
