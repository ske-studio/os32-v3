# Rage 128 Pro を表示の HAL につなぐ時に足りない物

> 出所: 調べ (Opus)、別の Opus の反証と直し、PM のまとめ (2026-12-27)。コードは main 81fcbc513 を読んだ。
>
> 状態: **現行 (2026-12-27)** — 調べだけ。設計と実装の様子は [RAGE128_DRV_DESIGN.md](RAGE128_DRV_DESIGN.md)。カードの手順は [RAGE128_HW.md](RAGE128_HW.md)、今の仮の画面は [PPC_FB_SCALE_DESIGN.md](PPC_FB_SCALE_DESIGN.md)。

ユーザー (2026-12-27)「本来の解像度はおいおい対応します。まず、rage128の、機能をHALに接続するにあたり、HAL側に足りない機能がないかを確認して資料をまず集めてください。独立してドキュメント化してね」

略号: V2 = sys/hal/gfx/v2、GF = sys/dev/video/geforce、PM = sys/platform/powermac、DP = PM/display_provider.c。

## 1. 結論

- 解像度・深さ・色・2D の加速・ページの切り替え・カーソル・省電力・2 画面は、今の HAL の口の表 (`GfxBackendV2`、29 個) で書ける。
- **3D・動画の重ね合わせ・MPEG-2 は、HAL の口が足りない。** 2026-12-27 の時点で 3D は番号の予約だけで後端に渡す口が無く、深度の面の形も無い (今は 32〜42 の単独指定は INVAL、束は [GFX3D_DESIGN](../gui/GFX3D_DESIGN.md) §4.1)。重ね合わせは毎回 CPU で写し、YUV のまま装置に渡す道が無い。MPEG-2 も後端に渡す口が無い。どれも GeForce の側でも足りない物なので、両機種の分を 1 つの設計で決める (U161)。
- 足りないのは PowerMac の側の土台。解像度を変えるのに要るのは §4 の A の 5 つ。
- 命令の輪 (CCE)・GART・カードの割り込み・重ね合わせ・拡大縮小・3D も、最初から作る (U161)。実機では 1 つずつ順に確かめる。
- 一番の危険は、PowerMac の Rage 128 で自前の解像度の設定が動いた例が見つからない事 (RAGE128_HW §1)。

## 2. この機械 (PowerMac3,3) の値

OF の採取 (2026-11-29) から。レジスタの中身と VRAM の量はまだ読んでいない。

| 物 | 値 |
|---|---|
| カード | PCI 1002:5046 rev 0、AGP、FCode 1.75 |
| 画面のメモリの窓 (BAR 0x10) | 0x94000000、64 MB |
| レジスタの窓 (BAR 0x18) | 0x90000000、16 KB |
| 拡張 ROM | 0x90020000、128 KB。I/O の BAR (0x14) は割り当て無し |
| OF の画面 | 1920x1200、8 bit、1 行 2048 byte、番地 0x96008000 (窓の先頭 + 0x2008000) |
| 周波数 | 基準 29.50 MHz、MCLK 140.0 MHz、SCLK 118.0 MHz |
| 割り込みの線 | 0x30 (AGP の interrupt-map の slot 0x10) |
| モニター | EIZO EV2455、アナログ。55〜76 Hz、31〜81 kHz、170 MHz まで。1920x1200@59.95 (154.0 MHz) が標準 |

## 3. 機能と HAL の突き合わせ

◎ 今のまま使える / ○ 形を変える / × 無い / − 要らない

| 機能 | 判定 | 根拠と、要る物 |
|---|---|---|
| レジスタの読み書き (並びの入れ替え) | ◎ | CPU の層の `mmio_rd32_le`・`mmio_wr32_le` (sys/arch/ppc/arch_endian_dma.h)。x86 にも同じ名前がある。USB と音が使用中 |
| カードの識別・BAR | ○ | OF の写しにある (PM/pci_capture.h)。引く関数が 1234:1111 専用 (PM/dac_window.c) なので一般の形にする |
| VRAM とレジスタを写す番地 | × | §5 |
| VRAM の切り分け | ◎ | heap_range で共通の heap が切る (V2/backend_reg.c)。1 行は 256 byte の倍数で全部の深さを満たす |
| 画素の並び | ◎ | 面はリトルエンディアンのバイト列 (V2/format.c)。カードの入れ替えの設定は 0 に固定 (RAGE128_HW §3) |
| 画素を 2・4 byte で直に書く所 | ○ | sys/hal/gfx/sync/sync_write.c だけが入れ替えの層を通らない。使う時に、今ある層を通す (2 byte 用と、待ちの無い書き方が層に無い)。面から写すだけなら触らない |
| 解像度の一覧と設定、深さ 8・15・16・32 | ◎ | enum_mode・mode_set。DRAW の面を RAM に置いて写せば、加速が無くても動く (V2/draw_bind.c)。利用者に見せるのは 8・16・32 |
| 24 bit の詰めた形 | − | 作らない決定 (GFX_MODESET_DESIGN §7) |
| 色表・gamma・省電力 | ◎ | palette・gamma・dpms。色表と gamma は同じ RAM なので後端で両立させる |
| 接続と EDID | ○ | 口は足りる。EDID の読み方が GF/edid.c の中にある。使う段で共通へ出す |
| ハードウェアのカーソル | ◎ | 2 色 + 透明 + 反転。2 色でない絵は CPU の重ねに任せる手本が Trident にある。画像を u32 で読む所はリトルエンディアンとして読む |
| 塗り・写し・文字の展開・切り抜き | ◎ | check で受けて emit で積む。受けない形は共通の CPU の描画へ落ちる |
| 完了待ち・キャッシュの掃き | ◎ | fence_wait・readback の中で済む |
| ページの切り替え・垂直の帰線 | ◎ | flip・flip_done・vblank_wait。読み取りの待ちでよい |
| オーバーレイ (YUV) | ○ | 層の口はある。申告が YUY2 の近傍だけで、check が常に「CPU の変換が要る」を返す (V2/overlay.c)。YUV のまま渡す道を足す |
| CCE・GART | ○ | GART は 16 MB 未満の頁だけを使い (V2/gart.c)、キャッシュの扱いも無い |
| カードの割り込み | ○ | OF から線を引く所が OHCI だけ (PM/pci_capture.inc) |
| OF の画面からの引き取り、戻し | × | §6 |
| 文字の画面・起動の絵 | ◎ | 今の後端で描く。例外の行だけは OF の画面へ直に書く (PM/console_text.c の fault_line) |
| 2 画面 | ◎ | 口は head ごとにある。5046 の 2 つ目の CRTC は資料では無い扱いで、メーカーの資料では未確認。実機で読んで決める |
| 3D | × | 2026-12-27 の時点: 番号 32〜42 の予約だけ (V2/extended.c)。後端に渡す口と深度の面の形を足す (今は 32〜42 の単独指定は INVAL、束は [GFX3D_DESIGN](../gui/GFX3D_DESIGN.md) §4.1) |
| MPEG-2 の手伝い | × | 番号だけで、後端に渡す口が無い。5046 で使えるかは調べ中 |

## 4. 足りない物 (優先順)

**A. 解像度を変えるのに必ず要る**

| # | 物 | 所 |
|---|---|---|
| A1 | 共通の表に Rage 128 を加え、組み込みの指定と受け皿を分ける | [表示の供給 §8](../gui/DISPLAY_PROVIDER_DESIGN.md#8-残す違いと理由やらない事)、DP、console_text.c の `of_fb_leave_palette` と `text_index` |
| A2 | VRAM とレジスタの窓の番地 | PM/platform_ppc_memmap.h に 1 か所ずつ (§5) |
| A3 | カードの ID と BAR を引く関数の一般化 | PM/dac_window.c |
| A4 | OF の画面との入れ替え | §6 |
| A5 | 表示の部品を root の mount 後に読み込む | `gfx_boot_reserve` の前に共通の `display_provider_load_modules` を呼ぶ |

**B. 速くする時・VRAM の面をアプリに直に見せる時に要る**

- まとめ書きの頁の属性 (sys/arch/ppc/video_wc.c は殻だけ)。
- 「物理の番地 = 仮想の番地」と仮定する所: V2/lock.c (頁の属性) と V2/v1_bridge.c。後端が kva の口で面の番地を返し、lock は `s->kva` の頁を読めば済む。
- CCE・GART・割り込みを使う時は、輪の置き場、GART の頁の上限とキャッシュの掃き、割り込みの線。

**C. 両機種の HAL に足す物** (GeForce の側でも足りない): 3D、YUV のままの重ね合わせ、MPEG-2。

**D. 使う段で**: EDID の読み方の共通化、カードの情報の PCI の欄 (V2/enum.c)。

**先に片付けると、手を入れる所が減る物** (両機種の共通の仕事)

1. 表示の種別の番号は `sys/kern/mm/pgalloc.h` の `LEDGER_SF_*` に集約済み。
2. 表示部品の読み込み (A5) は `gfx_module_load` に集約済み。Rage 128 もこれを使う。
3. 供給の表から引く部分の共通化 (A1)。PC-98 の gfx_selector.c と DP。

## 5. 番地

- カードの番地 (0x94000000・0x90000000) は、アプリの私有の帯 (0x80000000〜0xFE000000) の中にある。アプリの表はこの帯を空にする (sys/kern/mm/paging_addrspace.inc) ので、GeForce のように物理と同じ番地へ写すと、アプリの syscall の中で触った時に落ちる。
- 別の番地へは `paging_map_phys` で写せる (音のレジスタが例、PM/snd_boot.c)。
  - レジスタ 16 KB: 0xFE000000 の装置の窓の空き (0xFE3CB000〜0xFE3CFFFF)。
  - VRAM 32 MB: 0x80000000 より下で RAM より上。例は 0x7E000000。RAM が 2 GB の時だけ当たる。
- 起動の時に写した OF の画面の窓は 3 MB までなので、1920x1200 の 16・32 bit は入らない。

## 6. OF の画面との入れ替え

**Rage 128 の部品が読めた時は of_fb を登録せず、読めない時だけ of_fb を使う** 形が一番単純で、成り立つ。同じ画面のメモリを 2 つの後端が予約して衝突する事 (sys/kern/mm/pgalloc_resource.inc) も無い。

- 順: root の mount → 部品の読み込みと写像 → `gfx_boot_reserve` (PM/console_text.c) → 文字の画面 → 起動の絵。アプリはまだ無い。
- `DISPLAY_FALLBACK_BACKEND` がリンクの時の定数 (sys/include/display_provider.h) で、gfx_core.c と 3 つの .inc の 9 か所が使う。最初の値だけ残し、ほかは供給に聞く関数 1 つに寄せる。
- 例外の行は、今の表示の番地・1 行の長さ・深さに合わせる。
- 失敗した時に OF の画面へ戻すには、始める前に RAGE128_HW §18 の値を控える。

## 7. 進める順の案

1. §4 の「先に片付ける」3 つ。
2. 値を読むだけの段: RAGE128_HW §19 のレジスタを G4 で読み、式の答え合わせをする。
3. 部品の骨: 1920x1200 の 8 bit のまま引き取り、色表だけを持つ。
4. 解像度と深さ。
5. 命令の輪と割り込み、塗り・写し・拡大縮小・カーソル。
6. 動画の重ね合わせ、3D。HAL の口が決まった後。

## 8. 確かめていない事

- レジスタの値の全部、VRAM の量、窓の後ろ半分の意味、モニターとの DDC の線、OF に EDID の性質があるか。
- 窓の番地が、ほかの初期化と当たらないか。AGP の DMA で CPU のキャッシュが見られるか。
- 組んでも動かしてもいない。
