# mplay の段 3 の細部 (FLAC・Ogg・ADPCM・送り・`-t`)

> 状態: **現行 (2026-12-31)** — [MEDIA_DESIGN](MEDIA_DESIGN.md) の段 3a・3b の細部。骨格は MEDIA_DESIGN、段 3 の決めが違う所はこちらが正。段の状態は票 TASK_MEDIA が持つ。【確】= 実物を読んで確かめた、【未】= §7。

## 0. MEDIA_DESIGN から変えた決め
- pull の読みは `mio_copy` でなく `mio_at` + `memcpy` (`mpull_read`): 既製品は 1〜4 KiB ずつ引くので、`mio_copy` だと `sys_read` もその大きさになる。
- pull の `audio` の戻り値は 1 = 進んだ、0 = 流れの終わり、負 = 誤り。
- pull の流れの Hz・ch・bit 数・長さはデコーダーの `open` が書く。`prepare` は `a_codec`・`a_ch`・`a_hz` を、`adec` が無い時はその場で、ある時は `adec->open` の後 (失敗でも) に写す。
- dr_flac の `DR_FLAC_NO_CRC` を外す: 付けると二分探索の送りが無く、SEEKTABLE の無い FLAC (ffmpeg 製) は送るたびに頭から解く。二分探索は float・double を使うので、「cdimg に浮動小数点を残さない」の条件は外す (アプリでは使ってよい)。
- Vorbis + Ogg の大きさは約 80 KB (表だけで 41 KB)。ADPCM の素材は ffmpeg で作る。

## 1. FLAC (§2 に「FLAC の範囲」として)
- **見分け** (`mr_pull.probe`): 頭が `fLaC` = 100。頭が `ID3` で、札の大きさ (10 + 同期安全の 28 bit、足の印で + 10) の先が 4 KiB の中にあり `fLaC` = 100。札が 4 KiB を超えて見えず、拡張子が .flac = 95 (`mr_raw` の 90 より上)。`OggS` = 100 (§2)。
- **読み手 `mr_pull`** (ML/mr_pull.c): `open` は `nst` = 1、`st[0].pull` = 1、`codec` = MC_FLAC か MC_VORBIS、`container` は `FLAC` か `Ogg` (MReader を 2 つ置かず、`open` が `m->info.container` を書き直す)。`fill`・`seek` は 0 (呼ばれない)。`close` は空。置き場と印は pull では取らない (`prepare` の malloc を `!s->pull` の時だけに)。
- **つなぎ** (ML/mio.c に足す、media_int.h に宣言): `typedef struct { Mio *f; u64 pos; } MPull;`
  `u32 mpull_read(MPull *p, void *dst, u32 n);` 位置から n バイトを `mio_at` + `memcpy` で写す。1 回に取るのは「塊の残り」(位置が塊の外なら 32 KiB) と n と終わりまでの小さい方で、n に届くか終わりまで繰り返す。返すのは写せた数。
  `int mpull_seek(MPull *p, s64 off, int whence);` 0 頭・1 今・2 終わりから。位置を変えるだけで読まない。0〜`size` の外は -1。
  dr_flac の `onRead`・`onSeek`・`onTell` と Tremor の `read_func`・`seek_func`・`tell_func` は、これを各 3 行で包む (`DRFLAC_SEEK_SET/CUR/END` は 0・1・2 に写す【確】cd_flac.c `flac_seek` の 3 つ)。ID3v2 は dr_flac が自分で飛ばす【確】(dr_flac.h「Skip over any ID3 tags」)。尻の ID3v1 は読まれずに終わる (フレームの数で止まる)。
- **実装を 1 つの .o に**: 新設 `lib/dr_flac/dr_flac_os32.h` (旗 `DR_FLAC_NO_STDIO`・`DR_FLAC_NO_OGG`・`DR_FLAC_NO_SIMD`・`DRFLAC_ASSERT(x) ((void)0)` を定義して `dr_flac.h` を引く。旗の置き場はここ 1 か所) と `lib/dr_flac/dr_flac_os32.c` (`#define DR_FLAC_IMPLEMENTATION` + 上の頭、2 行)。libos32cd をリンクするアプリは libdrflac.a も要る (sdk/README.md と CD_IMAGE_DESIGN の書き直し)。build/libs.mk に zlib と同じ形の規則 (`$(LIB_PREFIX)lib/dr_flac/%_prog.o`、`$(LIBDIR)/libdrflac.a`【確】手本は `libzinflate.a` の 12 行)。`APP_GRP_mplay`・`APP_GRP_cdimg` に `libdrflac.a` を足す。cd_flac.c は `#define` 6 行を消して `dr_flac_os32.h` を引くだけ (ほかは変えない)。ML/md_flac.c も同じ頭を引く。`INC_libos32media` に `-Ilib/dr_flac` を足す。README.OS32 の旗の行を直す。
- **開く** (`md_flac.open`): 状態 `{ drflac *dec; MPull io; }` を calloc → `drflac_open(rd, sk, tl, st, NULL)`。0 なら自分で free して OS32_ERR_IO (`開けません`)。`s->hz` = `sampleRate`、`s->ch` = `channels`、`s->bits` = `bitsPerSample` (名前 `FLAC` は読み手の `mr_pull` が付ける)。`close` は 0 を受ける (NOSYS の後も `media_close` が呼ぶ)。
- **受ける範囲**: 1・2 ch、Hz は 1〜192,000 (48,000 超は §2 の `skip`)、ビット数は見ない (dr_flac が開ける 4〜32 bit 全部)。3 ch 以上・192 kHz 超は `why` = MW_UNKNOWN で NOSYS (Hz・ch は書いた後)。Ogg に入った FLAC は断る (§2 の Ogg)。
- **16 bit への直し**: `drflac_read_pcm_frames_s16` (上位 16 bit を取る。24 bit の WAV と同じ切り捨て)。`le` = 0。
- **長さ**: `totalPCMFrameCount` × 1,000 ÷ Hz (64 bit)。ビットレート = ファイルの大きさ × 8,000 ÷ 長さ (札と絵も数える。pull は全部この式)。**0 (不明)** の時は `dur_ms` = `bitrate` = 0 で、鳴らすのは読めなくなるまで。表示は §4。送りは dr_flac に任せ、動かせなければ NOSYS (位置は dr_flac が元へ戻す【確】`drflac_seek_to_pcm_frame` の終わりの回復)。
- **`audio` の約束 (pull)**: `p` = 0・`n` = 0・`eof` = 0 で呼ばれる。1 回 = `drflac_read_pcm_frames_s16` 1 回:
  `want = (SHEET_FRAMES - o->frames) * o->skip` (`SHEET_FRAMES` = 1,024)、`room = (o->cap - o->frames) / o->skip * o->skip`、小さい方を枚の続きへ読む → `o->frames += aout_reduce(dst, got, ch, skip)` → `return got ? 1 : 0`。
  枚の容量は 4,096 フレームなので、`skip` = 4 (192 kHz) でも空の枚から 4,096 入力を 1 回読めば 1 枚になる。終わりの端数 (`skip` 本未満) は `aout_reduce` が捨てる。
- **`media_step` の A の変え方** (media.c。`unit == 2` の塊を `unit == 1` の塊の後ろへ移し、3 行を変える):
  ```
  MUnit u = {0};  int unit = s->pull ? 1 : media_unit(s, &u);              /* 変える */
  if (unit == 1) { u32 before = o.frames;
      int n = m->adec->audio(m->ad, u.p, u.n, s->pull ? 0 : s->q.eof, &o);   /* 変える */
      if (n < 0) return n;
      if (n) { if (!s->pull) mq_eat(&s->q, n);  …samples・next_pts・aout_push は今のまま… }   /* 変える */
      if (s->pull) unit = 2; }                                             /* 足す: pull の 0 = 終わり */
  if (unit == 2) { m->a_end = 1; return aout_push(&m->ao, &o, m->next_pts, 1); }   /* 移す */
  …fill の 4 行は今のまま (pull は来ない)…
  ```
- 速さ: 枚が 8,192 フレームだった版の見積もりで、16 bit 44.1 kHz の 1 枚 約 12 ms、24 bit 192 kHz の 1 回 16,384 入力 約 25 ms + 読み 1 回 (Ra266)【未】。今の 1 枚は 1,024 フレーム。

## 2. Ogg Vorbis (§2 に「Vorbis の範囲」として)
- **Tremor 820fb32 の入れるファイル** → `lib/media/tremor/` (無改変): .c 13 本 block・codebook・floor0・floor1・info・mapping0・mdct・registry・res012・sharedbook・synthesis・vorbisfile・window。頭 15 本 asm_arm (misc.h が無条件に引く【確】misc.h)・backends・block・codebook・codec_internal・ivorbiscodec・ivorbisfile・lsp_lookup・mdct・mdct_lookup・misc・os・registry・window・window_lookup。入れない: 例の 2 本、`config_types.h` (どこからも引かれない【確】)。.c の中の同名の static (`ilog`) があるので 1 つにまとめて組まない。
- **libogg 06a5e02** → `lib/media/ogg/` (無改変): `framing.c`・`bitwise.c`・`crctable.h`・`ogg/ogg.h`・`ogg/os_types.h`。**自作 1 本** `ogg/config_types.h` (`<stdint.h>` の型で `ogg_int16_t`〜`ogg_uint64_t` の 6 行。上流は configure が作る【確】config_types.h.in)。書く側の関数は `--gc-sections` が落とす【確】build/config.mk `PROGRAM_LDFLAGS`。
- **規則** (build/libs.mk、zlib と同じ形): 15 個の .o を `$(LIBDIR)/libtremor.a` に。旗は `$(LIB_FLAGS) -DHAVE_ALLOCA_H -Ilib/media/ogg -Ilib/media/tremor` だけ。`_LOW_ACCURACY_`・`_ARM_ASSEM_`・`HAVE_CONFIG_H` は定義しない。`-w` は付けない (暗黙の宣言の誤りを消さない)。`APP_GRP_mplay` に足す (cdimg は段 17 まで足さない)。
  - 浮動小数点: 無い【確】(tremor/*.c の `float`・`double` は注釈と整数の `_float32_unpack` だけ。`<math.h>` は引くが関数は呼ばない)。64 bit の掛け算 (`MULT32`) と割り算は libgcc。
  - `alloca`: 6 本が計 14 か所で使う【確】。os.h が `HAVE_ALLOCA_H` の時に `<alloca.h>` を引く【確】。最大は sharedbook.c の符号の数 × 8 バイト (8,192 個で 64 KB) で、アプリのスタック 256 KB の内。VLA ではない。
  - バイト順: misc.h は `<sys/types.h>` の `BYTE_ORDER` で `union magic` の並びを選ぶ。両方の newlib は `sys/types.h` → `machine/endian.h` で定義する【確】(読みだけ)。両機種で config は同じ。
- **開く** (`md_vorbis.open`): 状態 `{ OggVorbis_File vf; MPull io; u32 hz, ch; u8 end; }`。`ov_callbacks cb = { rd, sk, 0, tl }` (`close_func` = 0 でよい【確】vorbisfile.c) → `ov_open_callbacks(st, &st->vf, 0, 0, cb)`。0 でなければ free して OS32_ERR_IO。`vi = ov_info(&vf, 0)` の `rate`・`channels` を `s->hz`・`s->ch` と状態へ (名前 `Vorbis` は読み手の `mr_pull` が付ける)。`close` = `ov_clear` + free。開く時の読みは頭・尻・頭の 32 KiB × 3〜4 回 (尻の長さ探し【確】vorbisfile.c)。
- **受ける範囲**: 1・2 ch、1〜192,000 Hz (48,000 超は `skip`)。3 ch 以上は MW_UNKNOWN で NOSYS。
- **長さ**: `ov_time_total(&vf, -1)` (Tremor は ms を返す。鎖は全部の和)。ビットレートは §1 の式。
- **`audio`** (枚が 1,024 フレームに届くまで続けて解く。`ov_read` は 1 回に 1 ブロックぶんしか返さない【確】vorbisfile.c `ov_read`):
  ```
  n = 0; want = (SHEET_FRAMES - o->frames) * skip; room = (cap - o->frames) / skip * skip;
  skipped = 0;
  while (!skipped && !st->end && (n < want || n % skip)) {
      ask = n < want ? room - n : skip - n % skip;  if (!ask) break;           /* 端数は足りない分だけ頼む = 持ち越しの置き場を作らない */
      r = ov_read(&st->vf, (char *)(dst + n * ch), ask * 2 * ch, &link);
      if (r == OV_HOLE) continue;   if (r < 0) return OS32_ERR_IO;   if (!r) { st->end = 1; break; }
      vi = ov_info(&st->vf, -1);   if (vi->rate == st->hz && vi->channels == st->ch) n += r / (2 * ch); else skipped = 1;   /* 違う link は 1 塊捨てて抜ける (鍵と sndl_pump を止めない) */
  }
  o->le = 0;  o->frames += aout_reduce(dst, n, ch, skip);  return n || !st->end;   /* 抜けた時の端数 (skip 本未満) は aout_reduce が捨てる */
  ```
  `ov_read` の出力はネイティブの並びの 16 bit で、切り詰めも中でする【確】(`CLIP_TO_15`)。欠け (OV_HOLE) は飛ばして続ける。
- **鎖 (chained)**: Tremor が link の切り替えを中でする【確】(`_fetch_and_process_packet`)。Hz と ch が最初の link と同じ link は続けて鳴らし、**違う link は鳴らさずに飛ばす** (MP3 の「途中で Hz か ch が変わる枠」と同じ決め)。飛ばした分、位置の表示は遅れる。
- **Ogg の中身の見分け** (`mr_pull.open`): 頭から続く「始まりのページ」(26 バイト目が区切りの数、5 バイト目の bit 1 が立つページ。8 ページまで、`mio_at` の 4 KiB の中) の中身の頭を表で見る: `\x01vorbis` = Vorbis、`OpusHead` = `Opus`、`\x7fFLAC` = `FLAC`、`Speex   ` = `Speex`、`\x80theora` = `Theora`。Vorbis があれば開く (絵と多重の .ogv も音は鳴る。Tremor が Vorbis の流れを選ぶ【確】vorbisfile.c)。絵の欄は書かない (段 5)。**Vorbis が無ければ** `codec` = MC_OTHER、`a_name` = 最初に見つけた名前 (どれでもなければ `Ogg`) → `prepare` が MW_UNKNOWN・NOSYS → 今の文「この形式は再生できません」に名前が入る。新しい文言は無い。
- RAM (見積もり、PCM の枚を除く): 約 0.3 MB【未】。速さ: 枚が 8,192 フレームだった版の見積もりで、44.1 kHz 2 ch の 1 枚 15〜25 ms (Ra266)【未】。

## 3. ADPCM の WAV (§2「WAV の範囲」に足す)
- **`fmt `** (`mr_wav.open`): 形 0x0011 = IMA、0x0002 = MS → `codec` = MC_ADPCM、名前 `IMA ADPCM`・`MS ADPCM`。`fmt ` の中身を丸ごと (20 バイト以上 4,096 以下。外は IO) malloc して `s->extra`・`extra_len` に置く (`media_close` が free【確】media.c)。`s->bits` = 4。
- **読み手の単位**: `Wav` に `stride` (PCM は ch × bits ÷ 8、ADPCM は nBlockAlign) と `spb` (1 塊のフレーム数、PCM は 1) を足し、長さ・送りを 1 つの式にする: フレーム = (位置 − 頭) ÷ `stride` × `spb`。`fill` は時刻を書かず `MP_NOPTS` にする (音の道は置き場の時刻を使わない。`mr_raw` と同じ。今の `stride` の割り算は ADPCM の 1 ch で 0 割りになる)。`stride` と `spb` は ch が 1・2 の時だけ計算する (外はデコーダーの `open` が断る)。`data` は `stride` の端数を捨てる (今の決めのまま)。
- **`spb` は式で出す** (`fmt ` の wSamplesPerBlock は見ない): IMA = (nBlockAlign − 4·ch) × 2 ÷ ch + 1、MS = (nBlockAlign − 7·ch) × 2 ÷ ch + 2。試しに作った物で欄と一致【確】(IMA 1,024 バイト 2 ch = 1,017、MS 1,024 バイト 1 ch = 2,036)。
- **長さ** = 塊の数 × `spb` × 1,000 ÷ Hz、ビットレート = `stride` × 8 × Hz ÷ `spb`。**nAvgBytesPerSec は使わない** (ffmpeg の物は 16,000 と書いてあり実際と合わない【確】)。
- **`fact` は読まない** (知らない塊として飛ばす)。最後の塊の詰め物 (1 塊未満) も鳴る。実測: ffmpeg の IMA は `fact` 44,088 に対し 44 塊 × 1,017 = 44,748 (15 ms ぶん)。切るには復号の側に残りの数と送りの後の位置が要り、仕組みが増えるため。
- **受ける範囲** (`md_adpcm.open`、外は MW_UNKNOWN で NOSYS): 1・2 ch、wBitsPerSample = 4、Hz 1〜192,000、IMA は (nBlockAlign − 4·ch) が 4·ch の倍数で 1 組以上、MS は nBlockAlign > 7·ch・`fmt ` が 22 + 4 × 係数の数 以上・係数の数 ≥ 7、`spb` × `skip` ≤ 8,192 (`ADPCM_BLOCK_MAX`。ADPCM の枚は 9,216 フレームで、作りかけは 1,023 までなので、空きは必ず 8,193 以上あり 1 組は必ず入る)。
- **復号** (ML/md_adpcm.c、自作、状態は塊をまたがない。`flush` 無し): `audio` は **`skip` 塊を 1 組** として、解く塊の数は、入力 (n ÷ stride)・枚の空き (空き ÷ spb)・枚が 1,024 に届くのに要る数 (ceil((1024 − frames) ÷ spb) × skip) の一番小さい物。`skip` の倍数に切り下げ (端数の持ち越しは無い)、eof で入力の残りを全部解ける時だけは `skip` 未満の塊も解く。最後に `aout_reduce` を 1 回。1 組に足りなくて eof でなければ 0 (もっと要る)。返すのは食べたバイト数。`le` = 0。1 標本ずつの口は作らない (塊ごとの内側の輪だけ)。
  - IMA【確】(手本 adpcm-lib.c `adpcm_decode_block`): 塊の頭は ch ごとに 4 バイト (最初の標本 s16 LE、段の番号、0)。続きは ch ごとに 4 バイト (8 標本、下の 4 bit が先) を交互。段の番号は 0〜88 に丸める (断らない)。
  - MS【確】(公開されている別の実装と突き合わせた): 塊の頭は 係数の番号 1 バイト × ch、delta s16 × ch、標本 1 × ch、標本 2 × ch。出す順は 標本 2・標本 1・続き。続きは上の 4 bit が先で ch を交互。予測 = (標本 1 × 係数 1 + 標本 2 × 係数 2) ÷ 256 (0 へ切り捨て) + 符号つきの 4 bit × delta、16 bit に丸める。delta = delta × 表[4 bit] ÷ 256、16 未満は 16。表は 230,230,230,230,307,409,512,614,768,614,512,409,307,230,230,230。係数は `fmt ` の物を使う (試しの物は標準の 7 組【確】)。番号が係数の数以上なら 0 番。
- **形 0x55 (中が MP3) は足さない**。段 3 でも断る (名前は今の `WAV`)。理由: §2 の表に無い、`fill` の時刻・長さ・送りに 3 つ目の枝が要る、素材と場面が 1 つ増える。要る時は MP4 の MP3 (段 11) と同じ「読み手が MC_MPA を名乗る」形で後から 1 段。

## 4. 送り (§3-5「送る」の行と §8 に足す)
- **`media_seek(m, ms, got_ms)` の音だけの手順** (media.c、`state` ≥ 1。3a では `s->pull` の枝を書かない):
  ```
  if (info.dur_ms && ms > info.dur_ms) ms = info.dur_ms;             /* 終わりより後は終わりへ。新しい枚を出さずに 1 に着く */
  us = ms * 1000LL;  s = &m->st[m->ai];
  rc = s->pull ? m->adec->seek(m->ad, us, &got) : m->rd->seek(m, us, us < m->now, &got);
  if (rc) return rc;                                                  /* NOSYS = 動かせない。何も変えていない */
  if (!s->pull) { q.r = q.w = q.mr = q.mw = 0;  q.eof = 0; }          /* 置き場を空に */
  if (m->adec->flush) m->adec->flush(m->ad);
  aout_reset(&m->ao, got);                                            /* 時計は次の枚が鳴るまで got。paused はそのまま */
  m->samples = got * m->ao.fmt.rate / 1000000;  m->next_pts = got;  m->a_end = 0;  if (m->state == 3) m->state = 2;
  if (got_ms) *got_ms = got / 1000;
  ```
  `samples` は出口の Hz (`skip` の後) で数える【確】(media.c `media_step`)。声に混ぜ終えた分 (最大 約 93 ms) は古い音が鳴ってから替わる (直さない)。
- **読み手・デコーダーがする事**:
  | 形式 | する事 | got |
  |---|---|---|
  | WAV (PCM・ADPCM) | `mr_wav.seek`: 番 = us × Hz ÷ 1,000,000 ÷ `spb`、`s->pos` = 頭 + 番 × `stride` (終わりを超えない) | 番 × `spb` の時刻 (PCM は 1 フレーム、ADPCM は塊の境 = 約 0.05〜0.2 秒手前) |
  | MP3 | `mr_raw.seek`: 下の式で `s->pos` を決める (枠の境に合わせない)。`md_mpa.flush` = `mp3dec_init` | 目標そのまま |
  | FLAC | `md_flac.seek`: `drflac_seek_to_pcm_frame(dec, us × Hz ÷ 1,000,000)`。偽なら NOSYS | そのフレームの時刻 (標本まで合う) |
  | Vorbis | `md_vorbis.seek`: `ov_time_seek(&vf, us ÷ 1000)`、0 でなければ NOSYS。`end` = 0 | 頼んだ時刻 (ms に切った us)。`ov_time_tell` は鎖の 2 本目以降で式が誤りなので使わない。ms ≥ 全長なら `ov_pcm_seek(&vf, ov_pcm_total(&vf, -1))` (`ov_time_seek` は全長で断る) |
- **MP3 の位置** (`mr_raw` に状態 `Raw { u64 first, start; u32 total; u8 toc[100], has_toc; }` を足す。`first` = 札の枠の頭、`start` = 最初に鳴らす枠、終わりは今の `m->f.size`):
  - **`Xing` に TOC がある** (`Info` = 固定ビットレートは使わない: 1/256 刻みで粗く、比例の式の方が合う) (札 + 4 の BE32 の bit 2。並びは 枠の数 (bit 0)・バイト数 (bit 1)・TOC 100 バイトの順で、無い欄は詰める): x = us × 25,600 ÷ 長さ (µs)、i = x ÷ 256 (100 以上は終わり)、a = toc[i]、b = i < 99 ? toc[i + 1] : 256、位置 = `first` + `total` × (a × 256 + (b − a) × (x mod 256)) ÷ 65,536。`total` = バイト数の欄 (無ければ 終わり − `first`)。`start` より前なら `start`、終わりより後なら終わり (途中で切れたファイル)。基点は札の枠の頭【確】(vbr.mp3)。
  - **TOC が無い** (札なし・`Info`・VBRI・TOC の無い `Xing`): 位置 = `start` + (終わり − `start`) × ms ÷ `dur_ms`。固定ビットレートはこれで合う。**VBRI の表は読まない** (作れる素材が無く検査できない。ずれは可変の度合いぶん)。
  - 可変の物は、送った後の表示と音が TOC の 1 区間 (曲の 1%) の中でずれる。直さない。
  - **溜め (reservoir)**: `flush` で空になる。送った先の最初の 1〜数枠は溜めが足りず `mp3dec_decode_frame` が 0 標本を返す【確】(minimp3.h `L3_restore_reservoir`)。`md_mpa` は今のまま食べて飛ばす。溜めは最大 511 バイトなので、ビットレートの低い物ほど枠の数が増える (64 kbps の素材で 3〜6 枠)。飛ばした枠の分 (1 枠 26 ms)、鳴る音が表示より先になるのは直さない。枠の頭は minimp3 が続きの枠で確かめて探す (16 KiB の決めのまま)。
- **止めている間の送り**: `aout_reset` は `paused` を変えず、枚は積むだけで鳴らさない【確】(aout.c `start`)。表示は got にすぐ変わる。再開で鳴る。
- **端**: 頭より前は 0。終わり以上は、ライブラリは終わりへ寄せ (上)、mplay は送らずに次の FILE へ移る (下)。終わった後の `media_seek` は再生中に戻る (本文のまま)。長さ 0 の FLAC は端を見ずに dr_flac に渡す。
- **CD** (userland/lib/cd/cd_play.c、sdk/include/os32/os32_cd.h に宣言。KAPI ではない): `int cdp_seek_to(unsigned long lba);` 範囲 (`first`〜`last`) の音の曲のうち `start` ≤ lba < `start` + `length` の曲を探し、無ければ INVAL。あれば `cdp_seek` と同じ順 (`sndl_voice_reset` → `collect` → `player.next` = その曲、`player.lba` = lba → `submit` → 止めていなければ `sndl_voice_play`)。曲の境は気にしない (位置は続きの番号)。`cdp_seek` と同じ所 (声を戻す → `collect` → 曲と lba を置いて `submit`) は内部関数 1 つにする。
  - src_cd.c の `seek`: 目標 = 相対なら今の lba (`cdp_pos`) + ms × 75 ÷ 1,000、絶対なら範囲の最初の曲の頭 + 同じ。範囲の頭より前は頭。範囲の最後の曲の終わり以上は 0 を返す (繰り返しの時も同じ。mplay が開き直す)。音の曲の外 (データの曲・セッションの間) に落ちたら、その後で最初の音の曲の頭。← で前の曲へ入る (曲の頭で止まらない)。表示の曲の番号は `cdp_pos` で自然に変わる (13 セクタ刻み)。
- **境目** (mplay.h の `Source` に足す): `int (*seek)(int relative, long ms);` 1 = 移った (動かせない時も 1)、0 = 終わりを越えた (mplay は n の端と同じく次の FILE へ。`-r` なら並びの頭)、負 = 誤り。src_media.c: 目標 = 相対なら `media_pos` + ms (負は 0)。`dur_ms` があり目標 ≥ `dur_ms` なら 0。`media_seek` の NOSYS は 1。
- **鍵**: ← = 0x1D (10 秒戻る)、→ = 0x1C (10 秒送る)【確】(sys/hal/input/legacy_keymap.c: 0x3b → 0x1d・0x3c → 0x1c、userland/shell/cmd_filer.c `FL_KEY_LEFT`・`FL_KEY_RIGHT`。less.c は ↑ ↓ だけ)。G4 の鍵盤で同じ値が届くかは【未】。押しっぱなし: 矢印を読んだら、同じ矢印が続く間 `kbd_trygetchar` で全部取り出して数え、数 × 10 秒を 1 回で送る。違う鍵が出たらそれは捨てずに次の回の鍵にする。送った回は `rc` が 0 でも行を書く (溜まった鍵で、離した後も送り続けたり表示が止まったりしない)。
- **`-t 分:秒`**: 書式は `分:秒` だけ (分 1〜3 桁、秒 1〜2 桁で 59 まで)。コロン無し・秒が 60 以上・ほかの字は使い方の誤り (2)。`-i` と一緒は 2。`-r`・`-n` とは一緒に使える。2 回書いたら後の物。**効くのは並びの 1 つ目の FILE の最初の 1 回だけ** (1 つ目が開けなくても次へは持ち越さない。p で戻った時と `-r` の 2 周目は頭から)。CD の像では `-n` の範囲の最初の曲の頭から数え、曲をまたいでよい。長さ以上なら鳴らさずに次の FILE へ (終了値は 0)。`0:00` は何もしない。mplay.c の `play` に引数を足し、音量を掛けた後に `s->seek(0, ms)` を 1 回。
- **表示**: 行の形は変えない。**長さが 0 (不明)** の時は `01:23 / --:--`、`-i` は `長さ --:--`、kbps の欄は出さない。使い方の文は `mplay [-i] [-r] [-t 分:秒] [-n 曲[-曲]] FILE...` (en は `[-t min:sec]`)。新しい文言はこの直しだけ。

## 5. 変えるファイル (§11 に「段 3 で変える所」として)
- 新設 (自作): ML/mr_pull.c (75 行)・md_flac.c (65)・md_vorbis.c (85)・md_adpcm.c (110)、lib/dr_flac/dr_flac_os32.h・.c (12)、lib/media/ogg/ogg/config_types.h (10)。
- 新設 (既製品、無改変): lib/media/tremor/ (28 本 + README.OS32)、lib/media/ogg/ (5 本 + README.OS32。README は版・SHA-256・入れたファイル・旗)、LICENSES/tremor.txt・libogg.txt (どちらも COPYING、BSD-3)。
- 直す: ML/media.c (`media_seek`、`media_step` の A、`prepare` の順と置き場、+55)・media_int.h (`MPull`、+6)・mio.c (+22)・mr_wav.c (+45)・mr_raw.c (+45)・md_mpa.c (`flush`、+6)・formats.c (`&mr_pull` を `&mr_raw` の前、`&md_adpcm, &md_flac, &md_vorbis`)、userland/lib/cd/cd_play.c (+20)・cd_flac.c (−6)、sdk/include/os32/os32_cd.h (+1)、userland/cmds/mplay/ の 4 本 (+75)、build/libs.mk (規則 2 つと `INC_libos32media` に `-Ilib/dr_flac -Ilib/media/ogg -Ilib/media/tremor`)・apps.mk (`APP_GRP_mplay`・`APP_GRP_cdimg`)、build/sources/ownership.mk、userland/deploy.yaml (/sys/licenses/tremor.txt・libogg.txt)、THIRD_PARTY.md (2 行足し、dr_flac の行の旗と置き場を直す)、lib/dr_flac/README.OS32、assets/filetypes (.flac・.ogg・.oga)、assets/i18n/ja.po・en.po (使い方の 1 文)、docs/manpages/mplay.1 (形式・鍵・`-t`)、CD_IMAGE_DESIGN (3a: `cdp_seek_to` の 1 行。3b: dr_flac の旗・CRC・libdrflac.a・cdimg の浮動小数点の条件)、sdk/README.md (3b: libdrflac.a)、tests/registry.toml の `media_core` (sources に lib/dr_flac・lib/media/tremor・lib/media/ogg、expect、変異)、tests/sound/media_core.py と tests/support/fixtures/media/ (player.c・README.md・素材)。os32_media.h は変えない (`media_seek` は宣言済み【確】)。KAPI・ABI は変えない。
- 大きさ (x86、見積もり【未】): mplay.bin + 約 88 KB (Tremor + libogg 80、ADPCM 2、dr_flac の CRC と二分探索 3、ほか 3)。cdimg.bin + 約 3 KB。PowerMac は 1.27 倍。自作 約 650 行、検査 約 200 行。RAM: FLAC は普通 40 KB (ブロック 4,608 × 2 ch × 4 バイト)、最悪 0.5 MB。

## 6. `media_core`・素材・変異・段の割り方 (§13 に足す)
- **素材 6 本** (PM が作る。各 20 KB 以下。矩形波は Python で WAV に書いてから ffmpeg に渡す。括弧は試しに作った大きさ):
  | ファイル | 中身 | 作り方 |
  |---|---|---|
  | tone.flac | 16 bit・44.1 kHz・2 ch・1 kHz の矩形波 0.25 秒 | `ffmpeg -i a.wav -frame_size 1152` (PADDING 8 KB は付いたまま。20.4 KB) |
  | hi.flac | 24 bit・96 kHz・1 ch・1 kHz の矩形波 0.125 秒 | `-c:a flac -sample_fmt s32` (19.3 KB) |
  | sine.ogg (8.3 KB) | Vorbis・44.1 kHz・2 ch・1 kHz の正弦波 2 秒 (88,200 フレーム) | `-f lavfi -i sine=… -ac 2 -c:a libvorbis -q:a 0` |
  | mono.ogg (4.3 KB) | Vorbis・22.05 kHz・1 ch・1 秒 (鎖の 2 本目だけに使う) | 同上 `-ac 1` |
  | ima.wav (11.4 KB) | IMA・11,025 Hz・2 ch・525 Hz の矩形波 1 秒 (11 塊 × 1,017) | `-c:a adpcm_ima_wav` |
  | ms.wav (11.4 KB) | MS・11,025 Hz・1 ch・同 2 秒 (11 塊 × 2,036) | `-c:a adpcm_ms` |
  検査が自分で作る物 (置かない): ID3v2 (10 + 100 バイト) を頭に足した tone.flac、STREAMINFO の ch を 6 に書き換えた tone.flac、`OpusHead` の 1 ページだけの Ogg、sine.ogg + mono.ogg をつないだ鎖。
- **場面** (値は作った時の長さ・高さから出す。ハッシュは使わない):
  1. tone.flac: フレーム数・上昇交差・名前 `FLAC`・`container` `FLAC`・長さ。ID3 を足した物も同じ結果。
  2. hi.flac: 声は 48 kHz、フレーム数は元の半分、高さ 1 kHz (24 bit → 16 bit と `skip` 2)。
  3. 6 ch の tone.flac: NOSYS・MW_UNKNOWN・`a_ch` 6・名前 `FLAC`。`OpusHead`: NOSYS・名前 `Opus`・`container` `Ogg`。
  4. sine.ogg: 88,200 フレーム・1 kHz・名前 `Vorbis`・長さ 2,000 ms。鎖: 88,200 フレームで終わる (違う Hz の link は鳴らない)。
  5. ima.wav・ms.wav: フレーム数 = 塊 × `spb`、525 Hz の上昇交差と振れ幅、名前、長さ。
  6. 送り (WAV 16 bit・ima.wav・cbr.mp3・vbr.mp3・tone.flac・sine.ogg、各 1 回): 途中で長さの半分へ → `got`、直後の `media_pos`、その後に出たフレーム数 = 全体 − got ぶん (PCM・FLAC・Vorbis は一致、ADPCM は塊の境、MP3 は残りの枠の数の − 8〜+ 2 枠: 位置のずれ ± 2 と、溜めが足りずに鳴らない枠 6 まで)、1 枚鳴った後の `media_pos` が got より先。
  7. 止めている間の送り (再開まで鳴らさない・位置は got)、終わった後の `media_seek(0)` (全部がもう 1 回出る)、終わりより後 (got = 長さ、新しい枚を出さずに 1 に着く)。WAV で各 1 回。
  8. `mplay` の引数: `-t 1:60`・`-t 90`・`-i -t 0:01` が 2。
  CD の送りと鍵はゲスト受入 (§12 の列のまま。CD のライブラリにホストの検査は無い【確】)。
- **変異 2 本**: ① media.c の `m->samples = got * …` を `m->samples = 0` に → 場面 6 の「1 枚鳴った後の位置」。② md_vorbis.c の link の Hz・ch の比べを外す → 場面 4 の鎖のフレーム数。(① は 3a、② は 3b。)
- **段**: 3a → 3b。線は「既製品を足すか」。`media_seek` の pull の枝と `MDecoder.seek` を呼ぶ所は 3b で足す。
  - **3a** (自作 約 350 行): `media_seek` の枠、WAV・MP3 の送り (TOC)、ADPCM の WAV、`cdp_seek_to`、鍵 ← →、`-t`、`--:--` の表示、使い方の文、説明書。素材 ima.wav・ms.wav、場面 5・6 (WAV・ADPCM・MP3)・7・8、変異 ①。動く物: .wav・.mp3・CD の像で ← → と `-t`、ADPCM の WAV。触る検査は `media_core` だけ。
  - **3b** (自作 約 300 行 + 取り込み): `MPull`、`mr_pull`、`md_flac`、`md_vorbis`、`media_step` と `prepare` の pull の枝、dr_flac を libdrflac.a へ (P4)、Tremor・libogg、許諾・配備・filetypes。素材 4 本、場面 1〜4・6 (FLAC・Ogg)、変異 ②。動く物: .flac・.ogg と、その送り。**最初に両機種で libtremor.a・libdrflac.a を mplay にリンクする所まで確かめてから書く** (§7 の 1)。触る検査は `third_party_licenses`・`build_sources`・`src_owner`・`c_dialect`。

## 7. 未確認
1. Tremor・libogg が両機種で誤りなく組めるか、libdrflac.a・libtremor.a の置き方を登録検査が通すか (3b の最初に確かめる)。
2. Ra266・G4 で 1 枚が 70 ms に収まるか (Vorbis、FLAC の 24 bit 96・192 kHz) と、送りにかかる時間 (Vorbis は 0.15〜0.5 秒の見積もり)。
3. G4 の鍵盤で ← → が届くか (コードの上では届く)。
4. 大きさと Vorbis の RAM の見積もり。
5. SEEKTABLE のある FLAC の送りと、4 KiB を超える ID3v2 を頭に持つ .flac (素材に無い)。
