# mplay の段 4 の細部 (.ac3 = AC-3 の生の流れを 2 ch で鳴らす)

> 状態: **現行 (2026-12-31)** — [MEDIA_DESIGN](MEDIA_DESIGN.md) の段 4 の細部。段 4 の決めが違う所はこちらが正。段の状態は票 TASK_MEDIA が持つ。【確】= 実物を読むか動かして確かめた、【未】= §7。ML = userland/lib/media、A3 = lib/media/ac3。照合の相手は ffmpeg 8.0.1 の**実行ファイル** (ソースは開いていない)。

## 0. MEDIA_DESIGN から変えた決め
- 手本を codec-ac3 から oxideav-ac3 (c0e5a95 = v0.0.15、MIT) に替える。理由は §1-2・§1-3。
- 浮動小数点の表は定数で置き、libm を足さない。アプリのリンクは `-lc -lgcc` だけ【確】(build/programs.mk `APP_LIBS`)。
- `prepare` の `aout_open` に渡す ch を「3 以上なら 2」にする (media.c の 1 行)。3 ch 以上を受けるデコーダーは 2 ch に混ぜて出す。`MediaInfo.a_ch` は元の数 (5.1 は 6) のまま。ほかのデコーダーは 3 ch 以上を `open` で断るので変わらない【確】。
- 量は書き直し 約 1,230 行 + 自作 約 170 行、大きさは約 22 KB (§5)。

## 1. 手本の実物
### 1-1 codec-ac3 425562f (今の §2 の行)
- 【確】言語は **C++** (頭だけ 11 本、src/ 計 2,715 行。Rust ではない)。LICENSE は MIT、Copyright (c) 2026 Phil Schatzmann。Arduino 向け。外への依存は `sinf`・`cosf`・`sqrtf` (表作り)。
- 【確】できる事: bsid 11 まで受ける (`ac3ParseSyncInfo`)、結合 (coupling)、再行列化、ディザ (256 個の表の LFSR)、短い塊 (256 × 2)、LFE、dba、dynrng、2 ch・1 ch への混ぜ (Lo/Ro、IMDCT の前に係数で混ぜる)。
- 【確】できない事: E-AC-3、compr (読み飛ばす)、ダイアログの正規化 (読むだけ)、CRC (見ない)、Lt/Rt、壊れた枠の埋め。
### 1-2 codec-ac3 の不具合 (写しを直して動かし、ffmpeg の復号と比べた)
| # | 所 | 中身 | 実測 |
|---|---|---|---|
| 1 | AC3Imdct.h `ac3BesselI0` | 級数の項が `x / (4·k·k)` (正しくは `x / (k·k)`)。窓が規格の物と違い、重ねで打ち消されない | 2 ch 48 kHz の 1 kHz: SNR **21 dB** (1 kHz 以外の成分が 8.9 %)。直すと 68 dB (0.02 %)【確】 |
| 2 | AC3FrameHeader.h `ac3ParseBsi` | cmixlev を読む条件が `acmod != kModeDualMono` (正しくは 1/0 を除く)。1 ch の流れで 2 bit ずれる | 1 ch 32・48 kHz: 2 ch と名乗り、音は雑音 (振れ幅 71 / 4,095)。直すと 70 dB【確】 |
| 3 | `ac3ParseSyncInfo` | bsid 11 を半分の Hz として受ける (11〜16 は E-AC-3 の範囲) | 読んだだけ |
| 4 | AC3Decoder.h `decodeBlock` | 1+1 の 2 本目の dynrng が 1 本目にも掛かる (`dynrng_` が 1 つ)。ch で blksw が違った後は「ch ごと + 後で混ぜ」に移るが、移る塊で重なりの状態が合わない | 読んだだけ |
| 5 | AC3Decoder.h `AC3SampleConvert` | 16 bit へは切り捨て | 小さい音で 33 dB (丸めなら 60 dB 台) |
- 1・2 を直した写しは、2 ch 48・44.1・32 kHz 68 dB、5.1 の 6 ch そのまま 71 dB、5.1 → 2 ch 67 dB (ffmpeg の `-downmix stereo` と倍率も一致)、oxideav の fixture `transient_bursts_stereo.ac3` 79 dB、ピンクノイズ 96 kbps 40〜42 dB・64 kbps 32 dB (ディザの乱数の違いと読む【未】)。
### 1-3 codec-ac3 を使わない理由
- 上の 1・2 の不具合があり、上流を追わないので自分で持ち続ける事になる。
- 表が規格の形でなく作り替えた形で (`kBapTab[305]` と `kBapTabZeroOffset`、0xC00 から引いた値の表など)、どこから来た形かを手元の資料で確かめられない。作者は独自の実装と書いている。規格の形の表を持つ手本があるので、そちらを使う。
### 1-4 oxideav-ac3 c0e5a95 (提案する手本)
- 【確】Rust、MIT (LICENSE: Copyright (c) 2026 Karpelès Lab Inc.、Cargo.toml `license = "MIT"`)、v0.0.15。全 56,606 行のうち AC-3 の復号の道は syncinfo.rs・bsi.rs・audblk.rs・imdct.rs・downmix.rs・tables.rs の試験を除いた約 6,800 行 (trace・統計・E-AC-3 と共用の欄を含む)。
- 【確】表は規格の形 (tables.rs: `BNDTAB[50]`・`BNDSZ[50]`・`MASKTAB[256]`・`LATAB[260]`・`HTH[3][50]`・`BAPTAB[64]`・`WINDOW[256]` は 5 桁)。bit allocation は psd → bndpsd → excite → mask → bap の順 (`run_bit_allocation`)。
- 【確】できる事: bsid 10 まで (bsi.rs:2123)、結合、再行列化、ディザ (xorshift、`dither_lfsr`)、短い塊 (`imdct_256_pair_fft`)、LFE、dba、dynrng・compr・ダイアログの正規化 (drc.rs、選べる)、CRC (crc.rs)、Lo/Ro と Lt/Rt (downmix.rs、PCM にしてから混ぜる)、壊れた枠の埋め (`conceal_frame`)、E-AC-3 (eac3/、移さない)。
- 【確】codec-ac3 の不具合 1・2 は無い (窓は表、cmixlev の条件は bsi.rs:68 の注釈どおり)。CHANGELOG に「44.1 kHz の `HTH` の 3 個が 1 段ずれていた」直しの記録があり、今の表は codec-ac3 の表 (引き算後) と 50 個とも一致。
- 【未】ここでは動かしていない (rustup に既定の版が無く、足していない)。上流は「外の復号器と比べて各 ch 89 dB 以上」と書く。過去の注釈に FFmpeg の振る舞いへの言及があり、言い換えた記録がある (CHANGELOG の r176 と、別の 1 行)。GPL の物から作ったと書いた所は無い【確】。
### 1-5 写すか自作かの線
- **書き直す (MIT の派生物、所属は「第三者の物」)**: oxideav-ac3 の塊の読み・exponent・bit allocation・mantissa・結合の展開・再行列化・IMDCT と、tables.rs の整数の表。
- **自作 (同じ A3 に置く。1 ディレクトリ 1 所属にする)**: ビット読み (`be32` (endian_be.h) で 32 bit をまとめて読み、シフトで 1 回に最大 16 bit を取る。1 bit・1 バイトずつの輪にしない。枠の終わりの 4 バイトだけは枠の外を読まず、残りを 0 で埋めた 32 bit を作る)、混ぜてから IMDCT、16 bit への丸め、浮動小数点の表 (式から作る)。
- **自作 (ML、共通実装)**: md_ac3.c、mr_raw.c の AC-3 の枝。
- **使わない**: codec-ac3 のコードと表 (照合にも使わない。§1-2 の結果は事実として残す)、oxideav の encoder・eac3/・crc.rs・container.rs・decoder.rs の Framer・wave_order.rs・`conceal_frame`・SPX・AHT。規格の文は写さない。
### 1-6 C のファイル割り (A3、計 約 1,230 行)
| ファイル | 行 | 元 (oxideav-ac3 src/) | 中身 |
|---|---|---|---|
| ac3.h | 30 | — | 外への口 (下) |
| ac3_int.h | 60 | audblk.rs `Ac3State`・`ChannelState` のうち AC-3 の欄 | 状態、ビット読み (`static inline`)、表の宣言 |
| ac3_tab.c | 150 | tables.rs | 整数の表と浮動小数点の表 |
| ac3_hdr.c | 90 | syncinfo.rs `parse`、bsi.rs `parse` の欄の順 | `ac3_header`、BSI (cmixlev・surmixlev を取り、残りは飛ばす) |
| ac3_blk.c | 330 | audblk.rs `parse_audblk_into`・`remat_band_count`・`decode_exponents` | 塊の頭 (blksw・dithflag・dynrng・結合の方針と座標・再行列化の旗・exponent・bit allocation の欄・dba・skip) |
| ac3_alloc.c | 130 | `run_bit_allocation`・`logadd`・`calc_lowcomp` | bap を出す |
| ac3_mant.c | 170 | `unpack_mantissas`・`fetch_mantissa`・`dither_lfsr`・`apply_rematrix`・`dsp_block` の結合と dynrng | 係数を作る |
| ac3_synth.c | 190 | imdct.rs `imdct_512_fft`・`imdct_256_pair_fft`・`ifft_r2_dit`・`butterflies`、`dsp_block` の窓と重ね | 混ぜ・IMDCT・窓・重ね・16 bit (混ぜと 16 bit は自作) |
| ac3.c | 80 | audblk.rs `decode_frame` | `ac3_new`・`ac3_free`・`ac3_reset`・`ac3_frame` |
```c
typedef struct { uint32_t size, hz, kbps; uint8_t kind, bsid, acmod, lfeon, fscod; } Ac3Hdr;   /* kind: 1 = AC-3、2 = E-AC-3。size = 枠のバイト数 */
int  ac3_header(const uint8_t *p, uint32_t n, Ac3Hdr *h);     /* n ≥ 8。0 = 枠の頭でない */
typedef struct Ac3 Ac3;
Ac3 *ac3_new(void);  void ac3_free(Ac3 *a);  void ac3_reset(Ac3 *a);          /* reset = 重なり (delay) を 0 に */
int  ac3_frame(Ac3 *a, const uint8_t *p, uint32_t size, int16_t *pcm, int out_ch);   /* 1 枠 → 1,536 フレーム (out_ch 1 か 2、並べて書く)。負 = 壊れた枠 */
```
- **表** (ac3_tab.c): 整数 約 0.8 KB = `kbps[19]` (u16)、`slowdec`・`fastdec`・`slowgain`・`dbpbtab` [4]、`floortab`・`fastgain` [8]、`bndtab[50]`・`bndsz[50]`、`latab[260]` (u8)、`hth[3][50]` (u16)、`baptab[64]`、`qbits[16]`。`masktab[256]` は `ac3_new` が `bndtab`・`bndsz` から作る。まとめ符号 (3・5・11 段) を展開した段の値の表 (32 × 3 + 128 × 3 + 128 × 2 = 736 個の float、2.9 KB。値は (2i − (n − 1)) ÷ n) と、FFT の並べ替えの表 (128 個の u8) は `ac3_new` が状態に作る。exponent の差 (7 bit → 3 つ) だけは割り算で出す。psd は `ac3_alloc.c` の中だけで持つ (3,072 − exp × 128)。
- **浮動小数点の表は定数** 768 個 (3 KB、9 桁で書く)。作り方の Python を README.OS32 に載せる:
  - `window[n]` = sqrt(S(n) ÷ (S(255) + 1))、S(n) = Σ_{j=0..n} I0(5π·sqrt(1 − ((2j − 256) ÷ 256)²))、I0(x) = Σ_k ((x÷2)^k ÷ k!)²。【確】tables.rs `WINDOW` (5 桁) との差は最大 5×10⁻⁶。
  - `xcs512[k]` = (−cos, −sin)(2π(8k + 1) ÷ 4096)、k < 128。`xcs256[k]` = 同 ÷ 2048、k < 64。`fftw[k]` = (cos, sin)(2πk ÷ 128)、k < 64 (64 点は 1 つおき)。【確】imdct.rs `LongTwiddle::build`・`ShortTwiddle::build`・`stage_twiddles`。
- 枠の大きさは表にしない: 48 kHz = kbps × 4、32 kHz = kbps × 6、44.1 kHz = (kbps × 320 ÷ 147 + (frmsizecod & 1)) × 2 バイト。【確】tables.rs `FRAME_SIZE_TABLE` の 38 行 × 3 列と全部一致。
### 1-7 移す時に変える所
- Rust の物: `Result`・`?` → 負の戻り値。借用を避けるための写し (`alloc_exp`・`AllocKey`・`.clone()`・`tails` の退避) は移さない。`Vec`・`OnceLock` → 定数の表。スライスの境界検査 → ビット読みが枠の終わりを越えたら 0 を返し、塊の終わりで「越えた」を 1 回見る。**配列の外へ書かないための次の検査は残す** (傷んだ .ac3 で普通に起きる): chbwcod > 60、cplbegf > cplendf + 2、塊 0 の chexpstr = 0 と結合の座標・方針の欠けは負で戻る、exponent は 0〜24 に切る、dba の band は 50 未満 (`parse_audblk_into`・`decode_exponents`・`run_bit_allocation`)。`debug_env`・`eprintln!`・`ToolStats`・`Probe` は移さない。f32 はそのまま `float` (手本の復号の道に f64 は無い【確】)。定数は `0.5f` と書く (PowerMac で double の演算にしない)。
- bit allocation は「その塊で exponent・baie・snroffste・deltbaie (結合は cplleake も) のどれかが来た ch だけ」計算し直す (手本の鍵の比べは移さない)。
- 手本は ch ごとに IMDCT してから混ぜる → §3 の「混ぜてから 2 回」。LFE は mantissa を読むだけで IMDCT しない。混ぜの係数は downmix.rs `fill_stereo`・`normalise` (2/1・3/1 の 0.7 は 0.7071 に、1/0 の 0.707 は 1.0 に)。
- **係数の倍率は 1 回だけ掛ける**: 塊の頭で ch と出口ごとに「混ぜの係数 (割った後) × dynrng × 2 × 32,767」を作り、出口の 2 本へ足す時に掛ける。× 2 は手本の `dsp_block` が IMDCT の後に掛ける物 (落とすと音が半分になる)。× 32,767 は 16 bit の幅。IMDCT の後は、窓・重ね・切り詰め・丸めだけになる。
- bsid は 8 まで (手本は 10 まで)。dynrng の式は drc.rs `dynrng_to_linear` の 1 つだけ移す。大きい配列 (係数 6 × 256、混ぜ 4 × 256、時間 2 × 512、重なり 2 × 256) は状態に置く (計 約 26 KB、`calloc` 1 回)。
### 1-8 置き先・所属・許諾
- 置き先 lib/media/ac3/ (§11 の TP/ac3)。build/sources/ownership.mk: `OWN_DIRECTORY += lib/media/ac3|第三者の物|-`、`OWN_FILE += lib/media/ac3/README.OS32|文書|-`、`OWN_FILE += LICENSES/oxideav-ac3.txt|第三者の物|-`。
- 各 .c の頭に「oxideav-ac3 v0.0.15 (c0e5a95) の <元のファイル> を C に書き直した。Copyright (c) 2026 Karpelès Lab Inc.、MIT」。README.OS32 に 版・元の URL・§1-6 の対応表・落とした物・足した物・表の作り方・「上流は追わない」。
- LICENSES/oxideav-ac3.txt (LICENSE の全文)、THIRD_PARTY.md に 1 行 (`C に書き直し、復号の AC-3 の道だけ`)、userland/deploy.yaml に /sys/licenses/oxideav-ac3.txt。

## 2. .ac3 の範囲 (§2 に「AC-3 の範囲」として)
- **`ac3_header`**: p[0..1] = 0x0B 0x77、bsid = p[5] >> 3。
  - bsid ≤ 10 (AC-3 の並び): fscod = p[4] >> 6 (3 は 0 を返す)、frmsizecod = p[4] & 63 (38 以上は 0)、kbps = 表[frmsizecod >> 1]、Hz = 48,000・44,100・32,000、size は §1-6 の式。acmod = p[6] >> 5、lfeon は頭から 51 + 2·[(acmod & 1) && acmod ≠ 1] + 2·[acmod & 4] + 2·[acmod = 2] ビット目。【確】素材 3 本 (p[6] = 0x43・0xeb・0x2f)。
  - bsid 11〜16 (E-AC-3 の並び): size = ((p[2] & 7) << 8 | p[3]) × 2 + 2、fscod = p[4] >> 6 (3 は Hz = 0)、acmod = (p[4] >> 1) & 7、lfeon = p[4] & 1。kbps = 0。【確】e.eac3 (p[4] = 0x34、枠 384 B)。
  - bsid 17 以上は 0。
- **見分け** (`mr_raw.probe` の頭、MP3 より先): ファイルの 0 バイト目で `ac3_header` が当たり、次の枠の頭 (size バイト先) が 4 KiB の中にあれば 0x0B77 を確かめる (無ければ確かめずに通す = 1 枠だけのファイル) → **80 点**。WAV・FLAC・Ogg の 100、ID3 の 90 より下、MP3 の 60・40 より上。**拡張子は見ない** (中身で決める)。頭に余りのある物・バイトを入れ替えた物 (0x77 0x0B)・WAV に入った AC-3 は当たらず「開けません」。
- **開く** (`raw_open` の頭で `mio_at(0, 8)` → 当たれば AC-3 の枝。ID3・APE の `bounds` は通さない): `s->pos` = 0、`s->hz`、`s->ch` = {2,1,2,3,3,4,4,5}[acmod] + lfeon、`nst` = 1、`container` と `a_name` = `AC-3` か `E-AC-3`。`Raw` に `u8 ac3, fscod; u32 kbps, nframes` を足す。
  - **断り方**: E-AC-3 か bsid 9・10 は `s->codec` = MC_OTHER → `prepare` が MW_UNKNOWN・NOSYS (Hz・ch・名前は入っている)。文は今の「この形式は再生できません: %s (E-AC-3)」。新しい文言は無い。bsid 8 以下は MC_AC3。
  - **長さ**: `nframes` = (MC_AC3 だけ。MC_OTHER は長さもビットレートも 0 のまま、割り算をせずに戻る) (バイト数 + 2) × Hz ÷ (kbps × 192,000) (64 bit、切り捨て)。`dur_ms` = `nframes` × 1,536,000 ÷ Hz、`bitrate` = kbps × 1,000。+ 2 は 44.1 kHz の枠の位置が平均より 2 バイト未満手前に来る分【確】(素材 2 本で −1.96〜+0.04)。
- **44.1 kHz**: 枠は 2 つの大きさが混じる (96 kbps は 416 と 418 B【確】)。読み手は大きさを仮定せず 32 KiB ずつ運ぶだけ (`fill` は今のまま)。
- **枠の途中で切れた時**: デコーダーが eof で 1 枠に足りない残りを捨てる (§3)。長さは切り捨てなので合う。
- 最初の枠と Hz が違う枠・bsid 9 以上の枠・出口が 1 ch なのに 1/0 でない枠は、鳴らさずに飛ばす (MP3 と同じ決め)。acmod が変わっても出口の ch 数が同じなら続けて鳴らす。

## 3. デコーダーの約束 (ML/md_ac3.c、自作 約 60 行)
- `open`: `ac3_new` (NOSPC)。断らない。`flush`: `ac3_reset`。`close`: `ac3_free`。`seek` は 0。
- **`audio`** (枚の続きへ直に書く。`skip` はいつも 1 なので `aout_reduce` は呼ばない。`le` = 0):
  ```
  used = 0;
  while (o->frames < SHEET_FRAMES && used < n) {
      q = p + used;  left = n - used;
      k = left >= 8 ? ac3_header(q, left, &h) : 0;
      if (left < 8 || (k == 1 && left < h.size + 2)) {                 /* 次の枠の頭まで届いていない */
          if (!eof) break;                                             /* 続きを待つ (used = 0 なら「もっと要る」) */
          if (k != 1 || left < h.size) { used = n; break; }            /* 切れた枠・端数は捨てて終わりへ */
      } else if (k != 1 || q[h.size] != 0x0B || q[h.size + 1] != 0x77) { used++; continue; }   /* 同期を 1 バイトずつ探す */
      if (h.bsid <= 8 && h.hz == o->hz && (o->ch == 2 || h.acmod == 1)) {
          s16 *dst = o->pcm + o->frames * o->ch;
          if (ac3_frame(st, q, h.size, dst, o->ch) < 0) { memset(dst, 0, 1536 * o->ch * 2); ac3_reset(st); }   /* 壊れた枠は無音 */
          o->frames += 1536;
      }
      used += h.size;
  }
  return used;
  ```
  - **1 回の `audio` で 1 枠** (32 ms ぶん)。間に `media_step` の `sndl_pump` が通り、遅い環境でも音が途切れない。1 枚は 6 枠で 9,216 フレーム (≤ `SHEET_CAP` 16,384【確】media_int.h、48 kHz で 192 ms)。置き場 64 KiB に 6 枠 (最大 3,840 B × 6) が入る。
  - 溜め: 無い (枠は 1 つで閉じる)。持ち越すのは重なり 256 × 2 だけ。「次の枠の頭を確かめてから解く」ので、同期の状態は持たない。eof では確かめずに最後の枠を解く。
- **混ぜ方** (Lo/Ro。行の和で割って 1.0 を超えない。c = cmixlev {0.7071, 0.5946, 0.5, 0.5946}、s = surmixlev {0.7071, 0.5, 0, 0.5}):
  | acmod (流れの並び) | L | R | 割る数 |
  |---|---|---|---|
  | 0 = 1+1 (Ch1 Ch2) | Ch1 | Ch2 | 1 |
  | 1 = 1/0 (C) | C | C | 1 (出口が 1 ch なら C そのまま) |
  | 2 = 2/0 (L R) | L | R | 1 |
  | 3 = 3/0 (L C R) | L + c·C | R + c·C | 1 + c |
  | 4 = 2/1 (L R S) | L + 0.7071·s·S | R + 0.7071·s·S | 1 + 0.7071·s |
  | 5 = 3/1 (L C R S) | L + c·C + 0.7071·s·S | R + c·C + 0.7071·s·S | 1 + c + 0.7071·s |
  | 6 = 2/2 (L R SL SR) | L + s·SL | R + s·SR | 1 + s |
  | 7 = 3/2 (L C R SL SR) | L + c·C + s·SL | R + c·C + s·SR | 1 + c + s |
  - 【確】5.1 (c = 0.5946、s = 0.5) で 0.4773・0.2837・0.2386。ffmpeg の `-downmix stereo` の出力と振れ幅が一致 (1,955・1,162・977 / 4,096)。
  - **LFE は混ぜない** (mantissa は読んで捨てる)。Lt/Rt は作らない。bsid 6 の代わりの係数は読まない。2 か国語 (1+1) は左右に分けて出し、片方を選ぶ口は作らない。
  - **混ぜてから IMDCT**: 塊ごとに、長い塊の ch と短い塊 (blksw) の ch を別々に、係数のまま出口の 2 本へ足す (最大 4 本)。空でない物だけ IMDCT し (普通は 2 回、ch で blksw が違う塊だけ 4 回)、時間の列を足してから窓と重ね。窓は長短で同じ【確】(`dsp_block`) なので ch ごとに解いた結果と同じ。重なりは出口の 2 本ぶんだけ持つ。
- **ディザ**: 有り (dithflag の立つ ch の bap = 0 の所に乱数 × 0.707、結合の所も)。乱数は xorshift32、種は固定、`flush` で戻さない。
- **動的範囲**: dynrng を掛ける (枠の最初の塊に無ければ 1.0、以後は前の値。1+1 は ch ごと)。compr・ダイアログの正規化・CRC は使わない (読み飛ばす)。
- **16 bit へ**: 倍率は係数に掛け済み (§1-7) → −32,768〜32,767 に切り詰め → ± 0.5 を足して `(int)` (四捨五入)。`lrintf` は libm なので使わない。
- **送りの後**: `flush` で重なりが 0 になり、次の枠の最初の 256 フレームは窓で立ち上がる (5 ms)。手当ては無い。

## 4. 送り (`mr_raw.seek` の AC-3 の枝)
```
k = us * hz / 1536000000;                                   /* 枠の番号 (64 bit) */
if (k >= nframes) { pos = m->f.size;  got = us; }
else { pos = k * kbps * 192000 / hz;  if (fscod == 1 && k) pos = (pos & ~1) - 2;  got = k * 1536000000 / hz; }
```
- 48・32 kHz は枠の頭ちょうど。44.1 kHz は枠の頭の 0〜4 バイト手前で、デコーダーの同期探しが次の頭に着く【確】(ffmpeg 製の 2 本で、枠の頭は k × 平均の −1.96〜+0.04 バイト)。44.1 kHz で大きさを 1 つしか使わないエンコーダーの物は、96 kbps で 1 枠に約 2 バイト (約 0.5 %) ずつ位置がずれる。手当てはしない。
- got は枠の境 (頼んだ時刻の 0〜32 ms 手前)。`media_seek` の枠は変えない (`flush` → `aout_reset(got)`)。mplay・鍵・`-t` は変えない。

## 5. 速さと大きさ (全部見積もり【未】)
- IMDCT 1 回 (512 点): 前のひねり 128 × (掛け 4 + 足し 2)、128 点の FFT = 7 段 × 64 = 448 個の蝶 × (掛け 4 + 足し 6)、後のひねり 128 × (4 + 2)、窓と重ね 256 × (2 + 1) = **掛け 約 3,330・足し 約 3,460**。x87 で 1 演算 6〜8 クロック (読み書き込み) として 約 45,000 クロック = 0.17 ms (266 MHz)。
- 1 枠 (5.1、448 kbps、Ra266): IMDCT 12 回 2.0 ms、mantissa 約 7,000 個 × 60 クロック 1.6 ms、bit allocation 0.8 ms (毎塊やり直す最悪で 2.4 ms)、混ぜ 0.4 ms、16 bit 0.5 ms、ほか 0.3 ms = **5.6〜7.2 ms** (32 ms ぶんの音。CPU の 18〜23 %。§7 の「約 6.7 ms」と合う)。
- **1 回 (1 枠) = 6〜7 ms で、70 ms の内**。2 ch 192 kbps は 1 枠 約 3.8 ms。G4 は約半分。**速くする必要は無い**。受入で超えたら FFT を 4 分割の形にする (その時に決める)。
- x87 の注意: (1) `float` で足りる。x87 は途中が 80 bit なので、x86・PowerMac・ホスト (SSE) で下の桁が違う → 検査は PCM の一致でなく数・高さ・振れ幅で見る。(2) とても小さい数 (denormal) は出ない (帰還が無く、係数は結合の座標を掛けても float の正規の範囲)。(3) A3 と md_ac3 は MMX を使わず、`audio` の中で `sndl_pump` を呼ばない。md_pcm は `emms` 済み【確】(md_pcm.c)。(4) `-ffast-math` は付けない。(5) `(int)` の丸めの制御語の出し入れが輪の外へ出るかは【未】(出なくても 1 枠 0.5 ms の内)。
- 大きさ: x86 で mplay.bin + 約 22 KB (コード 16、表 4、つなぎ 2)。RAM + 約 26 KB。

## 6. 変えるファイル・`media_core`・受入・段
- 新設 (書き直し): A3 の 9 本 (§1-6) と README.OS32、LICENSES/oxideav-ac3.txt。新設 (自作): ML/md_ac3.c (60)。
- 直す: ML/mr_raw.c (`probe`・`raw_open`・`raw_seek` の枝と `Raw`、+ 70)、ML/formats.c (`&md_ac3`)、ML/media.c (`aout_open` の ch、1 行)、build/libs.mk (`AC3_OBJ` = lib/media/ac3/*.c を今の `lib/media/%_prog.o` の規則で組んで `$(LIBDIR)/libac3.a`、`ALL_LIB_OBJ`、`INC_libos32media` に `-Ilib/media/ac3`、clean の行)、build/apps.mk (`APP_GRP_mplay` に libac3.a)、build/sources/ownership.mk (3 行)、userland/deploy.yaml、THIRD_PARTY.md、assets/filetypes (`.ac3=/bin/mplay.bin`)、docs/manpages/mplay.1・README.md・命令の一覧 (形式に AC-3)、MEDIA_DESIGN (§2 の行と「AC-3 の範囲」、§3-2 の 1 文、§11・§12・§15)、tests/registry.toml の `media_core` (sources に `lib/media/ac3`、expect、変異)、tests/support/fixtures/media/player.c (AC-3 の枝: `a_ch` 6 で声は 2 ch、Hz、長さ、送りの got)、tests/sound/media_core.py (cc の行に `-Ilib/media/ac3` と A3 の .c。`-lm` を足さずに組める事が libm なしの確かめになる)、tests/support/fixtures/media/ (README.md・素材)。os32_media.h・KAPI・ABI・文言 (ja.po・en.po)・mplay の 4 本は変えない。触る検査: `media_core`、`third_party_licenses`、`c_dialect`、`src_owner`、`build_sources`。
- **素材 5 本** (PM が作る。`F` = `ffmpeg -y -f lavfi`。大きさと枠は ffmpeg 8.0.1 で作って確かめた【確】):
  | ファイル | 作り方 | 中身 |
  |---|---|---|
  | st.ac3 (12,288 B) | `F -i "sine=frequency=1000:sample_rate=48000:duration=1" -ac 2 -c:a ac3 -b:a 96k` | 2/0、32 枠 × 384 B = 49,152 フレーム、振れ幅 2,896 |
  | st44.ac3 (12,120 B) | 同上 `sample_rate=44100` | 29 枠 (416 B と 418 B) = 44,544 フレーム |
  | mono.ac3 (8,064 B) | 同上 `sample_rate=32000`・`-ac 1 -b:a 64k` | 1/0、21 枠 = 32,256 フレーム、振れ幅 4,095 |
  | s51.ac3 (14,336 B) | 300・500・700・60・1,100・1,300 Hz の `sine=f=…:r=48000:d=0.5` を 6 本 `-f lavfi -i` で並べ、`-filter_complex "[0][1][2][3][4][5]join=inputs=6:channel_layout=5.1:map=0.0-FL\|1.0-FR\|2.0-FC\|3.0-LFE\|4.0-BL\|5.0-BR[a]" -map "[a]" -c:a ac3 -b:a 224k` | 3/2 + LFE、16 枠 × 896 B = 24,576 フレーム、cmixlev 1・surmixlev 1。`map` を書かないと 1 本目が C に入る【確】 |
  | e.eac3 (3,072 B) | `F -i "sine=frequency=1000:sample_rate=48000:duration=0.25" -ac 2 -c:a eac3 -b:a 96k` | E-AC-3、bsid 16 |
  検査が自分で作る物: 頭に 0 を 3 バイト足した物、3,940 バイトで切った物 (10 枠 + 100 B)。
- **場面** (値は作り方から出す。ハッシュは使わない。「残り」= 中ほどの 0.2 秒から 1 kHz の成分を引いた残りの RMS ÷ 全体の RMS):
  1. st.ac3: 49,152 フレーム、上昇交差 1,000 ± 2、残り 1 % 以下 (ffmpeg の復号で 0.02 %、§1-2 の窓の誤りで 8.9 %【確】)、名前と `container` `AC-3`、`a_ch` 2、長さ 1,024 ms、96,000 bps。
  2. st44.ac3: 44,544 フレーム、上昇交差 1,000 ± 2、長さ 1,010 ms、声は 44.1 kHz。
  3. mono.ac3: 1 ch で 32,256 フレーム、残り 1 % 以下、振れ幅 4,095 ± 3 %、長さ 1,008 ms。
  4. s51.ac3: `a_ch` 6、出るのは 2 ch 24,576 フレーム。中ほど 0.3 秒の成分の振れ幅: L は 300 Hz 1,955・700 Hz 1,162・1,100 Hz 977 (± 3 %)、500・1,300・60 Hz は 40 以下。R は 500 Hz 1,955・700 Hz 1,162・1,300 Hz 977、300・1,100・60 Hz は 40 以下。
  5. 断り: e.eac3 = NOSYS・MW_UNKNOWN・名前 `E-AC-3`・48,000 Hz・2 ch。頭に 3 バイト = IO。
  6. 切った物: 15,360 フレームで終わりに着く、長さ 320 ms。
  7. 送り (500 ms へ、各 1 回): st.ac3 は got 480 ms、その後に出るのは 26,112 フレームちょうど。st44.ac3 は got 487 ms、23,040 フレームちょうど (44.1 kHz の位置の式と同期探し)。
- **変異 2 本**: ① ac3_synth.c の混ぜの「行の和で割る」を外す → 場面 4 の振れ幅。② ac3_hdr.c の 44.1 kHz の `+ (frmsizecod & 1)` を外す → 場面 2 のフレーム数。
- **受入** (両機種で同じ手順。長い素材は置かない): (1) `mplay -i` で 5.1・448 kbps の 3 分の自作の素材が `AC-3 48.0kHz 6ch 448kbps` と長さを出す。(2) `mplay` で最後まで切れずに鳴り、空白・← →・↑ ↓・n・q が効く。(3) 44.1 kHz の 2 ch と 1 ch が鳴る。(4) e.eac3 は断りの文と終了値 1。(5) ファイラで .ac3 を選ぶと鳴る。(6) 1 枚の時間を段 3 と同じ測り方で測り、§7 に書く。
- **段は割らない** (書き直し 1,230 + 自作 170 + 検査 約 120 行、1 日)。順は: A3 を両機種でリンクまで → PC の cc で A3 だけを組み、素材 4 本を ffmpeg の復号と比べる (残り 1 % 以下、s51 は 6 ch を出さないので混ぜた後の振れ幅で)。短い塊は素材に無いので、使い捨ての台で確かめる (リポジトリに入れない): (a) 256 点の IMDCT 2 本を、定義の式を直に足した値と比べる (b) 実物の長い .ac3 を 1 本、最後まで解いて ffmpeg の復号と比べ、blksw・dba・dynrng・結合の出た塊の数を数える (ch で blksw が違う塊の差は、相手の側が崩れる事があるので不具合と決めない) → つなぎと検査。割るなら線は「A3 と PC での照合まで (4a、利用者に見える物は無い)」と「読み手・md_ac3・検査・文書 (4b)」。

## 7. 未確認
1. 書き直した C が ffmpeg の復号と合うか (oxideav-ac3 そのものは動かしていない)。段の最初に PC で確かめる。
2. Ra266・G4 での 1 枚の時間と、大きさ・RAM (§5 は演算の数と行数からの見積もり)。
3. 1+1・bsid 6・圧縮の強い dynrng の物の音 (素材に無い)。
4. 市販の DVD から取った 5.1 の .ac3 での音。
5. gcc の x87 で `(int)` の丸めが輪の中で遅くならないか。

## 8. 確定 (2026-12-31、Opus のレビュー、PM が反映)
- 採った: E-AC-3 の長さの 0 除算、残す境界の検査の名指し、ビット読みの形、倍率を 1 回にまとめる、短い塊の照合、player.c、表の食い違い、44.1 kHz のずれの文、係数の大きさの文。
- 削った: bsid 9 の場面、E-AC-3 の fscod2 の枝、状態の psd。
