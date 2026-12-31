# mplay の段 12・13・17 の設計 (AAC-LC の音・H.264 Baseline の絵 = 旗つき、CD の cue の中の MP3・Ogg)
> 状態: **現行 (2027-01-01)** — 設計を確定した (起草 r1 → 独立レビュー → PM の採否を畳んだ物)。実装はまだ。段の状態は票 TASK_MEDIA が持つ。[MEDIA_DESIGN](MEDIA_DESIGN.md) (MD) の段 12・13・17 の細部で、違う所はこちらが正。[段 11 の細部](MEDIA_STAGE11_DESIGN.md) (S11) の続き。基点は段 11a・14・15a まで入った版 (段 11b・15b はまだ)。
> 略号: ML = userland/lib/media、TP = lib/media/<名>、MP = userland/cmds/mplay。印: 【確】= コードを読んだ・PC で動かして確かめた、【見】= 見積もり、【未】= §12。OS32 のソースは「パス + 関数名」で指す。手本の行番号は h264bsd 42bcb5d・aacdec (AOSP android-4.1.2_r1) の物。
> 前提: 前景 1 本・協調切替、前の版との互換なし、装置の故障・悪意への手当てなし (途中で切れたファイル・追いつかない機械は普通に起きる)、整数演算だけ、U204。KAPI (v130)・`MReader`・`MDecoder` の形は変えない。公開の口に足すのは `MW_SIZE` (os32_media.h) と `cd_track_path` (os32_cd.h) の 2 つ。GPL・LGPL の実装、h264-classic の `avcdeclib/`、SimpleMPEG、docs/archive は開いていない。
## 0. r1 → final の変更
| ID | 変えた事 (どれも枝のコードで確かめた【確】) | 節 |
|---|---|---|
| P1-1 | ML/media.c `prepare` の絵の枝は `open` が負なら全体を返していた → NOSYS は理由を書いて続ける (音と同じ)。NOSPC は今のまま全体を返す。`md_h264` の `open` は失敗の時に自分で解放する | §5-1 |
| P1-2 | 旗を替えても mplay.elf が組み直されない (リンクの前提に旗が無い) → `config/media-patent.flags` を前提に足す。記号の検査は mplay.elf を `nm` で見る make の規則 | §5-2 |
| P1-3 | `ALL_LIB_ARCHIVES` に入れた .a は build/sdk.mk が SDK に写す → `libos32mediapat.a` は `libs:` の前提にだけ足す。配る物の置き場ごとの確かめを足した | §5-2・§5-3 |
| P1-4 | ML/mr_mkv.c `mkv_fill` は絵の最初の塊の前に `extra` を付け、レースをまとめて 1 印にする → `extra` は `cut` = 1 の時だけ、`cut` = 3 は枠ごとに印。`mkv_track` が `cut` = 3 を入れる | §5-1 |
| P2-1 | `extra_len` < 2 の AAC は NOSYS・名前 `AAC` | §3-3 |
| P2-2 | `period` を決めた所 (`md_h264` の `open`・`mr_mp4`) で `fps1000` も書く | §4-2・§5-1 |
| P2-3 | 素材: 屑は頭でなく途中に入れる (見分けは頭を見る)。HE-AAC の印は設定の全体を作り直す (並びが変わる)。`nal_ref_idc` を 0 に書き換える素材は作らない (§13) | §8 |
| P2-4 | 外の曲のパスは写して持つ。`cd_open` が失敗した像は 1 項目のまま。src_cd の `skip(-1)` は「同じ cue から展開した前の項目がある時だけ」先頭の曲で 0 を返す | §6 |
| P3-1 | `FILE "x.mp3" WAVE` も、RIFF でなければ外の曲 (`cd_wave_open` が NOSYS を返す) | §6 |
| P3-2 | H.264 は鍵 (IDR) の絵を渡したらすぐ `skip_key` = 0 (B の絵が無いので、鍵の直後の絵を捨てない) | §5-1 |
| P3-3 | 断りの名前を種類の名に (`AAC Main`・`AAC 5.1ch`)。大きすぎる H.264 は名前 `H.264` のまま、上限を書いた文。新しい文は 2 つ (en.po・ja.po) | §5-4 |
| P3-4 | NAL を渡す前に尻の 0 を落とす (手本 h264bsd_byte_stream.c `h264bsdExtractNalUnit` の 216〜219 行は `00 00 00` を誤りにして NAL ごと捨てる) | §4-2 |
| 削-1・2 | 旗なしの player の記号の検査は置かない。`md_h264` の時刻の控えは 16 件 → 2 件 (番号 & 1。flush をまたいでも合う事を PC で確かめた) | §5-2・§4-2 |
| 削-3 | 段 17 は一番小さい形: 外の曲は TOC に載せない。`cdimg`・`CD_Track`・`cd_track_add` は変えない (r1 は TOC に載せて `cdimg -l` に出した) | §6 |
| U204 | h264bsd の 1 画素ずつ計算する輪は上流のまま入れる (PM 決定)。置き換えは §9 | §4-1 |
| TS | 段 15a (.ts) が入ったので受け方を決めた: AAC (ADTS) は 12b、H.264 は 13c で**受ける** (約 35 行)。境目は「PES 1 つ = 絵 1 枚」(`cut` = 2 の意味を替え、開始符号で絵を切る約 30 行は作らない)。LATM (0x11) は断る | §4-5 |
| 追 | r1 の後に確かめた事: `h264bsdExtractNalUnit` の置き換えを実際に書き、11 本で上流と全バイト一致。`open` で SPS だけから大きさを読む手と `flush` の手順が動く。`pv_audio_type_defs.h` の 4 行で 67 個が両機種で旗なしに組める | §3-1・§4 |
## 1. 実物の確認と、親の設計との違い (手本 2 本を別の場所に写し、ホスト x86-64・i386-elf-gcc・powerpc-elf-gcc + qemu-ppc の利用者モードで組んで動かした。素材は ffmpeg の実行ファイル)
| # | MD・S11 の決め | 実物【確】 | この設計 |
|---|---|---|---|
| 1 | aacdec を「C に直す」(110 KB) | LC に要るのは復号の 141 個中 **.cpp 67 個 + ヘッダ 108 個** (リンクの map でたどった)。C++ の物は `bool` の類、型名のキャスト 1 か所、外に実体の無い `__inline` 33 か所だけ。.o の合計は **66.3 KB (i386)・80.8 KB (PowerPC)**。浮動小数点の命令は 0、64 bit の掛け算は 1 命令 (`imul`・`mulhw`) で libgcc を呼ばない | 名前を .c に替え、直しは §3-1 の 4 種 (約 45 行) |
| 2 | (記述なし) | aacdec はビッグエンディアンで音が違う (16 bit 2 個を 32 bit 1 個で読む所が 2 関数。qemu-ppc で 96 % の標本が不一致) | 6 行直す。直した物は 5 本で x86 と全標本一致 |
| 3 | AAC の ch は設定を渡せば分かる | `PVMP4AudioDecoderConfig` は `encodedChannels` にいつも 2 を書く。5.1 を渡すと枠の同期を失って屑を出す | ch と Hz は `md_aac` が設定から読み、3 ch 以上は開く前に断る |
| 4 | NAL を `h264bsdDecode` に渡す (書き換えない) | `h264bsdExtractNalUnit` は 03 を**入力の上で詰める**。同じ NAL をもう一度渡す時 (`readBytes` = 0) は番地が同じなら抜き出しを飛ばす | 「置き場の中をその場で詰める」に改める (害は無い: `put` が戻ると枠が `mq_eat` する)。`extra` の SPS・PPS は写しを渡す |
| 5 | PowerPC の直しは h264-classic が手本 | 直しは要らない (qemu-ppc で 3 本の全画素が x86 と一致)。ffmpeg の復号とも全バイト一致 (4 スライス・参照 5 枚も) | h264-classic は開かない |
| 6 | H.264 の RAM は 320×240 で約 2 MB、75 KB | 並べ替えなしでは面は参照の枚数 + 1 枚。確保の実測: 320×240・参照 3 枚 = 551 KB、640×480・参照 3 枚 = 2.16 MB、参照 1 枚 = 1.24 MB。.o は 90.7 KB (i386)・105.4 KB (PowerPC)。スタックは 1 関数 最大 約 2 KB | MD §10 の行を直す |
| 7 | Main・High は profile で断る | SPS の読みは 66 以外も通す (Main は PPS、High は SPS で誤りになり、絵が 1 枚も出ない) | `md_h264` の `open` が profile の 1 バイトを見る |
| 8 | MP4 は続いた標本を 1 印にまとめる。`cut` = 0 は置き場の全部が 1 単位 | ML/mr_mp4.c `mp4_fill` はその通り。生の AAC と H.264 は枠の境目を流れの中に持たない。`mr_mp4` は H.264 の `w`・`h`・`period`・`fps1000` を入れない。ML/mr_ts.c は H.264・AAC に名前だけを入れ (`extra` なし・`cut` = 0)、印は PES ごと | `cut` = 3「印 1 つ = 1 単位」と、`cut` = 2「同じ。ただし次の印が来るまで待つ」(§5-1) |
| 9 | 旗なしの検査は `package_machines` | その検査は荷物の計画だけを見て実行像を見ない | make の規則で見る (§5-2)。.aac・.m4a の filetypes はいつも載せる |
| 10 | 段 17: `mpcm_*` を libos32cd が呼ぶ | 今は cue に MP3・OGG の FILE が 1 つあると userland/lib/cd/cd_cue.c `parse` が像の全部を NOSYS にし、データの曲も読めない。単独の MP3・Ogg は mplay がもう鳴らす | libos32cd では復号しない (§6) |
| 11 | Apache-2.0 の 2 本は NOTICE も | NOTICE があるのは aacdec だけ。h264bsd は LICENSE.md 1 枚 (Apache-2.0 の表示 + 包みの MIT) | §8 の末尾 |
## 2. データの流れ (音 44.1 kHz・128 kbps、絵 320×240・500 kbps・30 枚/秒での量【見】)
| 通す所 | 1 回の量 | 単位と回数 | 写し |
|---|---|---|---|
| .aac: ファイル → 置き場 | 32 KiB | `sys_read` 1 回 (約 2 秒に 1 回)。今の ML/mr_raw.c `fill` のまま、印は窓ごとに 1 つ | 0 |
| MP4・MKV の AAC・H.264 → 置き場 | 1 標本 (音 約 370 B、絵 約 2 KB、鍵の絵 10〜20 KB) | `mx_push` = `memcpy` 1 回 + 印 1 つ。音 43 回/秒・絵 30 回/秒。`sys_read` は 32 KiB の窓ごと (今のまま) | 1 |
| .ts → 置き場 | 束 1 つの中身 (184 B 以下) | 今の ML/mr_ts.c `ts_fill` のまま (束ごとに `memcpy`、印は PES ごと)。変えない | 1 |
| 置き場 → aacdec | 1 枠 (ADTS は頭 7・9 バイトを飛ばす) | その場で読む。ビットは 32 bit に組んで読む (可変長の符号 = 例外)。同期を失った時だけ `memchr` で 0xFF を探す | 0 |
| aacdec → PCM の枚 | 1,024 フレーム | 係数は 32 bit、PCM は 16 bit の単位で枚の続きへ直に書く。状態 48,680 B は `open` で 1 回 | 0 |
| 置き場 → h264bsd | NAL 1 つ | その場。`00 00 03` は 32 bit ずつ探し、あった NAL だけ `memmove` で詰める | 0 |
| h264bsd: 符号 → 画素 | 絵 1 枚 (MB 300 個) | 符号は 1 つずつ (例外)。MB の書き出しは上流が 32 bit ずつ。**補間・逆変換・境目のぼかしは 1 画素ずつの C (上流のまま。PM 決定、§9)** | 0 |
| 面 → 画面 | 絵 1 枚 | 今の ML/vout.c のまま (`pl`・`pitch` だけを見る【確】) | 1 / 2 |
| cue の外の曲 | — | libos32cd を通らない。mplay が `media_open` する | — |
## 3. 段 12: AAC-LC
### 3-1 取り込み (TP/aacdec、AOSP android-4.1.2_r1 の frameworks/av/media/libstagefright/codecs/aacdec、Apache-2.0)
- **置く物**: 下の 67 個を .c の名前で。ヘッダは `gcc -MM` で出る 108 個だけ。旗は立てない (`AAC_PLUS`・`HQ_SBR`・`PARAMETRICSTEREO`・`PV_ARM_*` なし)。SoftAAC*.cpp・Android.mk は置かない。
  apply_ms_synt, apply_tns, byte_align, calc_gsfb_table, decode_huff_cw_binary, deinterleave, digit_reversal_tables, esc_iquant_scaling, fft_rx4_long, fft_rx4_short, fft_rx4_tables_fxp, find_adts_syncword, fwd_long_complex_rot, fwd_short_complex_rot, gen_rand_vector, get_adif_header, get_adts_header, get_audio_specific_config, get_dse, get_ele_list, get_ga_specific_config, get_ics_info, get_prog_config, get_pulse_data, get_tns, getfill, getgroup, getics, getmask, hcbtables_binary, huffcb, huffdecode, hufffac, huffspec_fxp, imdct_fxp, infoinit, intensity_right, inv_long_complex_rot, inv_short_complex_rot, iquant_table, long_term_prediction, long_term_synthesis, lt_decode, mdct_fxp, mdct_tables_fxp, mix_radix_fft, ms_synt, pns_corr, pns_intensity_right, pns_left, pulse_nc, pv_normalize, pvmp4audiodecoderconfig, pvmp4audiodecoderframe, pvmp4audiodecodergetmemrequirements, pvmp4audiodecoderinitlibrary, pvmp4audiodecoderresetbuffer, q_normalize, set_mc_info, sfb, tns_ar_filter, tns_decode_coef, tns_inv_filter, trans4m_freq_2_time_fxp, trans4m_time_2_freq_fxp, unpack_idx, window_tables_fxp
- **直す所は 4 種だけ** (README.OS32 に一覧、直したファイルの頭に「OS32 で直した」の 1 行 = Apache-2.0 4 条 b)。①〜③ で 67 個が両機種の `-Werror=implicit-function-declaration -Werror=implicit-int -Werror=vla` で誤り 0【確】。`-Wall` の警告は 5 件 (直さない)。
  ① pv_audio_type_defs.h の `#include <stdint.h>` の次に 4 行: `#include <stdbool.h>`、`#define OSCL_IMPORT_REF`、`#define OSCL_EXPORT_REF`、`#define OSCL_UNUSED_ARG(x) (void)(x)`。② get_audio_specific_config.c の `(eMP4AudioObjectType)` を `(tMP4AudioObjectType)` に (1 か所)。
  ③ getbits.h (4)・pv_normalize.h (2)・fxp_mul32_c_equivalent.h (27) の `__inline` を `static inline` に (C では外に実体が無くリンクで落ちる)。
  ④ trans4m_freq_2_time_fxp.c の長い窓の枝 (上流の .cpp の 669・670・679 行と 1672・1673・1685 行) で、32 bit で読む 3 つの値 (`*(pFreq2T++)`・`*(win++)`・`*(pFreq2T_2++)`、計 6 か所) を、`__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__` の時だけ上下 16 bit を入れ替えてから使う (`static inline` の関数 1 つ。マクロにすると `++` が 2 回効く)。
- LTP・ADIF・ADTS の上流の読み (11 個、約 9 KB) は呼ばれない。上流を削らずに残し、リンクの `--gc-sections` に任せる。U204: 輪は 32 bit の係数と 16 bit の PCM の単位で、直しは要らない。
### 3-2 呼ぶ口と量【確】
- 口: `PVMP4AudioDecoderGetMemRequirements` → `PVMP4AudioDecoderInitLibrary(&ext, mem)` → `PVMP4AudioDecoderConfig(&ext, mem)` (設定を `pInputBuffer`・`inputBufferCurrentLength` に) → 枠ごとに `PVMP4AudioDecodeFrame(&ext, mem)` → `PVMP4AudioDecoderResetBuffer(mem)`。中で確保しない。状態は 48,680 B (i386)、スタックは 1 関数 160 B 以下。
- 1 枠: 入力 = 生の 1 枠 (`inputBufferUsedLength` = `remainderBits` = 0、`inputBufferMaxLength` = 0)。出力 = `pOutputBuffer` へ 1,024 フレーム × `desiredChannels` の 16 bit (交互、機種の並び)。`outputFormat` = `OUTPUTFORMAT_16PCM_INTERLEAVED`、`aacPlusEnabled` = `repositionFlag` = false、`pOutputBuffer_plus` = `pOutputBuffer` + 2,048 (旗なしでは書かれない)。0 = 成功。
- 照合: ffmpeg の復号との差の RMS が 1 未満 (16 bit、雑音の代入 PNS を切った素材)。PNS を使う流れは乱数が違うので合わない (正常)。ADTS と生の 1 枠で PCM は全バイト一致。`desiredChannels` = 1 は 1 ch で出る。96・8 kHz も解ける。
### 3-3 `md_aac` (ML/patent/md_aac.c、約 125 行)
- **渡し方は生の 1 枠に 1 本化**。読み手はどの入れ物でも `extra` に設定 (AudioSpecificConfig) を入れる。ADTS の流れ (.aac・.ts) は読み手が最初の頭から 2 バイトを作る (`extra[0]` = 2 << 3 | Hz 番号 >> 1、`extra[1]` = Hz 番号 << 7 | ch << 3)。`s->cut` が 3 なら「渡された分 = 1 枠」、0 なら ADTS の頭を自分でたどる。
- **`open`**: 種類 = `extra[0]` >> 3、Hz 番号 = (`extra[0]` & 7) << 1 | `extra[1]` >> 7、ch の欄 = (`extra[1]` >> 3) & 15。断る物は NOSYS・`MW_UNKNOWN` で、名前を `m->info.a_name` に書く: `extra_len` < 2・Hz 番号 ≥ 12・ch の欄 0・`Config` の失敗 (960 フレームの枠など) → `AAC`。種類 1・3・4 → `AAC Main`・`AAC SSR`・`AAC LTP`、2・5・29 以外の残り → `AAC`。ch の欄 3〜7 → `AAC 3ch`・`AAC 4ch`・`AAC 5ch`・`AAC 5.1ch`・`AAC 7.1ch` (`s->ch` に 3・4・5・6・8)。種類 5・29 は名前を `HE-AAC` にして **LC の部分だけ鳴らす** (上流は旗なしだと `upsamplingFactor` を 1 のままにする【確: get_audio_specific_config.c の `#ifdef AAC_PLUS`】)。`s->hz` = 表の Hz、`s->ch`・`desiredChannels` = ch の欄。失敗の時は自分で解放し `*d` を書かない。
- **`audio`** (`o->le` = 0。1 回に 1 枠で戻る = ML/md_ac3.c `audio` と同じ形):
  - `cut` = 3: 渡された `n` バイトを 1 枠として解き、**必ず `n` を返す** (印を割らない)。
  - `cut` = 0: 頭 = `FF Fx` (層 0)、長さ 13 bit、頭は 7 (CRC つきは 9) バイト。枠の全部が無ければ 0 (eof なら `n`)。次の枠の頭が続かない・Hz 番号か ch が開いた時と違う枠は、鳴らさずに次の頭へ (`adts_sync`)。1 枠に塊が 2 つ以上の ADTS は最初の 1 つだけ鳴る (手当てしない)。
  - 復号が失敗した枠と**送りの直後の 1 枠**は、1,024 フレームの無音にして数に入れる (前の枠との重ね合わせが無く、実測で最大 5,171 の差。2 枠目からは差 1 以内【確】)。失敗の後は `ResetBuffer`。書いた後は `o->frames += aout_reduce(dst, 1024, o->ch, o->skip)` (48 kHz を超える元の時だけ減る)。
- **`flush`** = `ResetBuffer` + 「次の 1 枠は無音」。**`close`** = free。
### 3-4 .aac (ML/mr_raw.c) と長さ
- `mpv_header` の隣に 2 つ置く: `int adts_header(const u8 *p, u32 n, Adts *h)` (Hz 番号・ch・枠の長さ・頭の長さ。0 = ADTS でない) と `u32 adts_sync(const u8 *p, u32 n, Adts *h)` (「頭があり、次の枠の頭も続く」最初の位置。無ければ `n`。0xFF は `memchr` で探す)。`md_aac`・`mx_audio_head` (.ts) も呼ぶ。並びは ffmpeg の実物の頭 `FF F1 50 80 24 5F FC` で照合した【確】。
- `probe`: `adts_sync` が 0 を返す = 70 (MP3 の 60 より上。ID3 つきは今の 90)。`raw_open`: `bounds` の後、MP3 を試す前に ADTS を見る → `MC_AAC`・`extra` 2 バイト (malloc)・`cut` = 0・入れ物と音の名前 `AAC`・`Raw` の `first`・`start`・`total`。`ADIF` で始まる物は `MC_OTHER`・名前 `AAC ADIF`。
- 長さ: 最初の窓 32 KiB の枠を長さ欄でたどり (約 80 枠)、枠の数 = 全体 ÷ 平均の枠の大きさ、長さ = 枠の数 × 1,024 ÷ Hz。**見積もり** (札の無い可変の MP3 と同じ扱い。全部は読まない)。送りは今の `raw_seek` の末尾の比例の式がそのまま効く【確】。頭と尻の詰め物は切らない。
## 4. 段 13: H.264 Baseline
### 4-1 取り込み (TP/h264bsd、42bcb5d、src/ の .c 26 個 + .h 29 個を全部。Apache-2.0 + 包みの MIT)
- **直す所は 2 つ** (ほかは無改変。`-Wall` の警告 3 件は直さない):
  ① h264bsd_byte_stream.c `h264bsdExtractNalUnit` の 193〜233 行 (03 を外す輪。全バイトを 1 つずつ読んで書く) を置き換える: 「0 のバイトを含む 32 bit の語だけ詳しく見て `00 00 0x` (x ≤ 3) を探す (ML/unit.c `start_code` と同じ手)。x が 3 でない・03 が最後・03 の次が 3 より大きい → 上流と同じく `HANTRO_NOK`。03 があれば前の区間を `memmove` で詰める。無ければ何も書かない」(約 35 行)。**書いて試した: 11 本 (正常 6・壊れ 2・連結 1・Main・High) で、絵と誤りの数が上流と全バイト一致**【確】。
  ② 音の補充: h264bsd_cfg.h に `void h264bsd_row(void);`。h264bsd_slice_data.c `h264bsdDecodeSliceData` の MB の輪と、h264bsd_deblocking.c `h264bsdFilterPicture` (`H264DEC_OMXDL` でない方) の行の変わり目で、**MB 4 行ごと**に呼ぶ (計 3 行)。実体は `md_h264` に置く。
- `md_h264` は NAL の本体だけを渡すので、上流が開始符号を 1 バイトずつ探す輪は通らない (本体の頭は 0 でない)。SEI・RGBA への変換は呼ばず、リンクで落ちる。
### 4-2 `md_h264` (ML/patent/md_h264.c、約 180 行)
| 口 | する事 |
|---|---|
| `open` | (1) `extra` が無い → NOSYS・`MW_UNKNOWN`。(2) **profile の 1 バイト** (`nal_len` ≥ 1 = `extra[1]`、0 = 最初の開始符号の後の 2 バイト目) が 66 でない → NOSYS・`MW_PROFILE`。(3) `h264bsdAlloc` → `h264bsdInit(st, 1)` (並べ替えなし。Baseline に B は無く、復号順 = 表示順)。(4) `extra` の SPS・PPS (avcC: `extra[5]` & 31 個の SPS、次の 1 バイトの数の PPS、それぞれ長さ 2 バイト + 本体。`nal_len` = 0 は開始符号で区切る) を**写しの置き場に 1 つずつ写して**渡す (長さが `extra_len` を出たら NOSYS)。(5) `st->sps[]` の最初の 1 つが無い (飛び越し・読めない SPS) → NOSYS・`MW_PROFILE`。(6) 大きさは上流の口 `h264bsdPicWidth`・`h264bsdPicHeight`・`h264bsdCroppingParams`・`h264bsdSampleAspectRatio` で読む。口は `st->activeSps` を見るので、**この間だけ `st->activeSps = st->sps[k]` にして読み、0 に戻す** (最初のスライスで上流が決め直す。この手で 5 本の値が合い、後の復号も変わらない【確】)。MB 数 > 1,620 (720×576) → NOSYS・`MW_SIZE`。`s->w`・`s->h` = 切り抜いた後、`s->par_n/par_d` = 比 (0 なら 1:1)。(7) `s->period` が 0 なら VUI の `timingInfoPresentFlag` で 2,000,000 × `numUnitsInTick` ÷ `timeScale` (µs。30 枚/秒の実物は 1/60)、無ければ 33,333。**`s->fps1000` が 0 なら 1,000,000,000 ÷ `period`**。失敗の時は全部解放して `*d` を書かない |
| `put(u)` | NAL を順にたどる (`nal_len` 1〜4 = 長さ欄をバイトから組む、0 = `start_code`)。**尻の 0 を落とし**、種類 1・5・7・8 だけを `h264bsdDecode(st, 本体, 長さ, 番号, &used)` に渡す。番号 = 絵の通し番号で、時刻は `pts[番号 & 1]` に控える (上流は絵の最初のスライスの番号を返す)。`PIC_RDY` → `h264bsdNextOutputPicture` を尽きるまで呼び、番地と時刻を**控え 2 件**に入れる。`HDRS_RDY` → 幅・高さ・切り抜きが開いた時と違えば NOSYS (`flush` の後にも 1 回来る。同じなら続ける)。`used` = 0 なら**同じ番地で**もう一度呼ぶ。`ERROR`・`PARAM_SET_ERROR` → その NAL を捨てて続ける。`MEMALLOC_ERROR` → NOSPC。補充が失敗していたら IO。0 を返す (1 は返さない)。`put(0)` は何もしない |
| `get` | 控えから 1 件。`pl[0]` = 面 + 切り抜きの上 × 幅 + 左、`pl[1]`・`pl[2]` = 色の面 (位置は半分)、`pitch` = MB の幅 × 16・× 8・× 8、`vf` = 0、`pts` = 控えた時刻 |
| `flush` | `h264bsdShutdown` → `h264bsdInit(st, 1)` → SPS・PPS を渡し直す。控えを空に (途中で flush → 次の IDR から誤り 0 で続く事を 2 本で確かめた【確】) |
| `close` | `h264bsdShutdown` → `h264bsdFree` → free |
- **面の寿命**: `get` が返した面は「次の `put`・`flush`・`close` まで」有効。ML/media.c `media_step` は出し待ち (`m->wait`) がある間 `put` を呼ばない【確】。
- **メモリ**: 面 = (SPS の参照の枚数 + 1) × (MB 数 × 384 + 47) B、ほかに MB あたり約 300 B (§1 の 6)。level は見ない (上流も断らない【確】)。
### 4-3 絵の境目・鍵・時刻 (ML/unit.c)
- **`cut` = 3 (MP4・MKV、段 15b の AVI)**: 印 1 つ = 絵 1 枚。**`cut` = 2 (.ts)**: 同じく印 1 つ = 絵 1 枚。ただし印は束が来るたびに伸びるので、**次の印が来るか eof になるまで 0 (もっと要る) を返す** (3 行)。開始符号で絵の切れ目を探す事はしない。
- 鍵と参照は中身で決める (`h264_flags`、約 15 行。NAL は `nal_len` か `start_code` でたどる): **鍵 = 種類 5 の NAL がある**、**参照 = 最初のスライスの `nal_ref_idc` が 0 でない**。入れ物の旗は使わない。
- 時刻 = 印の時刻、無ければ `s->disp`。その後 `s->disp` = 時刻 + `period`、`u->dur` = `period`。
### 4-4 遅れ・送り・壊れた流れ・音の補充
| 場面 | 決め |
|---|---|
| 始め・送りの後・1 秒超の遅れ | 今の枠のまま: `flush` の後、鍵 (IDR) まで解かずに捨てる。鍵を渡したら `skip_key` = 0 (P3-2) |
| 遅れた時に捨てられる絵 | 参照でない絵だけ。**x264 などの Baseline は全部の絵が参照**なので、追いつかない機械では「1 秒遅れる → 次の IDR まで絵が止まる」を繰り返す (IDR の間隔は 2〜10 秒が多い)。音は続く |
| 途中で切れた・壊れた | 切れた最後の NAL は捨てる (23 枚目まで出た)。途中 40 バイトを壊した流れは上流が前の絵で埋め、60 枚出た【確】。絵が出なかった `put` の分、飛ばした枚数が 1 ずれる事がある (手当てしない) |
| 大きさが途中で変わる | NOSYS → 絵を外して音だけ (ML/media.c `put_video`。MPEG-2 と同じ) |
| 音の補充 | `void h264bsd_row(void)` = 「今の復号器の `vo->pump` が立っていれば `sndl_pump`、失敗を覚える」(ML/md_mpv.c と同じ `d->vo->pump`。今の復号器はファイルの中の変数 1 つで指す)。640×480 で 1 枚に約 14 回【見】 |
### 4-5 .ts・.m2ts (段 15a の ML/mr_ts.c に足す。AAC は段 12b、H.264 は段 13c)
- **受ける** (H.264 の側は約 35 行)。理由: Main・High に「Baseline だけ」の文を出すには、どのみち SPS を読む約 25 行が要る。受ける分はその上に約 10 行で、絵を開始符号で切る仕組みは要らない (ffmpeg が作った .ts は 30 PES とも絵 1 枚ずつで、鍵の PES の最初の束に 区切り・SPS・PPS が入っていた【確】)。.ts の H.264 の大半は Main・High で、文が出て音だけになる (§10)。
- **AAC (12b)**: `ts_tables` は 0x0F だけを `MC_AAC` にし、**0x11 (LATM) は `MC_OTHER`**、`identify` が名前 `AAC LATM` で断りに回す (今は旗なしで「この版には入っていません」と出るが、旗つきでも鳴らないので文を替える)。0x0F は `identify` の今の音の集め (4 KiB) を通し、ML/mx.c `mx_audio_head` に `MC_AAC` の枝を足す: `adts_sync` で最初の頭を探して `hz`・`ch`・`extra` 2 バイト・名前 `AAC` (頭が無ければ今の音と同じく 0)。`cut` は 0 のまま (PES に枠がいくつ入っても `md_aac` が頭をたどる)。ADTS の頭は置き場に残し、`md_aac` が飛ばす。約 15 行。
- **H.264 (13c)**: (1) `ts_open` の最初の PES 探しで、H.264 は「その束の中身に SPS (種類 7) の開始符号がある PES」だけを始まりにする (MPEG-2 の `0x1b3` の条件と同じ場所。3 行)。(2) `identify` は同じ 4 KiB の集めを通し、ML/mx.c `mx_h264_extra` (約 15 行) が「SPS の開始符号から、7・8 でない最初の NAL の開始符号の前まで」を `extra` に写す (`nal_len` = 0、`cut` = 2)。PPS が 1 つも無い・1 MiB の中に SPS が無い → `mx_other` で名前 `H.264`・`MW_UNKNOWN` (音だけ)。大きさ・profile・枚数/秒は `md_h264` の `open` が同じ道で決める。(3) 送りの鍵: ML/unit.c に `h264_key` (種類 7 の開始符号の位置。`mpv_key` と同じ形、6 行) を足し、ML/mr_raw.c `raw_key` が絵の流れが `MC_H264` の時にそれを使う (2 行)。`ts_scan` と `pes_seek` は変えない。送った先は SPS のある PES で、枠は IDR まで捨てる (IDR の無い放送の流れは Main・High で、先に断っている)。
- 前提は「PES 1 つ = 絵 1 枚」。PES に絵が 2 枚入った流れは 2 枚目の時刻が 1 枚ずれ、3 枚以上は控えからあふれて落ちる。絵が PES をまたぐ流れは上流がスライスをつないで出すが、鍵の印がずれる事がある (どちらも手当てしない)。段 15b の .avi は 1 chunk = 絵 1 枚なので `cut` = 3 と `mx_h264_extra` をそのまま使う (15b の中で約 10 行)。
## 5. 共通の変更
### 5-1 枠 (ML)
- media_int.h: `cut` の注釈に「2 = 印 1 つが 1 単位で、次の印を待つ」「3 = 印 1 つが 1 単位」。`Adts`・`adts_header`・`adts_sync`・`h264_key`・`mx_h264_extra` の宣言。sdk/include/os32/os32_media.h の理由に `MW_SIZE` (大きさが上限を超える) を末尾に足す。
- unit.c `media_unit`: `cut` = 3 → `u->n` = `u->eat` = 先頭の印の長さ。絵なら §4-3 (計 約 30 行)。`cut` = 2 は 13c。
- media.c `prepare` の絵の枝 (P1-1): `rc = dec->open(...)` の後で `info.v_w`・`v_h`・`v_fps1000` を書く (今は前)。`rc == OS32_ERR_NOSYS` なら `info.v_why = s->why ? s->why : MW_UNKNOWN` にして `continue`、ほかの負は今のまま返す。`put_video` の NOSYS も `s->why` があればそれを書く。`media_step`: `put_video` の後の `skip_key` の更新を、`MC_H264` なら 1 → 0 に (P3-2、1 行)。
- mr_mp4.c: `add_track` が `MC_AAC`・`MC_H264` に `cut` = 3。`mp4_fill` はその流れで**標本を 1 つずつ `mx_push`** (まとめる輪を回さない)。絵の印には stts から出した時刻 (`Mp4Cur` に刻みの積算と stts の位置を足し、`mp4_step`・`rewind_table` で進める。11b が時刻の表を先に入れていればそれを使う)。`mp4_table` で刻みの合計を取り、絵は `period` = 長さ ÷ 標本の数、`fps1000` = 標本の数 × 1,000 ÷ 長さ (秒)。音の印は `MP_NOPTS` のまま。約 25 行。
- mr_mkv.c (P1-4): `mkv_track` が `MC_AAC`・`MC_H264` に `cut` = 3。`mkv_fill`: `extra` を前に付けるのは `s->cut == 1` の時だけ。`cut` = 3 はレースの枠ごとに `mq_room` + `memcpy` + `mq_put` (時刻は最初の枠だけ、残りは `MP_NOPTS`)。入り切らなければ次の枠の番号を `Mkv` に控えて 0 を返し、続きから (`discard` で 0 に戻す)。約 15 行。
- formats.c: `#ifdef MEDIA_PATENT` で `&md_aac, &md_h264,` を表に足す。`#ifdef` はここだけ。
### 5-2 `MEDIA_PATENT` の作り方
- build/config.mk: `MEDIA_PATENT ?= 0`。
- build/libs.mk: TP/aacdec・TP/h264bsd の .c は今の `$(LIB_PREFIX)lib/media/%_prog.o` の規則で、ML/patent/*.c は今の ML の型規則で組む (`INC_libos32media` に 2 つの `-I` を足す。ML/patent は `DEFINE_LIB` の `wildcard` の外なので `libos32media.a` に入らない【確】)。合わせて **`$(LIBDIR)/libos32mediapat.a`**。ML/formats.c を `-DMEDIA_PATENT=1` で組んだ **`formats_pat.o`** を別の規則で。.o は `ALL_LIB_OBJ` に足し (依存の追跡)、**.a は `ALL_LIB_ARCHIVES` に入れず `libs:` の前提にだけ足す** (P1-3)。`clean-libs` に 3 行。両機種の `make all` は `libs` を通る【確】ので、いつも組まれて腐らない。
- build/apps.mk: `MEDIA_PATENT=1` の時だけ `APP_IN_mplay` に `formats_pat.o`、`APP_GRP_mplay` に `libos32mediapat.a` (表を持つ .o を先に直に渡すので、`libos32media.a` の formats.o は引かれない)。**旗の印 `config/media-patent.flags`** (中身が同じなら mtime を変えない。x86 は build/kernel-objects.mk の df-guard.flags、PowerMac は build/targets/ppc-powermac.mk の input-measure.flags と同じ型) を mplay.elf の前提に足す (P1-2)。
- **記号の検査**: mplay.elf を前提にした印 `media-patent.ok` を両機種の `programs` の前提に足す。`nm` (`AR` の名前から作る) で `h264bsd`・`PVMP4Audio` を含む記号を数え、旗 0 で 1 件でもあれば失敗、旗 1 でどちらかが 0 件なら失敗。リンクの旗に `-s` は無い【確: build/config.mk `PROGRAM_LDFLAGS`・build/ppc-user.mk `PPC_USER_LINK`】。
- 旗つきのリンクは CI が通らない道なので、段 12a・13a の完了条件に「両機種で `make MEDIA_PATENT=1 programs` が通り、そのあと旗なしに戻して `make all`」を入れる。
### 5-3 配る物に旗つきの物が載らない事 (P1-3。旗つきで組んだ木からの配備は、組んだ本人の機械だけの話なので手当てしない = PM 決定)
| 置き場 | 確かめた事【確】 |
|---|---|
| sdk-dist | build/sdk.mk `sdk` は `$(SDK_ARCHIVES)` (= `ALL_LIB_ARCHIVES` + 機種の .a + nano) を名前で写すだけで、`*.a` をまとめて写す行は無い。`sdk-dist` はその置き場を tar にするだけ → `ALL_LIB_ARCHIVES` に入れない `libos32mediapat.a`・`formats_pat.o` は載らない |
| MINIMAL・起動 FD | mplay.bin の札は `programs` (NORMAL)。MINIMAL は `core`・`base`、FD は BOOT + MINIMAL から除外を引いた物 (build/packages.yaml) → mplay そのものが無い。.a は userland/deploy.yaml に 1 行も無い |
| NORMAL (CD)・hsync の束 | どちらも userland/deploy.yaml の名前で mplay.bin を取る。`MEDIA_PATENT` を渡す所はリポジトリに無い (文と文書のほかに git grep が 0 件。CI・tools/ci も) → 旗なしの mplay。加えて記号の検査が旗なしの `make all` で毎回落とす |
### 5-4 断りの文 (両機種同じ。新しい文は 2 つ、assets/i18n/en.po・ja.po の `app:mplay`)
| 場面 | 理由・名前 | 文 | 起きる事 |
|---|---|---|---|
| 旗なしで AAC・H.264 | `MW_NOTBUILT` | 今の `notbuilt` | 片方が解ければ流す |
| H.264 の Main・High・飛び越し | `MW_PROFILE`・`H.264` | 新 `baseline`: 「H.264 は Baseline だけ再生できます」/ "H.264: only the Baseline profile can be played" | 音があれば音だけ、終了値 0 |
| H.264 が 720×576 より大きい | `MW_SIZE`・`H.264` | 新 `too_large`: 「H.264 は 720×576 までの大きさだけ再生できます」/ "H.264: only pictures up to 720x576 can be played" | 同上 |
| AAC の 5.1 ch・Main・LATM など | `MW_UNKNOWN`・`AAC 5.1ch`・`AAC Main`・`AAC ADIF`・`AAC LATM` | 今の `unsupported`: 「この形式は再生できません: %1$s (AAC 5.1ch)」 | 絵があれば絵だけ |
| HE-AAC (設定に印) | 断らない・`HE-AAC` | 無し。`-i` と行の表示が `HE-AAC 22.0kHz 2ch` | 半分の Hz で鳴る |
- MP/src_media.c `reasons`: 絵の理由が `MW_PROFILE`・`MW_SIZE` の時は、絵を「再生できません」の名前の並びから外し、上の文を `play_error` で出す (約 8 行)。
## 6. 段 17: cue の中の MP3・Ogg (一番小さい形)
- **判断**: 要るのは「その cue が開け、外の曲が順に鳴る事」。復号は libos32cd に持ち込まない (持ち込むと cdimg に minimp3 と Tremor が入り、可変の MP3 の長さを区画の数に直す仕事が増える)。外の曲は **TOC に載せず**、曲番号 → ファイルの表だけを持つ。
- **libos32cd** (約 25 行): userland/lib/cd/cd_cue.c `parse` は、FILE の種類が BINARY・MOTOROLA・WAVE・FLAC でなければ「外」の種類にする (今は NOSYS)。`finish` は、種類が外の時と、WAVE・FLAC で `cd_wave_open`・`cd_flac_open` が NOSYS を返した時 (44.1 kHz・16 bit・2 ch でない、RIFF でない = P3-1) に、その FILE を**外の曲**にする: 条件 = TRACK が 1 つ・INDEX 01 が 00:00:00 (違えば NOSYS のまま。1 本の MP3 を曲に分けた cue は受けない)。`CD` に `u16 ext[100]` (曲番号 → ファイルの番号 + 1) と数を足す。LBA は進めない。cd_wave.c `cd_wave_open` は RIFF・WAVE でない頭で NOSYS を返す (今は IO)。cd_core.c: `const char *cd_track_path(CD *cd, unsigned number)` (外の曲のパス、違えば 0。`cd_close` まで有効)。`cd_open` は TOC が空でも外の曲があれば通す (MP3 だけの cue)。
- **mplay** (約 40 行): MP/mplay.c `main` は引数を項目 {パス (写し), 先頭, 末尾, 元の引数の番号, 外か} の並びに展開してから今の輪を回す (並びは引数 1 つにつき 99 件まで取る)。`is_cd` の引数は `cd_open` → 曲番号を `-n` の範囲 (無ければ 1〜99) で順に見て、TOC の音の曲が続く間は 1 項目 {像, 先頭, 末尾}、`cd_track_path` が返す曲は 1 項目 {そのファイル, 外}。**外の曲が 1 つも無い像・`cd_open` が失敗した像は、今と同じ 1 項目 {像, -n の値}** (誤りの文も今のまま `src_cd_open` が出す)。外の項目は拡張子に関わらず `src_media_open`・`src_media_info` で開く。`-i` も項目ごとに 1 行 (`src_cd_info` に先頭・末尾を足す)。n・p・`-r`・続けて開けなかった数は項目で数える。
- **p (P2-4)**: MP/src_cd.c `skip(-1)` は、先頭の曲で「同じ引数から展開した前の項目がある」時だけ 0 を返す (`src_cd_open` に 1 引数足す)。それ以外は今のまま曲の頭へ戻る。**cue の中に外の曲が無い時は、像が 1 つでも並べても、p の動きは今と 1 つも変わらない**【確: `skip`・MP/mplay.c `play`・`main` を読んだ。いつも 0 を返す形にすると、先頭の曲の p で像を開き直し、改行が 1 つ出て一時停止が解ける】。前の項目へ戻ると、その項目の最初から鳴る (ファイルと同じ)。
- 見え方: 外の曲は普通のファイルの行で出る。「曲 05/29」と `cdimg -l` は像の中の曲だけ。外の曲は 48 kHz の Ogg・FLAC も鳴る。`FILE "x.flac" WAVE` (曲ごとのファイル) も外の曲として鳴る。
## 7. 段・ファイル・大きさ
| 段 | 動く物 | 前に要る段 | 読む節 | 触る検査 | 変異 (fail の文) | 受入 (両機種で同じ手順。12・13 は旗つきで組んだ像) |
|---|---|---|---|---|---|---|
| 12a | aacdec の取り込み、旗の仕組み、`.aac` | 無し | §2・§3・§5-2・§5-3・§8 | `media_core`・`third_party_licenses`・`package_machines` | `adts_crc` = CRC つきの頭を 7 バイトで読む (`FAIL ADTS crc`)。`aac_mute` = 送りの後の 1 枠を黙らせない (`FAIL AAC seek`) | 3 分以上の .aac (44.1 kHz・2 ch) が切れずに鳴り、← → が効き、`-i` の長さが合う (見積もり)。旗なしの像は「AAC は、この版には入っていません…」で 1 |
| 12b | .m4a・.mp4・.mkv・.ts の AAC、`cut` = 3、断りの名前 | 12a | §3-3・§4-5・§5-1・§5-4 | `media_core` | `mark_unit` = `cut` 3 で置き場の全部を返す (`FAIL M4A frames`)。`mkv_lace` = レースを 1 印にまとめる (`FAIL MKA frames`) | .m4a が最後まで鳴る。HE-AAC の .m4a が鳴って `HE-AAC` と出る。5.1 ch は断る。AAC の .ts が鳴る |
| 13a | h264bsd の取り込み、.mp4・.mkv の H.264 が映る | 12b | §4-1〜4-4・§5-1・§5-4 | `media_core`・`third_party_licenses`・`package_machines` | `h264_crop` = 切り抜きの位置を足さない (`FAIL H264 crop`)。`mkv_prefix` = `cut` 3 でも `extra` を前に付ける (`FAIL MKV H264 frames`) | 320×240・30 枚/秒の Baseline + AAC の .mp4 (1 分以上) で絵と音がずれず、終わりに飛ばした枚数が出る |
| 13b | 送り・遅れ・断り・尻の 0、実測を MD §7 へ | 13a (MP4 の送りの場面は 11b の後) | §4-4・§5-1・§8 | `media_core` | `h264_key` = IDR でない絵も鍵にする (`FAIL H264 seek`)。`h264_tail` = NAL の尻の 0 を落とさない (`FAIL H264 zeros`) | .mkv で ← → が効く。High の .mp4 は文を出して音だけ。640×480 は枚数を記録するだけ (合否にしない) |
| 13c | .ts の H.264 (`cut` = 2、SPS から `extra`、送りの鍵) | 13b (15a は入っている) | §4-3・§4-5 | `media_core` | `ts_wait` = `cut` 2 で次の印を待たない (`FAIL TS H264 frames`)。`ts_sps` = SPS の無い PES から始める (`FAIL TS H264 start`) | Baseline の .ts が映って鳴り、← → が効く。High の .ts は「Baseline だけ」の文で音だけ |
| 17 | cue の外の曲 | 無し | §6 | `media_core` | `cue_ext` = 外の曲で並びを切らない (`FAIL cue list`) | データ + .ogg の曲の cue (tools/cdimg/mkcdtest.py に 1 つ足す) で `cdimg -l`・`-a` が通り、`mplay x.cue` が順に鳴らし、n・p・`-n 2-3` が効く。外の曲が無い cue の p が今と同じ |
- 触る検査の残りは、変えたパスからスキル os32-touched-checks で引く。登録検査は足さない。完了条件は ROLES §0 (触った機種の `make all` と触った検査) + §5-2 の末尾。
| ファイル | 変更 | 行【見】 | 段 |
|---|---|---|---|
| TP/aacdec/ (新、.c 67 + .h 108、上流 1.57 MB)、README.OS32 | §3-1 | 直し 約 45 | 12a |
| ML/patent/md_aac.c (新) | §3-3 | 90 + 35 | 12a / 12b |
| ML/mr_raw.c、ML/media_int.h | §3-4 | +60・+5 | 12a |
| build/config.mk・libs.mk・apps.mk (+ PowerMac の印の置き場)、ML/formats.c | §5-2 | +1・+22・+16・+6 | 12a |
| ML/unit.c、ML/mr_mp4.c、ML/mr_mkv.c | §5-1 | 12b: +8・+6・+15 / 13a: +22・+20・0 | 12b / 13a |
| ML/mr_ts.c、ML/mx.c、ML/unit.c、ML/mr_raw.c | §4-5 | 12b: ±6・+10 / 13c: +10・+15・+9・+2 | 12b / 13c |
| TP/h264bsd/ (新、.c 26 + .h 29、上流 0.78 MB)、README.OS32 | §4-1 | 直し 約 40 | 13a |
| ML/patent/md_h264.c (新)、ML/media.c、os32_media.h | §4-2・§5-1 | +180・±10・+1 | 13a |
| MP/src_media.c、assets/i18n/en.po・ja.po、docs/manpages/mplay.1、assets/filetypes (.aac・.m4a) | §5-4 | +8・+8・+10・+2 | 12a・13a |
| userland/lib/cd/cd_cue.c・cd_wave.c・cd_core.c・cd_int.h、sdk/include/os32/os32_cd.h、MP/mplay.c・mplay.h・src_cd.c | §6 | +14・±2・+6・+1・+1・+34・+3・+5 | 17 |
| LICENSES/aacdec.txt・h264bsd.txt、THIRD_PARTY.md、build/sources/ownership.mk、userland/deploy.yaml | §8 の末尾 | 各 2〜6 | 12a・13a |
| tests/sound/media_core.py、tests/support/ (mp4gen.py・mkvgen.py・fixtures/media/)、tests/registry.toml | §8 | 場面ごと 約 30 | 各段 |
- **mplay.bin**: 旗なしは段 12a・12b・13c の読み手と 17 の分で約 +2 KB (両機種)。旗つきは約 +150 KB (x86)・+180 KB (PowerMac)【見: TP の .o の合計 157・186 KB から呼ばれない関数を引き、包みを足した】。cdimg は約 +0.2 KB。**RAM** (旗つき): AAC +48 KB、H.264 は 320×240 で約 0.6 MB、640×480 で約 1.3〜2.2 MB。
## 8. 検査・許諾
- `media_core` に場面を足す。**組むのは 1 回、リンクを 2 回** (旗なしの player = 今の場面の全部、旗つきの player = formats.c を `-DMEDIA_PATENT=1` で組み直した物 + ML/patent + TP の 2 本 = 下の場面)。組む時間は開発機で約 +4 秒【確】→ registry の秒を直す。`sources` に TP/aacdec・TP/h264bsd・ML/patent を足す。
- 置く素材 (各 2〜19 KB。コマンドは fixtures/media/README.md に): `tone.aac` (1 kHz・1 秒・44.1 kHz 1 ch、`-c:a aac -aac_pns 0 -f adts`)、`st.aac` (2 ch・22.05 kHz)、`s.264` (色の縞 64×48・30 枚・`-c:v libx264 -profile:v baseline -g 10 -f h264`)、`crop.264` (50×38)、`high.264` (`-profile:v high` の数枚)、`hd.264` (黒 1 枚の 1280×720)、`av264.mkv`・`av264.ts` (`s.264` + `tone.aac` を `-c copy`)。.mp4・.m4a は tests/support/mp4gen.py が流れから組む (avcC・esds・長さ欄つきの標本)。レースつきの .mka は自作 (tests/support/mkvgen.py、約 40 行)。
| 段 | 自作 (Python) の変形 | 場面で見る事 |
|---|---|---|
| 12a | CRC つきの頭に付け替え、**途中の枠の間に屑 100 B**、ch の欄を 6 に、尻を切る | フレーム数・高さ・名前・長さの見積もり (±5 %)、CRC つきと屑の後で同じ数、`AAC 5.1ch` の断り、切れた物が終わる、送りの後の最初の 1,024 フレームが無音で時計が合う |
| 12b | mp4gen で設定を替える: 普通、**HE-AAC の印つきに全体を作り直した物** (種類 5・Hz 番号・ch・拡張の Hz 番号・種類 2 の順)、`extra` なし。mkvgen でレース 4 枠。`av264.ts` の PMT の 0x0F を 0x11 に | フレーム数と高さ、`HE-AAC` の名前、`extra` なしの断り、レースの枠が全部鳴る、読みの回数が S11 の線の内、.ts の音のフレーム数 (絵は「入っていません」)、`AAC LATM` の断り |
| 13a | mp4gen で `s.264`・`crop.264` + 音 | 30 枚の順と間隔 (stts の時刻)、縞の色の平均と位置 (切り抜きの左上)、音のフレーム数、`-i` の大きさと枚数/秒、`-v`・`-a`、.mkv でも同じ枚数 |
| 13b | NAL の尻に `00 00 00` を足す、途中 40 B を壊す、尻を切る、`high.264`・`hd.264` を .mp4 に | 送った先が IDR (.mkv)、1 秒超の遅れで IDR まで飛ぶ、尻の 0 つきが全部映る、「Baseline だけ」「720×576 まで」の文と音だけ続く事、壊れた物・切れた物が終わる |
| 13c | `av264.ts` の最初の鍵の PES を削った物、`high.264` を .ts に (`-c copy`) | .ts で 30 枚と音、送った先が IDR、頭が鍵でない物は次の SPS から始まる、High の .ts が文を出して音だけ |
| 17 | player で `cd_open`・`cd_toc`・`cd_track_path`・`src_cd_open` を代役にする | データ 1 + 像の曲 + 外の曲 2 の並びと開く順、`-n` の範囲、外の曲が無い TOC は 1 項目、p で戻る先 |
- ビッグエンディアンはホストの検査で見えない。段 12a・13a の完了条件に「qemu-ppc で、素材の PCM・画素のハッシュが x86 と一致」を 1 回 (手順は README.OS32。登録しない)。cue の読み (cd_cue.c) をホストで組む検査は無いので、受入で見る。
- **許諾の書類**: LICENSES/aacdec.txt = Apache-2.0 の全文 + 上流の NOTICE。LICENSES/h264bsd.txt = 上流の LICENSE.md + Apache-2.0 の全文。TP/<名>/README.OS32 に版・取得元・SHA-256・置いたファイル・切った旗・直した所。THIRD_PARTY.md に 2 行 (「既定の配布物には入らない」と書く)、build/sources/ownership.mk に「第三者の物」。userland/deploy.yaml で /sys/licenses/ へいつも置く (旗で分けない)。特許の事実は MD §9 のまま。
## 9. 後の速さの仕事へ送る物 (機能が揃った後。この段では作らない)
- h264bsd の 1 画素ずつの輪: 予測の補間 (h264bsd_reconstruct.c)、境目のぼかし (h264bsd_deblocking.c。開発機では時間の約 4 割)、イントラ予測、逆変換 → MMX・AltiVec か 32 bit 単位に。README.OS32 に残した場所と理由を書く。遅れた時にぼかしを省く・絵を間引く手。重ね合わせの面へ直に出す (写し 1 回を消す)。aacdec の MDCT の MMX・AltiVec。
## 10. 正直な所
- **配布物 (旗なし) で増えるのは段 17 だけ**: MP3・Ogg の曲を持つ cue が開け、順に鳴る。.aac・.m4a・H.264 の .mp4 は理由の 1 行が出るだけ。
- 旗つきで自分で組むと: AAC-LC (1・2 ch、8〜96 kHz) が鳴る。HE-AAC は**こもった音** (LC の部分だけ。v2 は 1 ch) で鳴り、設定に印がある物だけ `HE-AAC` と出る (印の無い物は `AAC` のまま、こもって鳴る)。H.264 は Baseline の 720×576 までだけで、今の動画の大半 (Main・High、HD) は文が出て音だけになる。**.ts・.m2ts の H.264 はほとんどがそれに当たる** (映るのは古い携帯向けの配信の切れ端と、自分で Baseline に変換した物)。
- 速さ (全部【見】。測ったのは開発機だけ: 320×240 が 0.22 ms/枚、640×480 が 0.80 ms/枚): AAC は両機種で届く。H.264 320×240 は Ra266・G4 とも境目 (15〜25 枚/秒)、640×480 は届かない (4〜8 枚/秒)。届かない時は捨てられる絵が無いので「数秒止まって飛ぶ」動きになり、MPEG-2 より見苦しい。.aac の長さは見積もり。AAC の頭の詰め物の分 (約 20〜50 ms)、音が絵より遅れる。`cdimg -l` に外の曲は出ない。1 本の MP3・FLAC を曲に分けた cue は今までどおり開けない。リポジトリに、配布物に入らない第三者のソースが約 2.3 MB (230 ファイル) 増える。
## 11. PM 決定と未決
- **PM 決定** (r1 の問いと推奨): h264bsd の 1 画素ずつの輪は上流のまま入れ、機能が揃った後の速さの仕事で置き換える。HE-AAC は断らずに LC の部分を鳴らす。.aac・.m4a の filetypes と許諾の 2 文はいつも配る。H.264 の上限は 720×576 (MB 1,620 個)。77・88 で Baseline 互換の印つきの物は受けない。記号の検査は make の規則 1 つ。旗つきの木からの配備は手当てしない。段 17 は §6 の形 (外の曲は TOC・`cdimg -l` に出さない)。.ts の LATM は断る。
- **未決: 無し** (P2-4 は、外の曲が無い時の動きを 1 つも変えない形にしたので、聞く事が残らない。.ts の H.264 は「受ける」に決めた。断るだけにするなら §4-5 の H.264 の項と段 13c を外せば済み、その時は `md_h264` の `open` の (1) が「この形式は再生できません (H.264)」を出して音だけになる)。
## 12. 未確認
- 実機・エミュレータでの動きと速さの全部 (PC での照合まで)。mplay にリンクした後の大きさ。OS32 の SDK の旗と newlib での組み (cross の gcc に近い旗で別の場所で組んだだけ)。make の型規則が ML/patent に当たる事と、実物の mplay.elf の `nm`。ビッグエンディアンは qemu-ppc の利用者モード (750) で AAC 5 本・H.264 3 本だけ。G4 の実機は未確認。
- **HE-AAC の実物は作れなかった** (ffmpeg に符号器が無い)。「LC の部分だけ鳴る」は上流のコードの読み。AAC の LTP・960 フレーム・ch の欄 0 は試していない (断る側)。
- H.264: 参照でない絵を持つ流れ (libx264 の Baseline は作らない。捨てる枝は MPEG の B と同じコードで、足すのは `h264_flags` の 1 行)、FMO・ASO・冗長スライス、level 3 超、`h264bsd_row` を挟んだ時の間隔、復号の中から `sndl_pump` を呼ぶ道。§4-1 ①・`open`・`flush` は PC の試しの形で確かめただけで、`md_h264` としては未実装。
- .ts: 見た実物は ffmpeg が作った 1 本だけ。放送・HLS・Blu-ray の実物で「PES 1 つ = 絵 1 枚」「鍵の PES の最初の 4 KiB に SPS と PPS」が成り立つかは未確認。§4-5 は読んで決めただけで、動かしていない。段 15b (.avi) はまだ無い。
- avcC の並びは ffmpeg の実物 1 本で見ただけ。mkvmerge が作るレースの形の実物は見ていない (nestegg が枠に分けて返す)。cue の実物も見ていない (種類を見ずに「知らない語は外」にしたので、語の違いは効かない)。AAC-LC・H.264 Baseline の特許の状況 (MD §9 のまま)。
## 13. 採らなかった指摘・形を変えて採った指摘
- 採らなかった指摘は無い。P2-3 の 3 つ目だけ形を変えた: `nal_ref_idc` を 0 に書き換えると、スライスの頭から参照の印の 1 bit (`dec_ref_pic_marking`) が無い読みになり、後ろが 1 bit ずれて解けない流れになる (手本 h264bsd_slice_header.c 302 行)。正しく作り直すには検査の側に約 40 行の bit の書き換えが要り、確かめる製品の行は 1 行なので、その場面は置かず §12 に書いた。
