# tools/raster_splash_asset.py — 配布するスプラッシュの画像を作って配る

> 状態: **現行 (2026-11-18)** — 出所: RASTER_SPLASH_*_DESIGN・TASK_RASTER_SPLASH (要約して移した)
ソース: `tools/raster_splash_asset.py`・`build/core.yaml` (配備の項目)

## 何をするか

`/boot/splash.osri` に置く画像を作り直す時に、手元で 1 本作り、受け入れた基準とバイト単位で照合してから置き換える。
通常の make からは呼ばない (明示のホストの操作)。

## 使い方と契約

- `python3 tools/raster_splash_asset.py INPUT -o assets/splash/splash.osri --reference <基準の .osri> [--threads N] [--replace]`。
- 生成器の入力 (`tools/img2osri.py`・`sys/kern/gfx/osri/osri_profile.h`・`tools/osri_*`) がコミット済みと一致しなければ止める。
- 一時ディレクトリで `img2osri.py --encoder enc2 --outs <B> --band 1 --threads N` を呼び、独立の復号で全行の OUT ≤ B を確かめ、基準と全バイトを比べる。違えば止める (期待値を黙って更新しない、違いの由来を調べる)。
- 既にある出力の置き換えは `--replace` を付けたときだけ。原画は変えない (生成中に変わったら止める)。
- 同じ場所に `splash.manifest.json` を書く: 原画の SHA256・生成器のコミットと各入力の SHA256・引数・threads・Python/Pillow/NumPy の版・出力の SHA256/CRC/バイト数/件数/最大 OUT/総 OUT。OS は sidecar を読まない。

## 配布

- `assets/splash/splash.osri` と記録 `splash.manifest.json` は git に入れる (ユーザー決定 2026-12-23: 起動の絵を両機種の配布に最初から入れる)。`build/core.yaml` の項目 (tag `data`) が `/boot/splash.osri` を配備の集合 (HDD の配備・hsync) に入れ、更新のたびに上書きする。PowerMac は起動ロゴの実装の段で同じファイルを使う。
- `/boot/user.osri` は配備に入れない。起動はこちらを先に使う (`docs/design/platform/pc98/splash_image.c.md`)。
- 起動 FD・MINIMAL には入れない (FD の空き 64KiB 以上を保つ、8.3 に入らない名前)。

## 既定の原画と期待の出力 (受入のとき)

- 原画: `assets/pc98splash.png` (1586×992 RGB、ChatGPT 生成、公開のリポジトリに入れてよい — DECISIONS U80)、SHA256 `0f13036904150d000e7afbf6ee5780fc91ec2185084febe6b105708df12f882c`。
- 出力 (B31・band 1): SHA256 `9c301ee0d1de8bacd94aeff7d60704af72911a9c7425f8ac46e30d17206b2bbe`、CRC `90bf34a3`、141,352B、1,657 件、実 OUT 最大 31・総 4,252。
- データの側の詰め (2026-12-18 に評価、不採用): 表示が全く同じになる番号の付け替えは総 OUT を 4,252→4,224 (−28/フレーム、0.66%) にしか減らさず、行の最大 31 も変わらない。ゲストは毎行 HBLANK の端を待つので周期・画面・最悪の行に効かず、道具の変更 (+411 行) に見合わなかった。毎フレームの初期 16 色の差分の戻しも、列の読み出しの手間で帰線内の時間が従来の 64 OUT 以下と言えず採らなかった。

## 差し替えと戻し

- 差し替え: 生成と検査 → 対応するカーネルを先に置く → 画像を置く → NP21/W と実機で確かめる → 前の画像を退避して差し替え → 読み戻した SHA を照合。
- 戻し: 退避した `.osri` を戻す。古いカーネルへ戻すときは画像も古いカーネルが受ける範囲へ戻す (受けない画像はロゴになる)。

## 検査

`test_raster_splash_asset.py (旧版 8bdf65861153)` (raster-splash-asset-host): 手元の資産の生成、画像があるとき・無いときの HDD/hsync/パッケージの集合、FD への混入なし、上書きの禁止。
