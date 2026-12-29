# sys/hal/input/input_service.h — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_D2_DESIGN (D1 で移した)
ソース: `sys/hal/input/input_service.h`

両機種の `input_*` は `sys/kern/input_bridge.c` に集める。起動時に `input_bridge_boot` が配列、方針、USB リピート処理、共通の打鍵の読み口を登録する。読み順は `input_legacy.c`、待ちは `input_wait.c` が決める。

PC-98 は `InputOps` に IRQ 番号、直列端末の読出しと先読み、診断と診断ログの 5 項目を登録する。PowerMac はこの表を登録せず、診断は `OS32_ERR_NOSYS` を返す。

- `KbdDiag`/`KbdDiagLogEnt` は既存SDK共有型を利用。kbd注入APIはカーネルの既存機構であり、表へ迂回させない。

- 文脈: 転送は協調文脈/KAPI内のみ。IRQは既存driver handlerが同じ状態を更新。getkey_waitのinterruptible・park・ring3_abort_checkの位置は移さない。新たにcli/stiを足さない。

- PC-98 の exec 回収は、親に前景を返す直前に ABORTED の場合だけ `input_discard_stop` を呼ぶ。CUI では未読の cooked 入力を破棄し、raw には STOP・CTRL・GRPH・TAB の make/break を順序どおり残す。押下中の修飾状態は保持する。通常終了と fault では CUI の先打ちを親が読める。GUI では従来どおり中断に使った CTRL+STOP の make を取り除く。

## 入力・ポインタ・時計の登録と到達

PC-98 は IRQ 公開前に `pc98_d2_bind` で入力、マウス、暦時計を登録する。PowerMac は `pm_usb_platform_init` でマウスを登録し、VIA の準備に成功すると暦時計を登録する。

`hal_contracts` は PC-98 の入力表の関数欄、マウスの移動とボタン、両機種の暦時計を確かめる。物理 IRQ と実時間は観測しない。
