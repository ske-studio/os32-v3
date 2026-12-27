# Rage 128 の参照ソース (無改変)

[RAGE128_HW.md](../RAGE128_HW.md) が指す手本の写し。**読むためだけの物で、OS32 のビルドにも配布物にも入らない。** 手を入れない。取った日 2026-12-27。

| ファイル | 元 | 何の手本か | SHA-256 |
|---|---|---|---|
| r128_crtc.c | A の src/ | PLL・CRTC・表示の FIFO | `72218b58502302cce1a5197980b90109d3cc336b11a630cf25809adb8605d3ce` |
| r128_driver.c | A の src/ | Mac での PLL の読み、控えと復元 | `af2183dc7209f5b31cd3c629bd9d13155776eaba410d0cd59faf032bc7a4f069` |
| r128_output.c | A の src/ | DAC・DDC | `6ce908827bdf873bc1db7a25601808bc1c5ec7910447c8de5d3d0c9a932ded96` |
| r128_accel.c | A の src/ | 描画部の待ち・掃き・リセット・初期化 | `6db371f86819f5d7bd9e8baa572ad2e1db5aa2c87d5f0288737245b7f0a2633e` |
| r128_reg.h | A の src/ | レジスタの定義 | `8b41a1a62a1ff5b88bdddfa4e57092d8f0e48a69e8a92b3e79511dceea11f3b6` |
| r128.h | A の src/ | メモリの表の欄 | `942862cf0217afaa348a2531f797b10b4e90f9b1bf5d022b6028b97dc6f704c1` |
| COPYING | A | A の許諾の全文 | `69f7c71859dc8f51aabdbe7a9ee915a480933eb81658f8af2bf4c918e65afe8b` |
| r128fb.c | B の sys/dev/pci/ | 塗り・写し・カーソル (PowerMac で動く) | `8d7cd8fc398a5d76b0fb4755aaa54334a2114ff350ecb58c7f09d857c07ba888` |

- A: [xf86-video-r128](https://gitlab.freedesktop.org/xorg/driver/xf86-video-r128) の commit 524f48c4f7c8。MIT/X11。
- B: [NetBSD](https://github.com/NetBSD/src) の r128fb.c 1.51 (commit a6460a59a9ea)。BSD 2 条項。

許諾文は各ファイルの頭書きにある。CCE の microcode、頭書きの無いファイル、広告条項つきのファイル、GPL の物は置かない。

## CCE の microcode (R4b)

この資料のディレクトリには置かず、`sys/dev/video/rage128/r128_microcode.h` に
FreeBSD stable/12 の `sys/dev/drm/r128_cce.c` (最終変更 bc16536d36e2) から
ATI 由来の 256 組を順序・値ともそのまま収録した。元の形のソースは無い。
MIT 許諾文は同ヘッダと `LICENSES/powermac-bsd.txt` に収録した。
参照ファイルの SHA-256 は `d2335e18bdd52c0a5e1fbafcba4339ad6449bf9f066001ec2ebc946a54e8db93`。
