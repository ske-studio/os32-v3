# sys/dev/video/geforce/geforce_platform.c — 設計
> 状態: **現行 (2026-10-30)** — 出所: GF_DRIVER_DESIGN (2026-10-29 確定、D0 で移した)
ソース: `sys/dev/video/geforce/geforce_platform.c`

BAR 全 decode 範囲を台帳予約し、BAR0 の必要頁と BAR1 の表示面を supervisor+PCD で写像し、BAR2 の窓と BAR1 の残りも順に写してから閉じる (ページ表を先に作る)。番地は PC-98 が恒等、PowerMac が固定の窓の仮想番地。予約凍結後に拡張せず、実使用前は ID/base/属性の一致を読取りで確認する。

wc_start/wc_stop/report は kernel の gf_wc を登録する。GUI の停止・装置の切替では共通 stop が wc_stop で lease を返す。同じ出力を使う全画面の子では保持する。WC は x86 の条件が揃った時だけで、PowerPC は使わない。BAR1 全域の実効型が WC でも台帳の UC 予約と表示 75 頁の写像は維持する。
