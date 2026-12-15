# 手動受入の設計記録
> 状態: **現行 (2026-10-31)** — 出所: RECOVER_T4B_INJECT (D1 で移した)
手動受入の現行入口は `tools/ops/` と `tools/guest_acceptance.yaml`。

## 外部と実機の運用入口

| 利用者 | 取得先と用途 |
|---|---|
| pc98emu | `git archive <SHA> tools/sound/snd2/` で音声の台本・WAV 生成・PCM 照合を取得する。GUI は `tools/ops/pc98_in2_gui.py`、共通の試行は隣の `in2_gui_trial.py` を使う。 |
| 実機ノート | 音声の手順は `tools/sound/snd2/README.md`。ゲストの実行一覧は `tools/guest_tests.txt`、手動受入の手順と合否は `tools/guest_acceptance.yaml` にある。 |
| os32powerpc | 遠隔シェルの受入は `python3 -B -m tests.infra.ci run --check ppc_link_session`。未移行の手動観測では `tools/ppc/link_sh_run.py` が `tests/support/fixtures/ppc_link/flow.inc` を読む。枝の載せ直しに使う表は `tools/ci/replay/move_map.json`。 |

手動の GUI・ARM 計測・H2 診断・実機採取と文書保守の台本は `tools/ops/` に置く。

### recover_t4b_host

rshell_recover の open_port/exchange を使い、受信を底の raw へ記録してから final 行または EOT だけを監視器へ渡さない。二重 reader にしない。
- フィルタは分割受信に対応し、final行抑止とEOT抑止を分ける。上位log・下位raw・abort回数を保存する。ゲストの送信成功をホストの終端受領と同一視しない。

- helper は既存 state の session/Image CRC を照合して virtual end だけを送る。begin/step の state/log を継続し、ver を再送しない。
- 単一の FilterPort.read が下位rawを保存してから final行またはEOTを抑止し、既存exchangeへ渡す。abort フレーム数は標準出力に出し、成功は既存exchangeのOKだけとする。

- [gf_accel](gf_accel.md)
- [ppc_qemu](ppc_qemu.md) — PowerPC の QEMU の受入の台本の落とし穴 (撮影の時・キー・変異の目印・期待の出所・CI の重み)

## gfx-lib2 詳細5　動画とカーソルの重なり（5f-3）

[詳細5 §5](../../../decisions/gui/GFX_LIB2_D5_DESIGN.md) の画面受入は取り込み後に PM が行う。
5f-ゲストで `gxlayer` を収録した M2 以後の像を使う。5f-3 の像だけでは実行できない。
5f-ゲストの後、PowerMac で `gxlayer 30` を起動する受入像は、通常は空の `KB_ROOT_BINS` に `gxlayer` を加えて組む（`build/targets/ppc-powermac.mk`）。
PC-98 は NP21/W で標準4面・PEGC・Cirrus、対応する実機で Trident・GeForce、
PowerMac は QEMU の of_fb を選び、起動ログで実際の提供者を確かめる。
提供者が違う回は未確認と記録する。像の SHA、提供者、mode、各点の画面と終了ログを組にして残す。

1. CUI から `gxlayer 30` を起動する。head 0 の画面を各点で採取し、30 秒以内に `n` で次へ進む。
2. P1 は全面が番号 1。P2 は (100,100) に白い十字と半透明の縁。P3 は (200,120) の 128×96 に縦縞が加わる。
3. P4 は (190,110) の 150×120 の背景だけが番号 2 になり、縞と十字が残る。P5 は十字が (260,160) の縞の上に移り、旧位置は番号 1 に戻る。
4. P6 は十字だけが消え、下の縞が連続する。P7 は縞も消え、番号 2 の矩形が欠けずに残る。終了後は CUI に戻り、SET の照会が 1、最終行が `gxlayer PASS rc=0 points=7` であることを確認する。画面との差異があれば失敗とする。

この列は SDK の全画面経路を通す。色交換と OSRI の遮蔽はホストの別の列で採点する。

### 提供者の確認

PC-98 は `/etc/system.cfg` に `GUI=0` と下表の設定を別行で書き、再起動する。
`make kernel-gfx-measure-diag` の計測像では起動から描画開始までシリアルを記録し、
対象の初期化行 `[gfx] init gen=… be=… started=1` の `be` を照合する。行がなければ未確認とする。

| 提供者 | 設定 | be |
|---|---|---|
| 標準4面 | GFX=pc98 | pc98-planar |
| PEGC | GFX=pegc | pegc-256 |
| Cirrus | GFX=cirrus | cirrus-gd54xx |
| Trident | GFX=trident | trident |
| GeForce | GFX=geforce | geforce |

PowerMac は of_fb 固定で、PC-98 の GFX 指定は不要。

### WM の部分 COMMIT（PowerMac の受入専用像）

[PowerMac の GUI ゲスト受入](../ppc_gui_accept.md) に従って `PPC_GUI_TRIAL=m2` の ISO を組み、
`python3 -B tools/ops/ppc_gui_accept.py --iso "$iso" --out "$out"` を実行する。
gshell が `/bin/guiprob.bin m2` を起動する。スクリプトが次のキー操作と撮影を行う。

1. `M2 PAINT` で窓の内側は白。画面上の左上は (232,170)、大きさは 176×74。
2. a を押したままにすると `M2 CLIP`。窓内の (32,32) から 32×32 だけが青 (0,0,168) になる。
3. a を離すと `M2 PARTIAL COMMIT`。青い正方形だけが黒になり、周囲は白のまま残る。

### ホスト検査との照合

| 入口 | 検査 | 確かめる範囲 |
|---|---|---|
| SDK の GX | `gfx2_video_sdk` | 標準4面・of_fb の模型で動画の部分確定と物理 front。PC-98 の WM 表は別の模型で転送と回収を確認 |
| WM の COMMIT | `gfx2_wm_commit` | 両 endian で実 handler の可視断片と確定。GX は代替 |
| 拡張 dispatcher | `gfx2_pc98_pixels`、`gfx2_pegc_draw`、`gfx2_cirrus_draw`、`gfx2_trident_draw`、`gfx2_gf_display`、`gfx2_of_session` | 6 提供者で SET、移動、色交換、OFF の画素。交換後の白は番号 7、赤系のカーソルは番号 6。of_fb では赤成分 255 と 128 を照合 |

SDK・WM から全提供者の出力までの通しと、製品 WM 上の動画とカーソルの色交換は未確認。
