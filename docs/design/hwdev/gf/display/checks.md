# sys/dev/video/geforce/display/checks.inc — 設計
> 状態: **現行 (2026-10-30)** — 出所: GF_DRIVER_DESIGN (2026-10-29 確定、D0 で移した)
ソース: `sys/dev/video/geforce/display/checks.inc`（取り込むのは診断の `sys/dev/video/geforce/gfinit_plan_c/checks.inc` だけ）

診断 C の画面モードの必須照合の並び。本番のドライバには入らない。診断 C の record/required・除外ファイルと二段の照合は維持する。機能 CHECK の descriptor は `sys/dev/video/geforce/diag/gfinit_plan_c.c` から共有し、診断の VRAM 模様/全域比較/REC は本番にリンクしない。
必須値：50C mask=EFFFFFFF/expected=10000204、選択後の 508 mask=0007FFFF、578 mask=8000FFFF、580 bit8、524=初回&~50000、C040=初回値。
さらに CONFIG&3=2、START=0、CR00..18（最終 CR11=AB・CR17=C3）/19/1A/25/28/44/42/1B/20/47、CR33=初回&~3B、SR01=01、MISC=E3、GENERAL=20100130、DACCLK&101=1、TEST bit20。CR1A mask=D7、ほかの列挙 CR は FF。
route01 とセルは上層の切替後に判定し、共有列の終了条件に route01 を混ぜない。510/TEST sense/scratch、50C bit28・CR1A bit3/5・680A24 全bit の照合は復活させず、AR/DAC の副作用読取りも増やさない。

## 落とし穴

- **読戻しできないビット**: 書いた値と全ビットを比較すると、動作していても照合で止まることがある。
  `sys/dev/video/geforce/display/checks.inc` は mask の範囲だけを比較し、50C bit28、CR1A bit3/5、680A24 を必須照合から外す。
  判定側も同じ mask を使う。`gfinit_plan_c_host.c (旧版 70d661a27cd2)` の CHECK 試験で照合条件を検査する。

## 移し替えた設計

必須CHECKの正典は `gfinit_plan_c.c` の内容を移す。50Cはmask EFFFFFFF／期待10000204、508は0007FFFF、578は8000FFFF、580 bit8、524=s&~50000、C040=初回値。
PLL係数は50C選択後。CONFIG&3=2、START=0、CR00..18（最終11=AB/17=C3）と19/1A/25/28/44/42/1B/20/47、CR33=s&~3B、SR01=01、MISC=E3、GENERAL=20100130。
CR1Aはmask D7、ほかの列挙CRはFF。DACCLK&101=1、TESTはbit20だけ。cfg50/54・1850/1854=0、Command0102、route&3=1、セル復元・VRAM一致も出口で確認する。
50C bit28、CR1A bit3/5、680A24の旧全bit照合は復活させない（`docs/POLICY_DEBUG.md`）。DACの自動増分やARのFF操作を通常MMIOのreadbackにしない。
