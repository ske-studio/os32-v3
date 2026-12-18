# sys/platform/pc98/video/splash_raster.c — 走査の判定・固定色・公開の表の再生

> 状態: **現行 (2026-12-18)** — 出所: RASTER_SPLASH_*_DESIGN・TASK_RASTER_SPLASH (要約して移した)
ソース: `sys/platform/pc98/video/splash_raster.c`

## 何をするか

1. `pc98_splash_raster_begin`: 24/31kHz と、VSYNC の後の可視行の位置 (active0) を判定する。
2. `pc98_splash_raster_frame`: 固定画像 (イベント 0 件) の 16 色を新しい VSYNC で 1 回書く。
3. `pc98_splash_raster_table`: 公開 KAPI `gfx_present_raster` と内蔵のロゴの表 (`GFX_RasterPalTable`) を 1 フレーム再生する。

VRAM・FS には触らない。VRAM の転送は `gfx_vram.c`、画像の行ごとの再生は [splash_raster_play.c](splash_raster_play.c.md) が持つ。

## begin の判定

- 入口が IF=0 なら NO_SYNC を返し、checked を立てない (次に IF=1 で使うときに判定し直す)。
- 09A8h (`PEGC_HSYNC_PORT`) の D0 (`PEGC_HSYNC_READ_HF`) で 31k か 24k かを決める。D0 は周波数だけで、HBLANK ではない。
- 00A0h (`GDC_GFX_STAT`) の bit5 の新しい立上りを 9 回採って 8 周期を測る。期待の周期と ±1% で照合する (64bit の交差積)。合わなければ dynamic_ok=0 で OK を返す。測った値を周期そのものには使わない。
- 8 回の高の期間の合計を「総行数−400」(非表示全体型) と「VS 行数」(VS 型) の両方と ±1 行で比べ、active0 を 0 か VBP に決める。どちらでもなければ dynamic_ok=0。
- 時計は `sys_time_now` (PIT 補間の µs)。待ちはどれも時刻の期限 (VSYNC は 100ms) と `POLL_LIMIT` (1,000,000 回) の両方で止まる。時計の逆行・停止も NO_SYNC。
- begin は 8〜9 フレーム (約 130〜160ms) かかる。`platform_splash_begin` が初回の判定を済ませる。

## 固定色 (frame)

`image->count != 0` は NO_SYNC で拒否する。新しい VSYNC の立上りの後、16 色を番号→G→R→B の 4 OUT ずつ書く。dynamic_ok に依らない (周期が合わなくても固定画像は出せる)。

## 公開の表 (table) の再生

- 入口の検査: IF=1・dynamic_ok・count 1〜200・line<400・index<16・異なる行の間隔 2 行以上 (昇順でない表もここで拒否)。どれかが違えば何も書かずに NO_SYNC。呼び手は転送済みの像を静止のまま出す。
- 旧口は shadow、専用の `pc98_raster_play` は begin の色を番号別の初期値にする。検査しながら同色を除き、完成 RGB444 と変化成分を保存する。相対目標と窓幅は上昇前に計算する。
- 差分なしは新しい上昇と frame 計数のみ。行0は全幅型なら上昇後、同期幅型なら下降 F 捕捉後に1行以上 IF を開けて出す。全幅型の行0単独は F を待たない。
- 予測下降の1行前から最大1行だけ IF=0。捕捉漏れ・半行以上の遅れ・初期期限切れは dropped。可視行は F + (active0+line) 行の1行前から新しい HBLANK を最大2行待つ。終端は CLI 前後に検査し、可視内の辺で番号と G/R/B の変化分だけを出す。復元後に当該行の late を数え、次の禁止まで切上げ1行以上開ける。
- 窓切れ・終端では残りを unapplied に加えて成功。再試行も先読みもない。適用済みの最後の色だけを旧口は shadow に反映し、専用口は静止色との差分があれば次の上昇で戻す。開始期限切れは次の上昇へ送る。真の復帰同期不能時だけ同期なしで戻して IO。詳細は [確定設計](../../../../decisions/display/RASTER_LEAN_DESIGN.md)。

## 落とし穴

- NP21/W の bit6 の高の期間は H の約 8 割で、実機 (31k で約 5.9µs) と違う。NP21/W で幅や位相が通っても、実機の時間の証拠にはならない。
- 054Ch bit5 は BIOS の起動時の写しで、begin の前後で変わらない。判定には使わない。
- `lines_us` は最大 434 行 × 100000 が u32 に収まるため、積と除算を u32 で行う。
- 参考にしたのは [FreeBSD releng/10.4 sys/pc98/cbus/gdc.c](https://github.com/freebsd/freebsd-src/blob/releng/10.4/sys/pc98/cbus/gdc.c#L655) の VSYNC の待ちと 16 色のパレットの設定 (BSD 3 条項)。描画コマンドと実装の構造は取り込まない ([HW1]・[HW3])。

## 診断の像

`SPLASH_RASTER_DIAG` のときだけ、フレームごとに先頭 128 件の予定・開始・終了・適用、IF=0 の区間の最大と合計、late/drop/unapplied を RAM に残す。通常の像では消え、`.text` は変わらない。

## 検査

- `input_work_viewer` は両入口と legacy_run のポート列、同期、計数、復帰、ロゴ、画像、Esc を確認する。`pc98_legacy` は再生を代替し、診断の行指定・ページとエラー伝播を検査する。
- KDEBUG_MEASURE の計測中かつ serial gate 未使用時に専用口の [raster] を1行出す。us/ticks は初回測定・復帰を含まない。
