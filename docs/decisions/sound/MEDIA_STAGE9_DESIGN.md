# mplay の段 9 の細部 (MPEG の CPU の道を速く、音を守る)

> 状態: **現行 (2026-12-31)** — 設計は確定 (Opus のレビュー 16 件を反映)、段 9a から実装する。[MEDIA_DESIGN](MEDIA_DESIGN.md) (以下 MD) の段 9 の細部。段の状態は票 TASK_MEDIA が持つ。基点は 99ec82cd0 (int-1231m)。
> S5・S7 = [段 5・6](MEDIA_STAGE5_DESIGN.md)・[段 7](MEDIA_STAGE7_DESIGN.md) の細部、DS = docs/decisions/gui/DVD_SHADER_DESIGN.md、D6 = docs/decisions/gui/GFX_LIB2_D6_DESIGN.md。GV = userland/lib/gfx/v2、ML = userland/lib/media、S = sys/hal/gfx/sync。
> 印: 【測】= PC で測った、【実】= int-1231m の実測 (実機のノート、PEGC は受入 539)、【確】= コードで確かめた、【見】= 見積もり、【未】= 未確認。
> PC の台 (リポジトリには入れない) は Ryzen AI 7 350、gcc 15.2 -O2、x86-64。PC の値は順位と比に使い、実機の ms は換算 (§1-4)。

## 0. 結論

1. **最初の段 (9a) は音を守る直しで、小さい** (ML/vout.c ±45 行、ML/md_mpv.c + 16 行、今ある口だけ)。音が延びる原因は 2 つの割れない呼び出し: (a) 1 枚ぶんの `gfx2_draw_present` (NP21/W の PEGC で約 150 ms)、(b) CPU の道の 1 枚ぶんの `gfx2_mpeg_items` (G4 の 720×480 で約 115〜145 ms、NP21/W で約 800 ms)。どちらも帯に分け、帯ごとに `sndl_pump`。**合格線 1 = 音が素材どおりの長さで鳴り切る** (G4・Trident。PEGC も同じ線で見るが、PEGC で落ちても 9a は G4 と Trident の合格で取り込む)。
2. 次に行の書き込みの輪 (9b、カーネル 1 ファイル)、復元の本体 (9c)、直流の近道 (9d)。AltiVec 版は os32powerpc の別の段 (9v) で、この設計は差し込む境目だけを決める (§3-6)。Trident は内訳の実測の後に 9t・9e で詰める (§8-3)。PEGC は 9a (音) までで、枚数の合格線を置かない (ラスタの書き込みが限界を決める)。
3. 復元 (720×480 の a30.m2v、PC【測】): 今 2.71〜2.92 ms/枚 → 試作 **0.289 (MMX、約 10 倍)・0.512 (32 bit の C、5.7 倍)**。今の道と全画素が同じ (§6)。

| 機械・道 | 素材 | 今 | 9a〜9d の後【見】 | 9v (AltiVec) の後【見】 |
|---|---|---|---|---|
| G4 (Rage 128 の層、復元は CPU) | MPEG-2 352×240 + 音 (join) | 【実】約 20 枚/秒 (193/600 飛ばし) | **等速** (1 枚 約 22 ms) | 等速 (約 16 ms) |
| 同 | MPEG-2 720×480 (a30、5.3 Mbps) | 【実】約 5.7 枚/秒 (730/900 飛ばし) | **約 19 枚/秒** (52 ms) | **約 27〜30 枚/秒** (33〜37 ms)。読み解き 13 ms + 逆量子化 2.5 ms は残る (8 Mbps なら読み解き 約 19 ms) |
| 同 | 720×480 + 音 (il20) | 【実】音が 0.72 倍に延びる | 9a で音は素材どおり。絵は上と同じ | 同左 |
| 同 | 720×480 の最悪の絵 (全部 2 方向・斜めの半画素・全 block に係数) | 【見】約 2.5 枚/秒 | 約 5 枚/秒 | 約 12 枚/秒 |
| NP21/W (PEGC) | MPEG-1 352×240 (av60)、MPEG-2 352×240 (join)・720×480 (il20)、どれも音つき | 【実】60 秒の素材が 72.8 秒 (出した 1 枚 約 500 ms)、20 秒の素材が 37.1 秒・49.3 秒 | 音だけを見る。av60・join は 9a で素材どおり (pl_mpeg の 1 枚が長ければ av60 は落ちる、§4-4)。il20 は 9c の後。枚数は記録だけ | — |
| Ra266 の Trident (CPU の道) | MPEG-1 352×240 + 音 (av60) | 【実】時間は収まる (62.2 秒)、約 7 枚/秒 | 9a〜9d では変わらない。9t・9e で詰める (§8-3) | — |
| Ra266 の GeForce (装置の道) | 720×480 + 音 (a60) | 【実】16〜18 枚/秒。音なしの a30 は 7/900 飛ばし | **段 9 は効かない** (§4-5)。切り分けを先に | — |

**親の設計と変わる点**
- MD §12: 段 9 を 9a〜9d + 9v に割り、先頭に音の直しを置く。受入の先頭は音。9t (Trident の重ね合わせ)・9e (MPEG-1 の載せ替え) は Trident の内訳の後に順を決める。
- MD §4「GV/mpeg_cpu.c 約 320 行」→ 新設 3 ファイル 約 310 行。**今の 1 画素の道 (`restore`・`decode`・GV/mpeg_predict.c) は消す** (U204。絵の外を指す動きも新しい道が受ける)。検査 `gfx2_mpeg_predict` は台を付け替える (§6)。
- MD §4「PowerMac は 32 bit の C、IDCT も」→ C の IDCT の本体は触らない (疎な形の試作は PC で差が無かった、§1-3)。入れるのは直流の近道。PowerMac の速い版は AltiVec (ユーザー 12-31、os32powerpc)。
- S7 §3「`get` で `gfx2_mpeg_items` を 1 回」→ CPU の道 (`dec` = 2) だけ MB の行の帯で呼ぶ。S5 §3-4「HOSTDATA 1 件 → present」→ 帯ごと。出力の枚は 1 枚ぶん (614 KB) から帯 1 本 (32 KiB)。
- S7 §8・MD §7 の見積もり: G4 の 720×480 は「10〜14 枚/秒」→ C で約 19、AltiVec で 27〜30。G4 の今は実測 5.7 (親は 2〜4)。
- S5 §2-2: MPEG-1 の載せ替えの条件を直す (§5)。

## 1. 実物の確認

### 1-1 MPEG-2 の CPU の道 (a30.m2v、720×480・900 枚。画面 640×480・16 bit)【測】
1 枚の中身: 項目 1,350、係数つきの block 1,315 (語 25,681)、口 1,311 (半画素なし 1,173・横 31・縦 44・斜め 62)、2 方向 67 MB、動き 0・係数なしの写し 869 MB、場の予測 0 (il20.mpg は 23)。

| 所 (関数は実在【確】) | 1 枚あたり | 割合 |
|---|---|---|
| 復元 `gfx2_mpeg_items` → `execute` (GV/mpeg_block.c) | 2.88 ms | 84 % |
| 　`interpolate` (GV/mpeg_predict.c、1 画素ずつ) | 503,323 回 | 全体の 38 % |
| 　`restore` (`execute` に展開。残差の足し・飽和・格納を 1 画素ずつ) | 8,100 回 | 20 % |
| 　`mpeg_predict` (1 画素ごとの入口) | 477,608 回 | 16 % |
| 　`mpeg_idct`・`mpeg_idct_fast`、`mpeg_iq_words` | 1,284 回、1,315 回 | 4 %、2 % |
| 読み解き `mpv_put` → `mpv_block` (ML/mpv_vlc.c) | 1,315 回、0.25 ms | 10 % |
| 出口 `vout_show` (`vout_yuv_row` 480 回 + 拡大 + 写し) | 0.28 ms | 8 % (`vout_yuv_row` 5 %) |
| 音 MP2 48 kHz の復号 (a60.mpg) | 0.015 ms | 0.4 % |

### 1-2 MPEG-1 の道 (v30.m1v、352×240・900 枚・1.1 Mbps、I 61・P 240・B 599)【測】
| 所 | 1 枚あたり | 割合 (gprof、20 回) |
|---|---|---|
| pl_mpeg の復号 計 | 0.24 ms (最長の 1 枚 0.55〜0.70 ms) | 68 % |
| 　`plm_buffer_read` (1 bit ずつ)、`plm_video_process_macroblock` (動き補償、1 画素ずつ) | 36,316 回、999 回 | 19 %、18 % |
| 　`plm_video_decode_block`・`plm_video_idct` | 398 回・289 回 | 12 %・6 % |
| 出口 計 (`vout_show`) | 0.094 ms (8 bit 0.113、1024×768 0.134) | 28 % |
| 　`vout_yuv_row` (MMX、240 回)・`show_planes` (拡大 + 同じ行の写し) | 0.046・0.036 ms | 20 %・16 % |
- 行の書き込み (PC では測れない)【確】: `gfx2_draw_present` → カーネルの `gfx2_present_draw` (sys/hal/gfx/v2/display.c) → `gfx2_commit_bound` (draw_dirty.c) → `layer_present` → 機種の present (PEGC は sys/platform/pc98/video/pegc_draw.c `present`、Trident は sys/dev/video/trident/present.c `tri_front_rows`) → `gfxsync_write_rows` → 行ごとに `gfxsync_row_write` (S/sync_write.c)。配布の設定 (assets/gfx/sync.cfg) は PEGC・Trident とも unit = 4・PLAIN で、4 バイトごとに「単位の決め直し + 方式の分岐 3 つ」を通る。Trident は 25.8 MB/秒 (TRI_BWCE_DESIGN §1)。

### 1-3 試作の結果 (復元だけ、ms/枚。U204 に合わせた最後の形)【測】
| 素材 | 今 (MMX の IDCT / C) | 9c + 9d (MMX / C) |
|---|---|---|
| a30.m2v 720×480 | 2.71 / 2.92 | **0.289 / 0.512** (9c だけなら 0.306 / 0.597) |
| il20.mpg 720×480 飛び越し | 2.80 / — | 0.277 / 0.422 |
| 同じ絵を 352×240 の MPEG-2 に直した物 (mat/v30p.m2v) | 0.68 / — | 0.084 / 0.162 |
| gfxdiag と同じ最悪の 1 枚、係数あり・予測だけ | 6.4・5.3 / 7.3・5.1 | 1.70・0.32 / 3.53・0.65 |
- C の列は自動のベクトル化を切った値 (G4 の C の代わり)。残り (C の 0.512 ms): IDCT 約 6 割、予測・足し・格納 3 割、逆量子化 1 割。**入れない物**: IDCT を語の列から直に解く疎な C。値は同じだったが a30 で 0.540 → 0.543 ms と差が無かった。

### 1-4 実機への換算
- **Ra266 = PC の約 105 倍** (MMX の計算)【測 + DS §8】: gfxdiag と同じ 8,100 block で、逆量子化 0.123 ms (Ra266 12.39 ms)、逆量子化 + MMX の IDCT 1.18 ms (129.05 ms)。**pl_mpeg と出口には甘い** (この比だと Trident の MPEG-1 は約 17 枚/秒、実測は約 7)。Ra266 の CPU の道の枚数は見積もらず、記録する。
- **G4 = PC の約 51 倍** (C)【実から逆算、2 点で合う】: a30 は解いた 1 枚 176 ms (30 秒で 170 枚) = (読み解き 0.25 + 復元 2.92) × 51 + 層へ 5 + 帰線待ち 8。同じ比で join (352×240) は 50 ms、実測 49 ms。AltiVec の列は命令の数からの見積もり (IDCT 5 倍、予測と足し 2.5 倍、逆量子化は同じ) で、実測は無い。

## 2. データの流れ (720×480 の 1 枚。U194・U204)

| 所 | 1 回の量 | 今の単位 | 設計の単位 | 呼び出し (今 → 設計) | 1 バイトが残る所と理由 |
|---|---|---|---|---|---|
| 予測 1 口 | 輝度 16×16 (場の部は 16×8)、色差 8×8 ×2 | 1 画素 | 行ごとに 8 B (MMX)・4 B (C)・16 B (AltiVec) | 約 50 万 → 約 1,300 (口 × 面) | 無し (幅は 8 の倍数) |
| 係数なし・1 口の続き (飛ばし) | 16 × N 画素 × 16 行 | 1 画素 | **N 個を 1 回** (幅 16N)、面へ直に | 869 MB → 約 130 回 | 無し |
| 2 口の平均 | 同じ量 | 1 画素 | 2 口目を「予測 + 控えと平均」の 1 回で | — | 無し |
| 絵の外を指す口 (規格の外) | 17×17 画素まで | 1 画素 | 行ごとに「左を端の値で埋める (4 B) → 中を 4 B で写す → 右を埋める」 | 規格の内の絵では 0 回 | 中の写しの尻 3 バイトまで (端の半端) |
| 逆量子化 | block の語 n 個 (平均 20) | 32 bit の語 | 変えない (`mpeg_iq_words`) | 1,315 | 無し (語ごとなのは端数合わせが前の和で決まるため) |
| IDCT | 64 個 (16 bit) | MMX の積和・C | 同じ。直流だけ・直流 + [7][7] は式 1 本 | 1,315 → 795 + 近道 520 | 無し |
| 残差の足し | 8×8 | 1 画素 | MMX は行 8 B。C は 4 画素を 32 bit で読み、語の中で足して切り、32 bit で書く | 84 KB/枚 | 無し |
| 格納 (控え → 面) | 16×16 + 8×8 ×2 | 1 バイト | 8 B ずつ。面は読み返さない | 1,350 × 3 面 | 無し |
| 読み解き | 1 枚 33 KB | 32 bit を覗いて表引き | 変えない | — | 無し (可変長の符号。開始符号の探しは 4 B、済み) |
| 色の変換 (x86) | 元の 1 行 | 8 画素 (MMX) | 変えない | 480 | 幅 ÷ 8 の余り (端の半端) |
| 色の変換 (PowerPC の C、層の無い画面だけ) | 元の 1 行 | **1 画素** | 輝度 4 B・色差 2 B ずつ読み、4 画素を 32 bit で書く (9a) | 480 | 幅 ÷ 4 の余り |
| 横の拡大 (`show_planes`) | 的の 1 行 | **1 画素ずつ読み書き** | 書きは 32 bit (8 bit 色は 4 画素、16 bit は 2 画素)。読みは表の位置から 1 画素 (9a) | 的の行の数 | 読み: 拡大の表が画素ごとに位置を決める (仕様が幅を決める所) |
| 画面へ | 的の全部 (614 KB) を 1 件 | 1 枚 | **帯 32 KiB ごとに HOSTDATA + present + 音の補充** | 2 → 帯の数 × 2 | 無し |
| 行の書き込み (カーネル) | 行 (640〜2,048 B) | 4 B ごとに分岐 4 つ | PLAIN の時は 4 B の輪だけ (9b) | — | 頭と尻のそろえの半端 |
| pl_mpeg の中 (無改変の既製品) | 1 枚 | 1 bit・1 画素 | 変えない | — | U204 の対象外 (PM 決定)。直すなら載せ替え (§5) |

## 3. 関数の形

### 3-1 口 (GV/mpeg_int.h に宣言。SDK の口・KAPI は変えない)
```c
/* 絵の項目 n 個を CPU で復元する。views は execute が lock した面 (今と同じ)。新設 GV/mpeg_cpu.c */
void mpeg_cpu(const GFX2_MpegHead *head, const GFX2_MpegItem *mb, u32 n, const u32 *level,
              struct mpeg_view views[3][3]);
/* この機械に速い版があるか。有無を見る所はここだけ (初回に決めて覚える)。新設 GV/<機種>/mpeg_mc_fast.c */
int mpeg_fast_have(void);
/* 予測 1 口を dst の w×h バイトへ。mode: bit0 横の半画素、bit1 縦の半画素、bit2 dst と平均。
   step = 横の隣までのバイト数 (1。NV12 の色差は 2)。w は 8 の倍数、h は 4・8・16。
   src は mode の半画素の向きにだけ 1 つ多く読める (bit0 なら右に step、bit1 なら下に 1 行)。dst と src は重ならない。戻り 1 = 済み、0 = 受けない (呼び手が C の式で)。 */
int mpeg_mc_fast(u8 *dst, u32 dstride, const u8 *src, u32 sstride, u32 w, u32 h, u32 mode, u32 step);
/* 8×8 の残差を足して 0〜255 に切る。pred = 0 は残差だけ。戻りは同じ。 */
int mpeg_add_fast(u8 *dst, u32 dstride, const short res[64], u32 pred);
/* 今ある口。形は変えない。中の有無の判定だけ mpeg_fast_have() に替える。 */
int mpeg_idct_fast(const short in[64], short out[64]);
/* 直流 dc と [7][7] の tail (−2〜2) だけの block。新設、GV/mpeg_idct.c */
void mpeg_idct_flat(int dc, int tail, short out[64]);
```
- 共通の C は GV/mpeg_cpu.c の `mc_c`・`add_c` (static) と今の `mpeg_idct`。輪の中の読み書きは `__builtin_memcpy` (4 B) か `__m64` の直。`memcpy`・`memset` を呼ばない。
- `mpeg_residual` の形は変えない (64 個を埋める)。シェーダーの道も同じ関数を使い続ける。

### 3-2 丸めの式 (バイトごとの値は今の `interpolate`・`mpeg_predict` と同じ)
| mode & 3 | 値 | 32 bit の C (4 バイトまとめて) | MMX (8 バイト) |
|---|---|---|---|
| 0 | a | 語のまま | movq |
| 1・2 | (a + b + 1) >> 1。b = 右隣 (step 先)・下の行 | `(a\|b) − (((a^b) & 0xFEFEFEFE) >> 1)` | 同じ式を por・pxor・pand・psrlq・psubb で |
| 3 | (a + b + c + d + 2) >> 2 | `Σ((x >> 2) & 0x3F3F3F3F) + (((Σ(x & 0x03030303) + 0x02020202) >> 2) & 0x03030303)` | 16 bit に広げて和 + 2、psrlw 2、packuswb |
| + 4 | 上の値 p と dst の q で (p + q + 1) >> 1 | 平均の式 | 同じ |
- `pavgb` は使わない (Pentium MMX・Pentium II に無い)。どの式も桁あふれが隣のバイトへ出ない。
- `add_c`: 予測の 4 バイトを 1 語で読み、バイトの位置ごとに `切る(残差 + 画素)` を語に組んで 1 語で書く。NV12 の色差は Cb・Cr の残差を交互に取る (C だけ。装置が断った絵しか通らない)。

### 3-3 `mpeg_cpu` の 1 項目 (幅 W・高さ H は輝度 16、色差 8。x0 = W × mbx、y0 = H × mby)
1. **飛ばしの続き**: 部が 1 つ・口が 1 つ・`cbp` = 0 の項目は、次の項目が「同じ行・`mbx` + 1・`cbp` = 0・同じ `pred`・2 口目なし・`tap[0][0]` の 6 バイトが同じ」の間まとめ、面ごとに予測を 1 回 (幅 W × 続きの数)、面へ直に書く。続きの四角が絵の外にかかる時は 1 項目ずつ。
2. **ほか**: 面の組ごと (Y・Cb・Cr。YV12 は Cb と Cr の面が入れ替わる = 面の番号 3 − 成分、今と同じ。NV12 は Y と CbCr = 幅 16 バイト・step 2) に、スタックの控え `temp[16×16]` (16 バイト整列、刻みはいつも 16。色差は左の 8 バイト) へ予測 → 係数つきの block に `mpeg_residual` の残差を足す → 控えを面へ 8 B ずつ。イントラは残差だけ (`pred` = 0)。
3. **口 1 つ**: 四角 `[x0 + (dx >> 1), + W + (dx & 1)] × [yorg + (dy >> 1), + h + (dy & 1)]` が参照の格子 (こま、または場 = 高さの半分) の内なら面を直に読む。外なら、端を重ねた控え (17 行 × 44 バイト) を §2 の形で作って読む (D6 §2 の「端複製」と同じ値)。

| 絵 | 予測の型 | 部 k の行 (控え) | 参照の行 (物理) | 部の高さ |
|---|---|---|---|---|
| こま | FRAME | 0〜H−1 | y0 + (dy >> 1)、刻み pitch | H |
| こま | FIELD・DUAL_PRIME | k、k + 2、… (刻み 2 行) | 2 × (y0/2 + (dy >> 1)) + parity、刻み 2 × pitch | H/2 |
| 場 | FIELD・DUAL_PRIME | 0〜H−1 | 2 × (y0 + (dy >> 1)) + parity、同 | H |
| 場 | 16X8 | k × H/2 から | 2 × (y0 + k × H/2 + (dy >> 1)) + parity、同 | H/2 |
- 色差の dx・dy は `/ 2` (0 向きの切り捨て、今と同じ)。口は 1 つ目が mode、2 つ目が mode | 4 (両方向・dual prime)。
- **場の DCT** (こまの絵の輝度で `dct` = 1): block b は控えの行 `b/2 + 2j`、刻み 2 行。ほかは `(b/2) × 8 + j`。横は `(b & 1) × 8`。
- **面へ**: こまの絵は y0 行から刻み pitch、場の絵は `2 × y0 + picture − 1` 行から刻み 2 × pitch。
- **主記憶と VRAM の違いは無い**: 書く先を読み返さず、参照は使う画素を 1 回ずつ読む。装置が断った絵 (NV12・VRAM、S7 §5) も同じ道【時間は未】。

### 3-4 直流の近道 (`mpeg_residual` の頭、9d)
- `mpeg_iq_words` の後、語の位置が「0 と 63 だけ、[63] は −2〜2」なら `mpeg_idct_flat(dc, tail, residual)` で終わる (`dc` はイントラなら + 1024)。ほかは今のまま。`mpeg_idct_dc` (63 個の走査) は呼び手が無くなるので消す。
- 式: `q = dc × 11585`、`H = (q + 16384) >> 15`、`L = q − 32768H`、`P = tail × T[x][7] × T[y][7]`、`out[y][x] = 切る((11585H + ((11585L + P) >> 15) + 16384) >> 15)`。D6 §2 の `floor((S + 2^29) / 2^30)` と同じ値 (`|11585L + P|` ≤ 7.1×10⁸)。`T[7−x][7] = −T[x][7]` なので積は 16 個。
- 端数合わせが [7][7] に ±1 を足すので、直流だけの block はほぼこの形 (a30 で 520 block 中 489)。

### 3-5 近似の幅 (文書で確かめた約束)
- IDCT の丸めは公開の式で固定 (D6 §2)、シェーダーの道 = CPU の道 (DS §0-6・§3-3) → **守る。段 9 で許す近似の幅は 0** (今の CPU の道と全画素が同じ)。専用回路 = CPU の道は約束でない (DS §0-6「±1 の差がありうる。許す」)。近似の IDCT には替えない (PM 決定、§8-1)。

### 3-6 速い版を差し込む境目 (C・MMX・AltiVec が同じ宣言。os32powerpc はこの節で書ける)
| 関数 | 1 回に渡す量 | 緩衝域の約束 | 値の約束 |
|---|---|---|---|
| `mpeg_mc_fast` | 1 口・1 面: 幅 16 (輝度・NV12 の色差)・8 (色差)・16N (飛ばしの続き)、高さ 4・8・16 | dst が控えの時は 16 バイト整列・刻み 16。面へ直の時 (幅 16N) と src は整列の約束なし。src を多く読めるのは mode の半画素の向きだけ (§3-1) | §3-2 の式とバイトごとに同じ |
| `mpeg_add_fast` | 8×8 の 1 block (残差の 1 行 = 16 bit × 8 = 16 バイト) | `res` は 16 バイト整列。dst は控えの中で、dst を含む 16 バイト整列の枠を読み書きしてよい (幅 8 の外は同じ値を書き戻す) | `切る(残差 + 画素)` |
| `mpeg_idct_fast` | 1 block (16 bit × 64) | `in`・`out` とも 16 バイト整列 (呼ぶ所は `mpeg_residual` の 1 か所。呼び手 3 つ = `mpeg_cpu`・GV/mpeg_planes.c・gfxdiag の宣言に `aligned(16)`) | `mpeg_idct` と 64 個とも同じ (D6 §2) |
| `vout_yuv_row`・`vout_uv_row` (ML/vout.c、static) | 元の 1 行 (幅 w)。帯の輪から行の数だけ | 今は整列の約束なし。`line`・`out` の 16 バイト整列は 9v で入れる | C の式と同じ (表引きと振り分けの位相を含む) |
- 置き場: GV/x86/mpeg_mc_fast.c (MMX)・GV/ppc/mpeg_mc_fast.c (今は 3 つとも 0 を返す)・今ある GV/<機種>/mpeg_idct_fast.c。build/libs.mk は `$(ARCH)/` の 2 ファイルを組む。
- **選ぶ所**: GV は `mpeg_fast_have()` の 1 か所 (x86 は `os32_cpu_caps() & OS32_CPU_MMX`。ppc は今 0 で、9v で `OS32_CPU_ALTIVEC` = `1UL << 6` を見る)。速い版 3 つは頭で `if (!mpeg_fast_have()) return 0;`。ML の旗は 9v で足す: 入れる所は `media_video` の `vout_open` の後 (`vout_open` は `*v = (MVout){…}` で全部を消すため)。
- 速い版の決まり: 受けたくない形 (書き先が 16 バイト整列でない等) は 0 を返す。呼び手はいつも `if (!…_fast(…)) …_c(…)`。ベクタの型を引数・戻り値に出さない。その関数をまたぐ `longjmp`・callback をしない。dst 系の命令を使わない。`-maltivec` はそのファイルだけ。常駐 (シェル・gshell) からは呼ばない: 常駐には AltiVec を許さないが、`os32_cpu_caps()` は常駐の中でも ALTIVEC を返すので、呼ぶとカーネルの例外で全体が止まる。x86 は終わりに `_mm_empty`。
- 合格線: C 版と全画素一致。照合の台は §6 の 2 つ (`cmc` の有無で C と速い版を切り替えて `cmp`)。

## 4. 出口と、割れない区間

### 4-1 どこが割れないか (音の先行は 85〜93 ms、補充の刻みを引いて約 81 ms)
| 区間 | 補充【確】 | NP21/W の PEGC | G4 (層あり) | Ra266 の Trident |
|---|---|---|---|---|
| **`gfx2_draw_present`** (§1-2 の道。的の全部の行の `gfxsync_row_write` と flush が 1 回) | できない | 標本の 30 % が全部ここ (HOSTDATA は `kmemcpy` で `gfxsync` を通らない) → 500 × 0.30 = **約 150 ms** | 通らない (層) | 640×480 で 24 ms、1024×768 で 55 ms【見】 |
| **MPEG-2 の復元 1 枚** (ML/md_mpv.c `mpv_get` → `gfx2_mpeg_items` 1 回) | できない | 720×480 で **約 800 ms**、352×240 で約 230 ms (下の逆算) | 720×480 で **約 115〜145 ms**、352×240 で 35 ms | 【未】(約 290 ms【見】) |
| MPEG-2 の読み解き 1 枚 (`mpv_put`) | できない | 【未】(復元の約 1/10) | 平均 13 ms、I は 2〜3 倍【見】 | 【未】 |
| MPEG-1 の復号 1 枚 (`plm_video_decode`) | できない (pl_mpeg は無改変) | 【未】 | 約 12 ms、I は約 35 ms【見】 | 【未】 |
| 変換と拡大 (`show_planes`) | 64 行ごと (済み) | 1 区間は全体の 1/7 | 通らない | 短い |
| 層への写し (`overlay_show`) | 輝度の後 (済み) | — | 4〜6 ms + 帰線待ち 最長 17 ms | — |
- 検算 (延びた秒数 ÷ 出した枚数 = 1 枚あたりの超過)【実】:
  - PEGC: av60 は (72.8 − 60 − 起動と切り替え) ÷ 138 枚 = 60〜80 ms で、present の 150 − 81 = 69 ms と合う。il20 と join は途中で画面を 2 枚・3 枚読んだ回 (延びに少し含む)。il20 は (49.3 − 20) ÷ 37 枚 = 790 ms、join は 17.1 秒 ÷ 55 枚 = 310 ms = 復元 約 230 + present の超過 69。
  - G4 の il20: 17.9 秒で 4.9 秒の延び ÷ 約 150 枚 = 33 ms → 復元 1 枚が約 115 ms (計算は 2.80 × 51 = 143 ms)。**G4 の原因は復元 1 枚で、present ではない**。
- Trident の av60 は時間が収まった【実】。present 単独では 81 ms を超えない。耳は【未】。

### 4-2 直し (9a、今ある口だけ・KAPI は足さない)
- **present を帯に** (`show_planes`): 帯の行数 = `32768 / (的の幅 × cpp)` (8 行以上)。帯ごとに「変換と拡大 → `gfx2_submit` (HOSTDATA、`dy`・`dh` が帯) → `gfx2_draw_present(g, &帯)` → `sndl_pump`」。`gfx2_commit_bound` は渡した四角の中の汚れ (1 画素 1 bit) だけを出して消す【確】ので、帯ごとに出せる。PEGC は 1 帯 51 行で約 16 ms + 変換 約 13 ms。帯は 640×480 で 10 本 (8 bit)・20 本 (16 bit)。`out` は帯 1 本ぶん。帯の頭が「前と同じ元の行」の時は、`line` に残っている変換済みの行から拡大だけやり直す。今の 64 行ごと・submit の前後の補充は、帯の補充 1 つにまとめる。
- **復元を帯に** (`mpv_get`、`vo->dec` = 2 の時だけ): 項目を MB の 1 行 (`cols` 個) ずつ `gfx2_mpeg_items` に渡し、間に `MVout` の `pump` が立っていれば `sndl_pump()`。語の位置は `n[b]` の和で進める。9c の後は 4 行ずつ。1 帯は G4 で約 5 ms、PEGC で約 27 ms【見】。装置の道 (`dec` = 1) は今のまま 1 回。帯ごとに面の lock・unlock が要る (720×480 の 1 枚で約 1.1 万ページの張りと外し)。9a の受入で帯なしの版と時間を比べ、重ければ 2 行ずつにする。
- **読み解きの途中** (`mpv_put`): スライス 1 本ごとに同じ補充 (720×480 で 30 回)。
- 重ね合わせの道と装置の道の出し方は変えない。

### 4-3 行の書き込みを速くする所 (9b、カーネル)
- S/sync_write.c `gfxsync_row_write`: `method` = PLAIN かつ `unit` = 4 の時、頭の半端 (そろうまで 1 バイト) → **4 B の輪** (読みは `__builtin_memcpy` で 4 B、big-endian は入れ替え = `gfxsync_row_read` と同じ形。書きは `arch_vram_write32_le`) → 尻の半端、で戻る。約 14 行。4 バイトずつの揮発の書き込みと順は今と同じ (Trident の BWCE の決めに触れない)。ほかの方式と unit 1・2 は今の輪のまま。
- 効き目【見】: NP21/W は 4 バイトあたりの命令が約 12 → 4。実機の Trident は 25.8 MB/秒が線の速さで変わらない。

### 4-4 遅れている時に、絵を減らして音を守れるか
- **守れる。決めるのは枚数でなく長さで、上限は 2 つ**。絵を捨てる規則 (S7 §7) は仕事の合計を減らすが、1 回の長さは縮めない。だから今は、絵を 9 割捨てても音が延びる。
  1. 補充の間の 1 区間 ≤ 約 81 ms (装置の先行)。9a の帯で守る。
  2. 1 回の `media_step` の合計 ≤ 約 340 ms (48 kHz)。`sndl_pump` は貸してある枚を混ぜるだけで、枚を満たす音の復号は `media_step` の頭だけ【確】(ML/media.c)。枚を増やす仕組みは足さない。
- 2 に当たる物: PEGC の il20 (復元 1 枚 約 800 ms) は 9a だけでは延びる → 9c の後に受入 4 で見る。PEGC の av60 も pl_mpeg の 1 枚が 160〜240 ms なら落ちる【推測、未】→ 落ちたら 9a は G4 と Trident の合格で取り込み、9e へ。

### 4-5 Ra266 の GeForce の a60 (装置の道) に段 9 は効くか
- **効かない**。装置の道は `mpeg_run` を通り、段 9 が直す `execute`・`mpeg_residual` を通らない。読み解き (`mpv_put`) と逆量子化 (`mpeg_iq_words`) は段 9 で変えない。
- 計算: 音なしの a30 は 7/900 飛ばし = 1 枚 33 ms 以下。音つきは出した 1 枚あたり 57〜60 ms。**音の側が 33.4 ms ごとに約 14〜19 ms を使っている**勘定になる。PC では MP2 の復号は同じ間に 0.015 ms (換算 1.6 ms) で、復号の重さでは説明できない【測】。
- 疑う所【未】: `sndl_pump` 1 回の重さ (48 → 44.1 kHz の変換を含む)、音の時計での遅れの判定、専用回路の終わり待ち。切り分け: `mplay -v a60.mpg` (絵だけ) と 44.1 kHz の音に替えた素材。段 9 とは別の票に。

## 5. MPEG-1 を md_mpv + この道に載せ替えるか

**今は載せ替えない。9a の受入と Trident の内訳の実測で決める (9e)。**
- 速くなる量【測】: 352×240 の 1 枚で pl_mpeg 0.237 ms → md_mpv 0.059 + 復元 0.084 = 0.143 ms (MMX)、C は 0.22 ms。G4 で約 −1 ms。G4 の av60 は今も飛ばし無し【実】。載せ替えると GeForce は専用回路の道になり、受入のやり直しが要る。
- 得る物は音の面: スライスごと・帯ごとに補充できる (pl_mpeg ではできない)。pl_mpeg の 1 画素の動き補償は U204 の対象外 (PM 決定)。
- 行数【見】: ML/md_mpv.c + 約 95 (MPEG-1 の頭・全画素のベクトル・行をまたぐスライス・エスケープ・逆量子化)、GV/mpeg_words.c + 約 12 と `GFX2_MpegHead` に「端数合わせをしない」印 (SDK の口が変わる)、ML/md_plm.c − 約 60。mplay は約 15 KB 減る。
- 載せ替える条件: (a) 9a の後も MPEG-1 で音が延びる機械がある (PEGC を含む、§4-4)、または (b) Trident の内訳で復号が主と出た時 (§8-3)。

## 6. 段

| 段 | 中身 | ファイル (行は見積もり) | 触る検査 |
|---|---|---|---|
| 9a 1 日 | 音を守る (§4-2)。`show_planes` の拡大の書きと PowerPC の色の変換を 32 bit に (§2) | ML/vout.c ±45、ML/md_mpv.c + 16 | `media_core` (場面 SLOW2 の代役の時計を「1 枚に 1 回進める」形に直す。submit・present の代役は直さない。帯の境は PC の `dump=` の照合が受け持つ) |
| 9b 半日 | 行の書き込みの輪 (§4-3)。段 9 に入れる (PM 決定)。カーネルなので候補は分け、独立レビュー | S/sync_write.c + 14 | `gfxsync` を見る今ある検査 (os32-touched-checks で引く) |
| 9c 1.5 日 | 予測・足し・格納 (§3-1〜3-3・3-6)。1 画素の道を消す | 新設 GV/mpeg_cpu.c 約 200・GV/x86/mpeg_mc_fast.c 約 95・GV/ppc/mpeg_mc_fast.c 約 15。GV/mpeg_block.c − 45、GV/mpeg_predict.c を消す (− 55)、GV/x86/mpeg_idct_fast.c ±3、GV/mpeg_int.h ±12、build/libs.mk + 1、ML/md_mpv.c の帯を 4 行に。文書は下 | `gfx2_mpeg_sdk`、`gfx2_mpeg_predict`、`gfx2_mpeg_idct`、`gfx2_draw_abi`、`gfx2_mpeg_prefix`、`ring3_instructions`、`media_core` |
| 9d 半日 | 直流の近道 (§3-4)。`mpeg_idct_dc` を消す | GV/mpeg_block.c + 9、GV/mpeg_idct.c + 20 − 10、GV/mpeg_int.h − 1 | `gfx2_mpeg_sdk`、`gfx2_mpeg_idct`、`media_core` |
| 9v (os32powerpc) | AltiVec: カーネルの手当て → §3-6 の 4 つの速い版、ML の旗、`line`・`out` の 16 バイト整列。9c・9d の後 | §8-2 の覚え | os32powerpc が決める |
| 9t (未設計) | Trident の重ね合わせを GFX2 の動画の層につなぐ (§8-3) | — | — |
| 9e 条件つき 1 日 | MPEG-1 を md_mpv へ (§5) | §5 | `media_core`、`gfx2_mpeg_sdk` |
- 順: 9a → 9b → 9c → 9d。9b は 9a と独立。9t と 9e の順は Trident の内訳の後。どの段も両機種の `make all`。新しい登録検査は無し。
- **検査の直し (9c)**:
  - `gfx2_mpeg_predict`: 台 (tests/support/fixtures/gfx2/gfx2_mpeg_predict.c) の `mpeg_predict(plan, x, y)` を、「1 項目を `mpeg_cpu` で復元して (x, y) を読む」台の中の関数に替える。場面と期待は同じ。台で要る物: 場の高さは今の式 `(h + 1 − parity) / 2`、色差の場面はベクトルを 2 倍にして渡す、`mpeg_residual` の代役 (0 を埋める)。ppc の `mpeg_mc_fast.c` を組んで C の式を通す。変異 7 本は同じ意味の新しい行へ付け替える (丸め・平均 → `mc_c` の式、切り捨て → `dx >> 1`、口と parity の取り違え・場の行・幅 → `mpeg_cpu` の口の所と端の控え)。
  - `gfx2_mpeg_sdk`: `sources` に新しい 3 ファイル (x86 の MMX を通る)。GV/mpeg_block.c の消える行を指す変異 6 本を付け替える: `gfx2_mpeg_intra_bias` (→ `mpeg_add_fast` の「`pred` が 0 の時の 0」を 128 に)、`gfx2_mpeg_transpose` (→ 足しの残差の行と列)、`gfx2_mpeg_dct_pred`・`gfx2_mpeg_field_parity` (→ `mpeg_cpu` の場の DCT の行・口の parity)、`gfx2_mpeg_cb_swap` (→ `3 − 成分`)、`gfx2_mpeg_zero_bias` (`short residual[64] = {0}` が無くなる。「係数の無い block を飛ばす」条件を外す形に意味を替える。場面で落ちなければ消す)。
  - tests/sound/media_core.py: 組むソースから `predict` を外し、`mpeg_cpu.c` と `ppc/mpeg_mc_fast.c` を足す。tests/registry.toml で GV/mpeg_predict.c を `sources` に持つ検査も同じ。tests/gfx/gfx2_draw_abi.py 523 行の一覧と fixtures/gfx2_draw_abi/receiver.c 286〜314 行 (戻り 13・14 と "predict") から `mpeg_predict` を消す。tests/gfx/gfx2_mpeg_prefix.py 17 行の一覧に `mpeg_cpu` と `x86/mpeg_mc_fast.c` を足す。
  - tests/infra/ring3_instructions.py の `MMX` と docs/09_exec.md 9 行: `mpeg_mc_fast`・`mpeg_add_fast`・`mpeg_fast_have` を足す。`gfx2_mpeg_idct` の変異は触らない。`mpeg_predict` の名を持つ文書を直す: GFX_LIB2_D6_DESIGN 113・145 行、DVD_SHADER_DESIGN 61・137 行、MEDIA_STAGE7_DESIGN 136 行。
- **新しい変異は 2 本**: (1) `media_core`: GV/mpeg_cpu.c の飛ばしの続きの幅 `W * run` → `W`。(2) `gfx2_mpeg_sdk`: GV/x86/mpeg_mc_fast.c の斜めの丸め `_mm_set1_pi16(2)` → `(1)`。
- **PC での 1 回だけの照合** (登録しない。台は bench/build.sh、試作は bench/mpeg_cpu.c):
  1. `b64 FILE dump=A` と `b64 FILE new final dump=B` を `cmp` (復元した全部の面)。a30.m2v 900 枚・il20.mpg 599 枚で、MMX と C (`cmc`) の両方が一致【測】。
  2. `BENCH_SPARSE=4 b64 rand 4000`: 乱数の項目 (こま・場の絵、5 種の予測、1・2 口、場の DCT、絵の外を指す動き、同じこまの 1 枚目を参照する 2 枚目の場、I420 と NV12) 8,000 枚・約 85,000 MB が一致【測】。式を 4 か所変えた版はどれも不一致になった。
  3. 実装者は台の試作を実物に替えて同じ 2 つを回す。試作は速い版を 1 ファイルに持つ (設計の形 = `mpeg_fast_have`・刻み 16 の控えは実装で)。9a は `dump=` の絵 (640×480) が帯なしと同じ事を見る (帯の境の照合はここだけ)。
  4. big-endian の C: 台の `rand` を ppc で組み、`qemu-ppc` で 1 回。色の変換は、MMX を外した C と今の C を 3 形式 (8・16・32 bit) で `cmp` し、ppc でも 1 回。

## 7. 受入 (両機種で同じ手順、利用者の入口から)

| # | 手順 | 合否の線 | 記録するだけ |
|---|---|---|---|
| 1 (9a) | `mplay F` と `mplay -a F` の全体の時間。F = av60.mpg・join.mpg (G4 と Trident は il20.mpg も) | **絵つき − 音だけ ≤ 画面の切り替えの時間 + 素材の 1 %**。G4・Ra266 の Trident・NP21/W の PEGC。耳で途切れが無い。PEGC だけ落ちた時は 9a を取り込み、9e へ (§4-4) | 出した枚数・飛ばした枚数。帯なしの版との時間の差 (§4-2) |
| 2 (9b) | 同じ | 1 を保つ | NP21/W の出した枚数 (9a との差) |
| 3 (9c・9d) | `mplay join.mpg` (352×240 の MPEG-2 + 音)、`mplay mat/v30p.m2v` | **G4: 飛ばし 1 % 以下** (MD §12 の線)。1 を保つ。絵の縞と帯が正しい | NP21/W・Trident の枚数 |
| 4 | `mplay a30.m2v`、`mplay il20.mpg` (720×480) | 終わりまで再生し、絵が崩れない (目視)。il20 は PEGC でも 1 の線 (音) | G4・NP21/W の枚数と全体の時間 |
- 画面の切り替えの時間は、同じ回に絵だけの短い素材で測る。Trident は実機の回で 1 を回す。PEGC に枚数の合格線は無い。GeForce の道は変えていないので測り直さない。MD §7・S7 §8 の見積もりは、ここで出た実測に書き換える。

## 8. 確かめていない事・未決

1. 決まった事 (PM): 無改変の pl_mpeg は U204 の対象外。9b は段 9 に入れる。IDCT は近似にしない (AltiVec で同じ値のまま速くできる見込み)。PEGC は 9a まで。
2. **os32powerpc へ渡す覚え** (コードを見た所まで。設計はしていない。境目の決まりは §3-6):
   - アプリの MSR: sys/arch/ppc/exec_enter.S 28 行が FP までで VEC が無い。常駐の入口 (43〜47 行) も FP だけ。
   - 保存: `struct arch_fp_context` (sys/include/exec_arch.h、ppc は 264 バイト・8 バイト整列、sys/arch/ppc/arch_exec_storage.h) を sys/kern/exec/exec.c の `fp_parent[]` と appslot.h の `fp_state` が持つ。型の注釈は「(and vector) state」。v0〜v31 + VSCR は 528 バイト・16 バイト整列。割り込みの道が SRR1 を作り直していないかは【未】。
   - 7400 の errata: PPC_7400_DESIGN は「MSR[VEC]=0 でも DST は実行可能」とし、7400・7410 では該当の tlbsync と POW の前に毎回 dssall を置く決め (同 248 行の項 4)。アプリが dst 系を使わなければ足す物は無い見込み。
   - 有無の口: `os32_cpu_caps()` の `OS32_CPU_ALTIVEC` (`1UL << 6`、os32powerpc の決め)。今の sdk/include/os32/os32_cpu.h は PowerPC で FPU だけを返す。
   - 組み方: アプリは `-mcpu=750 -mhard-float -mcall-sysv -mno-eabi` + カーネルと共通の `-mno-altivec` (build/arch/ppc.mk)。EABI でないのでスタックは ABI で 16 バイト整列のはず【未、crt の入口】。`media_core` と `gfx2_mpeg_predict` は ppc のファイルを PC で組むので、AltiVec の本文は `__ALTIVEC__` で囲むか別ファイルに。
   - IDCT は近似なしで書ける見込み: 行パスの積は 2^25 未満・和は 2^28 未満 (32 bit の 4 並び)、列パスの H は 14 bit・L は 15 bit で 16 bit の並びに入る。QEMU で分かる事: VEC を立てた起動、保存と回収、全画素一致。実機だけ: 速さ、7400 の errata。
3. **Trident**: MPEG-1 は約 7 枚/秒【実】。内訳を実機で測定中 (decode / convert / hostdata / present)。結果で 9t (T/video.c に移植済みの 9682 の重ね合わせを GFX2 の動画の層につなぐ。今は T/layer_cursor.c の check がカーソルだけを受けて SW になる。T = sys/dev/video/trident) と 9e の順を決める。9t の中身はまだ設計しない。
4. U204 と速さがぶつかる 1 か所: C の `add_c` は、32 bit で読み書きする形が PC では 1 画素ずつより遅い (最悪の 1 枚 2.35 → 3.53 ms、a30 は 0.509 → 0.512 ms)。設計は U204 に合わせた。G4 での差は【未】(9v の後は通らない)。
5. 入れなかった物: x86 の MMX の IDCT を対称で組み直す (値は同じ、約 90 行。Ra266 では全 block に係数のある絵が逆量子化 + IDCT だけで 129 ms、DS §8。PC-98 の CPU の道で 720×480 を狙う時だけ)、B の絵を層の面へ直に復元する (G4 で 1 枚 4〜6 ms)、逆量子化の表の先作り、§4-5 の切り分け。
6. 【未】NP21/W・Trident で pl_mpeg の 1 枚が何 ms か (受入 1 が答える)。9c の後の帯 4 行と il20 の 1 枚が NP21/W で 2 つの上限に収まるか。帯ごとの lock の固定費。装置が断った絵 (NV12・VRAM) の時間。G4 の AltiVec の見積もり全部。台を ppc で組んで `qemu-ppc` で回せるか (組み方は実装者が確かめる)。
