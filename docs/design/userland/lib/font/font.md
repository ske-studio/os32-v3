# userland/lib/font/src/ — 設計
> 状態: **現行 (2026-12-28)** — 出所: TASK_FONTPERF・TASK_T7_AND_FOLLOWUPS の契約を今のソースと照らして要約
ソース: `userland/lib/font/src/` (`reader.rs`・`outline.rs`・`raster.rs`・`cache.rs`・`bundle.rs`・`engine.rs`・`limits.rs`・`paths.rs`)・`tools/gen_g16.py`

GUI の文字の字形を TrueType から作る共通の Rust クレート。gshell と libos32gui がそれぞれ私有の `Engine` とキャッシュを持つ (共有しない)。上限と寸法の定義は `limits.rs`、フォントのパスは `paths.rs` の 1 か所。

## 1. フォントと探す順

- 和文は JF ドット東雲ゴシック 16、欧文は Inconsolata。ほかの TrueType に替えられる形を保つ (字形は表から読み、特定のフォントの字の並びを前提にしない)。
- 読めるのは glyf の輪郭を持つ TrueType。cmap は platform/encoding (3,10) の format 12、(3,1) の format 4 の順に選ぶ。
- 半角の ASCII は欧文 → 和文、半角の U+00A0〜U+024F は欧文だけ、全角は和文だけを引く。無い字は KCG で描く。

## 2. 読み取りとラスタ

- ファイル全体をメモリに置かない。source の `read_at` で表と字形を読み、face ごとに 1 KiB × 16 枠の読み取りキャッシュと、34 KiB までの cmap の写しを持つ。点・輪郭・複合字形・読み取り量には `limits.rs` の上限があり、超えた字は KCG で描く。
- ラスタは整数だけで、浮動小数点を使わない。16 ppem で 1 回だけ塗り、面積 128/255 以上を黒とする。32px は 16px の結果を縦横 2 倍にする。
- 出来上がったビットマップだけをキャッシュに入れる。途中の失敗は入れず、KCG に落とす印を入れる。

## 3. キャッシュ

- arena は gshell (常駐の像の中)・アプリ (確保し、trim で返す) とも 128 KiB。枠は 16px の字のセル 40 B × 3,200 と、セルに収まらない字の 96 B × 32。32px は溜めない。
- 追い出しは枠の種類ごとの clock。当たると印を立て、新しく入れた字の印は立てない。無効化は全部まとめてだけ。
- 借りたビットマップを返す (`release`) までは、close・trim・無効化・arena の取り外しを Busy で断る。

## 4. 描き済みの字形の束 (`.g16`)

和文の 16px の字をホストで描いておくファイル。形の正典は `tools/gen_g16.py` の docstring。

- 中身: 128 B のヘッダ (`OSG1`、版 1)、BMP の索引 8,704 B (CRC-32 つき)、先読みの列 (36 B/字)、全部の字 (32 B/字、512 B 境界から)。先読みの順は JIS 1〜8 区 → 画面の文言の字 (`tools/g16/ui_chars.txt`) → 辞書の費用の順。
- 開く時に、版・寸法・節の範囲・索引の CRC と、開いている和文フォントとの対 (ファイルの長さ、head の checkSumAdjustment・modified) を見る。合わなければ束だけを捨てる。ヘッダの SHA-256 はゲストでは照合しない。
- 使うのは全角・16px の外れだけで、1 字を 1 回の読み取りで得る。32px には使わない。束に無い字、読み取りの失敗、束を開けない時 (ファイルが無い・lease の枠が無い) は TrueType の道で描く。続けて 8 回読めなければ束を閉じる。
- フォントを開いた直後に、gshell も GUI のアプリ (libos32gui) も、束の先頭から最大 1,600 字をキャッシュに入れる。ASCII の印字文字 95 字も先に描いておくのは gshell だけ。

## 5. 1 回の文字列の描画と失敗

- `begin` で開いている face の lease を 1 回ずつ確かめ、字ごとに `resolve` → 描画 → `release`、最後に `end`。lease が失効していれば face と束を閉じ、キャッシュを空にして KCG だけで描く (`Stale`)。
- 開けない時も KCG だけで描く。文字の描画は失敗を返さない。理由は `Reason` と統計に残る。`Reason::NoFpu` は番号を保つためだけに残り、今は使わない。
- フォントの設定が変わると、その世代でまとめて開き直す。
