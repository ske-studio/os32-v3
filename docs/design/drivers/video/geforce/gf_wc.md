# sys/dev/video/geforce/gf_wc.c — 設計
> 状態: **現行 (2026-11-01)** — GF_ACCEL_DESIGN §3–4 の S10
ソース: `sys/dev/video/geforce/gf_wc.c`

描画開始時に video_start と GeForce V2 の開始処理を経て、初回転送の前に wc_start を呼ぶ。1 は WC、0 は UC で続行し、負値なら開始に失敗する。全域の WC は x86 で条件が揃った時だけで、PowerPC (`arch_video_wc_eligible` が 0) は使わない。GUI の停止・装置の切替では共通 stop が wc_stop で lease を返す。同じ出力を使う全画面の子では保持する。

kernel は lease を 1 個持つ。active の間は復元未確認の負値を含めて前回結果を返す。解放後の再開始では適用条件を再評価する。固定予約と表示の写像は停止中も残る。

32 bit の prefetchable な BAR1 全域について、長さに対する整列、台帳の decode と所有者、永久 UC 予約の被覆、RAM・他資源との非交差を確認する。表示の 75 頁と BAR0 は恒等写像で supervisor/RW、PCD=1・PWT=0・PAT=0 を求める。輪と一時窓、GFX2 の利用者の窓も同じキャッシュ属性で作るため、別名を探す頁表走査は行わない。

BAR0 の実効 UC の確認は読み取りだけの CPUID/MSR 検査で行う。ID bit/Intel/MSR/MTRR と拡張 leaf の範囲を確認した上で、BAR0 に重なる WC 組と WC default を保守的に拒否する。PAT2=UC- の確認とBAR1 全域の MTRR 選択・変更・復元は既存 x86 部品が行う。根拠は [Intel SDM Vol.3A 253668-060US](https://www.intel.com/content/dam/www/public/us/en/documents/manuals/64-ia-32-architectures-software-developer-vol-3a-part-1-manual.pdf) §11.11–11.12、表11-6。CPU 命令のみなので [HW3] の既存装置実装参照は不要。

report は計測終了後の文字列 record を serial_puts_polled へ渡す口。計測本体・sample 配列は後段。ホスト T1 は real C の結線と状態不変を検査し、実機 WC/PCI 排出の成立は PM の受入で確認する。
