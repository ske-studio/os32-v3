# TASK_INPUT_HAL — 入力の HAL と USB HID の共通化

> 状態: **受入待ち (2026-12-18)** — 本票の実装の段は全部 main (W[1]〜W[4]・S3x、M5〜M7・S4・S4i、7b・A0y・7c・7d、A0z (KAPI v92)、G の初段、U2-x0/p0 と U2 第1/2段、6b、E-x1〜3、A、E-p 26bcd3cab、L 2461355de・2c0659a34、UART 404783b99)。PowerMac の USB は共通 in2 に接続済みで独占も公開済み。残りは G/R の受入の照合、PC-98 の S4 取消と G4 の実機の確認 (受入記録へ追記)、dead key の仕様と試験の確定 (§3)。後続のパッドは P2e (in2_test、958f6a353・b30101ea7) まで main で、P3〜P5 は本票の受入と別に続ける。詳細は [INPUT_HAL_DESIGN](../../decisions/INPUT_HAL_DESIGN.md)。
> 関係: 票 TASK_AV_HAL (入力の in2・XInput)、票 TASK_ARCH_CTX (実行文脈)、PowerPC の P3 (LAN の SH) はこの票の 1p・1a・1b・4c を前提にする。

## 0. ユーザー決定 (2026-11-14〜15)
| 項目 | 決定 (原文) |
|---|---|
| 発端 | 「現在のGUIやCUIはドライバーが直接シェルやGUIに向かって入力している状態ですよね？なるべくHALに向かうようにしていきます」「アーキテクチャの拡張や新規デバイス対応はこのあたりで一度収めてHALを中心にしばらく据えようと思います」 |
| USB | 「特に、PPCですでにUSBでの入力を成功させています。これのアーキテクチャ依存も解消したいです」 |
| U1 | 公開 ABI の切り替えの段だけ 1 段 400 行の例外:「U1認める」 |
| U2 | 入力元の上限:「推奨: 16 枠に広げ、上限は定数 1 か所 (IN2_MAX_DEV) で持つ」→「OK」 |
| U3 | PowerPC の CTRL+C: **確定 (2026-11-15)** — 追補 [INPUT_BIND_DESIGN](../../decisions/INPUT_BIND_DESIGN.md) (BSD キーマップを踏襲した操作の割り当て表、文字は BSD・操作は DOS、Mac は OS X) |

## 1. 詳細設計 (確定) の要約
- 層: 装置 (PC-98 鍵盤・バスマウス・USB の OHCI/HID) → 入力元ごとのイベント (16B) → 共通の入力状態 (入力元ごとの押下の表・合成・焦点・独占) → 出口 (今の InputOps/PointerOps の互換、in2)。PowerPC の usbp_input_key/mouse/release の切り目を採る。
- 文字端末 bridge (sys/kern/input_legacy.c): serial の混入・GUI への注入・park・待ちの期限を共通に。serial と注入は provider の関数ポインタ。
- 段の表は設計の §7、受入は §8。段 0 は T1b (main) が担う。

- [M7[3] の IME 接続と登録 B](../../decisions/INPUT_BIND_M7_3_DESIGN.md)
- [7d の gshell 入力独占と AV の G1](../../decisions/INPUT_7D_EXCL_DESIGN.md)

## 2. 段の状態
| 段 | 状態 |
|---|---|
| 1p・1a・1b・2a〜2c・3a[n]・3c[n]・3d・4c-pre・4c・4d[n]・5a〜5d | main |
| 3b・M1・M2 | 追補 2 の S1p・S1h・S0b・S3 に置き換えて main |
| M0[n] | main |
| keymap2 | [INPUT_KEYMAP_DESIGN](../../decisions/INPUT_KEYMAP_DESIGN.md) §7。H0〜S3d・S1h・S1ht・S2h、W[1]〜W[4]・S3x は main。PowerPC の H-usbp〜S3b と 5e 相当は下記。 |
| M5・M6・M7[1]〜[3]・S4・S4i | main。S4・S4i は [INPUT_S4_DESIGN](../../decisions/INPUT_S4_DESIGN.md) |
| U2-x0/p0・U2 第1/2段 | 初回の編集文脈は main `31f738b43`、組込の開始・終了は `6b66581cd`、Action と通常入力の順序は `cb856015a`・`ccfce09a1`。PC-98 実機での S4 取消は未確認。 |
| 7b・A0y・7c | main。7c は公開の `in2_acquire` を閉じた形。 |
| 7d | A〜D は main `61b062037`。独占の公開は PC-98 が `55baac15a`、PowerPC が `fa8808a9f`。 |
| 6a・6b | 6a 相当の InputOps/PointerOps 登録は main。6a 名義の SHA は未確認。6b の USB repeat と rshell・OSRI の待ちは main `277996cd2`・`c813ecffb`。G4 実測は未確認。 |
| 7a | 前景所有に相当する F1 は main `f0021ee31`。 |
| A0z・G | A0z の KAPI v92 は main `749bd60c8`。G の初段で評価済みの Key を WM に配送 (`b4fb124d8`)。旧 U1〜U3g は INPUT_KEYMAP_DESIGN §7 で組み替えた G の受入条件で追う。G/R の最終受入は未確認。 |
| PowerPC H-usbp〜S3b・5e 相当 | USB usage から共通の鍵盤入力・ポインタへの経路は main (`d84eb462a`・`d5d94a630`・`fa8808a9f`)。LAN 入力の優先を維持。旧段ごとの完了記録と G4 実機受入は未確認。 |
| A | IME の取得と機種別 keymap 登録は main `3b09723ee`・`83f6e0d94`。 |
| E・L | E-x1〜3 のコマンド中断は main `3c5e5b066`・`23902a16f`。L の PC-98 CUI UART は F9(d) に従い、IRQ4 の受信時に前景・世代・表で ETX を一度評価する。FEP 取消を優先し、中断は EOI 後の非 V86・CPL3 復帰点で消費する。E-p (PowerMac の Ctrl+C・Cmd+. の世代付きの中断) と L の PC-98 UART・両機種の GUI の注入は int-hal-r2 で着地 (LAN と PowerMac の ESCC は別)。 |

## 3. 残り (試験でない物、2026-12-23 に持越し台帳から)

| ID | 残り | いつ・条件 |
|---|---|---|
| INPUT-KM-DEAD | accent/dead key の保留状態と合成の実装・試験。既定の PC-98 の表に accent は無く、延期中は dead/accent を登録・交換で拒否する (PM 決定) | [INPUT_KEYMAP_DESIGN](../../decisions/INPUT_KEYMAP_DESIGN.md) H0b の W/S3 で所有者・世代・flush と試験を確定し、拒否を解く前に確かめる。JIS の 2 本の間は作らず、登録での拒否を仕様として確定する (PM 決定 2026-12-24、[GUI_SCROLL_DESIGN](../../decisions/gui/GUI_SCROLL_DESIGN.md) §2-1、段 D1) |
| GUI-TERM-CTRL | GUI の端末 (t5a_display の inject.rs の from_key) は制御キーのうち RETURN・BS・TAB だけを子へ注ぐ。Ctrl+C は窓までは KEY で届く (pc98emu req103) が、端末で走る子を止められなかった | 端末の入力の段。§2 の L の「GUI の注入」が入った後の動きを見てから直し、端末で走る子が Ctrl+C で止まる事を確かめる。設計は [GUI_SCROLL_DESIGN](../../decisions/gui/GUI_SCROLL_DESIGN.md) §2-2 (段 T1。端末の sh ごと止まる形でよい、ユーザー 2026-12-24) |
