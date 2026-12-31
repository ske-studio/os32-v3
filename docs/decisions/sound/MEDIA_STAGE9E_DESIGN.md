# mplay の段 9e の細部 (MPEG-1 の絵を md_mpv へ載せ替える)

> 状態: **現行 (2027-01-01)** — 設計は確定 (Opus のレビューを反映)、実装する。[MEDIA_DESIGN](MEDIA_DESIGN.md) (以下 MD) の段 9e の細部で、違う所はこちらが正。[段 9 の細部](MEDIA_STAGE9_DESIGN.md) (S9)・[段 8 の細部](MEDIA_STAGE8_DESIGN.md) (S8) と並ぶ。段の状態は票 TASK_MEDIA が持つ。基点は段 9d まで入った版。段 8 より先に入れる。
> 略号: ML = userland/lib/media、GV = userland/lib/gfx/v2、PL = lib/media/pl_mpeg/pl_mpeg.h (MIT、c871f2b、無改変。版を固定した外の手本なので行番号で指す)。印: 【測】= PC で測った、【実】= int-1231n の受入の実測、【確】= コードを読んで確かめた、【見】= 見積もり、【未】= §8。OS32 のソースはパスと関数の名前で指す。
> 前提: 前景 1 本・協調切替、前の版との互換なし、整数演算だけ、KAPI は足さない、大量のデータを 1 バイトずつ読み書きしない (U204)。MPEG-1 で違う所は PL を手本に自分の言葉で書く (規格の文は写さない)。GPL・LGPL の実装と SimpleMPEG は開かない (U203)。

## 0. 結論
- MPEG-1 の絵を `md_mpv` で読み解き、MPEG-2 と同じ `gfx2_mpeg_items` の道 (専用回路・シェーダー・CPU) で復元する。pl_mpeg の関数は呼ばなくなり、表だけを引く。
- 理由: NP21/W の PEGC で MPEG-1 + 音が延びる (S9 の受入 1)。pl_mpeg は 1 枚の復号の途中で音を補充できない (§1)。大きさ: 1 日。ML/md_mpv.c + 約 45 行、GV/mpeg_words.c + 6 行、SDK の頭に欄 1 つ、ML/md_plm.c − 約 78 行。

## 1. 載せ替える理由 (PEGC の av60 = MPEG-1 352×240 + 音、60 秒)
- 【実】絵つき 75.13 秒、音だけ 60.74 秒、1,799 枚中 1,596 枚飛ばし。超過 14.4 秒 (画面の切り替えを含む)。G4 は 61.86 秒で延びない。
- 量の見積もり【測 + 実】: pl_mpeg の I の絵は PC で 0.55〜0.70 ms (平均の絵は 0.24 ms)。NP21/W ÷ PC は MPEG-2 の復元の実測から 285〜340 倍 → I の 1 枚 157〜238 ms。音の先行 81 ms を 76〜157 ms 超え、av60 の I は 122 枚なので 9.3〜19.2 秒。実測の 14.4 秒はこの幅に入る。
- 添える事 (どちらも単独では決め手にならない): present を帯に分けた後も超過は減っていない。同じ画面・同じ出口を通る MPEG-2 352×240 (join) は 2.8 秒 (切り替えを含む)。
- 飛ばした絵は pl_mpeg に渡さない【確】(ML/media.c `media_step` が `put` の前で捨てる) ので、復号するのは出した枚数だけ。
- **直に測った**【実、int-1231n、使い捨ての測り版で 1 回ずつ】: 81 ms を超えた復号は音つきで 261 回・超えた分の和 11.07 秒・最長 183 ms (-v は 334 回・11.89 秒・181 ms)。画面へ出す 1 回は最長 54 ms で、81 ms を超えた回は無い。超過 約 14 秒の大半は復号で、残りは画面の切り替えなど。

## 2. データの流れ (352×240 の 1 枚 = 項目 330 個)
| 所 | 1 回の量 | 今 (pl_mpeg) | 段 9e | 1 バイトが残る所と理由 |
|---|---|---|---|---|
| 置き場 → 単位 (ML/unit.c `picture`) | 絵 1 枚 (平均 4.6 KB) | pl_mpeg の輪の置き場へ写す | 写さない (単位をその場で読む) | 無し (開始符号の探しは 4 B) |
| 読み解き (`mpv_put` → `slice` → `mpv_block`) | 1 枚 | 1 bit ずつ (36,316 回/枚) | 32 bit を覗いて 8 bit の表引き。音の補充はスライスごとのまま (1 枚が 1 スライスの流れのための手当ては足さない) | 無し (可変長の符号) |
| 逆量子化 (`mpeg_iq_words`) | block の語 | 係数ごと (読みと一緒) | 32 bit の語ごと | 無し (前の符号で決まる) |
| 復元 (`mpv_get` → `gfx2_mpeg_items`) | 4 行の帯 (88 項目) | 1 画素ずつ | 段 9c の道 (MMX 8 B・C 4 B・AltiVec 16 B)。帯の間に音の補充 | 無し |
| 面 → 画面 | 1 枚 | pl_mpeg の 3 面を出口へ | `md_mpv` の面 (CPU の道は I420・主記憶、装置の道は NV12・VRAM) を同じ出口へ | 段 9a のまま |
- 1 枚【測】: PC で 0.237 → 0.143 ms (MMX)・0.22 ms (C)。PEGC は読み解き 約 18 ms・復元 約 25 ms【見】で、いちばん長い区間は出口の帯 (約 29 ms)。

## 3. 手順
1. sdk/include/os32/os32_gfx2_mpeg.h: `GFX2_MpegHead` の末尾 (位置 244) に `unsigned long flags;`、`#define GFX2_MPEG_HEAD_MPEG1 1u`。大きさは 248 B。波及先は §7。カーネルへ渡す `GFX2_MpegRun` は変えない (逆量子化は GV の中で済む) ので、KAPI の版は上げない。
2. GV/mpeg_words.c `mpeg_iq_words` に引数 `int odd` (§4-2)。第 4 引数の `odd` は、復元の 2 か所 (GV/mpeg_block.c `mpeg_residual`、GV/mpeg_words.c `mpeg_iq_picture`) が `head->flags & GFX2_MPEG_HEAD_MPEG1` (0・1)、userland/system/gfxdiag.c が 0 を渡す。
3. ML/mpv_vlc.c `mpv_block` に引数 `int mpeg1` (逃げ符号、§4-1)。呼ぶ所は ML/md_mpv.c `blocks` の 1 か所。
4. ML/md_mpv.c:
   - `Mpv` に `u8 mpeg1, full[2];`。`mpv_open` で `mpeg1 = s->codec == MC_MPEG1`。MPEG-1 なら 1 回だけ `frame_only = 1`、`order = scan`、`head.flags = GFX2_MPEG_HEAD_MPEG1` (ほかの絵の値は `calloc` の 0 のまま: `conceal`・`nonlinear`・`intra_vlc`・`dc_precision`・`picture`)。
   - 新しい関数 `head1(d, b)`: 絵の頭から f_code と全画素の印だけを読む (§4-1)。
   - `mpv_put`: 変数 `picture_ext` の名を `ready` に替える。絵の頭の枝で、MPEG-1 なら種類の後に `head1` を呼んで `ready = 1`。終わり (全部の項目が揃った後) に全画素の 2 倍の輪 (§4-1)。
   - `slice`: 番地の数え方と上限、詰め物 (§4-1・§5)。
   - `const MDecoder md_mpv1` を足す (`.codec = MC_MPEG1`、関数は `md_mpv` と同じ)。
5. ML/formats.c: 一覧と宣言の `md_plm` を `md_mpv1` に。ML/vout.c `vout_open`: 面を作って道 (`dec`) を決める枝の条件 `s->codec == MC_MPEG2` に MPEG-1 を足す。
6. ML/md_plm.c: `Plm`・`plm_start`・`put`・`get`・`flush`・`close_plm`・`md_plm` を消す。残すのは PL の取り込みと `mpv_plm_tree`。

## 4. MPEG-1 で違う所
### 4-1 読み解き (ほかは今の `md_mpv` のまま通る)
| 所 | MPEG-2 (今) | MPEG-1 | PL の行 |
|---|---|---|---|
| 列の拡張・絵の拡張 (0xB5) | 絵の拡張が無ければ壊れた絵 | 無い。`head1` の後で `ready` を立てる | — |
| 絵の頭 | 10 bit 目から種類 3 bit | 同じ種類の後、29 bit 目から: P・B は「全画素の印 1 bit + f_code 3 bit」(前方)、B は続けて後方の同じ 4 bit。`fcode[向き][0]` = `fcode[向き][1]` = 読んだ値、`full[向き]` = 印。種類 4 (D の絵) は今の範囲の確かめで壊れた絵 | 3050〜3066 |
| 動きの単位 | いつも半画素 | 印が立つ向きは 2 倍。`mpv_put` の終わりで、`full[0]`・`full[1]` のどちらかが立つ時だけ、その絵の全部の項目の口を回り、`ref` − 1 の向きの印が立つ口の `dx`・`dy` を 2 倍する (6 行)。予測値と `vectors` は符号の単位のまま | 3290〜3299 |
| スライス | 1 行の中だけ | 行をまたぐ。上限は絵の終わり (§5 の式)。頭の番地の確かめ (前のスライスの続きである事) は同じ | 3111〜、3136〜 |
| 番地の増分 | 35 (逃げ) を足す | 加えて 34 (詰め物) を読み飛ばす (MPEG-1 の時だけ) | 3142 |
| マクロブロックの頭 | motion_type・dct_type を読む事がある | 読まない (`frame_only` = 1 で今の分岐のまま)。種類の表・cbp・量子化の刻み (5 bit、線形、`scale` = 2 × 符号) は同じ | — |
| 係数の逃げ符号 | run 6 bit + 符号つき 12 bit | run 6 bit + 8 bit。その 8 bit が 0 なら次の 8 bit (値 128〜255)、128 なら次の 8 bit − 256、ほかは符号つき 8 bit。値 0 は壊れた block | 3439〜3444 |
| 半画素の丸め・2 方向の平均・色差の動き (÷ 2、0 の向き)・直流の表・係数の表・走査・既定の行列 | — | 同じ (GV の復元は変えない) | — |

### 4-2 逆量子化 (`mpeg_iq_words` の `odd` = 1)
| 事 | MPEG-2 (`odd` = 0、今のまま) | MPEG-1 (`odd` = 1) |
|---|---|---|
| 係数 1 つ | 積を 0 の向きに切り捨て → −2048〜2047 に切る | 積を 0 の向きに切り捨て → **0 でない偶数は 0 の向きへ 1 寄せる** → 切る。輪の中の `if (!v) continue;` の後に `v -= sign & -(~v & odd);` |
| 直流 (INTRA) | × `intra` (8 >> dc_precision)。寄せない | 同じ (× 8) |
| block の終わり | 和が偶数なら [63] の最下位を反転 (語が必ず 1 つ以上になる) | 反転しない。**語が 0 個なら値 0 の語 `GFX2_MPEG_WORD(0, 0)` を 1 つ置く** (末尾の印を付ける語が要る。INTRA で直流が 128・交流なし = 灰色の block で毎回起きる) |
- 終わりの形: `if (odd) { if (!count) out[count++] = GFX2_MPEG_WORD(0, 0); } else if (!(sum & 1)) { 今の反転 }`、その後に今の `out[count - 1] |= 1;`。
- PL (3466〜3480) は負の積を負の側へ切り捨てていて、上の「0 の向き」と値が 2 ずれる事がある。PL には合わせず、今の `mpeg_iq_words` の切り捨てを使う。3 つの道とも同じ関数を通るので、道ごとの手当ては無い。

## 5. `slice` の番地と、段 8 との境目
- `slice` には「スライスの最初か」の `int first` が既にある。番地の基点は別の名 `u32 start = 0;` (その絵 = 部の最初の項目) で持つ: `base = start + row × cols`、`at = d->count − start`、`mbx = at % cols`、`mby = at / cols`、上限 `limit = mpeg1 ? start + cols × rows : base + cols`。今の `d->count + skip >= base + d->cols` の比べを `>= limit` に替える。
| 境目 | 段 9e が置く形 | 段 8 がする事 |
|---|---|---|
| 絵の頭 (`mpv_put`) | `head1` と `ready` | 部を始める行を同じ枝に足し、`ready` を部ごとに戻す。`head1` は触らない |
| 予測値 (`vectors`) | 触らない (全画素の 2 倍は `mpv_put` の終わり。MPEG-1 の部は 1 つ) | 型ごとに書き直す。MPEG-1 が通るのはこまの絵の FRAME の型だけ |
| 番地 (`slice`) | `start` からの番号 | `start` を部の頭に替えるだけ。MPEG-1 の上限は触らない |
| 逃げ符号 (`mpv_block`) | 引数 `mpeg1` | ML/mpv_vlc.c は触らない |
| 頭 | `mpv_open` で `d->head.flags` に 1 回 | 場ごとの頭は `d->head` を写して作り、`flags` を引き継ぐ。頭は 248 B |

## 6. 消す物・残す物
| 物 | 扱い |
|---|---|
| pl_mpeg の関数 (`plm_video_*`・`plm_buffer_*` ほか) | 呼ぶ所が無くなる。libos32media の `-ffunction-sections` とリンクの `--gc-sections` で落ちる【確】。mplay は約 15 KB 減る【見】 |
| PL 本体 (無改変・SHA-256 つき) | 残す (表 9 個 = 符号の表 7 と走査・行列 各 1 を `mpv_plm_tree` が引く。追加の符号表は自作)。lib/media/pl_mpeg/README.OS32 の「使う関数」の文を「表だけを使う」に直す |
| LICENSES/pl_mpeg.txt と userland/deploy.yaml の配る行 | 残す (表と流れが同作から来ている) |
| ML/md_plm.c | 表の受け渡しの約 20 行。ファイルの名前は替えない |

## 7. 段・検査・受入
| 段 | 中身 | ファイル (行は見積もり) | この段が読む節 | 触る検査 |
|---|---|---|---|---|
| 9e 1 日 | §3 の 6 つ | ML/md_mpv.c + 45、ML/mpv_vlc.c・.h + 8、ML/md_plm.c − 78、ML/formats.c ±2、ML/vout.c ±1、GV/mpeg_words.c + 6、GV/mpeg_block.c・mpeg_int.h・userland/system/gfxdiag.c ±4、SDK (C と Rust) + 6、検査の台 約 + 45、tests/registry.toml ±4、文書 | §3〜§7 (§1・§2 は背景) | `media_core`、`gfx2_mpeg_iq`、`gfx2_draw_abi`、`gfx2_mpeg_sdk`。登録検査は足さない |
- **頭 244 → 248 B の波及先** (全部。ほかの台は欄を名前で初期化しているので変わらない【確】):
  - sdk/include/os32/os32_gfx2_mpeg.h: 構造体・注釈の「244 B」・大きさの確かめ `gfx2_chk_MpegHead`・定数。
  - sdk/rust/os32api/src/gfx2_mpeg.rs: `GFX2_MpegHead` に `pub flags: u32`、定数 `GFX2_MPEG_HEAD_MPEG1`、大きさの `assert`。
  - tests/support/fixtures/gfx2_draw_abi/probe.rs: 大きさの `assert` と、`flags` の位置 244 の `assert` を足す。
  - tests/support/fixtures/gfx2_draw_abi/receiver.c: 大きさの `_Static_assert`、`FIELD(GFX2_MpegHead, flags, 244)`、`mpeg_iq_words` を呼ぶ所の引数。
  - tests/support/fixtures/gfx2/mpeg_block_input.h: 大きさの `_Static_assert`。
  - 文書: docs/KAPI_SPEC.md (v128 の行の終わりに 1 文)、docs/decisions/gui/GFX3D_RECORDS.md の `GFX2_MpegHead` の行 (欄に flags)、S8 §1 の表の「244 B」。
- **`gfx2_mpeg_iq`** (tests/support/fixtures/gfx2/gfx2_mpeg_iq.c): 呼び出しに `odd`。`mismatch` は「1 語だけで値 0」を許す。MPEG-1 の値を 4 つ足す: 正の偶数になる係数、負の偶数になる係数、0 になる係数、INTRA で直流 128 だけ (期待は [0] = 1024、語は 1 つ)。
- **`media_core`**: MPEG-1 の場面は `md_mpv` を通る。場面 SLOW1 は消す。場面を 1 つ足す (tests/sound/media_core.py の I の絵の作り手の隣、Python 約 15 行): 全部が灰色の I の絵 1 枚で、**1 スライスが全部の行を持ち、途中に番地の詰め物 (`0000 0001 111`) が 1 つ**。マクロブロック 1 個 = 増分 `1` + 種類 `1` + 輝度 4 つ (`100` `10`) + 色差 2 つ (`00` `10`)。期待は 1 枚出て全画素 128。行をまたぐスライス・詰め物・語が 0 個の block の 3 つを通る。
- **変異**: 新しく 2 本 = ① GV/mpeg_words.c の `& odd` を外す (`gfx2_mpeg_iq`)、② ML/md_mpv.c の上限の `mpeg1 ?` を外していつも `base + cols` に (`media_core` の灰色の場面)。付け替え 1 本 = `last_reference` を ML/md_mpv.c の old `!d->end || !d->nref || d->ret`・new `1`・fail `FAIL MPEG-2 frames` に。
- **PC での 1 回の照合** (登録しない、使い捨ての台): 352×240・900 枚の .m1v と、同じ絵を ffmpeg の `-q:v 1` で作り直した 2 秒 (長い逃げ符号が出る) を `md_mpv` で復号し、ffmpeg の実行ファイルの復号と全画素の差が 3 以内 (S7 §9-1 と同じ線)。丸めの向きの誤りは差が積もってここで出る。
- **受入** (`mplay` から、両機種で同じ手順):
  1. NP21/W の PEGC: `mplay av60.mpg` − `mplay -a av60.mpg` ≤ 画面の切り替え + 素材の 1 % (S9 の受入 1 の線)。枚数は記録だけ。
  2. G4: av60.mpg と .m1v 30 秒が今と同じ (飛ばし無し・8/900 以下)、絵が正しい。
  3. Ra266 の GeForce: av60.mpg が飛ばし無し (MPEG-1 が専用回路の道に替わる)。黒か灰色の場面がある MPEG-1 を 1 本足して絵が崩れない事 (値 0 の語を回路が受けるか)。Trident は時間と枚数を記録。
- 文書: MD §2・§4・§7・§12、S9 §5 ほか、S8 §1・§8、S5 §2-2、docs/INDEX.md の行。

## 8. 確かめていない事
1. 全画素の印が立つ流れ (素材が無い。PL と同じ 2 倍で書く)。色差の半端の扱いは、実装者が規格の本文で確かめる。§4-2 の丸めの向きも同じ (PC の照合が受け持つ)。NP21/W の MMX の速さ (復元 約 25 ms は C の比からの見積もり)、mplay が小さくなる量。
