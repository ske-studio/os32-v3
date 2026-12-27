# ATI Rage 128 Pro (1002:5046) の機能ごとの手順と出典

> 出所: 資料集めと抜き出し (Opus)、別の Opus の照合と直し、PM のまとめ (2026-12-27)。
>
> 状態: **現行 (2026-12-27)** — 調べだけ。ドライバの設計は [RAGE128_DRV_DESIGN.md](RAGE128_DRV_DESIGN.md)。HAL との突き合わせは [RAGE128_HAL.md](RAGE128_HAL.md)。

コードは写していない。集めた資料と許諾は §21。
**メーカーの資料は 1 つも読んでいない** (正規の公開が無い)。以下はすべて公開の実装から読み取った事で、実機では何も確かめていない。

出典の略号 (版と URL は §21。X と N の主なファイルは [rage128/](rage128/README.md) に写しがある):
- X = `xf86-video-r128/src/`、XO = `xf86-video-r128-6.8.4/src/`
- N = `netbsd/sys/dev/pci/r128fb.c`、NM = `netbsd/sys/arch/macppc/macppc/machdep.c`
- F = `freebsd-drm/stable/12/`、H = `haiku の src/add-ons/accelerants/ati/`、M = `mesa/src/mesa/drivers/dri/r128/`
- レジスタの名前の後の数字は MMIO の位置 (16 進)。PLL の物は PLL の番号。
## 1. 実装の見込みを左右する事
1. **NetBSD は時刻と PLL を設定しない。** OF の幅・高さ・深さを引き取る (N:222-246)。CRTC_OFFSET = 0、CRTC_PITCH = 幅 ÷ 8、深さは自分で書く (N:711・777-780)。OF の linebytes (2048) は使わない。
2. **X.Org も PowerPC では、既定で OS の framebuffer に任せる** (X r128_driver.c:1209-1215)。自前のモード設定のコードはあるが、PowerMac で動いた記録は見つからない。
3. **X.Org の今の版は、BIOS の無い 5046 を内蔵 LCD (LVDS) と VGA の組と見なす** (X r128_output.c:477-486)。続けて無い BIOS の表を読む (488 行から)。接続の判定は写さず、VGA (CRT) に固定する。
4. **PLL の情報は OF の性質と、OF が設定した後のレジスタから取れる** (§5)。BIOS の表は要らない。
5. **DDC の線の組が実装で食い違う** (§9)。先に OF の `EDID` の性質を見る。
6. **OF の設定の控えを先に取る。** 1920x1200x8 が出ている今の値が、この板で唯一の確かな正解になる (§18)。
## 2. 識別と資源
| 事 | 手順の要点 | 出典 |
|---|---|---|
| 識別 | 1002:5046 = PF、AGP 4x、TMDS 付きの Pro | X r128_driver.c:862・963、`netbsd/sys/dev/pci/pcidevs`:1763 |
| 割り当て | BAR0 (0x10) = VRAM、BAR1 (0x14) = I/O (X r128_reg.h:718・746・933。この機械の OF は割り当てていないが、使わないので影響は無い)、BAR2 (0x18) = MMIO | N:250-260、X r128_driver.c:764・783 |
| MMIO の大きさ | 0x4000 | X r128.h:113 |
| VRAM の量 | CONFIG_MEMSIZE (00f8) を読む。単位はバイト | X r128_driver.c:904、N:262-266、H rage128_init.cpp:121 |
| メモリの種類 | MEM_CNTL (0140) の下位 2 bit。0 = SDR 1:1、1 = SDR 2:1、2 = DDR | X r128_driver.c:906-933 |
| BAR0 と VRAM の差 | X は基点を 64 MB の境界に丸める。VRAM の外は触らない | X r128_driver.c:764 |

- 窓は 64 MB だが、VRAM の量は CONFIG_MEMSIZE で決める。前半の先頭が VRAM の 0 番地なのは確か (N:264-271・782)。後ろ半分は、同じ VRAM の 2 つ目の窓と読むのが自然 (**推測**)。その通りなら OF の画面は VRAM の 0x8000 にあり、CRTC_OFFSET = 0x8000、CRTC_PITCH = 256 のはず。CONFIG_APER_0_BASE (0100)・APER_1_BASE (0104)・APER_SIZE (0108) を読めば決まる (X r128_reg.h:299-301)。自前のドライバは前半だけを使う。
- SDR 1:1 の時、X と Haiku は 5046 を「64 bit 幅」の表に落とす。Pro の 32 MB の板の幅は未確認 (§6)。
## 3. ビッグエンディアン
| 事 | 手順の要点 | 出典 |
|---|---|---|
| MMIO | 常にリトルエンディアン。PowerPC は lwbrx/stwbrx で触る | N の bus_space_read_4 / write_4 の使い方、X r128_reg.h:52-57 |
| VRAM の窓 | CONFIG_CNTL (00e0) の下位 2 bit。0 = 入れ替え無し、1 = 16 bit 単位、2 = 32 bit 単位 | X r128_reg.h:303-305、r128_crtc.c:156-164 |
| X の深さとの組 | 8 bpp は 0、15/16 は 1、32 は 2。24 は設定しない。CPU の並びのまま画素を書くためのやり方 | 同上 |
| **OS32 での値** | **全部の深さで 0 に固定する。** OS32 の面はリトルエンディアンのバイト列なので、入れ替え無しで合う。深さごとの切り替えも、カーソルとオーバーレイの打ち消しも要らない。CPU とカードの両方で入れ替えない | OS32 の sys/hal/gfx/v2/format.c |
| 深さを変える時 | X は OR で足すだけで、前の bit を消さない。自前では 2 bit を消してから入れる | X r128_crtc.c:160-161 |
| 画素でない物を置く時 | 窓の入れ替えを切るか、CPU 側で打ち消す | X r128_video.c:864-871・1000-1003、r128_cursor.c:178-187 |
| host data | §11 の文字の展開を見る。2 つの実装で違う | N:727-734、X r128_accel.c:368-381 |
| CCE の輪・GART の表 | 中身はリトルエンディアンで書く | F r128_drv.h:520-527、ati_pcigart.c:215 |
| SURFACE0〜3 | LOWER/UPPER/INFO (0b04〜0b3c) がある。r128 の実装は使っていない | X r128_reg.h の SURFACE の並び |

Radeon の SURFACE_CNTL の名前は r128 の定義に無い。Rage 128 では CONFIG_CNTL が主な口になる。
## 4. レジスタの口
- 直: MMIO の窓に 32 bit。一部は 8 bit でも書く (CLOCK_CNTL_INDEX、PALETTE_INDEX)。リトルエンディアンなので、下位の byte は表の番地そのもの。
- 索引: MM_INDEX (0000) / MM_DATA (0004)。定義だけで、読んだ実装は使っていない (X r128_reg.h)。
- PLL の口: CLOCK_CNTL_INDEX (0008) の下位 byte に番号を書き、CLOCK_CNTL_DATA (000c) を 32 bit で読み書きする。書く時は番号に bit 7 (PLL_WR_EN) を足す (X r128_driver.c:344-351、r128_reg.h の OUTPLL)。
- 番号の幅: X は 6 bit (0x3f)、FreeBSD は 5 bit (0x1f、F r128_cce.c:91、r128_drv.h:401-406)。2 つ目の PLL は 0x20 以上なので X の幅が要る。Pro の 1 つ目だけならどちらでも同じ。
- 0008 の bit 8-9 は、使う分周の組の選択 (PLL_DIV_SEL)。byte で書けば壊れない。
## 5. PLL (PPLL) と画素の周波数
**元の値の取り方 (Mac)**: X の PowerPC の道は、基準を 29.50 MHz と決め打ちし、残りをレジスタから逆算する (X r128_driver.c:582-608)。

| 値 | Mac での取り方 | 出典 |
|---|---|---|
| 基準の周波数 | OF の `ATY,RefCLK` (kHz)。NetBSD は節に無ければ親を見る。この実機は 29500 | NM:412-419 |
| 基準の分周 (rd) | PPLL_REF_DIV (PLL 3) の下位 10 bit を読む。OF が設定済み | X r128_driver.c:600-601 |
| VCO の範囲 | 125〜250 MHz と決め打ち | X r128_driver.c:595-596 |
| XCLK | X_MPLL_REF_FB_DIV (PLL 0a) の bit 8-15 = Nx、bit 0-7 = M。XCLK_CNTL (PLL 0d) の下位 3 bit で {-,1,2,4,8,3,6,12} を選ぶ。XCLK = 2 × Nx × 基準 ÷ (M × 分周) | X r128_driver.c:598-607 |

- BIOS も無い時の X の仮の値は rd = 65、XCLK = 103 MHz (同 618-622)。
- `ATY,MCLK` は 140.0 MHz、`ATY,SCLK` は 118.0 MHz と読める。上の XCLK がどちらと合うかを実機で見る。DDA の計算に効く。
**計算** (X r128_crtc.c:349-402、H rage128_mode.cpp:190-246):
1. 後段の分周を 1,2,4,8,3,6,12 の順に試し、画素の周波数 × 分周が VCO の範囲に入る最初の物を採る。符号は 0,1,2,3,4,6,7 (5 は予約)。
2. fb = rd × VCO ÷ 基準 (四捨五入)。11 bit まで。
3. PPLL_DIV_3 = fb | 符号 << 16。

rd = 65、29.50 MHz の時の計算の例 (この調べで計算。rd は実機の値で直す):

| モード | 画素 MHz | 分周 | fb | PPLL_DIV_3 |
|---|---|---|---|---|
| 640x480@60 | 25.175 | 8 | 444 | 0x000301bc (実際 25.19) |
| 800x600@60 | 40.00 | 4 | 353 | 0x00020161 |
| 1024x768@60 | 65.00 | 2 | 286 | 0x0001011e |
| 1280x1024@60 | 108.00 | 2 | 476 | 0x000101dc |
| 1920x1200 (154 MHz) | 154.00 | 1 | 339 | 0x00000153 |

**書く順** (X r128_crtc.c:496-568):
1. VCLK_ECP_CNTL (PLL 8) の下位 2 bit を 0 (CPUCLK) にする。
2. PPLL_CNTL (PLL 2) の RESET (bit 0)・ATOMIC_UPDATE_EN (16)・VGA_ATOMIC_UPDATE_EN (17) を立てる。
3. CLOCK_CNTL_INDEX の DIV_SEL を 3 にする。
4. PPLL_REF_DIV、PPLL_DIV_3 (PLL 7) の fb、同じ所の後段の分周を書く。
5. PPLL_REF_DIV の bit 15 が 0 になるのを待ち、bit 15 に 1 を書いて更新を頼み、また 0 を待つ。
6. HTOTAL_CNTL (PLL 9) に 0 を書く。
7. PPLL_CNTL の RESET・SLEEP (bit 1)・2 つの ATOMIC を落とす。
8. 5 ms 待つ。VCLK_ECP_CNTL の下位 2 bit を 3 (PPLLCLK) に戻す。
**食い違い**:
- 更新の待ち: Haiku は REF_DIV・DIV_3・HTOTAL の 1 つごとに待ちと更新を行う (H rage128_mode.cpp:326-337)。X は途中の待ちを外し、まとめて行う (X r128_crtc.c:517-530)。
- 順: Haiku は DIV_SEL を 1 番目に、X は RESET の後に書く。
- DIV_0: 今の X は PPLL_DIV_0 (PLL 4) も書く (X r128_crtc.c:532-539)。古い版と Haiku は書かない。
- bit 15 の待ちは、どちらも上限が無い。自前では上限を付ける。
## 6. 表示の FIFO (DDA)
- DDA_CONFIG = 細かい転送の間隔 | 精度 << 16 | Rloop << 20、DDA_ON_OFF = Ron << 16 | Roff (X r128_crtc.c:643-717)。
- 入力は XCLK・実際の画素の周波数・画素の byte 数・メモリの種類の表。FIFO は幅 128 bit、深さ 32。
- メモリの表は X r128_driver.c:176-184 (出典は SDK-G04000 の 3-21 ページと書いてある)。
- 式 (X r128_crtc.c:666-698): XPT = XCLK × 128 ÷ (画素の周波数 × bpp)。精度 = XPT の bit 数 + 1。細かい間隔 = XPT の式の値 << (11 − 精度)。Roff = 細かい間隔 × 28。Ron = (4×MB + 3×max(Trcd−2, 0) + 2×Trp + Twr + CL + Tr2w + XPT) << (11 − 精度)。
- 成り立つ条件は Ron + Rloop < Roff。満たさないモードは断る。
- この調べの計算では、XCLK 103・118・140 MHz、8/16/32 bpp、メモリの表の 4 種の全部で、640x480@60 から 1920x1200@60 (193.25 MHz) まで条件を満たした (216 通り、余裕は最小で Roff の 19%)。計算だけで、実機では未確認。Rloop は表の 8 番目の値 (16 か 17)。
- 128 bit か 64 bit かが分からない間は、OF が 1920x1200x8 で入れた DDA の値を読み、どちらの表に近いかを見る。
## 7. 画面モードの設定の順
**全体の順** (X r128_crtc.c:884-946、r128_output.c:115-152): 画面を消す → 計算 → 共通 → DDA → CRTC → PLL → DAC → 画面を出す → パレット。
Haiku は消す段が無く、DAC_CNTL を PLL より前に書く。CRTC_EXT_CNTL と CONFIG_CNTL は書かず BIOS の値に頼るので、そこは X を手本にする (H rage128_mode.cpp:266-348)。
**共通の段** (X r128_driver.c:2178-2199・2556-2580): FP_GEN_CNTL は今の値に BLANK_DIS を足す (Haiku の形。X は 5046 では元の値を控えずに全体を書く)。OVR_CLR・OVR_WID の 2 本・OV0_SCALE_CNTL・MPP の 2 本・SUBPIC_CNTL・VIPH_CONTROL・I2C_CNTL_1・GEN_INT_CNTL・CAP0/1_TRIG_CNTL を 0 にする。BUS_CNTL は、burst が有効なら bit 24・25 を足す。最後に CONFIG_CNTL。
**CRTC** (X r128_crtc.c:87-148・255-272):

| レジスタ | 値と単位 | 上限 (r128_reg.h の幅から) |
|---|---|---|
| CRTC_GEN_CNTL (0050) | bit 24 EXT_DISP_EN、bit 25 EN、bit 8-10 深さ、bit 0 二重走査、bit 1 飛び越し | — |
| CRTC_EXT_CNTL (0054) | bit 3 VGA_ATI_LINEAR、bit 6 XCRT_CNT_EN、bit 15 CRT_ON。消す bit 8-10 は変えずに書く | — |
| CRTC_H_TOTAL_DISP (0200) | 8 画素単位、各 −1。下位 = 全体、上位 = 表示 | 表示 2048、全体 4096 画素 |
| CRTC_H_SYNC_STRT_WID (0204) | 始まり = 画素の位置 − 8 + 補正。幅は 8 画素単位で 1〜63。bit 23 = 負の極性 | — |
| CRTC_V_TOTAL_DISP (0208) | 行、各 −1 | 2048 行 |
| CRTC_V_SYNC_STRT_WID (020c) | 始まり −1、幅 1〜31、bit 23 = 負の極性 | — |
| CRTC_OFFSET (0224)・OFFSET_CNTL (0228) | **VRAM の先頭からの位置** (byte、8 の倍数、32 MB 未満)。CNTL は 0。**OF の画面の番地と BAR0 の差 (0x2008000) を書かない** — カードの側では 0x02000000 から先は AGP の領域になる。CUR_OFFSET・DST_OFFSET も同じ | X r128_reg.h:1452、F r128_drv.h:376、r128_cce.c:332 |
| CRTC_PITCH (022c) | 1 行の画素数 ÷ 8。X は 1 行を 64 画素の倍数に揃える (X r128_driver.c:1569) | — |

- 深さの値: 8 = 2、15 = 3、16 = 4、24 = 5、32 = 6。
- 水平同期の補正 (CRT): 8 bpp = 0x12、15 と 16 = 9、24 = 6、32 = 5 (X r128_crtc.c:70)。
- 24 bpp の CRTC_OFFSET は 8 と 3 の倍数にする (同 310-312)。加速の pitch も 3 倍する (X r128_accel.c:331)。Haiku は 24 bpp を扱わない。OS32 も 24 を外してよい見込み。
- 640x480@60 の時刻: 25.175 MHz、640/656/752/800、480/490/492/525、両方負 (`netbsd/sys/dev/videomode/modelines`:33-34)。
**640x400 について**: VESA の表の 640x400 は 85 Hz だけで、今のモニター (55〜76 Hz) には使えない。640x480@60 の中央 400 行を使う形なら、時刻に触らずに VRAM の置き方だけでできる。モニターの一覧にある 720x400@70 (28.32 MHz、分周 8、fb 499 = 0x000301f3) も使える。
## 8. DAC とパレット
- DAC_CNTL (0058): MASK_ALL (bit 24-31)、8BIT_EN (bit 8)、VGA_ADR_EN (bit 13)。RANGE_CNTL (bit 0-1) と BLANKING (bit 2) は元の値を残す (X r128_output.c:60-81)。
- 食い違い: Haiku は VGA_ADR_EN を立てない (H rage128_mode.cpp:305)。Mac は VGA の口を使わないので、どちらでも動く見込み (未確認)。
- 書き: bit 5 (PALETTE_ACC_CTL) を 0 にして 1 つ目を選ぶ。PALETTE_INDEX (00b0) の下位 byte に番号、PALETTE_DATA (00b4) に R<<16 | G<<8 | B。続けて書くと番号は自動で進む (X r128_reg.h の OUTPAL、H rage128_mode.cpp:395-398)。
- 読み: PALETTE_INDEX の bit 16-23 に番号を書き、PALETTE_DATA を続けて読む (X r128_driver.c:2413-2425)。
- NetBSD は PALETTE_INDEX を 32 bit で書く (N:690-700)。
- **直接色でも表は要る。** 15/16/32 bpp でも値が表を通る。32 bpp は 0〜255 の直線にする。15 bpp は 8 個ずつ、16 bpp は緑だけ 4 個ずつ同じ値にする (X r128_driver.c:1643-1679)。Haiku は全部の深さで 0〜255 の直線にする (H rage128_mode.cpp:389-398)。
## 9. DPMS・DDC・EDID
**DPMS** (CRTC_EXT_CNTL): bit 8 = 水平同期を止める、9 = 垂直同期を止める、10 = 表示を消す。待機 = 8+10、休止 = 9+10、切 = 全部 (X r128_crtc.c:801-859、XO r128_driver.c:4342-4383)。
- 今の X は、待機・休止・切のどれでも CRTC_EN と CRT_ON (bit 15) も落とす (X r128_crtc.c:843-855、r128_output.c:83-95)。NetBSD・Haiku・古い X は 3 bit だけ。3 bit だけの方が戻す手順が短い。
**DDC の口**: GPIO_MONID (0068)。線は 0〜3 の 4 本。MASK = bit 24+n、EN = 16+n、Y (読み) = 8+n、A (出す値) = n。
手順 (X r128_output.c:330-336・414-441): MASK を立て、A を 0 にする。線を 0 にする時は EN = 1、離す時は EN = 0。読みは Y。後は普通の I2C (番地 0x50) を bit で振る。

| 実装 | データ | クロック | 出典 |
|---|---|---|---|
| 今の X、2 つ目の CRTC が無い部品の VGA (5046 はここ) | 線 1 | 線 2 | X r128_output.c:571-586 |
| 今の X、DVI | 線 0 | 線 3 | 同上 |
| 古い X と XFree86 4.3 (DFP の検知の時) | 線 0 | 線 3 | XO r128_driver.c:1282-1310、`xf86-4_3_0_1/src/r128_driver.c`:1234-1302 |

どちらが Mac の板の配線かは分からない。両方の組を順に試すのが安全。
**OF から取る道**: NetBSD は表示の節の `EDID`、`EDID,A`、`EDID,B` を順に見る (NM:397-409)。BIOS の代わりになる。別の Rage 128 の Mac で `EDID` の性質が出た報告がある (検索結果の要約だけ、linuxppc-dev 2003-02)。この実機の有無は未確認。
**EDID の読み方**: `netbsd/sys/dev/videomode/edid.c`、`haiku の src/add-ons/accelerants/common/decode_edid.c`。
**Apple の sense 線**: DDC が無い時に MONID 0-2 で見る方式が PowerBook G3 の文書にある (検索結果の要約だけ)。EV2455 は DDC を持つので、要らない見込み。
## 10. ハードウェアカーソル
| 事 | 要点 | 出典 |
|---|---|---|
| 形 | 64x64、2 面、1024 byte。1 行 16 byte = AND 面 8 byte + XOR 面 8 byte。各 byte は左が上位 bit | N:1403-1421、H rage128_cursor.cpp:66-91 |
| 意味 | AND/XOR: 0/0 = CLR0、0/1 = CLR1、1/0 = 透明、1/1 = 反転 | H rage128_cursor.cpp:77-82 |
| 置き場 | VRAM の中、16 byte の境界 (X)。N は最後の 1 頁、H は最後を 4 KB に丸める | X r128_cursor.c:227、N:264、H rage128_init.cpp:123 |
| 色 | CUR_CLR0 (026c)・CLR1 (0270) に RGB 各 8 bit | N:1385-1388 |
| 位置 | HORZ_VERT_OFF (0268) → POSN (0264) → OFFSET (0260) の順。前の 2 つは bit 31 (LOCK) 付き。最後の OFFSET で外れる | X r128_cursor.c:148-151、N:1465-1469 |
| 有効 | CRTC_GEN_CNTL の bit 16。bit 17-19 (形式) は 0 | N:777・1434-1439 |

- 画面の左と上にはみ出す時の補正が 3 通り。N は −x、X は −x + 1、H は −x を偶数に丸める (N:1454-1463、X:138-141、H:40-48)。上は OFFSET を 1 行 16 byte ずつ進める。
- 形を書く時、X は先にカーソルを消す (X r128_cursor.c:170-193)。
- 8 bpp では窓の入れ替えが無いので byte の順のまま書ける。16/32 bpp では打ち消しが要る (§3)。
- 二重走査の時、X は y を 2 倍、飛び越しでは半分にする (同 143-146)。
## 11. 2D の加速
**初期化** (X r128_accel.c:305-397、N:702-783): SCALE_3D_CNTL (1a00) = 0 → 描画部のリセット (§16) → DEFAULT_OFFSET (16e0)・DEFAULT_PITCH (16e4、画素 ÷ 8) → AUX_SC_CNTL (1660) = 0 → DEFAULT_SC_BOTTOM_RIGHT と SC_BOTTOM_RIGHT を最大 (各 0x1fff)、SC_TOP_LEFT = 0 → DP_WRITE_MASK (16cc) = 全部 1 → DP_DATATYPE (16c4) → idle を待つ。
NetBSD は SRC/DST の OFFSET と PITCH も書き、描画部のリセットはしない。
**待ち**:
- FIFO は 64 段。GUI_STAT (1740) の下位 12 bit が空きの数。書く本数だけ空くのを待つ (X r128_accel.c:147-177)。NetBSD は要る数より 1 つ多く空くのを待つ (N:154-163)。
- idle: 空き 64 を待ち、GUI_STAT の bit 31 が 0 になるのを待ち、その後にキャッシュを掃く (X r128_accel.c:182-217)。
- 掃き: PC_NGUI_CTLSTAT (0184) に 0xff を足し、bit 31 が 0 になるのを待つ (同 106-116)。**CPU が VRAM を直に触る前に必ず要る。**
- X は時間切れで描画部をリセットする。NetBSD の待ちには上限が無い。

DP_GUI_MASTER_CNTL (146c) の共通の部分 = 深さ << 8 | bit 28 (色の比べ無し) | bit 29 (補助の切り抜き無し)。

| 操作 | 要点 | 出典 |
|---|---|---|
| 塗り | 共通 + ブラシ単色 (13<<4) + 元は色 (3<<12) + ROP P (f0)。DP_BRUSH_FRGD_CLR = 色、DP_CNTL (16c0) = 3 (右・下)、DST_Y_X (1438)、DST_WIDTH_HEIGHT | N:803-824、XO r128_accel.c:330-354 |
| 写し | 共通 + 元は VRAM (2<<24) + ROP S (cc)。重なる時は DP_CNTL の向きを逆にし、始点を右端・下端 (−1) にする。SRC_Y_X (1434)、DST_Y_X、DST_HEIGHT_WIDTH | N:836-872、XO:571-619 |
| 線 | DP_CNTL_XDIR_YDIR_YMAJOR (16d0) で向き、DST_Y_X、DST_BRES_ERR・INC・DEC、最後に DST_BRES_LNTH で始まる | XO:357-406 |
| 点線 | ブラシ 32x1 の 1 色。長さ 32 までの 2 の累乗 | XO:446-504 |
| 模様の塗り | ブラシ 8x8 の 1 色。BRUSH_DATA0・1 | XO:633-668 |
| 文字の展開 | 共通 + 切り抜き (bit 3) + 元は 1 bit の前景・背景 (0<<12)、透明は 1<<12 + 元は host data (3<<24)。DP_SRC_FRGD_CLR・BKGD_CLR。幅は 32 に切り上げ、余りは切り抜きで捨てる | XO:762-881、N:962-1056 |
| 画像の書き込み | 元は色 + host data。X の計測では、8 bpp の 100x100 以上は CPU の直書きの半分ほどの速さ | XO:883-1011 |
| 切り抜き | SC_TOP_LEFT (16ec)・SC_BOTTOM_RIGHT (16f0)。右下は含む | XO:837-838 |

- 座標の詰め方: Y_X の口は y<<16 \| x、X_Y の口は x<<16 \| y、WIDTH_HEIGHT (1598) は w<<16 \| h、HEIGHT_WIDTH (143c) は h<<16 \| w。色は BRUSH_FRGD (147c)・SRC_FRGD (15d8)・SRC_BKGD (15dc)。X と NetBSD で使う口が違うので、混ぜると縦横が入れ替わる (X r128_reg.h:458・552-580、N:820-823、XO:351-352・617-619)。
- 写しの食い違い: Haiku は逆向きの始点を「幅」だけ進める (H rage128_draw.cpp:236-254)。Haiku の幅は 1 少ない数なので、X・NetBSD の「幅 − 1」と同じ意味。
- host data の終わり: X は最後の語を HOST_DATA_LAST (17e0) に書く (XO:861-866)。NetBSD は HOST_DATA0 (17c0) だけを使う。X の形が安全。
- X は「直に流すと何かを上書きする」と注記し、1 行ずつの間接に限っている (XO:812-823)。FIFO の待ちを 8 語ごとに入れる。
- host data の byte の順: X は DP_DATATYPE の bit 29 を立て、入れ替え無しで書く。NetBSD は bit 29 に触らず、同じく入れ替え無し (stream) で書く。NetBSD は OF の残した値で動く事になる。自前では値を決めて書き、非対称な文字の形で確かめる。
- 塗りと写しは PowerMac で動いている実装 (NetBSD) があるので、危険が最も小さい。
## 12. CCE と DMA
- 命令の輪を使う道。レジスタに直に書く道 (PM4 の方式 0) だけでも §11 は全部できるが、OS32 では最初からこの道で作る (U161)。
- 起動 (F r128_cce.c:182-249・314-350): idle → microcode 256 組を PM4_MICROCODE_ADDR/DATAH/DATAL へ → PM4_BUFFER_OFFSET (0700) = 輪の位置 | 0x02000000 → 読み書きの位置を 0 → 水位 → BUS_CNTL (0030) の bit 6 (bus master 禁止) を落とす → PM4_BUFFER_CNTL (0704) に方式と大きさ → PM4_MICRO_CNTL (07fc) の bit 30。
- 止め: PM4_MICRO_CNTL = 0 → PM4_BUFFER_CNTL = 方式 0 (同 266-273)。
- 癖: 輪の頭の 32 語を、輪の終わりの後ろにも写す (F r128_drv.h:484-500)。
- PCI GART: 表は 32 KB、1 語 = 4 KB の頁の物理番地、リトルエンディアン。PCI_GART_PAGE (017c) に表の番地 (F ati_pcigart.c:147-227、r128_cce.c:561-576)。1 を書くと切れて AGP になる (X r128_dri.c:378-385)。
- AGP: AGP_BASE (0170)・AGP_CNTL (0174) (X r128_dri.c:357-376)。Mac 側の AGP の橋の設定は別に要る。
- microcode は MIT の表示があるが元の形のソースが無い。使わないので取り込まない。
## 13. VBLANK・走査位置・ページフリップ
- 割り込み: GEN_INT_CNTL (0040) の bit 0 で許し、GEN_INT_STATUS (0044) の bit 0 で見て、同じ bit に 1 を書いて消す。始めと終わりは全部の割り込みを 0 にする (F r128_irq.c:51-119)。
- 垂直同期を待つ: GEN_INT_STATUS の bit 2 に 1 を書いて消し、bit 2 が立つまで見る。割り込みは要らない (X r128_driver.c:366-376)。
- 走査位置: CRTC_VLINE_CRNT_VLINE (0210) の bit 16-26 が今の行。CRTC_STATUS (005c) に VBLANK の記録 (bit 1)。定義だけで、読む手順の手本は無い (X r128_reg.h)。
- 食い違い: DRM は止める処理を空にしている (F r128_irq.c:82-94)。Haiku は VBI の操作を知らないとして空のまま (haiku の driver.cpp:215-241)。
- フリップ: CRTC_OFFSET に次の面の位置を書く。CRTC_OFFSET_CNTL の bit 16 (FLIP_CNTL) を立てると同期して替わる。DRM は CCE の WAIT_UNTIL (1720) の bit 0 で、前の切り替えの終わりを待つ (F r128_state.c:530-570・1271-1305)。CPU だけで「替わったか」を見る手本は無い。
- 書き込みの番地は 8 の倍数。32 MB なら 1920x1200x8 の面が 10 枚以上入る。
## 14. オーバーレイ (YUV)
- 1 面。YUY2・UYVY と、面の分かれた YV12・I420。元の大きさの上限は 2048x2048 (X r128_video.c:117-118)。
- ECP の分周 (VCLK_ECP_CNTL の bit 8-9): 画素の周波数が 125 MHz 未満は 0、250 未満は 1、以上は 2 (同 69-80)。
- 初期化: OV0_SCALE_CNTL (0420) = 0、フィルター・色・色の鍵 (GRAPHICS_KEY_CLR/MSK、KEY_CNTL) (同 170-178)。
- 更新: OV0_REG_LOAD_CNTL (0410) に 1 → bit 3 を待つ → 増分・位置・pitch・番地 (16 byte の境界) → SCALE_CNTL (YUY2 = 41ff8b03、UYVY = 41ff8c03、YV12 = 41ff8a03) → LOAD_CNTL = 0 (同 645-830)。
- 切り: OV0_SCALE_CNTL = 0。
- ビッグエンディアンでは、データを書く間だけ窓の入れ替えを切る (同 864-871)。8 bpp の画面なら要らない。
- X のこのファイルは頭書きが無い。Haiku の `rage128_overlay.cpp` (MIT) と突き合わせる。
## 15. 2 つ目の CRTC・3D
- **5046 に 2 つ目の CRTC は無い、として扱われる。** X は有りをモバイルの LE・LF・MF・ML だけにする (X r128_driver.c:817-874)。メーカーの資料では確かめていない。
- 3D: 固定機能。texture は 2 枚まで、大きさは 1024x1024 まで、3D・立方体の texture は無し (M r128_context.c:194-204)。三角形は CCE の命令で送る (M r128_ioctl.c、F r128_state.c)。
## 16. リセットと復帰・電源
- 描画部のリセット (X r128_accel.c:119-145、F r128_cce.c:277-312): キャッシュを掃く → CLOCK_CNTL_INDEX と MCLK_CNTL (PLL 0f) を控える → MCLK_CNTL に bit 16・17 を足す → GEN_RESET_CNTL (00f0) の bit 0 を立てて読む → 落として読む → MCLK_CNTL・INDEX・RESET を戻す。FreeBSD は「見本のとおり、変えるな」と注記する。
- リセットの後は §11 の初期化をやり直す。CCE も止まる。
- 全体のリセット・メモリの初期化の手本は無い。**VRAM の時刻や MPLL に触らない。** ここを壊すと、OF の再起動でしか戻せない。
- 電源: NetBSD は休止と復帰に未対応と書く (N:355)。X にも D3 からの戻りの手順は無い。DPMS だけにする。
## 17. BIOS の表の代わり
| PC で BIOS から取る物 | X の場所 | Mac での代わり |
|---|---|---|
| 基準の周波数・分周・VCO・XCLK | X r128_driver.c:624-635 | §5 (OF の性質と PLL の読み) |
| 接続の種類 | X r128_output.c:488-514 | VGA に固定。OF の節の性質で裏付け |
| EDID (VBE) | XO r128_driver.c:1260-1266 | OF の `EDID`、または §9 の DDC |
| 画面の幅・高さ・linebytes・番地 | (VBE) | OF の性質 (NM:371-396) |
| パネルの時刻 | X r128_driver.c:456 から | 要らない (パネルが無い) |
| メモリの初期化 | BIOS の起動 | OF の FCode が済ませている |
## 18. 引き取り・控え・復元
**控える物** (X r128_driver.c:2277-2496):
- MMIO: OVR 3 本、OV0_SCALE_CNTL、MPP 2 本、SUBPIC、VIPH、I2C_CNTL_1、GEN_INT_CNTL、CAP 2 本、BUS_CNTL、CONFIG_CNTL、CRTC_GEN/EXT、DAC_CNTL、CRTC の時刻 4 本、OFFSET・OFFSET_CNTL・PITCH、DDA 2 本、DP_DATATYPE、GEN_RESET_CNTL、CLOCK_CNTL_INDEX、AMCGPIO_EN_REG・MASK。加えて FP_GEN_CNTL・GPIO_MONID・MEM_CNTL (X は後の 2 つを控えない)。
- PLL: PPLL_CNTL、REF_DIV、DIV_0〜3、VCLK_ECP_CNTL、HTOTAL_CNTL、XCLK_CNTL、X_MPLL_REF_FB_DIV、MCLK_CNTL。
- パレット 256 個。
- X は DIV_0 と DIV_3 だけを戻す。OF が DIV_SEL の 1・2 を使っていれば足りないので、4 組とも控える。
**戻す順** (X r128_driver.c:2499-2553): 消す → AMCGPIO・CLOCK_CNTL_INDEX・GEN_RESET・DP_DATATYPE → 共通 → DDA → CRTC → PLL → DAC → 垂直同期を待つ → 出す。パレットは別に書き直す。
- 注意: X は PLL を書く所で DIV_SEL を 3 に固定する。OF の選択が 3 でなければ、最後に控えた CLOCK_CNTL_INDEX を戻す。
- VGA のレジスタは PowerPC では触らない (XO r128_driver.c:1981-1986)。
- 描画部は OF が使った後の状態が分からない。NetBSD は掃きから始める (N:708)。X はリセットから始める。
## 19. この実機で最初に読む値 (読むだけ)
1. CONFIG_MEMSIZE、MEM_CNTL、CONFIG_CNTL、CONFIG_APER_0/1_BASE・SIZE。
2. CLOCK_CNTL_INDEX の bit 8-9 (OF の使う分周の組)、PPLL_REF_DIV、DIV_0〜3。1920x1200 の時刻から画素の周波数を逆算し、29.50 MHz を確かめる。
3. X_MPLL_REF_FB_DIV・XCLK_CNTL から XCLK。118 か 140 MHz に合うか。
4. CRTC の時刻 4 本、CRTC_GEN/EXT_CNTL、DAC_CNTL、DDA の 2 本。§6・§7 の式の答え合わせに使う。
5. DP_DATATYPE の bit 29。
6. OF の表示の節とその親の性質の一覧 (`EDID` で始まる物、`ATY,` で始まる物、display-type の類)。

PLL の番号を選ぶには 0008 へ書く必要がある。bit 7 を立てなければ、PLL の中身は変わらない。
## 20. 確かめられていない事
- メーカーの資料との一致。上の全部。
- 5046 の自前のモード設定が PowerMac で動いた実例。
- DDC の線の組、OF の `EDID` の有無、Mac の板での MONID の使われ方。
- VRAM の幅 (128 / 64 bit)、量が 32 MB か、BAR0 の後ろ半分の意味。
- DAC の上限の周波数 (X は VCO の 250 MHz だけで縛る)。
- CRTC_OFFSET の書き込みが、FLIP_CNTL 無しの時にいつ効くか。
- PCI の割り込みの線が Mac で届くか。
- 他の実装 (Linux の aty128fb) は GPL のため読んでいない。そこにだけある PowerMac の癖の情報は、この資料に入っていない。

## 21. 集めた資料と許諾

写しを [rage128/](rage128/README.md) に置いたのは、頭書きに許諾文があり、最初の実装に要る 7 本と COPYING だけ。ほかは下の URL から同じ版を取れる (取った日 2026-12-27)。

| 略号 | 物 | 版 | URL | 許諾 |
|---|---|---|---|---|
| X | xf86-video-r128 | 524f48c4f7c8 | https://gitlab.freedesktop.org/xorg/driver/xf86-video-r128 | MIT/X11 (r128_video.c・r128_dga.c は頭書き無し) |
| XO | 同、6.8.4 (XAA の 2D 加速が残る版) | a42310730100 | 同上 | 同上 |
| — | 同、XFree86 4.3 の版 | c56aaef79028 | 同上 | MIT/X11 |
| N・NM | NetBSD の r128fb と PowerMac の OF | r128fb.c 1.51 (a6460a59a9ea) | https://github.com/NetBSD/src | r128fb.c は BSD 2 条項。NM ほか一部は広告条項つき |
| F | FreeBSD の drm r128 | stable/12 (bc16536d36e2) | https://github.com/freebsd/freebsd-src | MIT |
| — | OpenBSD の drm r128 (消える直前) | b284d24b99be の親 | https://github.com/openbsd/src | MIT |
| H | Haiku の ati | dfc12687cc0c | https://github.com/haiku/haiku | MIT (頭書きは名だけ、許諾文は License.md) |
| M | Mesa 7.11.2 の r128 | ea72e3cda842 | https://gitlab.freedesktop.org/mesa/mesa | MIT |

取らなかった物: ATI のレジスタの資料 (メーカーが公開した物は見つからない。第三者の写しだけが在るので取らない)、VESA の規格 (入手に申込みが要る。時刻の表と EDID の読み方は N・H で足りる)、Linux の aty128fb ほか GPL の物 ([HW3]・[L1])。
