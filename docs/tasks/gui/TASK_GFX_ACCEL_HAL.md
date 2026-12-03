# HAL に織り込む描画の高速化 (DIRECT/SHADOW)

> 状態: **実装中 (2026-12-04)** — [高速化設計](../../decisions/gui/GFX_ACCEL_HAL_DESIGN.md)。[表示分離](../../decisions/gui/GFX_HAL_SEPARATION_DESIGN.md) D/E1〜E3 は main。Cirrus の往復は受入済み (req181)。S1 が残る。

## 0. ユーザー決定 (2026-11-08、原文)
- 「すべて要ります。重要度別に分けて機能実装。あ、でもHALに織り込んだほうが良いのかも？」
- 「HALが実装された場合はネイティブやPEGCなど機能的にバッファリングした方が良いものが利用する方にします。つまり、十分に描画が早い場合はHALからのグラフィックへの書き込みのみに出来るようにする方を正にします。」
- 「cirrusは物理デバイスがないのでそのままでいいです。」
- 「GeforceはHALからVRAM」— GeForce の既定は DIRECT。計測は効果の記録で、切り替えの条件にしない。
- 将来の 3D・浮動小数点の口への申し送り: 「HALではCPUチェックを行いMMX Pentium以上から受け付けるのが現状良いと思います。それ以下は大きめのテーブルを用意して計算させるほうが実用的に思います。」

## 1. 要約
- 方式: 描画の速い backend (GeForce) は DIRECT — libos32gfx・libos32gui・WM が HAL の口 (KAPI の submit) から VRAM へ直接。Trident・PEGC・PC-98・Cirrus は SHADOW (RAM の CLIENT + present) のまま。
- 重要度の順: P0 (典型操作の計測) → D1 (GPU の fill と put) → D2 (窓の移動・スクロールを VRAM の中の複写) → D3 (SHADOW の変わった所だけ) → D4 (文字の mono) → D5 (M2MF)。
- 今回足す口は INDEX8 専用。16/32bpp の形式付きの口は別の版 (他社カードの調べ `~/os32-tmp/run/gpu-survey/SURVEY.md` §6 の 17 件と合わせる)。
- 段の表・並列の順・試験と変異は確定設計の §7・§8。

## 1-1. SHADOW の backend の実測 (全画面 640x480x8 の present、実機 Ra266、2026-11-08)
| backend | 方式 | 1 枚 | 欠け |
|---|---|---|---|
| PEGC | rep movsd (既定) / dword / word / byte | 14.09ms / 14.09ms / 23.65ms / 46.93ms | すべて 0 |
| PEGC | dword + 間隔 0〜600ns (`pegc gap sweep`) | 14.1ms (0ns)〜141ms | すべて 0 (間隔は要らない) |
| Trident | dword + 間隔 80ns (既定) / 70ns / 0ns | 21.5ms / 19.8ms / 12.9ms | 0 / 0 / 59 万バイト |
| GeForce | dword + WC (p95) | 7.37ms | 0 |
PEGC は資料どおり 16 ビットのバスで、dword と rep movsd が同じ時間。読み出しは全画面 89.0ms (dword・rep movsd)、176.9ms (word)、352.7ms (byte) で書き込みの約 6.3 倍 — PEGC は「書くだけの DIRECT」を足す方向 (確定設計の追記 2)。HW-BASIC の pegc_burst は F00000h が RAM (043Bh=0xDF) のため unavailable。証拠 `~/os32-tmp/evidence/2026-11-08/pegc-bench/`、`tri-gap/`。

## 2. 段の状態
| 段 | 状態 |
|---|---|
| H1 (宣言、KAPI 83) | 実装済み (Opus レビュー取り込み可) |
| P0a・P0b・P0c (計測) | 実装済み (P0a は Opus の直し 1 済、P0b 取り込み可) — 追記 1 で欠けを決めた |
| A0 (宣言の段、追記 3)・H2・H3・H4・L0・L1・G1・G2 | 実装済み (第 2 波、Opus レビュー取り込み可)。L1b でレビューの F1・F2・F3・F5・F6 を直した |
| L1c・L2〜L7・U1・W4 (第 3 波) | 実装済み (Opus レビュー・直し済み)。L1c で確定設計に追記 4 |
| H5・H6・W1・W2・W3 (第 4 波) | 実装済み (Opus レビュー・直し済み)。W3 で GUI proto 2 |
| U2・U3+U4 | 実装済み (Opus レビュー・直し済み)。共有ライブラリの番号表に 122・123 |
| G3・G3b | **実機受入完了 (2026-11-09、main 13a4ffd、Ra266 の GeForce)** — GeForce の既定は DIRECT。初回 (6b7e301) は gfx_draw_font に DIRECT の振り分けが無く文字が出ず低いメモリを壊した → 直し (振り分けと直書きの守り) の後、文字・窓の移動・スクロール・CUI と GUI の行き来・全画面・leftover 0 を確認。証拠はノートの `~/os32-tmp/evidence/2026-11-09/gfdirect2/` |
| H2a | 不要で閉じた (2026-11-10、H2 が読みに既存の `ring3_user_range_ok` を使って着地、`sys/hal/gfx/gfx_hw_submit.c`) |
| 表示分離 | D/E1〜E3 は main。Cirrus の CUI↔GUI は受入済み (req181)。S1 を今の main に合わせる。 |
| S1 | planar 転送の診断 A1/A2 は main `7aef96e69`・`9678b9a95`。送信の修正 `ff3e05d91` (wt/gfx-g4m、sol のレビュー 5 回目で取り込み可) は main 外。段 A の採取 (pc98emu req135、11-30) は 6 組とも済み — 復元だけの byte 下限の比は move 0.222・scroll 0.301・menu 0.527・desktop 0・char 0.020・list 0.058 で、どれも合格の値 1.5 以下 (設計 §5 の諮りは不要)。今の T/P は 1.55〜2.10。B1/B1b/B2/C は未着手。変更時は gfx_vram.c の PPC ビルドを維持する。damage.rs は `userland/gshell/src/damage.rs`。 |
| G4m | 不透明 MONO の製品経路は main `4a4a1fde3`。実機受入は未確認。 |
| G5m | CPU と M2MF の計測基盤は main `b7329984b`・`95e899454`。Ra266 の PUT/GET 別の測定と製品経路の切替は未確認。 |
