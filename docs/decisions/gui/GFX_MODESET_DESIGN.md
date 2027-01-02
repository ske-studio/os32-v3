# gfx-modes 詳細設計 r2 — 色の深さ・解像度・同期周波数を HAL の口につなぐ

> 出所: PM の作業置き場 `~/os32-tmp/run/gfx-modes-1222/DESIGN.final.md` (2026-12-22 確定)
> 状態: **現行 (2026-12-23)** — 利用者が画面の大きさ・色の深さ・周波数を選ぶ口の設計 (確定)。段の状態は V3_PLAN の該当の行が持つ
> 読み替え: 本文の KAPI の「v107」(段 M3) は v108 (v107 は日本語入力の ime_user_add が取った)


## r1→r2 の変更 (A・B・C = Opus、S = sol の表の上からの番号、(a)〜(h) = PM の決め)

- A1・A2・S3・(a): 既定の 640×480@60 の 3 行は範囲 (EDID・申告) で絞らず、枠を先に残し、追い出さない。戻りの仕組みは足さない。
- A3・S1: 範囲は state->edid (最後の接続の 1 つ) を使わず、接続ごとに block 0 から出す。
- A4・(c): 実機 Ra266 は EDID が読めない (-405) 前提。今の配線で進む道 (申告) を主に、EDID の道は host で確かめる。
- B1・S2: ModeInfo の pad を接続の mask (conn_mask) にし、命令は今の接続の行だけを出す。HAL も合わない id を断る。
- B2・S14: 鍵 MON_H・MON_V・MON_CLK を lib/bootjson の固定表に登録し、値を検査する。
- B3・S8: 選べる物 = 列挙に出た行。EDID が言った行は範囲の記述子が無くても選べる。断る文言は 1 つ。
- B4・(f): 申告の表から reduced blanking を除く。同点は pixclk の大きい方。
- B5・S11: 98 標準は native の道で、400 行は 24.83・31.47 kHz の両方が有るので 0 (`-`) のまま。PEGC・Cirrus・of_fb も数で持たないので 0 のまま (r1 の「表から埋める」を取り下げ)。
- B6: 申告を使わない装置は `this device has fixed modes` (両機種同じ文言)。
- B7・S16・(d): 描画機能の段 D1 (32 bit の単色 8×8 模様の ROP)・D2 (実線) を足す。手本 xf86-video-nv。色つき模様の 32 bit は手本に無いので作らない。
- B8・S15・(e): 保存 (GFXMODE・`gfxmode set`・`Keep?`) を GUI の設計 (PM の言う M6) へ移す。命令は list・monitor・test だけ。
- C1・S7・S6・(b): **KAPI v107**。ConnectorInfo の範囲の欄と ModeInfo の conn_mask を 1 つの版で。hwdev_layout・hwdev_contract・gfx2_abi の更新を段 M3 に入れる。
- C2: 層 4 の実機受入 GF-L4-Ra266-* は合格済み (TASK_GF_FEATURES.md) と書く。C3: 98 標準は `4bit` と出す (鍵の形の指摘は保存の移動で対象外)。
- S4・S19: M1 の test は深さだけを選ぶ。今の mode と大きさ・clock・htotal・vtotal・極性が同じ行だけ。大きさと Hz の選択は M4。
- S5・(f): 申告に最大の pixel clock (MON_CLK) を入れる。無い時は「水平の上限 × その行の htotal」が上限で、「上限なし」にしない。
- S9・(h): mode_source[96]・ModeInfo.source の定数・SRC_TV・gfx2_draw_mode_info の公開を削る。出所は接続の range_src で見せる。選ぶ関数は命令の中。
- S10: interlace・doublescan の行は `i`・`d` を付けて出し、test では選ばない。refresh_mhz は今の式 (走査 1 回の周波数) のまま。
- S12: test は present が終わってから 10 秒を数え、seen・cancelled・timeout と close の結果を 1 行で出す。
- S13: mode_set の後の確保の失敗でも必ず close し、コンソールへ戻った事を出す。host で確かめる。
- S17: gfxmodes.bin を PC-98 と PowerMac の両方に組み込み (build/ppc-user.mk の形)、所有の登録、同じ手順の受入。
- S18: 「EDID 無しは 1 timing × 最大 3 深さ」「24 bit 詰めは手本に実装が無い」と言い直す。
- (g): 見せ方は 8・16・32、24 の別名なし。範囲が無ければ 640×480@60 だけ。Trident の 31 kHz より上は申告の範囲に入る行だけ、15 bit は無し。
- 段の順の組み替え (設計者): 「口の欄 (M3)」を「申告 (M4)」の前に置く。理由は §5 の先頭。

## 0. 前提と結論

- 基点 main ef65fa61d (KAPI v106)。読み取りだけ。ビルド・検査・実機は未実施。前景 1 本・協調切替、整数演算、装置の故障・攻撃への備えは書かない。
- 依頼 (ユーザー 2026-12-22): GeForce の 16 bit (24・32 bit も) を HAL につなぐ。解像度と同期周波数も HAL 化する。口の設計から。
- 略: H = sdk/include/os32/os32_gfx2.h、V2 = sys/hal/gfx/v2、GF = sys/dev/video/geforce、TRI = sys/dev/video/trident、LIB = userland/lib/gfx/v2、N = ~/os32-tmp/refs/geforce6200/nouveau (MIT)、X = ~/os32-tmp/refs/geforce6200/xf86-video-nv (git 8234bcee、2026-05-02、MIT、COPYING)。
- 口 (gfx2_mode_count・get・set、H:178-180) は既に有り、GeForce の 8・16・32 bit の列挙と mode_set は通る。無いのは利用者の入口、今の接続で絞る欄、モニタの範囲を聞く欄と申告、GeForce 以外の周波数の欄、v1 の共通の口の直接色。
- 24 bit 色 = 32 bit 収納 (XRGB8888)。利用者には 8・16・32 と見せる。
- 段は 6 つ: M1〜M4 と描画機能 D1・D2。GUI と保存は別の設計 (未決 U1)。

## 1. 今どこまで有るか

| 装置 | チップと手本 | 後端が持つ | HAL の口に出る | 利用者が選べる |
|---|---|---|---|---|
| GeForce 6200・深さ | N は XRGB8888・RGB565・XRGB1555 と 8 bit を走査 (N dispnv04/crtc.c:1266-1270・578)。24 bit 詰めは手本に実装が無い | INDEX8・RGB565・XRGB8888 (GF/display/modes.c) | fmt 1〜3 で列挙 (GF/gf_v2_enum.c) | 診断 gfxdiag・gfx2draw と LIB の gfx2_draw_mode(id) だけ。**命令が無い** |
| GeForce・解像度と周波数 | EDID の DTD・標準・established、DMT の表 (GF/edid.c)、GTF・CVT | EDID の範囲・PLL・VRAM で絞り最大 96 行 (GF/display/api.h)。**EDID 無しは 640×480@60 の 1 timing × 最大 3 深さ** (modes.c) | timing の欄が全部埋まる (gf_v2_enum.c)。head に届く全部の接続の行が混ざる (:108-114) | 無い |
| GeForce・起動時 | — | 640×480×8@60 固定 (GF/display/service.c)。v1 の present は 640×480 INDEX8 だけ (GF/backend_geforce.c) | — | `gfxmode geforce` (装置だけ) |
| Trident TGUI9682 | 8・15・16・24 詰め・32 bit | 640×{480,400,350} × 8・16・32 bit の最大 9 行。申告があれば 800×600・1024×768・1280×1024 の 6 行も (TRI/mode_640.c、TRI/backend_trident.c) | shim が id・w・h・fmt だけ。**timing は 0** (V2/enum.c) | kdebug の `tri mode`、LIB |
| Cirrus・PEGC・of_fb | — | 各 1 行 (cirrus/backend_cirrus.c、pc98/video/backend_pegc.c、of_fb/backend_of_fb.c) | 1 行、timing 0 | 無い |
| 98 標準 | 640×400・200、16 色 | 2 行 (backend_pc98.c) | native の道 (pc98/video/planar_mode.c)、timing 0 | gfx2_display_enter の 1・2 |

- 実機 Ra266: GeForce の出力は PC-98 本体のアナログ入力を経てモニタへ出る配線で、DDC は -405 (TASK_GF_FEATURES.md)。直結は 2026-11-08〜09 だけ (RA266.md)。つまり今は 640×480@60 の 3 行だけが出る。層 4 (表示) の実機受入 GF-L4-Ra266-* は合格済み (同 :59)。
- host: gfx2_gf_modes・gfx2_gf_display が 565・8888 の走査の面・mode_set・転送・読み戻しを確かめている (tests/support/fixtures/gfx2/gfx2_gf_display.c)。
- v1 の共通の口の直接色 (ユーザー 2026-12-20) は ~/os32-tmp/run/gfx-direct/DESIGN.final.md の段 1a に設計済みで main に未着 (sys/include/gfx_format.h の gfx_format_desc は PLANAR4・PACKED8 だけ、gfx_core.c)。

## 2. 色の深さ

| 見せ方 | fmt | 収納 | GeForce の走査 | GeForce の描画機能 (今) | 今回足す |
|---|---|---|---|---|---|
| 8 bit | INDEX8 = 1 | 1 B | 可 | 塗り・写し・単色の展開・転送・ROP 16・模様つき ROP。拡縮は不可 (GF/accel_scale.c) | 線 (D2) |
| 16 bit | RGB565 = 2 | 2 B | 可 (N crtc.c:592-593) | 上の全部と拡縮 | 線 (D2) |
| 32 bit | XRGB8888 = 3 | 4 B | 可 (N crtc.c:578) | 塗り・写し・単色・転送・ROP 16・拡縮。模様つき ROP は UNSUPPORTED (GF/accel_rop3.c) | 単色 8×8 模様の ROP (D1)、線 (D2) |

- 24 bit 詰め (3 B/画素) と 15 bit は作らない (§7)。
- チップで動くかソフトかは既存の gfx2_check_actual の答えで出る。色の渡し方は gfx-direct §4 のまま (ARGB はそのまま詰める、INDEX は既定の 256 色で引く、直接色で色の表の設定は NOSYS)。

## 3. 口

### 3-1 既存で足りる物・足す物

| 要る事 | 既存の口 | 判定 |
|---|---|---|
| 一覧・選ぶ・周波数だけ変える | gfx2_mode_count・get・set、LIB の gfx2_draw_mode (候補の面を作って渡す、LIB/context.c) | 足りる |
| 今の mode | gfx2_head_info の mode_id・w・h・connector_mask | 足りる |
| 元に戻す | gfx2_draw_close → コンソール (V2/modeset.c、GF/gf_v2_display.c) | 足りる |
| 今の接続の行だけを見る | 無い (混ざる) | **足す ①** |
| モニタの範囲を聞く | 無い | **足す ②** |
| 範囲の申告 | 無い | **足す ③** |
| shim の装置の周波数 | 欄は有るが 0 | **足す ④** (Trident) |

### 3-2 足す物

①② H の 2 つの構造体。大きさと欄の位置は変えない (ModeInfo 40 B、ConnectorInfo 64 B)。**KAPI v107**、関数は足さない。
```c
/* GFX2_ModeInfo: unsigned short pad → */
unsigned short conn_mask;              /* この行を出せる接続 (接続の番号の bit、16 本まで)。0 = 装置が言わない */
/* GFX2_ConnectorInfo: unsigned long reserved[4] → */
unsigned short h_min_khz, h_max_khz, v_min_hz, v_max_hz;
unsigned long pixclk_max_khz;          /* 0 = この接続に範囲が無い */
unsigned char range_src, range_pad[3];
#define GFX2_RANGE_NONE 0      /* 分からない: 640x480@60 だけ */
#define GFX2_RANGE_EDID 1      /* モニタが言った (範囲の記述子が無ければ 4 つの値は 0) */
#define GFX2_RANGE_DECLARED 2  /* 利用者が申告した */
#define GFX2_RANGE_DEVICE 3    /* 装置の固定の表 */
```
- GeForce の conn_mask: mode_connector[i] と同じ接続で head_mask に head が入る route の番号の bit (gf_v2_enum.c の絞りと同じ条件)。shim は 1。
- 共通の gfx2_mode_set (V2/modeset.c の gfx2_mode_find の後) に 1 行: `mode.conn_mask && !(mode.conn_mask & conn_mask)` なら INVAL。GeForce の中は既に断っている (GF/display/modeset.c) ので答えは変わらず、全装置で同じ約束になる。
- GeForce の範囲: gf_v2_enum_conn が読む block 0 (gf_v2_enum.c) から、`gf4_edid_range(const u8 block[128], struct gfx_monitor_range *out)` (新設、GF/edid.c の static range() :388 を包む。gf4_data_ops の末尾に 1 口、GF4_DATA_VERSION 2→3) で出し、接続ごとの覚え detected[] (gf_v2_enum.c) に置く。gf4_state は変えない。
- 生成済みの配置契約: tools/hwdev_layout.json (GFX2_ConnectorInfo :127、GFX2_ModeInfo :166、struct GfxMode :1337、struct gf4_data_ops :1782) → sys/dev/hwdev/generated/hwdev_contract.h の再生成、tests/support/fixtures/gfx2/gfx2_abi.c の欄の位置の追記、sdk/kapi.json の version 107、KAPI_SPEC の版の表、`make clean` → `make all` を両機種 (スキル os32-kapi-add)。欄の位置と大きさは変わらないので `KAPI-Break:` 行は要らない見込み。比較の道具 (tests/tools/kapi_sync.py) が要ると出したら PM に戻す。

③ 共通 HAL に「モニタの申告」(新設: sys/include/gfx_monitor.h、sys/hal/gfx/monitor.c)。
```c
struct gfx_monitor_range { u16 h_min_khz, h_max_khz, v_min_hz, v_max_hz; u32 pixclk_max_khz; };
void gfx_monitor_declare(const struct gfx_monitor_range *r);  /* 起動時に 1 回 */
const struct gfx_monitor_range *gfx_monitor_declared(void);   /* 申告が無ければ NULL */
```
- 鍵は system.cfg の MON_H (`"30-81"`、kHz)・MON_V (`"56-76"`、Hz)・MON_CLK (`"110"`、MHz、省ける)。lib/bootjson.c の bootjson_kind (:5-18) に種類を 2 つ足し (範囲・MHz)、valid (:20-44) で「数字-数字、下 ≤ 上、H は 15〜200、V は 40〜200、CLK は 10〜400」を検査する。範囲を読む `bootjson_range(const char *s, unsigned *lo, unsigned *hi)` (新設) をカーネルと命令で共用する。空の文字列 = 申告なし (`gfxmode monitor none`)。
- 読むのは起動時、GFX= を読む所 (sys/platform/pc98/gfx_selector.c、sysconfig_get_str)。PowerMac も同じ共通の関数を呼ぶ (使う装置が無いので値を持つだけ)。MON_H と MON_V の片方だけは申告なしと同じ。
- GeForce (GF/display/modes.c の gf4_detect :367-):
  - 対象は EDID が読めなかったアナログ (GF4_ANALOG) の接続だけ。EDID が読めた接続は EDID だけ。TV・TMDS は今のまま。
  - EDID も申告も無いアナログが表示中なら、初期の画面を出した後に block 0 を 1 回だけ読み直し (`gf4_retry_edid`)、EDID が明示した行だけを表の末尾に足す。範囲からは足さない。今ある行と番号は変わらず、推奨の印は端子の先頭の行に残る。
  - `gf4_range_modes(const struct gfx_monitor_range *, struct gf4_edid_state *)` (新設、edid.c、gf4_data_ops に 1 口): DMT の表 (edid.c) のうち、reduced blanking でない・interlace と doublescan でない・水平と垂直が範囲の中・clock が上限以下の行を、表の順 (小さい方から) に最大 GF4_RANGE_ROWS = 28 行 (新設の定数) 足し、e の範囲に申告を入れる。後は今の timing_fits・PLL・VRAM の絞りを通る。
  - clock の上限: MON_CLK が有ればそれ。無ければ「水平の上限 × その行の htotal」(水平の検査と同じ式)。口の pixclk_max_khz には、MON_CLK か、無い時は採った行の最大の clock を入れる。
  - 申告の渡し方は既存の文脈の受け渡し (GF/geforce_module.c) に 1 欄足し、層の検査 (include_layers・link_layers) を通す。
- **既定の 640×480@60 を守る** (EDID の道も同じ):
  - 既定の行 (modes.c) は範囲の比べを通さない。構造の検査・PLL・VRAM だけを通す (範囲なしの状態を渡す。modes.c 末尾の gf4_surface_check と同じ形)。
  - 既定をまだ入れていない接続では、ほかの行を GF4_MODES − GF4_DEPTHS (= 93) までしか入れない。既定の 3 行は required (pinned) で入れる。EDID に同じ timing が有って重複になる時は、その既存の行を pinned にする。
  - 行の順は変えない (接続の先頭の行 = 推奨、gf_v2_enum.c の決めを保つ)。

④ GfxMode (sys/include/gfx_mode.h) に `u32 pixclk_khz; u16 htotal, vtotal;` (新設、0 = 持っていない)。
- gfx2_v1_enum_mode (V2/enum.c) が 0 でない時に pixclk・htotal・vtotal・hsync_khz10・refresh_mhz を埋める。式は GeForce の物 (gf_v2_enum.c) を V2 の `gfx2_mode_fill_timing(GFX2_ModeInfo *)` (新設) に 1 つ置き、GeForce もそれを呼ぶ。refresh_mhz の意味は今のまま = 走査 1 回の周波数 (interlace は field、doublescan の h は倍にした面の高さ、edid.c)。
- 埋めるのは Trident だけ (tri_mode の dot_khz・ht・vt を build_modes で写す)。PEGC は GDC の列で持ち (pc98/pegc.h)、98 標準の 400 行は 24.83・31.47 kHz の両方が有り、Cirrus・of_fb は数を持たないので 0 のまま (`-` と出す)。位置で初期化している既存の表はそのまま組める。

### 3-3 規則 (全機種で同じ)

- **選べる物 = 列挙に出た行のうち今の接続 (head の connector_mask) の行**。カーネルが範囲・PLL・VRAM で絞り終えているので、命令は列挙を信じる。断る文言は `gfxmode: not in the mode list of this device and monitor` の 1 つ。
- **既定の mode**: 装置の今の既定 (GeForce・Trident・Cirrus・PEGC は 640×480×8、98 標準は 640×400×16、PowerMac は of_fb なら OF の画面、Rage 128 なら 800×600×16)。EDID の推奨へ自動で上げない。
- **保存した mode**: PowerMac は次の起動から当てる。of_fb は大きさだけ ([PPC_FB_SCALE_DESIGN](../ppc/PPC_FB_SCALE_DESIGN.md))。Rage 128 は大きさと深さを文字・GUI・アプリに使い、1920×1200・32 bit を保存した時は文字が 8 bit で始まり、GUI と全画面アプリは 32 bit への切り替えを試す ([RAGE128_DRV_DESIGN §8.3](../ppc/RAGE128_DRV_DESIGN.md))。ほかの装置では、GUI と全画面アプリ (`gfx2_draw_enter(0, …)`) が始まる時に当てる。
- **選び方** (命令の中の関数): w・h・fmt が一致、`i`・`d` の行は除く。Hz の指定あり → refresh_mhz を四捨五入した Hz が一致 (59.94 は 60)、複数なら pixclk の大きい方。指定なし → 60 Hz、無ければ 60 に最も近い物 (同じ近さなら低い方)。
- [HW1] mode の切替は後端の mode_set だけ。[C4] 新しい数値と鍵の名は名前つき定数。[C1] H は C89 の形。

## 4. 使い手

### 4-1 `gfxmode` に足す (命令の名は 1 つ)

組み込み (userland/shell/cmd_sys.c) は今の `gfxmode <装置>`・`gfxmode diag` を保ち、list・monitor・test は外のプログラム gfxmodes.bin (userland/system/gfxmodes.c、新設) を起動するだけ。両機種に組み込む (PowerMac は build/ppc-user.mk の gfxdiag と同じ形の規則と収録の一覧、所有の登録)。HDD だけで起動 FD に入れない。

| 命令 | 段 | する事 |
|---|---|---|
| `gfxmode list [bpp]` | M1 (接続の絞りと Hz は M3) | 画面に入る (gfx2_draw_enter) → 全 fmt の行を集める → 出る → 文字で出す。例 ` 12  800x600  16bit  60.3Hz  37.9kHz` (`*` 今、`+` 推奨、`i`・`d`、周波数が 0 の装置は `-`、98 標準は `4bit`) |
| `gfxmode test <bpp>` | M1 | 今の mode と w・h・pixclk・htotal・vtotal・flags (極性) が同じで fmt だけ違う行を選ぶ |
| `gfxmode monitor` | M3・G3 | 表示中（`*`）と接続を検出した端子を各 1 行。種類・名前（あれば）・推奨解像度と Hz（列挙できれば）・範囲・出所。例 `* VGA    range unknown: 640x480@60 only`、`  DVI-I  KH245V  1920x1080  60Hz  30-83kHz  48-76Hz  170MHz  (EDID)`。範囲なしは `EDID (no range given)`、ほかの端子で情報が読めなければ `no EDID`、固定の装置は `this device has fixed modes` |
| `gfxmode monitor <h-h> <v-v> [clk]` / `none` | M4 | MON_H・MON_V・MON_CLK を書く (次回起動から)。どの装置でも書く |
| `gfxmode test <WxH> [bpp] [Hz]` | M4 | §3-3 の選び方 |

test の流れ: 入る → gfx2_draw_mode → 色の帯・階調・四隅の枠・mode の文字 → gfx2_draw_present が済んでから diag_wait_key (userland/lib/rt/diag_wait.h) で 10 秒 → gfx2_draw_close → 1 行 `gfxmode: 640x480 16bit 59.9Hz seen, back to console (close 0)`。Enter = seen、ほかの鍵 = cancelled、鍵なし = timeout。途中のどの失敗 (mode_set の NOSPC、その後の DRAW の確保の失敗 LIB/context.c) でも必ず close し、`gfxmode: <理由> (rc), back to console (close 0)` を出す。映らない時は何も押さなければ 10 秒で戻る。シリアルの rshell からも同じ。

### 4-2 GUI と保存 (今回は作らない)

GUI が 640×480×256 色以外で動くには、起動時の mode の指定 (gshell +40 行)、直接色での 16 色の持ち方 (gx.rs・LIB +100)、GeForce の直接色の親子 (gfx-direct 段 1b、150〜250 行と設計 1 巡)、Settings の画面のページ (+200)、640×480 を直に書くアプリ (userland で 25 ファイル) の決まりが要る。合計 500〜600 行と設計 2 件。保存の鍵 GFXMODE と `gfxmode set` は使い手が GUI なので、そこで一緒に決める (未決 U1)。

### 4-3 親子の引き継ぎ

今の決まりのまま (GUI_HANDOFF_DESIGN.md §1)。命令は終わるとコンソールに戻る。足す物は無い。

## 5. 段 (1 段 = 半日〜1 日)

順は M1 → M2 → M3 → M4。D1・D2 は M1 の後ならいつでも (M3・M4 と並べられる)。PM の基本の順 (申告 → 欄) を入れ替えた理由: 申告の後、実機で新しい信号を出す前に「カーネルが取った範囲」を `gfxmode monitor` で見て確かめたい事と、list を今の接続の行だけにする事が、どちらも v107 の欄に依る。M3 は実機では見える物が変わるだけで信号は変えない。

`gfx2_ge` は U138 で廃止。D1・D2 に着手する時に画素の比べ方を決める。

| 段 | 利用者に見える事 | 触るファイル (行) |
|---|---|---|
| M1 GeForce の 16・32 bit を入口につなぐ | `gfxmode list`、`gfxmode test 16`・`32` (GeForce・Trident で直接色の帯が出て戻る) | gfxmodes.c 新設 230、cmd_sys.c +15、PC-98 と PowerMac の組み立て・収録・所有 +25、fixture 170、docs/07_shell.md +8。**kernel 0 行** |
| M2 v1 の共通の口を直接色に | 直接色の親 (Trident) の下の子が親の mode のまま始まる | gfx-direct/DESIGN.final.md の段 1a をそのまま (確定済み、実装の依頼だけ) |
| M3 口の欄 (KAPI v107、①②④) | list が今の接続の行だけ・Trident に Hz、`gfxmode monitor` (見る) | H +14、sdk/kapi.json、V2/enum.c +25、V2/modeset.c +2、gfx_mode.h +2、GF/gf_v2_enum.c +35、GF/edid.c +15、GF/display/data.h +2、TRI/backend_trident.c +3、hwdev_layout.json と生成物、gfx2_abi.c +12、gfxmodes.c +60、fixture +90、KAPI_SPEC の版の表 |
| M4 範囲の申告 (③) | `gfxmode monitor 30-81 56-76 110` → 再起動 → list に行が増える、`gfxmode test 800x600 16` | gfx_monitor.h 新設 20、monitor.c 新設 50、lib/bootjson.c +35、pc98/gfx_selector.c +10、powermac の同じ所 +6、GF/edid.c +40、data.h +2、modes.c +30、geforce_module.c +6、gf_v2_enum.c +10、hwdev_layout.json (gf4_data_ops)、gfxmodes.c +80、fixture +130 |
| D1 32 bit の単色 8×8 模様の ROP (GeForce) | 32 bit の画面で模様つきの塗りがチップで動く (既定は切、診断で比べる) | GF/accel_rop3.c +15、GF/gf_v2_ops.c・gf_v2_preflight.c +20、切替の診断の命令 +30、userland/diag/pc98/gfx2_ge.c +90、fixture +80 |
| D2 実線 (GeForce、8・16・32 bit) | 線がチップで動く (既定は切、診断で比べる) | GF/accel_line.c 新設 110、accel_objects.c +20、accel.h +6、gf_v2_ops.c・gf_v2_preflight.c +35、gfx2_ge.c +20、fixture +120 |

| 段 | host の試験 (期待の出所) と変異 | NP21/W・QEMU | 実機 Ra266 (今の配線、シリアルの rshell を開いたまま) |
|---|---|---|---|
| M1 | 既に出来ている所は gfx2_gf_modes・gfx2_gf_display を回して確かめるだけ。新しい検査 gfx2_gf_user_mode: gfx2_gf_display の土台に LIB と命令の選ぶ関数を結び、enter → 列挙 → 同じ timing の RGB565 の行 → gfx2_draw_mode → 赤を塗って読み戻し 0xf800、XRGB8888 は下位 24 bit が 0xff0000、close で元の mode。clock だけ違う行・極性だけ違う行を置いて選ばれない事。mode_set の後の確保の失敗で close と元の mode。変異: 565 と 8888 の取り違え、極性の比べを外す、失敗時の close の省略 | Cirrus・PEGC: list 1 行、`test 8` が出て戻る、`test 16` を 1 つの文言で断る。QEMU PowerMac: 同じ文言 | list は 640×480@60 の 3 行 (ほかに TV の行が混ざれば記録)。`test 16`・`test 32` = **今出ている信号と同じ timing**。帯の写真、起動ログの VRAM の量 |
| M2 | gfx-direct §6 | 同 §7 | Trident の直接色の親子 (同設計) |
| M3 | gfx2_abi (欄の位置)、gfx2_gf_connector (2 つの接続に別の範囲の EDID を置き、各自の範囲が出る・記述子なしは EDID で値 0)、gfx2_gf_modes (conn_mask、別の接続の id の mode_set が INVAL)、gfx2_enum_bounds (shim の conn_mask 1、Trident の 400 行 25175 kHz・800×449 → 70086、480 行 → 59940、式から手で)。変異: 範囲を state->edid から取る、conn_mask を常に全 bit、htotal と vtotal の入れ替え | list の `-` と `4bit`、monitor が `this device has fixed modes` | 信号は変えない。monitor が `range unknown`、list が VGA の 3 行だけ、Trident の list に 59.9・70.1 Hz |
| M4 | bootcfg (鍵の登録、"30-81" 可、"81-30"・"30"・"a-b"・範囲の外は不可、空 = 消す)。gf_display_data に gf4_range_modes (30-50 kHz・56-61 Hz・上限なしで残る行、MON_CLK 40 で落ちる行を DMT の表から手で。rb と interlace が入らない、28 行で止まる)。gfx2_gf_modes: 申告 60-75 Hz でも既定の 3 行が残る、行が満杯でも既定が入る・追い出されない、EDID が読めた接続は申告を使わない、TV・TMDS に足さない。EDID の道 (範囲つき・範囲なし) はここで host だけで確かめる。変異: 既定を範囲で絞る、93 の枠を外す、rb を入れる、clock の上限を外す、EDID 有りに申告を足す | 鍵を書いて起動し monitor が `this device has fixed modes`、mode は増えない | 先に未決 W1 の答え (配線とモニタが受ける範囲) を得る。申告 → 再起動 → `gfxmode monitor` で値を確かめる → 範囲の端でない行を clock の低い方から 1 つずつ (800×600@60 → 1024×768@60)。映らなければ触らず 10 秒待つ |
| D1 | GeForce の命令の列を手本の順 (ROP → 模様 → 矩形) と照らす。32 bit で色の上位 8 bit が立つ、色つき模様の 32 bit は UNSUPPORTED のまま、8・16 bit の列は基点と同じ。変異: 上位 8 bit を立てない、色つきを通す | GeForce が無いので host だけ | `gfxmode test 32` と同じ信号の上で gfx2_ge: チップの結果とソフトの結果を全画素で比べる。合格で既定にする (後の取り込み) |
| D2 | 線の命令の列 (色 → 2 点、終点を描く時の足し、切り抜き)、8・16・32 bit の形式の値。変異: 終点の足しを外す、x と y の入れ替え | host だけ | gfx2_ge の線の例 (Trident で使った 160 例) を 3 つの深さで。軸平行が合い斜めが合わない時は軸平行だけを既定にする |

- **D1 の中身**: 手本 X src/nv_xaa.c:163-180 (NVSetPattern)・376-423 (Mono8x8、色に `~0 << depth` を立てる :386-390)、src/nv_dma.h (PATTERN_FORMAT_DEPTH24 = 3)。今は GF/accel_rop3.c が cpp 4 を全部 UNSUPPORTED にしている。kind が GF3_PAT_MONO (GF/accel.h) の時だけ cpp 4 を通す。X に色つき 8×8 模様の入口は無い (nv_xaa.c に Color8x8 が無い) ので、GF3_PAT_COLOR の 32 bit は作らない。
- **D2 の中身**: 手本 X src/nv_xaa.c:580-628 (SolidLine・HorVertLine・TwoPointLine、終点を描く時は (x2,y2)-(x2,y2+1) を足す :621-626)、:631-655 (切り抜き)、:711-716 (線の偏り OCTANT1・3・4・6)、src/nv_dma.h (LINE_FORMAT・LINE_COLOR・LINE_LINES)、オブジェクトの用意は :203-282。`int gf3_line(struct gf3_accel *, const struct gf3_surface *dst, i32 x1, i32 y1, i32 x2, i32 y2, u32 color, u32 alu, u32 planemask, u32 dl)` (新設、引数の並びは gf3_fill に合わせる)。HAL の GFX2_OP_LINE の約束 (終点・刻み) は変えず、チップの刻みが合うかを実機の画素の比べで決める。速度は合わせない。
- **画素の比べ**: userland/diag/pc98/gfx2_ge.c (268 行) は共通の口だけで書かれている (gfx2_check_actual が HW の時だけ DRAW と SYSMEM の両方に同じ op を流して比べる、:26-38)。GeForce へ広げる所は 3 つ: 画素を 32 bit でも持つ (今は 8・16 bit、:9-13)、走査の面を自分で作る装置の mode_set (今は head.scanout_sid を渡す、:234)、模様つきの塗りの例。
- **既定は切**: Trident の時と同じ進め方 (切替の番号を診断の命令で入れ、実機で合格した機能だけを後で既定にする。形は TRI_TEST_GE_MASK、sys/include/tri_command_contract.h)。GeForce の側の切替は新設。
- **実機で出してよい信号**: M1・M3・D1・D2 は今出ている 640×480@60 だけ。M4 は申告の範囲の中で、端でない行を低い方から。EDID の道はモニタ直結の回が有った時だけ実機で見る。
- **戻し方**: 待つ (10 秒)。戻らなければシリアルから `reboot` (何も保存しないので次は元のまま)。申告を取り消すのは `gfxmode monitor none` → `reboot`。
- M3 だけ KAPI の版が上がるので clean ビルドと SDK を使う物の組み直しが要る。新しい検査は os32-test-basis の形で登録する。

## 6. 像・常駐・VRAM の予算

| 物 | 増え |
|---|---|
| kernel の text + rodata | M2 +4 KiB 以内 (gfx-direct §7)、M3 +0.4 KiB、M4 +0.7 KiB |
| geforce.mod (今 236,448 B) | M3 +0.4 KiB、M4 +0.8 KiB (DMT の表は既に中)、D1 +0.2 KiB、D2 +1.2 KiB |
| gfxmodes.bin (新設、HDD、両機種) | 10〜14 KiB の見込み |
| sh (起動 FD に入る) | +0.3 KiB |
| 常駐の RAM | 申告 12 B、接続ごとの範囲 12 B × 32、GfxMode の 8 B × 行 (Trident はモニタの申告なしで最大 9 行、申告の範囲の内で最大 15 行 = 120 B) |

- 走査の面 1 枚 (GeForce、pitch は 64 の倍数、B): 640×480 = 307,200 / 614,400 / 1,228,800、800×600 = 499,200 / 960,000 / 1,920,000、1024×768 = 786,432 / 1,572,864 / 3,145,728、1280×1024 = 1,310,720 / 2,621,440 / 5,242,880 (8 / 16 / 32 bit)。
- 切替の間は今の面・候補の面・DRAW で最大 3 枚。列挙の絞りは 1 枚分 (modes.c) なので、入らない時は mode_set の NOSPC で分かり、命令が理由を出して戻る。GeForce の VRAM の量は実機の値が文書に見つからない (M1 で記録)。
- Trident (2 MiB) は申告なしで 640 幅の 9 行まで、申告があれば 800×600・1024×768・1280×1024 を足して最大 15 行 (追加の画面は版 7c490cb8 の Ra266 で 8 bit の 3 つを確認)。RAM (Ra266 は 63 MB): 命令は親が居ないので退避なし。

## 7. 作らない物・確かめていない事・未決

| 作らない物 | 理由 |
|---|---|
| 24 bit 詰め・15 bit・24 の別名 | 詰めは GeForce の手本に実装が無く、同じ色数が 32 bit 収納で出る。15 bit と別名は PM の決め |
| GeForce の 32 bit の色つき模様の ROP | 手本 X に入口が無い |
| KAPI の関数の追加、時間で戻すカーネルの仕掛け、起動の画面が出ない時の戻りの仕組み | 既存の口で足りる。命令が待って戻す。既定の行を絞らないので起動は変わらない |
| 保存 (GFXMODE)・GUI の大きさと直接色・Settings のページ | GUI の設計へ |
| mode ごとの出所の欄、TV の入口、EDID の上書き、抜き差しの検知 | 接続の range_src で足りる。依頼に無い |
| Cirrus・PEGC・of_fb の行を増やす | PM の決め。口は同じなので後で後端に行を足せば命令は変えずに出る |

確かめていない事: GeForce の線のオブジェクトの class と subchannel の割り当て (D2 の実装で X の :203-282 と GF/accel_objects.c を突き合わせる)。GF の表 (GF/accel_surface.c) の 32 bit の模様の形式の値が手本の 3 と同じか。走査の面を自分で作る装置で gfx2_ge がそのまま動くか。画面を始める前に GeForce で列挙が数えられるか (命令は入ってから数える形で避けた)。配置の比べの道具が欄の名付けを破断と数えるか。実機の GeForce の VRAM の量。層 4 の実機受入に 16・32 bit の走査が入っていたか (閉鎖台帳はアーカイブで、[D4] により読んでいない)。

未決:
- **U1 (ユーザー) GUI を 640×480×256 色以外で動かす設計を、この後に続けるか** — 推奨: 続ける。保存 (GFXMODE)・Settings の画面のページ・GeForce の直接色の親子をそこでまとめて決める (§4-2 の量)。
- **W1 (ユーザーに聞く、実機の配線とモニタ)** — 左のモニタの型番と、説明書に有る水平・垂直・最大 clock の範囲。あわせて、GeForce の出力が 98 本体のアナログ入力を経る今の配線が 31 kHz より上の信号を通すか。M4 の実機はこの答えを申告に入れてから行う。分からない間は M1・M3・D1・D2 (640×480@60 のまま) だけを実機で進める。

## 確定 (2026-12-22、Opus の r2 の確認、PM が追記。**上の本文と食い違う所は、この節が正**)
- N1 (M1): 同じ timing の行が複数の接続に有る時は、**今の INDEX8 の id より大きい中で最小の id** を選ぶ (同じ接続の深さは続き番号)。host に「別の接続に同じ timing」の例を足す。
- N2 (M1): M1 の実機の list は DVI-I の 3 行と TV の行も混ざってよい (絞りは M3)。期待は「今の接続の 640×480@60 の 8・16・32 bit が有る」。
- clk (M4): MON_CLK は必須。MON_H・MON_V・MON_CLK の 3 つが揃わなければ申告なし。水平×htotal からの代わりの上限は作らない。
- N3 (D1): cpp 4 で断るのは色つき模様 (COLOR) だけ。kind 0 (描いた後の戻し) と MONO は通す。
- N4 (D1・§2): 32 bit は模様なしでも F0・CC 以外の ROP を今は preflight が断る。D1 の範囲に「模様なしの ROP 16 (32 bit)」を含める。
- N5 (D1・D2): gfx2_ge を広げる所に装置の門 (backend_kind) を足す。32 bit の比べは下位 24 bit。D2 の 32 bit は D1 の後 (D2 の 8・16 bit は先でよい)。
- N6 (M4): GFX= を読むのは kernel_gfx_config.inc。PowerMac の申告の読み込みは使い手が無いので作らない (命令は `this device has fixed modes`)。
- N7 (M4): rb の印の無い reduced blanking 3 行 (1366×768 の 72 MHz、1600×900、2048×1152) も申告の表から除く。
- N9 (M4、2026-12-23): 1 つの接続に ANALOG と TMDS の両方がある時 (DVI-I)、**申告で足した行は ANALOG の経路だけ**に付ける (列挙・推奨・設定とも)。既定の 3 行と EDID から来た行は今どおり両方で共有する。TMDS は EDID の範囲だけを使う。
- N10 (M4): 申告の保存は、全部の引数を検査した後に MON_CLK を消し、MON_H・MON_V を書き、最後に MON_CLK を書く (3 つが揃うまで申告なし、の規則で途中の組は効かない)。途中で書けなければ `monitor range not saved; no range is declared` と出して終了 1。`none` も MON_CLK から消す。KAPI は足さない。
- N8 (M3): conn_mask 0 の行 (98 標準) は list が必ず通す。clock の上限が未記載の時は口では 0。
- PM 決定: 段の順は M1 → M2 → M3 → M4、D1 は M1 の後、D2 は D1 の後。M4 の実機は W1 (モニタの型番と配線) の答えの後。
