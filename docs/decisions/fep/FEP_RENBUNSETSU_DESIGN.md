# 連文節変換 (FEP 段 B) 詳細設計 r2

> 出所: PM の作業置き場 `~/os32-tmp/run/fep-ren/DESIGN.final.md` (2026-12-23 確定)
> 状態: **現行 (2026-12-23)** — 連文節変換 (段 B) の設計 (確定)。段 A が先に入る。段の状態は FEP の索引 (docs/tasks/fep/00_INDEX.md) が持つ

> 2026-12-23、設計者 (Fable)。基点 main b97b327。リポジトリは読んだだけ。試しと計測は PM の作業置き場の `fep-ren/` (`proto/` = Rust の試作、`meas/` = 台本と `out_exp*.txt`)。r2 で足した計測: exp7 (物理の読み)・exp8/8b/8c (学習の語を格子に足す規則)・exp9 (数字・英字)・exp10 (段 A r2 の「残す行」を入れた辞書)。
> **[測]** = 台本・試作の出力。**[見]** = 見積もり。**[推]** = 推測。**[読]** = コードを読んだだけ。大きさは byte か KiB で書く (r1 は MiB を MB と書いていた)。前提: シングルタスク・協調切替、U71、整数だけ、GPL なし。段 A (PM の作業置き場の `fep-a/DESIGN.r2.md`) が先に入り、鍵・単語登録・辞書の元は段 A が正。
> 完了の基準の案: 検査 `kkc_link`・`kkc_format`・`kkc_core`・`kkc_host`・`ime_bunsetsu_keys`・`kkc_exact_same` が PASS、両機種の診断の出力が期待と全行一致、pc98emu の受入 7 項目、§14 の合否 (新しい文で 1 回) が線を越える。

## 0. r1→r2 の変更 (採否の ID ごと)
| ID | 変えた事 | 節 |
|---|---|---|
| R1 | `kkc_prefer`・`fep_store_user_pick` をやめ `kkc_add_word` 1 本に。空白の時に学習 DB から SQL 1 本で取り格子に足す。足し方の規則は測って決めた | §5・§9 |
| R2 | 位置は字で数える。表に無い字 (数字・英字・記号) は 1 字 1 語。上限は kana_buf に入る 127 字。容量の超過は全部 `KKC_E_FULL` で返し、その入力は単文節へ | §5・§6-1 |
| R3 | `input_shift_state()` は「今の状態」で、GUI は打鍵の時の修飾を捨てている。keydata の bit 16 で SHIFT を渡す (入力の契約に 1 ビット足す) | §10 |
| R4 | `ime_dict_suspend` で kkc の FD を閉じ記憶を返す。再開の後の最初の入で読み直す | §7 |
| R5 | panic は 1 行出して停止 (`sys_halt`)。通常の失敗は全部戻り値 | §5 |
| R6 | 待ちの表を物理の読みの回数で書き直した (ext2 の間接表・SQL・右 ID のまとめ) | §8 |
| R7 | 初回の読み込みの秒数を B0 で実機と NP21/W で測る。許す秒を先に決めた | §8 |
| R8 | 覚えるのは「最初に表示した文節と違う物を確定した時」。C が最初の表示を持つ | §9 |
| R9 | 変換中の印字の鍵は段 A の U-3 (確定して次のかなを打ち始める) に合わせた | §10 |
| R10 | 合否は固定の後に別の書き手の新しい 100 文以上で 1 回。95 文は回帰用。96%・95% は「選びに使った文での値」 | §6-2・§14 |
| R11・R12 | 採否の票に中身が無く、Opus の全文も渡されていないので直していない。示されれば直す | — |
| K1 | 4 塊の予算と `KKC_MORE` を削除。代わりに 1 打鍵の最悪の読みの回数を表に | §8 |
| K2 | 塊の cache 64 → 16、`kkc_abi` を削除 (B0 は `kkc_work_bytes` を呼ぶ) | §4・§7 |
| K3 | 表の kind 1 (密)・小さい表の段・`tools/kkc_classes.py` を削除。r1 の未決 2 は「足さない」で閉じる | §6 |
| K4 | 辞書ファイルの中の notice を削除 (ライセンスは `/sys/licenses/mozc/LICENSE` だけ) | §6-1 |
| M | 記憶は初回の入で取り、切っても持ち続ける。小 (38 頁) と大 (494 頁) に分け、大が取れなければ単文節 | §7 |
| S1 | 再リンクの依存: fep.elf の前提にアーカイブ、アーカイブの前提に crate の全ファイル | §3 |
| S2 | work の並び・ポインタの寿命・塊を借りる期間・出力の cap・負の戻りの時の C の動きを表に | §5 |
| S3 | 文節ごとの確定予定の表記と先頭の語を C が持つ (候補の一覧は 1 つのまま) | §10 |
| S4 | 部分確定の配送: 文節の単位で commit_buf に足す。入らない文節は変換中に残す | §10 |
| S5 | 後変換 (F6〜F10) の範囲: 変換の前は段 A のまま全部、変換中は注目の文節だけ | §11 |
| S6 | ops は段 A の v8・26 本のまま足さない。KAPI も足さない | §11 |
| S7 | 疎な表を実物の Rust で全升照合し、LE と順位の変異で落ちる事を確かめる | §14 |
| S8 | 段の完了条件: B4 は確保・読み込み・戻りだけ。利用者の入口の文字列の一致は B5・B6 | §13 |
| S9 | 所属・ビルドの登録・検査の登録を段ごとの一覧に | §15 |
| S10 | kdebug の `imefeed` をやめ、段 A と同じ診断 `fep_meta_test` に `ren` の節を足す (KAPI だけを使う。kdebug の取り込みは増やさない) | §14 |
| S11 | 配布の容量を段 A r2 の値 (fep_m.db 9,077,760 B) で計算し直した | §16 |
| A・PM 追加 | 辞書は段 A r2 の (d) と同じ語 (Mozc 6000 以下 + 今の辞書の語を残す行)。元データは段 A と共用。戻り先は kkc.dic の単文節にし、fep_m.db は最後の 2 段 (B8a・B8b) でやめる | §6・§12・§13 |
## 1. 実物の確認 (D1〜D7 は r1 のまま、D8〜D10 が r2 で分かった事)
| # | 依頼・r1 の前提 | 実物 | 影響 |
|---|---|---|---|
| D1〜D7 | (r1 §1 の表のまま) | 変わったのは D6 だけ: dict_id は段 A が `mozc-oss` に替え `user_meta` の照合も段 A が直す。kkc.dic は同じ dict_id を持つ。D5 の疎の表は 2,022,075 B | D6 は段 B で直し無し |
| D8 | SHIFT+←→ が C に届く | GUI は `fep::feed` が `_mods` を捨てる (`userland/gshell/src/fep.rs`)。`input_shift_state()` (`sys/hal/input/input_service.c`) は今の状態で、打鍵の時の修飾ではない | §10 |
| D9 | 1 打鍵で読む塊は 2.3 | ext2 は 1 KiB の塊で、下の間接表の cache は 1 枠 (`sys/fs/ext2/ext2_inode_indirect_cache.inc`)。256 KiB ごとに表を読み直すので物理の読みは平均 4.2 [測: exp10] | §8 |
| D10 | 辞書は初回の入で開く | `ime_dict_boot` は起動時にも呼ばれ (`sys/kern/ime/fep_body.c` の `fep_module_init`)、`ime_toggle`・`ime_set_mode` (`ime.c`) からも呼ばれる。閉じるのは `ime_boot_abort` (`ime.c`) と `ime_dict_suspend` (`ime_suspend.c`) | §7 |

GUI は PPC で動く (gshell・libos32gui は今も PPC 向けの Rust)。両機種で違うのは target spec・再配置の表・既定の描画だけで、変換の本体・宿主・辞書・鍵・文言は同じソース・同じファイル。
## 2. 全体の形
| 層 | 置き場 | 持つ物 |
|---|---|---|
| 鍵・画面・状態 | C: `sys/kern/ime/ime_bunsetsu.inc`・`ime_bunsetsu_render.inc` (新設、ime.c が取り込む) | 文節の列・注目・切れ目の指定・文節ごとの確定予定の表記 |
| 宿主 | C: `sys/kern/ime/ime_kkc.c`・`kkc.h` (新設) | 記憶の確保、ファイル、塊の cache、段階 (level)、panic の出口 |
| 変換の本体 | Rust: `lib/os32_kkc/` (新設、staticlib) | 引き、格子、最小コスト法、文節分け、候補。確保なし・I/O なし・静的な可変の変数なし |
| 学習・登録 | C: 既存の `fep_store_learn` (`sys/kern/ime/ime_store.h` の `fep_store_live_connections`) + `fep_store_user_scan` (新設) | SQLite のまま (表 `dict_user` は変えない) |
| 辞書と表 | `/db/kkc.dic`・`/db/kkc.con` (新設)、道具 `tools/kkc_build.py` (新設) | 読み取り専用 |
## 3. Rust の組み立て (決める事 1)
- spec (`build/powerpc-os32-kernel.json` 新設、FM 音源と共用)・cargo の呼び方 (`build/kkc.mk`・`tools/kernel_rustc.py` 新設)・mkmod の 1 行・部品の上限 128 KiB・lint の約束は r1 §3 のまま。両 spec で組めてリンクが通り、浮動小数点・AltiVec・386 に無い命令は 0 [測]。
- **依存 (S1)**: `$(KKC_ARCHIVE): $(shell find lib/os32_kkc -type f) <spec> tools/kernel_rustc.py build/kkc.mk rust-toolchain.toml`。`build/fep-module.mk` の `$(FEP_OUT)/fep.elf` の前提と命令の両方に `$(KKC_ARCHIVE)`。`build/ppc-fep-module.mk` の `$(FEP_OUT)/fep.elf` の前提に足し、命令を `$(filter %.o %.a,$^)` に。
- mkmod: `tools/mkmod.py` の `relocations` を `kind in (1, 2, 4)`、もう 1 か所の `kind` の比べを `kind in (2, 4)` に。上限: `tools/module_schema.py` を `image_max=131072, mem_max=131072, reloc_max=4096, load_span_max=147456` に (ops_version は段 A の値のまま)。
## 4. 最初の段 B0 = 小さな試作 (決める事 2)
`proto/os32_kkc/src/lib.rs` (約 300 行) を `lib/os32_kkc` の初版として入れ、§3 の配線で両機種の fep.mod に入れる。C からは `kkc_work_bytes()` を 1 回呼ぶだけ (振る舞いは変えない)。同じ段で §8 の読みの速さを測る。

続ける・C に戻すの線は r1 §4 の表のまま: Rust の分の .text が x86 9 KB・PPC 11 KB 以下なら続ける (試作は 5.5 / 6.9 KB [測]、完成の見込み 12〜14 / 15〜18 KB [見])、13 KB・16 KB 超、mkmod を通らない再配置、消せない浮動小数点、`core::fmt` の取り込みのどれかで C に戻す。
## 5. C と Rust の境目 (決める事 3) — `sys/kern/ime/kkc.h` (新設)
```c
#define KKC_MAX_CHARS 127     /* kana_buf[128] (ime.h の `IME_USER_LIST_MAX`) に入る字の最大。位置は字の番号 */
#define KKC_MAX_SEG 24
#define KKC_MAX_CAND 32       /* = IME_MAX_RESULTS (ime.h) */
#define KKC_E_FORMAT (-1)     /* magic・format・id_hash が合わない */
#define KKC_E_ARG (-2)        /* 引数が範囲の外 */
#define KKC_E_FULL (-3)       /* 格子・表記の置き場・文節の数・出力の cap のどれかが足りない */
#define KKC_E_IO (-4)         /* block() が NULL を返した */
typedef struct Kkc Kkc;       /* work の先頭に Rust が置く。C は中を見ない */
typedef struct {
    const u8 *head; u32 head_bytes;   /* 辞書の頭 (ヘッダ + 索引) */
    const u8 *conn; u32 conn_bytes;   /* 連接の表。NULL・0 = 表なし (kkc_exact だけ使える) */
    const u8 *(*block)(void *io, u32 index); void *io;   /* 1 KiB の塊 */
} KkcSetup;
typedef struct { u8 start, end, cands, flags; } KkcSeg;  /* 4 B。位置は字。flags bit0 = 第 1 候補が学習・登録の語 */
u32 kkc_work_bytes(void);
int kkc_open(Kkc *k, u32 work_bytes, const KkcSetup *s);            /* 0 / 負 */
int kkc_feed(Kkc *k, const u8 *kana, u32 bytes);                    /* かな全体。前と同じ頭は残し差分だけ引く。戻り = 字数 */
int kkc_add_word(Kkc *k, const u8 *yomi, u32 yb, const u8 *surf, u32 sb); /* 学習・登録の 1 行。戻り = 足した節の数 (0 可) */
int kkc_convert(Kkc *k, const u8 *cut, KkcSeg *out, u32 max);       /* cut[128]: 0 自由・1 必ず切る・2 切らない。戻り = 文節の数 */
int kkc_cands(Kkc *k, u32 seg);                                     /* その文節の候補の一覧を作る。戻り = 数 (末尾 2 つはひらがな・カタカナ) */
int kkc_exact(Kkc *k, const u8 *kana, u32 bytes);                   /* 単文節: 読みが全部合う語の一覧を作る。戻り = 数 */
int kkc_text(const Kkc *k, u32 cand, char *out, u32 cap);           /* 今の一覧の候補の表記 (NUL つき)。戻り = byte 数 */
int kkc_head(const Kkc *k, u32 cand, char *yomi, u32 ycap, char *surf, u32 scap); /* 先頭の語 (学習の鍵) */
```
| 約束 (S2) | 中身 |
|---|---|
| work | 4 byte 境界 (頁の先頭を渡す)。`kkc_open` から C が捨てるまで Rust だけが書く |
| head・conn | `kkc_open` から C が level を下げるまで有効で、中身が変わらない |
| `block()` の戻り | 次の `block()` の呼び出しまで有効。Rust は呼び出しをまたいで持たない (要る物は work に写す) |
| 出力の cap | 足りなければ `KKC_E_FULL` で、何も書かない。候補の一覧は最後の `kkc_cands`・`kkc_exact` の 1 つだけ |
| `kkc_exact` の順 | 表記が読みと同じ語は末尾、ほかは (同じ表記の最小のコスト, 表記の byte 列) の順。段 A の SQL (`ORDER BY cost,kanji`、かなのまま +20000) と同じ並びになる |
| panic (R5) | Rust の `#[panic_handler]` → C の `kkc_panic` (新設): `IME: kkc panic` を出して `sys_halt()` (`sys/include/sys.h`、取り込みに 1 本足す)。戻らない |

| 負の戻り | C の動き |
|---|---|
| `kkc_open` | 辞書が駄目なら level 0、表だけ駄目なら level 1 (§7)。表示 1 行 |
| `kkc_feed`・`kkc_add_word`・`kkc_convert` の `KKC_E_FULL`・`KKC_E_ARG` | その入力だけ単文節の道 (段 A の「縮めて探す輪」) で変換する。level は変えない |
| `kkc_cands`・`kkc_text`・`kkc_head` | 変換をやめて入力中に戻す (かなは残る。ESC と同じ) |
| どれかの `KKC_E_IO` | level 0 にして 1 行出す (装置の故障の手当てはしない、U71) |

呼ぶ順: 初回の入で `kkc_open` → 打鍵ごと `kkc_feed` → 空白で `kkc_feed`・`fep_store_user_scan` が行ごとに `kkc_add_word` → `kkc_convert` → 文節ごとに `kkc_cands`・`kkc_text(0)`・`kkc_head(0)` を C の置き場へ写す。`KkcSeg` = 4 B・`KkcSetup` = 24 B を両側の静的な検査で固定する。
## 6. 辞書と連接の表 (決める事 4)
### 6-1. 形式 (多 byte の値は全部リトルエンディアン。両機種で同じファイル。Rust は `from_le_bytes` だけで読む)
| ファイル | 中身 |
|---|---|
| `/db/kkc.dic` | ヘッダ 128 B: `"KKD1"`、format u16 = 1、min_reader u16 = 1、nblocks、idx_off、heap_off、heap_bytes、data_off (1024 の倍数)、words、id_hash、dict_id[48] (段 A と同じ `mozc-oss`)、source_version[48]。索引 = 塊ごとの先頭の読み。塊 1024 B = `[前と同じ頭の長さ][残りの長さ][残り][語の数]` + 語ごと `[表記の長さ][表記][左 ID u16 (最上位ビット = 右も同じ)][右 ID u16][コスト u16]`、終わりは 0xFF。1 つの読みは 2 塊までまたぐ [測] |
| 読みの符号 | 1 byte: 0x01〜0x56 = U+3041〜U+3096、0x57 = ー |
| 表に無い字 (R2) | 1 字 = 1 語、表記はその字のまま、コストは `unk_cost`。数字 (半角・全角) は `num_id`、ほかは `user_id` の ID。10 例 (3がつ・10じにあう・だい3かい・abcをつかう 等) が期待どおりで、コスト 1000〜5000 で結果は同じ [測: exp9] |
| `/db/kkc.con` | ヘッダ 64 B: `"KKC1"`、format、min_reader、nid = 2672、scale = 64、user_id (名詞,一般 = 1851)、num_id (名詞,数 = 2043)、unk_cost = 3000、id_hash、table_id[24]。ID ごとの旗 u8 × nid (bit0 自立・bit1 接頭・bit2 数・bit3 サ変の名詞・bit4 サ変の動詞)。本体は疎の 1 種類: 行ごと `{例外の位置 u32、既定の値 u8}`、行ごとのビット列 (u32 × 84)、64 列ごとの順位 u16 × 42、例外の値 u8 の列 |
| 版の印 | 読む側は magic・format・min_reader・`id_hash` (dic と con で一致) を見る。合わなければ §7 の level を下げる |

文節の切れ目: 語 a の次の語 b の前で切るのは「b が自立」かつ「a が接頭でない」かつ「数の続きでない」かつ「サ変の名詞 + サ変の動詞でない」かつ「a・b の両方が表に無い字でない」。手で付けた文節との一致は 82% (易)・90% (難) [測: exp4]。
### 6-2. 語の選び方と大きさ (段 A r2 の (d) と同じ語) [測: exp1・exp6・exp10。正解率は**選びに使った文での値** (易 45 文 163 文節・難 50 文 214 文節)]
- 入れる行 = Mozc の公開辞書のコスト 6000 以下の行 + 「残す行」(コスト 6000 超で、今の fep.db に在る (読み, 表記) の行、77,435 行)。**残す行も Mozc の行なので、左右の文脈 ID とコストは上流の値をそのまま使う** (最大のコスト 17,080 で u16 に収まる。付け直しは無い)。CP932 に写せない行を落とすのも段 A と同じ関数を使う。kkc だけの違い: かな以外の読みの行は入らない、読みは 12 字まで (段 A は 10 字まで)。

| 語の選び方 (表は 8 ビット・疎) | 語 | kkc.dic | 索引 (RAM) | 文節 易 / 難 | 文 45 / 50 | 格子 (語/字、1 文の最大) |
|---|---|---|---|---|---|---|
| 6000 以下だけ (r1) | 224,585 | 4,192 塊 = 4,335,084 B | 42,348 B | 96% / 94% (156・202) | 38 / 41 | 26.4〜28.3、1,094 |
| **6000 以下 + 残す行 (配る)** | **301,265** | **5,365 塊 = 5,547,553 B** | **53,665 B** | **96% / 95% (156・203)** | 38 / 41 | 29.0〜31.0、1,224 |
- 残す行の影響: 辞書 +1.21 MB、索引 +11 KB、格子 +10% (work の格子を 2048 → 3072 語に。42 字で約 1,770 語 [見])、1 打鍵の読み 4.0 → 4.2、正しさは難の文節が 1 つ増えただけ (コストが高いので道にはほとんど入らない)。
- 連接の表: 全部 16 ビット (13.6 MB) 95% / 94%、**全部 8 ビット・疎 2,022,075 B (配る。例外 875,723 升 + ビット列 897,792 B は測、合計は見)**、行 256 組 668 KB は 87〜91%、行・列 512 組 256 KB は 88% (配らない)。
- 全部の語で表記の byte 数 ≤ 読みの字数 × 6 [測] (道具が確かめる) → 辞書の語だけの変換は 254 byte を超えない。
### 6-3. 道具・元の置き場・ライセンス
- 元は段 A が置く `assets/mozc/` を共用する: `dictionary_oss.c6500.tsv.xz` (2,742,484 B)・`dictionary_oss.keep.tsv.xz` (598,896 B)・`LICENSE`・`README.OS32`。段 B が足すのは `connection_single_column.txt.xz` (2.02 MB) と `id.def` だけ。行の読み込み (min のコスト・CP932・31 byte) は `tools/fep_to_sqlite.py` と同じ関数を使う (段 A の生成器から関数を 1 つ切り出す)。 `tools/kkc_build.py -o assets/kkc.dic assets/kkc.con` (標準ライブラリと整数だけ。生成物は git に入れない)。ライセンスは `/sys/licenses/mozc/LICENSE` (上流のまま。Mozc の BSD 3 条項・NAIST と ICOT・沖縄辞書の 3 つの文を含む) に置く (`build/packages.yaml` の fmgen の行と同じ形)。
## 7. 記憶の置き場と段階 (決める事 5)
| 塊 | 中身 | 大きさ | 取る時 |
|---|---|---|---|
| 小 | work (`kkc_work_bytes()`、約 80 KiB [見]: 格子 48 + 表記 24 + 状態と学習の行 8) + 辞書の頭 (53,793 B) + 塊の cache 16 KiB (16 塊) | **38 頁 (152 KiB)** | 初回の入 |
| 大 | 連接の表のファイル全体 | **494 頁 (1,976 KiB)** | 小の直後。`pgalloc_free_pages()` (`sys/kern/mm/pgalloc.h` の `LEDGER_PERM_RW`) ≥ 494 + 1024 頁の時だけ |
- 取り方: `pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, n)` (`pgalloc.h` の `pgalloc_alloc_n_owner`。取れなければ 0 を返す、`pgalloc_owner.inc` の `pgalloc_alloc_phys`)、`P2V` で使う。KHEAP と SQLite の池は使わない。
- **取る所 (M)**: `ime_dict_boot` はファイルを開いてヘッダを見るまで。確保と読み込みは `ime_kkc_ensure()` (新設) で、`ime_toggle` と `ime_set_mode` の「辞書が開いた後」の 2 か所から呼ぶ。**入を切っても返さない** (また使う)。返すのは `ime_boot_abort` と `ime_dict_suspend(1)` (FD を閉じ、小・大とも `pgalloc_free_n_owner` で返す。辞書の入れ替えで大きさが変わるため)。再開の後は次の入で `ime_kkc_ensure()` が読み直す (R4)。表の FD は読み終えたら閉じ、辞書の FD は `vfs_fd_set_protect` (`sys/fs/vfs.h` の `vfs_ls_window`) を掛けて開いたままにする。

| level | 条件 | 動き | 表示 (1 行) |
|---|---|---|---|
| 2 連文節 | 小・大が取れ、2 つのファイルの版が合う | この設計の全部 | なし |
| 1 単文節 | 大が取れない・空きが足りない・kkc.con が無いか版違い | 段 A と同じ単文節 (引く先は B8a の前は fep_m.db、後は kkc.dic)。失う物: 文を一度に打つ変換・文節の伸縮・部分確定 | `IME: renbunsetsu off (memory: free N pages, need M)` か `(table)` |
| 0 | 小が取れない・kkc.dic が無いか版違い・`KKC_E_IO` | B8b の前: fep_m.db の単文節。B8b の後: 学習・登録の語とひらがな・カタカナだけ | `IME: dictionary unavailable (<理由>)` |
- **総 RAM の足切りは置かない**。同じ機械でも GUI の後は空きが違うので、初回の入の時の空きの頁数だけで決める。level 2 に要る空きは 532 + 1024 = 1,556 頁 (6.08 MiB)、level 1 は 38 頁。残す 1024 頁 (4 MiB) は [推] で、B4 で 6 升を測って決め直す。

見込み [推]: 8 MB は level 1 (単文節。今と同じ使い方が残る)、12 MB は CUI から入れれば level 2・GUI の後は level 1 かもしれない、16 MB 以上は level 2 (GUI の後は連続した 494 頁が取れない事がありうる)。6 升 = RAM 8・12・16 MB × 起動後 (CUI)・GUI 起動後の空きで、全部未測。
測り方: level 1 の表示の `free N pages` を画面で読む (PM が NP21/W の RAM の設定を替えて採る)。GUI の後に 16 MB で落ちるなら、大だけ起動時に取る形へ変える (B4 の中で決める)。
## 8. 読み込みと待ち (決める事 6)
打鍵ごと: かなが 1 字増えるたびに `preedit_draw` の後で `kkc_feed`。その字で終わる読み (最長 12 字、頭が辞書に続く物だけ) を引く。**予算は無い** (K1)。BS は格子の末尾を捨てるだけ。

| 時 | 物理の読み (1 KiB の塊) | 内訳 |
|---|---|---|
| 起動 | 2 + open の分 | 2 つのヘッダ |
| 初回の入 | 約 2,040 (連続。ext2 のまとめ読みに乗る) | 辞書の頭 53 + 表 1,975 + 間接表 約 10 |
| 1 打鍵 [測: exp10、95 文 1,817 打鍵] | **平均 4.2・95% が 7 以下・最大 10** (上の間接表がほかのファイルに追い出されていると +1)。理屈の上限 49 | 辞書の塊 平均 2.4 (最大 6、cache 16 と 64 で同じ) + 下の間接表 平均 1.8。上限 = 引き 12 回 × 2 塊 × (塊 + 下の表) + 上の表 |
| 空白 | 辞書 0 (打鍵で済んでいる) + SQL 1 本 | `dict_user` の全走査: 100 行で 5 頁、1,000 行で 34 頁、5,000 行で 167 頁 [測: ホストの SQLite、頁 1 KiB] |
| 候補・注目の移動・伸縮 | 0 | 格子は RAM。伸縮は計算だけ |
| 確定 | 今と同じ (`fep_store_learn` を覚える文節の数だけ) | — |
| 1 文 (20 字前後) の合計 | 平均 80・最大 156 [測] | — |
- 計算 (R6): 位置ごとに、そこで終わる語を右 ID ごとに最小の 1 つへまとめてから、左 ID ごとに最小を取る (台本と同じ)。1 文 30〜100 万命令 [見]。B2 でホストの命令数を測り、平均 100 万を上限にする。
- **許す秒 (先に決める、未決 2)**: 実機 Ra266 で、初回の入 3 秒以内、1 打鍵は 95% が 0.1 秒以内・最大 0.3 秒以内、空白 (20 字・学習 1,000 行) 1 秒以内。
- **測る (R7)**: B0 で `time wc /db/fep_m.db` (シェルの `time`、`userland/shell/cmd_base.c` の `cmd_exit`。新しいコードは要らない) を実機と NP21/W で回し、MB/秒から初回の入の秒を出す。3 秒以内 = このまま。3〜8 秒 = 読む間だけ末行に `IME: loading...` を出す。8 秒超 = ユーザーに聞く。打鍵と空白は B5 の像で診断の計時と実機の体感で見る。
- 打鍵が線を越えた時の手: 先読みをやめて空白の時にまとめて引く (1 文 80 回)、または ext2 の下の間接表の枠を増やす (FS の直しで別の票)。学習の走査が線を越えた時の手: 行を記憶に写して持つ。どちらも測ってから。
## 9. 学習・登録との関係 (決める事 7)
- 学習 DB (`/etc/fep_user.db`) の表も dict_id の照合も段 B では変えない (D6)。段 A の `ime user add` の行も同じ表なので同じ道で効く。
- **効かせる (R1)**: 空白の時に `int fep_store_user_scan(FepStore *s, const char *kana, int (*row)(void *ctx, const char *yomi, const char *kanji), void *ctx)` (新設、`ime_dict.c`)。SQL は `SELECT yomi,kanji FROM dict_user WHERE instr(?1,yomi)>0 ORDER BY last_ts DESC LIMIT 128` の 1 本 (`instr` は SQLite の組み込みで、`lib/sqlite3/os32_sqlite_config.h` の OMIT に無い [読])。行ごとに `kkc_add_word`。
- **足し方の規則** (Rust の中): かなの中でその読みが現れる全部の位置について、(a) 同じ区間の辞書の語のうち最小のコストの語が自立語でなければ**格子に足さない**、(b) 足す時はコスト 0、ID は同じ区間・同じ表記の辞書の語が有ればその ID、無ければ `user_id`。(c) 文節の読みが行の読みと全部一致する時は、(a) に関わらずその表記を候補の先頭に置く (段 A の「その読みの第 1 候補」と同じ)。
- 規則の根拠 [測: exp8・8b・8c、辞書は 6000 以下だけの版]: 外れた文節の先頭の語 18 行を覚えさせて 95 文を変換し直すと、文節 358 → 365、文 79 → 84 (直った 15、壊れた 6 は全部同じ読みの別の語を覚えた分)。コストを「同じ区間の最小 − 1500」にしても 366・85 で差が無いので定数を持たない。(a) が無いと、は=歯・から=殻 のような 15 行で 26〜30 文節が壊れる (「このプログラム歯動きません」)。(a) が有れば 15 行とも格子に入らない。
- **覚える (R8)**: C は最初の変換の時の文節 (始まり・終わり・表記) を写しておく。確定する文節のうち、最初の表示に同じ (始まり, 終わり, 表記) が無い物だけ、先頭の語の (読み, 表記) を `fep_store_learn` に渡す。ひらがな・カタカナの候補と、先頭の語の表記が読みと同じ時は覚えない (段 A の後変換が覚えないのと同じ)。切れ目の学習は段 C。
## 10. 画面と操作 (決める事 8)
- 画面: 今と同じ末行。文節を順に描き、**注目の文節は黄、ほかは白**、末尾に注目の文節の候補の番号 `(02/12)`。色は今ある 6 色だけで、TVRAM も gshell (`fep.rs` の `attr_color`) も変えない。一覧は今の 3 行 (`candlist_draw`、`ime_render.inc`)。
- **C が持つ物 (S3)**: 文節ごとの確定予定の表記 (詰めた置き場 512 B と始まりの表)、先頭の語 (読み 36 B・表記 31 B)、覚えない印、最初の表示の写し。合わせて .bss 約 3 KB [見]。候補を選ぶと `kkc_text`・`kkc_head` で写す。置き場に入らない候補は選べない (鍵を食うだけ)。伸縮の後は、注目より前の文節は C の写しをそのまま使い、注目から後ろだけ `kkc_convert` の結果で置き換える。
- **修飾 (R3)**: gshell の `feed` (`fep.rs`) が SHIFT の時 keydata の bit 16 を立てる。`ime_feed_key` (`ime.c`) は入口で `g_ime.key_shift` (新設) に取り、keydata を下 16 ビットに戻してから今の処理へ (素通りの戻りは今と同じ値)。CUI は `ime_cui_process` が `input_shift_state() & SHIFT_SHIFT` を同じ変数に入れる (今の SHIFT+空白と同じ出所、`ime_cui_process.inc` の `ime_cui_process`)。KAPI の型と本数は変えない (`docs/KAPI_SPEC.md` の `ime_feed_key` の説明に 1 行)。
- 鍵 (推奨 = ATOK 式、未決 1。入切・変換の始め・F6〜F10・XFER/NFER は段 A の表が正):

| 鍵 | 変換中 (一覧なし) | 一覧あり |
|---|---|---|
| 空白 | 注目の文節の次の候補 (一覧は開かない。今と同じ) | 次の候補 |
| SHIFT+← / SHIFT+→ | 注目を左 / 右の文節へ | 同じ (一覧は閉じる) |
| ← / → | 注目の文節を 1 字縮める / 伸ばす → そこから後ろを変換し直す | 前 / 次の頁 (今のまま) |
| ↓ | **先頭から注目の文節までを確定** (残りは変換中)。今の「一覧を開く」から変わる | 次の候補 (今のまま) |
| ↑・XFER | 一覧を開く | 前 / 次の候補 |
| 1〜9 | — | その候補を選び、注目を次の文節へ |
| Enter | 全部を確定 | 同じ |
| ESC・BS | かなに戻す (一覧ありなら一覧を閉じる) | — |
| F6〜F10・NFER | 注目の文節だけを後変換の表記に替える (§11 A8) | 同じ (一覧は閉じる) |
| ほかの印字の鍵 (R9) | 全部を確定し、その鍵を次のかなの打ち始めにする (段 A の `ime_candidate_commit` → `ime_input_key` → 1 を返す、と同じ道) | 同じ |
- **確定の配送 (S4)**: 文節を先頭から順に、表記がまるごと入る間だけ `commit_buf[256]` (`ime.h`) に足す (文節の境目 = UTF-8 の字の境目)。入らない文節は変換中に残り、注目はその先頭へ移る。辞書の語だけなら全部入る (§6-2)。超えるのは長い登録語を並べた時だけで、もう一度 Enter で残りが出る。印字の鍵で全部が入らなかった時は、その鍵は食うだけにする。受け側の gshell の `COMMIT_MAX` は段 A が 256 にする。配送の順 (確定文字 → 次の未確定) は段 A の規則に載る。
## 11. 段 A (r2) と合わせる点
| # | 点 | 段 B の前提 |
|---|---|---|
| A1 | 変換を始める鍵と NFER・F6〜F10 | 段 A の表のまま。段 B は空白の枝 (`ime_convert.inc` の `ime_input_key`) の頭で level を見て分かれるだけ |
| A2 | 完全一致・縮めて探す輪 | level 1 と `KKC_E_FULL` の戻り先としてそのまま使う。B8a で引く先だけ `kkc_exact` に替える |
| A3 | 単語登録 (KAPI `ime_user_add`、表 `dict_user`) | 表が同じなので §9 の SQL で連文節にも効く |
| A4 | 辞書の元・dict_id・置き場 `/db/fep_m.db` | 同じ元データ・同じ語・同じ dict_id (§6)。fep_m.db は B8b まで配る |
| A5 | `ime dict` の表示と S・M・L (`ime_switch_dict`) | B8b で M = kkc.dic の dict_id・語数・format を同じ形で出す。S・L は SQLite の辞書なので B8b で無くなる (未決 3) |
| A6 (S6) | KAPI v107・ops v8・26 本 | 段 B は KAPI も ops も足さない。`fep.rs` は段 A (COMMIT_MAX) と段 B (bit 16) の両方が触る |
| A7 | fep.mod の大きさ | 段 A の後の値を B0 の基点にする |
| A8 (S5) | 後変換の範囲と綴りの持ち方 (`seg_kana`・`seg_raw`) | 変換の前は段 A のまま未確定の全部。変換中は注目の文節の字の範囲だけ。文節の境目が綴りのまとまりの中に落ちる時は、段 A の「2 字の片方を消した時」の規則と同じ扱い。確定しても覚えない |
| A9 | raw_buf 128・確定文字の配送・診断 `fep_meta_test`・PowerMac の `ime` の組み立て (A4b) | 段 A を正とする。段 B の診断は A4b の後に載る |
## 12. 大きさ・fep_m.db をやめた時に変わる物
| 物 | 今 [測] | 段 B の後 [見] |
|---|---|---|
| fep.mod x86 / PPC | 38,332 / 54,244 B | +Rust 12〜14 / 15〜18 KB、+C 9〜11 / 12〜14 KB、.bss +3 KB。B8b で SQLite のシステム辞書の分が減る。上限は 128 KiB に |
| 常駐のカーネル | — | 取り込み口 7 本 (`vfs_read_fd`・`vfs_seek`・`vfs_fd_set_protect`・`pgalloc_alloc_phys`・`pgalloc_free_n_owner`・`pgalloc_free_pages`・`sys_halt`) の番地の分だけ |
| 記憶 | KHEAP・池の中 | level 1 で +152 KiB (B8a の後)、level 2 で +2,128 KiB (頁の池) |
| 起動 FD | fep.mod は FD に無い (`build/packages.yaml` の fep の行) | 変わらない |

B8a・B8b で変わる物: (1) **候補は変わらない** — 同じ語・同じ順なので、fep_m.db に在る読みは全部同じ一覧が出る (`kkc_exact_same` が全部の読みで確かめる。違うのは かな以外の読みの行が出ない事と、読み 11〜12 字の語が増える事)。9 語 (今日・私・東京・日本・食べる・パソコン・山本・太郎・花子) は 1 位 [測: exp10]。(2) 2 つ目の辞書が無くなる (kkc.dic が読めない時は level 0)。(3) `ime dict` の meta の項目 (cost_scale・sha256 など) と S・L の切り替えが無くなる。`ime_switch_dict` は M だけ 0、ほかは `OS32_ERR_NOSYS` を返す。(4) 池の予約 (reserve_kb・cache_pages) は meta でなく `ime_store.h` の定数になる。
## 13. ファイルと段 (段 A の取り込みの後。1 段 = 半日〜1 日)
| 段 | 中身 | 主なファイル (新 = 新設) | 完了の条件 (S8) |
|---|---|---|---|
| B0 | 試作と配線 (§3・§4)、読みの速さの計測 (§8) | 新 `lib/os32_kkc/`、新 `build/powerpc-os32-kernel.json`・`build/kkc.mk`・`tools/kernel_rustc.py`、`build/fep-module.mk`・`ppc-fep-module.mk`・`tools/mkmod.py`・`tools/module_schema.py`、新 `sys/kern/ime/kkc.h`、`tools/prototypes/fep_imports.def` | `kkc_link` が PASS、§4 の表が「続ける」、実機と NP21/W の MB/秒 |
| B1 | 道具と形式、小さい固定の辞書 (B0 と並列) | 新 `tools/kkc_build.py`・`tools/kkc_read.py` (参照の読み手)、`assets/mozc/` に表と id.def、新 `tests/support/fixtures/kkc/` | `kkc_format` が PASS |
| B2 | 本体 1: 符号・表に無い字・引き・`kkc_exact`・格子・疎な表・最小コスト法・文節分け | 新 `lib/os32_kkc/src/{kana,dict,lattice,conn,path}.rs` | `kkc_core` の該当の例、命令数 |
| B3 | 本体 2: 候補・表記・先頭の語・`kkc_add_word`・切れ目の指定 | 新 `lib/os32_kkc/src/{cand,user}.rs` | `kkc_core` の全部 |
| B4 | 宿主: 確保・読み込み・cache・level・suspend・abort・panic、2 つのファイルを像に載せる (B3 と並列) | 新 `sys/kern/ime/ime_kkc.c`、`build/fep-common.mk` の `FEP_BODY_NAMES`、`ime.c`・`ime_suspend.c`・`ime.h`、`build/assets.mk`・`userland/deploy.yaml`・`build/packages.yaml`・`build/ppc-install-boot.mk` の `$(HD_DIR)/FEP.DB`・`userland/system/install.c` の `main` の隣 | `kkc_host` が PASS、起動と初回の入の表示、§7 の 6 升の空き。**文字列の一致は見ない** |
| B5 | 画面と鍵 1: 変換・注目の移動 (bit 16)・候補・全部の確定、診断の `ren` の節 | 新 `ime_bunsetsu.inc`・`ime_bunsetsu_render.inc`、`ime_convert.inc`・`ime_render.inc`・`ime_cui_process.inc`、`userland/gshell/src/fep.rs`、`userland/diag/fep_meta_test.c` | `ime_bunsetsu_keys` の該当の升、診断が両機種で期待と一致、受入 (1)〜(3)(6) |
| B6 | 画面と鍵 2: 伸縮・部分確定・学習 (`fep_store_user_scan`)・変換中の後変換 | `ime_bunsetsu.inc`、`ime_dict.c`・`ime_store.h` | `ime_bunsetsu_keys` の全部の升、受入 (4)(5)、覚えた語が次に出る |
| B7 | 文書、質の検査と合否 (§14) | `docs/design/kernel/ime/` に 1 機能 1 枚、`THIRD_PARTY.md` | `kkc_quality`、合否の 1 回、両機種の受入 |
| B8a | 単文節の引く先を `kkc_exact` に替える (fep_m.db は開いたまま level 0 の戻り先) | `ime_dict.c` (`store_search_once` の辞書の側)、`ime_kkc.c` | `kkc_exact_same` が PASS、段 A の受入と `fep_meta_test words` がそのまま通る、受入 (7) |
| B8b | fep_m.db をやめる: SQLite のシステム辞書の道・`fep_meta_probe` の辞書の照合・S と L・生成器・配布の行を外す | `ime_dict.c`・`sys/kern/fep_boot.c`・`userland/cmds/ime.c`・`ime_info.inc`・`fep_meta_test.c`・`raw_wait_test.c`、`tools/fep_to_sqlite.py` (削除)、`build/assets.mk`・`deploy.yaml`・PowerMac の導入の一覧 | 両機種の `make all`、kkc.dic を別名にすると level 0 の表示が出て学習の語は出る、更新の前の学習の行が出る |
- **fep_m.db をやめる段を最後に置く理由**: 連文節の受入が両機種で済むまで、段 A の受入した道 (fep_m.db) を level 0・1 の戻り先に残す。B8a は候補が変わらない事を全部の読みで機械的に確かめられるので、B7 の後すぐ出せる。B8b は命令 (`ime dict s|l`) と診断を触るので分ける。B4〜B8a の間は像に両方が載る (§16)。
## 14. 試験 (決める事 9)
| 検査 (新設) | 種類 | 見る物 | 変異 1 行 | 関門・所要 [見] |
|---|---|---|---|---|
| `kkc_link` | host | 両機種の fep.elf: 再配置の種類が D2 の集合、浮動小数点・AltiVec・386 に無い命令が 0 | spec の `-hard-float` を外し f32 の式を足す | 通常、40 秒 |
| `kkc_format` | host | 道具の出力を参照の読み手 (byte を 1 つずつ読む) で読み戻し、語・升が元と一致。表記 ≤ 読み × 6。2 回作って同じ byte 列 | コストの 2 byte を BE で書く | 通常、5 秒 |
| `kkc_core` | host (cargo test、実物の Rust) | 固定の辞書 (約 200 語) と固定の疎な表 (300 ID。例外 0 の行・全部例外の行・列 0・63・64・299 の升を含む): **全升が道具の書き出しと一致 (S7)**、最小コストの道、切れ目の規則 5 条、`cut` の 3 値、候補の順、`kkc_exact` の順、`kkc_add_word` の規則 (a)(b)(c)、表に無い字、`KKC_E_FULL` (格子・文節・cap)、BS の後の格子 = 打ち直し | (1) 表の読みを `from_be_bytes` に (2) 順位の塊を 1 つずらす (3) 規則 (a) を外す | 通常、20 秒 |
| `kkc_host` | host (C を libc なしで、vfs と pgalloc は偽物) | 小が 0 → level 0、大が 0・空き不足 → level 1、版違い、suspend で FD が閉じ頁が返る、再開の後の入で読み直す、`block` が NULL → level 0、16 塊の cache | 大の確保の 0 の検査を外す | 通常、5 秒 |
| `ime_bunsetsu_keys` | host (段 A の `ime_convert_keys` と同じ型、kkc は偽物) | §10 の表の全部の升、bit 16、部分確定の順と残り、256 B を超える確定、R8 の覚える・覚えない、R9、level 1 と `KKC_E_FULL` の時の単文節 | (1) bit 16 を見ない (2) 覚える条件を「いつも」に | 通常、5 秒 |
| `kkc_exact_same` | host | 配る辞書の全部の読み (約 16.7 万) で、実物の Rust の `kkc_exact` の一覧が段 A の辞書の SQL の一覧 (先頭 32 件) と同じ。違ってよいのは §12 (1) の 2 種だけ | 「読みと同じ表記は末尾」を外す | 通常、30 秒 |
| `kkc_quality` | host | **回帰**: 配る辞書と表で 95 文 (選びに使った文) の出力を `expect.txt` に固定。変わったら理由を書いて更新。実物の kkc.con の全 7,139,584 升を実物の Rust で引いて元の値と照合 | 表の scale を 32 に | 週次専用、1 分 |
| 診断 `fep_meta_test ren <台本>` (S10) | 両機種のゲスト | 台本 (ローマ字と鍵の列) を KAPI `ime_set_mode`・`ime_feed_key` に流し、確定の byte 列を 1 行ずつ出す。ホストが期待と比べる。PPC のバイト順の確かめを兼ねる | — | 受入で回す (登録検査にしない。段 A と同じ理由) |
- **合否 (R10、1 回だけ)**: 文は PM が別の書き手に用意させる (この設計者は書かない・見ない)。本数 100 文以上。種類 = 日常の文・仕事の文・数字つき・固有名詞つき・口語・30 字以上の長い文を各 15 文以上。測り方 = 辞書・表・切れ目の規則・定数をコミットで固定した後に、ホストの実物の Rust で 1 回流し、`common.score` と同じ数え方 (切れ目と表記が正解の集合に入る文節の数、文まるごとの一致) で数える。学習は空。**合格の線 = 文節 90% 以上 かつ 文 65% 以上** (採らなかった小さい表の値 87〜92%・6〜7 割を下の端にした。線は文を見る前に PM が確定する)。落ちた時は語彙 6500 と比べ直してユーザーへ (流した文は回帰用に回し、次の合否には新しい文が要る)。
- pc98emu の受入 (像 = 候補の CI の配布物): (1) 起動と初回の入に off・unavailable の行が無い (2) `kyouhaiitenkidesu` + 空白 → 末行が期待の表記、先頭の文節が黄 (3) SHIFT+→ で黄が次へ (4) → で 1 字伸び後ろが変わる (5) ↓ で先頭が確定し残りが変換中 (6) Enter で全部がシェルの行に入る (7) `/db/kkc.con` を別名にして再起動 → off の 1 行が出て単文節で変換できる。GUI は gshell の端末で (2)〜(6)。PPC は診断と、PPC-USB-KANA が閉じた後に同じ 7 項目。実機は §8 の秒。
## 15. 所属・登録と、触る既存の検査 (S9)
| 段 | 所属・ビルドの登録 | 検査の登録 | 追従が要る既存の検査 |
|---|---|---|---|
| B0 | `build/sources/ownership.mk` に `lib/os32_kkc` (os32_opna の 2 か所の登録と同じ形)・spec・`build/kkc.mk`・`tools/kernel_rustc.py`。`python3 -B -m tools.ci.config_sources --check` (cargo と RUSTC_WRAPPER を拾う、`tools/ci/config_sources.py` の `cargo_inputs`) | `kkc_link` | `build_sources`・`src_owner`、`include_layers`・`link_layers`、`block_module_pairs`・`v86_mouse_pack`・`xgip_host`・`ppc_hdd_install_7450`・`pcm_boot_order`・`pcm_route`・`irq12_delivery`・`gfx2_gf_detach`・`gfx2_layer_module_inputs`・`x86_pcat_common_compile` (mkmod・schema)、`ppc_common_compile`・`ppc_media_build`・`ppc_fd_boot` |
| B1 | ownership に道具・`assets/mozc` の 2 本・fixture | `kkc_format` | 段 A の `fep_dict_words` (読み込みの関数を切り出すので) |
| B2・B3 | ownership に src の各ファイル | `kkc_core` (変異 3) | — |
| B4 | ownership と `build/fep-common.mk` の `FEP_BODY_NAMES` に `ime_kkc` | `kkc_host` | `ime_input_ops` (目印の 3 行を動かさない: `if (!services_public) return input_trygetkey(`・`before terminal injection. */`・`input_shift_state() & SHIFT_SHIFT`)、`wm_ime_guard`・`input_exec_command`・`input_policy_abi`・`install_replace`・`pc98_loop_mount`・`gfx2_layer_park`、`gfx2_sync_package`・`ppc_install_media`・`mucom88_player`・`opna_rhythm_pack`・`in2_diag_host` (packages)、`ppc_hdd_install_7450` (媒体の照合に 2 本足す) |
| B5・B6 | ownership に `.inc` 2 本 | `ime_bunsetsu_keys` (変異 2) | B4 の列の ime の組 + gshell の組 (`touched_checks.py` が出す物)、段 A の `ime_convert_keys`。B5 は `ime_cui_process.inc` の `ime_cui_process` の行を残して隣に足す |
| B7〜B8b | ownership に文書。B8b で削除するファイルの行を外す | `kkc_quality`・`kkc_exact_same`。段 A の `fep_dict_words` は B8b で外す | B4 の packages の列、週次 `ime_result` (`userland/cmds/ime.c`) |
## 16. 配布 (決める事 10、S11)
| 時 | `/db` の辞書 | 今の main (fep.db 5,826,560 B) との差 |
|---|---|---|
| 段 A の後 | fep_m.db 9,077,760 B | +3.25 MB |
| B4〜B8a (両方が載る) | fep_m.db + kkc.dic 5,547,553 B + kkc.con 2,022,075 B = 16,647,388 B | +10.82 MB |
| **B8b の後** | kkc.dic + kkc.con = **7,569,628 B** | **+1.74 MB** (段 A の後より −1.51 MB) |
- NORMAL2.PKG・PowerMac の導入の媒体 (`build/ppc-install-boot.mk` の `HD_MEDIA_FILES`、KKC.DIC・KKC.CON の 2 本)・hsync は上の差のとおり。実機を B4〜B8a の間に更新すると両方が入る (16.6 MB)。起動 FD は変わらない。ライセンスは `/sys/licenses/mozc/LICENSE` 6 KB。 リポジトリ: 段 A の `assets/mozc` (3.34 MB) に、段 B が連接の表 2.02 MB と id.def を足す。r1 の未決 3 (元データの置き方) は段 A の U-1 で決まるので消した。
## 17. 未決 (ユーザーが決める物だけ)
| # | 決める事 | 推奨 |
|---|---|---|
| 1 | 文節の鍵の流儀 (§10)。ATOK 式にすると変換中の ↓ が「一覧を開く」から「部分確定」に変わる | **ATOK 式** (一覧は ↑ と XFER) |
| 2 | 許す待ち (§8): 初回の入 3 秒、1 打鍵 0.1 秒 (最大 0.3 秒)、空白 1 秒 (実機 Ra266) | **この値で始め**、B0 と B5 の実測で見直す |
| 3 | 最後の段 (B8b) で fep_m.db をやめる。候補は変わらないが、`ime dict s\|l` (S・L の辞書への切り替え) と meta の表示項目が無くなる | **やめる** (辞書 −1.51 MB、SQLite の辞書の道が 1 本減る)。S・L は配っていない |
## 18. 反論と、測っていない事
- 反論は無い。採否と形を変えた所が 2 つ: (1) R3 は「`input_shift_state()` で足りるか」を確かめた結果、足りない (今の状態で、打鍵の時の修飾でない) ので契約に 1 ビット足す案にした。(2) S10 は kdebug の命令でなく段 A と同じユーザーランドの診断にした。
- 気になる点 (採否どおりに書いたが実測で変えうる): 記憶を初回の入で取ると、GUI の後は連続した 494 頁が取れないかもしれない (§7)。空白ごとの SQL の全走査は学習の行数に比例する (§8)。
- 測っていない事: 実機・NP21/W の時間の全部 (B0・B5 で測る)。§7 の 6 升の空きと GUI の後の連続した頁。完成した Rust の大きさと命令数 (試作はホストで正しさを走らせていない)。疎な表を引く速さ。`kkc_add_word` の規則の、95 文より広い文での効きと、残す行を入れた辞書での値 (18 行と作った 15 行、6000 以下だけの辞書で測った)。表に無い字は 10 例だけ。候補の 2 位以下の質。新しい文での正解率 (合否の 1 回で初めて分かる)。`kkc_exact` と段 A の SQL の一覧の一致 (設計の上で同じ並び。実物では B8a の検査で初めて確かめる)。`sys_halt` が部品から呼んで「表示して停止」になるか。段 A r2 は辞書・綴り・診断の節だけ読んだ。

## 確定 (2026-12-23、U86: fable r1 → Opus と sol → PM の採否 → fable r2 → Opus「数行の直しで確定」、PM が反映)
本文より以下が優先する。
- N1 (§5): sys_halt() は 1 回待って戻る (sys/kern/sys.c)。kkc_panic は noreturn、1 行出した後 `for (;;) sys_halt();`。
- N2 (§8・B0): 読みの速さは `time wc` では測れない (最初の 64 KiB だけ)。fep_meta_test に、辞書を最後まで読む節を 1 つ足して測る。
- N3 (§9 a): 登録・学習の語が助詞・助動詞と同じ読みの時も、道に選ばれない大きいコストで格子に足し、候補の一覧から選べるようにする。区間に辞書の語が無い時も足す。
- N4 (§9 b): 同じ読みはコスト 0 を最新の 1 行だけ、ほかは一覧用。B3 の条件: 148 語を段 A で全部確定した学習 DB を入れて 95 文を流し、空の DB より文節の正解が下がらない。下がれば 1 字の読みは一覧用だけにする。
- N5 (§7): 大きい方の記憶 (約 494 頁) は起動時に取る (fep_store_open の後、空きの条件は設計のまま)。中身を読むのは初回の入。切った時・suspend では返さず持ち続け、新しい表が入らない時だけ取り直す。小さい方は初回の入。日本語を使わない 16 MB 以上の機械でも約 2 MB を持つ。
- N6 (§13): B8b に sys/kern/sqlite_engine.c と fep_boot.c の IME_DICT_PATH の照合。B4 に tools/ppc/install_packages.py・tests/infra/ppc_install_media.py。THIRD_PARTY.md は元データを木に入れる段で (段 A の A2 で済んでいれば追記だけ)。
- N7: 辞書の名前は段 A の確定どおり fep_m.db (この写しでは直してある)。変換中の 。 、 数字は段 A の F2 と同じく一緒に確定、a〜z だけが次のかなの打ち始め。
- bit 16: ime_feed_key の頭 (負値と STOP の判定の後) で下 16 ビットに戻す。CUI は今の状態を読む方式のまま。
- 許す待ち: 初回 3 秒・1 打鍵 0.1 秒 (最大 0.3)・空白 1 秒。`IME: loading...` は常に出す。打鍵が超えた時の第一候補は ext2 の間接表の枠を増やす事。
- 合否 (PM 決定): 固定の後、別の書き手の新しい 100 文以上で 1 回。(1) 文節 90% (2) 文 65% (3) 同じ文を段 A の打ち方 (語ごとに空白) で打った時より、1 文が正しく出るまでの鍵の数が少ない。境目 (文 60〜70%) なら 100 文を足して合わせて判定する。
- 段の割り直し: B2 = 「引き・kkc_exact」と「表・格子・道」、B4 = 「宿主」と「配布・導入」に分ける。段 A の道は、B8a が両機種で受入済み・Ra266 で 1 回更新して使えた後に B8b で外す。
- R11・R12: 段 A の後は ops v8・26 slot。GUI の 1 回の確定は段 A の COMMIT_MAX 256 に合わせる。
ユーザーの決定 (2026-12-23「段A以降もOK」): ATOK 式・許す待ち・B8b とも推奨どおり。
カーネルの部品向けの PowerPC の spec は build/powerpc-os32-kernel.json (FM 音源の S5 でも使う)。

### 実装の間に決めた事 (2026-12-23、PM)

- N8 (2026-12-23、段 A2 の直しに合わせる): 単文節の順は「コスト + 文頭の連接 (連接の表の行 0 を語の左 ID で引く) の最小」。kkc_exact も同じ順にする (§6 の「最小のコスト」を読み替え)。連接の表が無い・載らない機械でも単文節が同じ順になるよう、行 0 (2,672 個) だけは kkc.dic の側に持つ。しきい値は元のコストのまま。
- N9 (2026-12-23、B0 の Opus のレビュー、PM 決定): (1) 段 B は、変換が使えるようになる段 (B5) まで枝 wt/fep-ren に留める。使われない Rust を製品の部品に載せない。(2) 完成形の線: Rust の分の .text が x86 20 KB・PPC 24 KB を超えたら、続ける前に PM へ (完成の見込みは 12〜14 / 15〜18 KB。13・16 KB の「C に戻す」線は B0 の試作の判断だけに使った)。(3) B2 で: PC-98 にも memcpy・memset の --defsym を足す、kkc_open の関数ポインタは Option にするか欄を埋めてから参照を作る、text は cap 不足で KKC_E_FULL を返し何も書かない、KKC_KEEP の -u を C の呼び出しに置き換える、fep_body.c の (void)kkc_work_bytes() を消す。(4) 段を束ねる時に、両機種の all・kkc_link・大きさ・ppc_hdd_install_7450 を最後の基点で取り直す。
- N10 (2026-12-23、B2 の Opus のレビュー): B5 の宿主は「feed が負なら convert を呼ばない」(頭の n 字だけの短い文が変換されて残りが消えるため)、kkc.h にも書く。B3 か B4 で、途中から打ち直した格子と新しく作った格子が同じ事の例を足す。B7 では文節の区切りの不一致を「余分な切れ目 / 足りない切れ目」に分けて出す。
- N11 (2026-12-23、B4 の停止を受けて PM 決定): KAPI は増やさない。B4 の確かめはホストの kkc_host と、起動・初回の入の表示。ゲストでの固定文の照合 (fep_meta_test の ren の節) は B5 で、通常の打鍵 (ime_feed_key) の確定列で行う。
- N12 (2026-12-23、B4 の Opus のレビュー、PM が直した): 初回の入の「IME: loading...」は未確定の行に出す (kprintf にしない)。GUI (gshell の fep.rs) でも、読む前に同じ文を描いてから入れる (B5 か B6)。kkc.dic は pinned。起動の表示は 1 行。
- N13 (PM が測って決める): 残す空き 1024 頁の妥当性。QEMU の PowerMac (128 MiB) でも boot 後の空きは 1,253 頁しかない = 頁の池は RAM の量と別に上限がある見込み。8・12・16 MB と PowerMac の GUI で「gshell + 一番大きいアプリが起動するか」を、大 (492 頁) の有無で比べる。足りなければ KEEP_PAGES を上げるか、池の大きさを見直す。B5 の受入の前に。
