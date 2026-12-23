# GeForce の接続とモードの列挙

ソース: `sys/dev/video/geforce/gf_v2_enum.c`、`sys/dev/video/geforce/display/modes.c`

[表示データ](gf_display_data.md) の gf4_data_ops 版 3 は gf4_edid_range を末尾に持つ。接続ごとにヘッダと検査和を確かめた EDID の先頭ブロックを渡し、既存の範囲記述子の読取りを使う。記述子なしでも出所は EDID、未記載の値は 0。読取り失敗では同じ経路の直近の値をブロック数とともに保持し、経路が変われば破棄する。

モードに対応する物理接続のうち対象 head を使える経路のビットを conn_mask にまとめる。接続数は DCB の経路数に合わせ、表現できる先頭 16 本を上限とする。テレビ以外の既定の VGA 640×480 は EDID の範囲から外れても残し、3 深度を表の容量による追出しから守る。PLL と VRAM の条件は維持する。起動時に推奨行へ切り替えない。
