# Trident 9682 の重ね合わせ回路を GFX2 の動画の層につなぐ (マルチメディアの段 9t)

> 状態: **現行 (2026-12-31)** — 動画の層と mplay の出口を実装済み。実機での受入は §8。[MEDIA_DESIGN](../sound/MEDIA_DESIGN.md) の段 9 の続き。段の状態は票 TASK_MEDIA が持つ。
> 発端: ユーザー 2026-12-31「pegcはラスタが絡むのでパフォーマンスには限界があります。トライデントではまだ詰められると思います」「トライデントの未使用機能をHALに接続」。

基点 99ec82cd0。略号: T = sys/dev/video/trident、V2 = sys/hal/gfx/v2、ML = os32-userland/userland/lib/media、GD = userland/system、X = xf86-video-trident (MIT) の trident_video.c。
【確】= コードか手本で確かめた、【見】= 見積もり、【未】= 未確認。

## 0. 決めた形
- 絵は mplay が **主記憶の YUY2 の面 3 枚** (GFX2_POOL_SYSMEM) に順に並べ替えて書き、`OVERLAY_SET` を呼ぶ (GeForce と同じ手順: lock → 書く → unlock → SET)。
- trident.mod の層が、その面を **gfxsync で VRAM の動画の塊へ 1 回写し** (169 KB、4 バイトずつ)、9682 の回路が拡大・色の変換・画面への重ねをする。
- VRAM の塊は原則 2 面ぶんを 1 つ。書くのは出していない面で、書き終えたら番地 3 本 (CR92〜94) を書いて戻る。**帰線は待たない**。2 面が入らなければ 1 面に書く。表示中の絵に新旧が混ざることがある。1 面も入らなければ CPU の道。
- 客は VRAM へ直に書かない。鍵なしは「装置の鍵 0 + HAL の 0 塗り」。新しく塊を試す時と確保する時に 2D の控え V を RAM に戻して解放する ([2D 設計 §3](TRIDENT_2D_DESIGN.md#3-v-と動画の層の取り合い))。
- 元の絵の幅の上限 384 は `GFX2_Caps.overlay_max_w` で呼び手に知らせる (KAPI v131)。tick・poll は層の道で使わない (止めは即時の道だけ)。

## 1. 実物の確認
| 項目 | 実物 | 結論 |
|---|---|---|
| 層の口 | V2/layer_private.h `struct layer_io` (check・prepare・display・stop・release)。T/layer_cursor.c `tri_layers` を T/backend_trident.c `trident_backend_ops` が登録【確】 | 口は今のまま |
| 動画の候補の kind | V2/layer_head.c `transition` が `c[i].kind = i` と入れる — **動画は 0、カーソルは 1**。V2/overlay.c `candidate` は kind を入れず 0【確】 | T/layer_cursor.c `check` の `c->kind != 1` → SW を、kind 0 で動画へ振り分ける |
| 候補に入って来る物 | `params` = {src, target, filter, key_mode, key, fmt}、`w`・`h` = 絵の大きさ、`box` = 画面で切った的、`frame[i]` = 客の面、`mode`・`colors` (overlay.c `candidate`・`overlay_route`・`set_video`)。caps の探りは frame なし・w = 0 (`gfx2_overlay_caps`)【確】 | check は frame が無い時も答える |
| stop の振り分け | stop・release は候補を貰わない。Rage 128 は `r->device_res` の札で分ける (sys/dev/video/rage128/r128_cursor.c `layer_prepare`・`layer_stop`)【確】 | 同じ形 |
| 毎枚の道 | 面の番地のほか (mode・箱・元と的・フィルター・鍵・形式・大きさ・刻み) が前と同じなら display だけを前の `layer_res` (issued = 1) で呼ぶ。違えば新しい `layer_res` (issued = 0) で prepare → display (layer_head.c `address_only`・`transition`)【確】 | display は `!r->issued` で始めの列か毎枚かを分ける |
| SW の時の合成 | overlay.c `set_video` が絵をカーネルのページへ写し (`video_snapshot_frames`)、present のたびに V2/layer_present.c `compose` が 1 行ずつ色を変えて前面へ【確】 | mplay は開く時の check で装置の道を選ぶ。開いた後に HAL が SW へ切り替えた時 (SW のカーソルが重なる等) はこの合成を通る |
| 鍵なしの HW | layer_present.c `compose`: 鍵なしの HW の箱は、HAL が前面の画素を **0 に塗る**【確】 | 装置の鍵 = 0・全 bit 比較で出る (key_mode 1 は `params.key`) |
| VRAM の面 | Trident の GFX2 は v1 の橋 (sys/platform/pc98/gfx_selector.c `providers`)。V2/v1_shim.c `shim_heap_range` は空、`shim_alloc` は NOSPC、`shim_kva` は NOSYS【確】 | 客は VRAM の面を取れない → 主記憶の面 |
| YUY2 の面 | lib/gfx2_video.h `gfx2_video_planes`: 1 平面、XRGB8888 の (w+1)/2 個 × h、1 行 2w バイト。主記憶の面は kva あり (V2/sysmem.c `gfx2_sysmem_alloc`)【確】 | 層は `frame[0]->kva`・`pitch` を読む |
| 提供者の表 | gfx_selector.c `providers` の Trident の行に `overlay_fmt` = YUY2、`overlay_filter` = NEAREST が既にある【確】 | check をこれに合わせる |
| 画面と VRAM | DRAW は主記憶 (T/trident_draw.c `bind_screen`)、前面は VRAM の頭 (T/vram.c `tri_vram_init`)。既定の画面は 640×480、59.94 Hz (T/mode_640.c。申告があれば 800×600・1024×768・1280×1024 も)、8・16・32 bit。Ra266 で書けるのは頭の 2 MiB (`TRI_VRAM_LIMIT_BYTES`)。16 bit は既定の pitch 1280 では V なし、mask で BASE と D565 を立てると pitch 2048 で V を使う | 16 bit の空きは pitch 1280 で約 1.48 MB、2048 で V を返した後 1,095,680 B。352×240 はどちらも 2 面、720×480 は順に 2 面・1 面。32 bit の空きは約 0.86 MB |
| 塊の確保 | T/video.c `video_allocate` = `tri_vram_resize(TRI_VRAM_VIDEO)`。モード替えは backend_trident.c `tri_hal_mode` が `tri_video_stop(d, true)` で止めて返す。`video.allocation` 以外の塊が残ると BUSY【確】 | **`d->video.allocation` を使う** (別の塊を足さない) |
| 書き込みの方式 | video.c `tri_video_put` の輪は `trident_write32` を 4 バイトに 1 回、ram_fallback (T/resources.c `TRI_RAM_FALLBACK_DEFAULT` = 1) では **1 バイトずつ**。present は gfxsync (T/present.c `tri_front_rows` → sys/hal/gfx/sync/sync_write.c `gfxsync_row_write`、4 バイトずつ・sync.cfg の方式)【確】 | put の輪は使わない。present.c `tri_v_sync_bind` で塊を結び `gfxsync_write_rows` (U204) |
| gfxsync の本数 | 上限 4 (sys/include/gfx_sync.h `gfxsync_bind`)。表示・2D の控え・巻き。巻きと動画は同時に無い (`transition` が BUSY)【確】 | 動画は 1 本 (取れた 2 面か 1 面を縦に並べた 1 つの面として結ぶ) |
| レジスタの列 | 始め: CR8F=10 → 86〜8D (窓) → 90/91 (幅×2) → 92/93/94 (番地÷8、94 は 3 bit) → 80〜83 (拡大) → 95/96 → 8E=94 → DAC[00]=95 (video.c `video_display` = X の DisplayVideo の 9682 の枝)。起動後の最初の reset だけ CR8E=84 → DAC[57]=C0 → CRBE=26。毎回、普段の鍵 50〜52 → mask 54〜56 → 位置補正の周期を初期化。終わる時は回路を止めず、鍵の色を普段の値に替えるだけ (`video_hide`)。手本の StopVideo (8E=84 → 91=00) は使わない: Ra266 がこの前後で固まった【確】 | 始めの列は手本と合う。作り直さず `video_display` を呼ぶ |
| 幅と刻み | `video_display` は CR90/91 に渡された幅×2 を書く。塊の刻みは w×2 を 16 に切り上げた値【確】 | 渡す幅は **`layer_pitch / 2`** (w が 8 の倍数でない時に刻みと合わせる) |
| 帰線の待ち | 最初の reset だけ VSYNC の立ち上がり **2 回** (`video_vblank`)。絵を出す時・閉じる時・2 度目からの開く時は **0 回**【確】 | 待ちを足さない |
| reset の時点 | 画面初期化の末尾と、モード切替 (`tri_hal_mode`) の `trident_adjust_frame` 直後に `trident_video_reset` を呼び、全画面の present より先に鍵と mask を色数に合わせる【確】 | open では呼ばない |
| 普段の鍵 | 8 bit (モード確定前を含む) は 16 番。色立方体の黒は 0 番と同色で、減色は先の 0 番を選ぶ【確】 | 終了時も 16 番に戻し、画面で使う 255 番 (#EEEEEE) との一致を避ける |
| 位置の補正 | video.c `video_fix_frame` が CRTC から hsync・vsync を出す。100 回に 1 回か、両方 0 の時だけ【確】 | 開いた時に `fix_frame = VIDEO_FIX_PERIOD` にして、次の表示で 1 回読む。位置や大きさを替えるたびには読まない |
| ダブルスキャン | GFX2 の候補にダブルスキャンのモードは無い | `video_doublescan` は呼ばない |
| tick に頼る止め | `tri_video_stop(d, false)` と `tri_video_tick`・`tri_video_poll`。呼び手は backend_trident.c `diagnostics` の表だけ【確】 | 層は `tri_video_stop(d, true)` だけ (U172) |

## 2. データの流れ (352×240、1 枚)
| 通す所 | 誰が | 量 | 単位 |
|---|---|---|---|
| pl_mpeg の Y・Cb・Cr → YUY2 の面 (主記憶、次の面) | ML/vout.c `vout_uv_row` 2 回 | 読み 211 KB、書き 253 KB (色の仮置き各 84 KB を含む) | 行の後半に Cb・Cr、次に行頭から Y と色を交互に書く。x86 は MMX で 8 組、PowerMac と端数は C で 2 組ずつ、最後の 1 組は 2 バイト |
| YUY2 の面 → VRAM の動画の塊 (出していない面) | trident.mod `tri_video_layer_frame` → `gfxsync_write_rows` 1 回 | **169 KB** (刻み 704 × 240) | 4 バイトずつ、sync.cfg の方式 |
| 番地の差し替え | 同上 | CR92・93・94 の 3 本 | 待たずに書いて戻る |
| 拡大・色・重ね | 9682 の回路 | 0 | — |
- **VRAM への書き込みは 1 回**。主記憶の面を 1 枚挟む (GeForce の形で客が面へ写す 1 回が、ここでは並べ替えを兼ねる)。
- **客が VRAM へ直に書く形は取らない**: (1) v1 の橋に VRAM の面が無く、足すには Trident 用の GfxBackendV2・モード替えで作り直す塊・写像の貸し出しが要る、(2) この装置の LFB への書き込みは全部 sync.cfg の方式を通す約束 (TRI_BWCE_DESIGN §4)、(3) 得は主記憶の 1 回ぶん (2〜4 ms【見】) で、VRAM の 6.5 ms 以上はバスで決まり変わらない。
- 回路は平面の YV12 を読めない。X も `tri_video_put` も CPU で YUY2 に詰めてから置く【確】。並べ替えは MMX の使える客の側 (U206)。
- **2 面**: 書いている面は出ていないので、書く間 (6〜17 ms) に新旧は混ざらない。番地を替える瞬間だけが 1 こまの途中に当たり得る。1 面の時は出ている面を上書きする。実機で絵が横に割れて見えた時だけ、番地の前に `trident_wait_vblank` 1 回を足す (9t-3 で目で見て決める)。

## 3. 1 枚あたりの見積もり (Ra266、ms。今の値は int-1231m の実測)
| | 今 (CPU の道) | 9t 音なし | 9t 音つき | 出所 |
|---|---|---|---|---|
| decode | 5.0 | 5.0 | 4.5 | 実測 |
| 並べ替え | convert 13.2 | 2〜4 | 2.5〜4.5 | 【見】数値は 1 回で詰める時の旧見積もり。2 回では主記憶の読み書きが 296 KB から 465 KB に増え、合計と余りも要実測。音つきは convert の伸び +15 % |
| hostdata | 20.6 | 0 | 0 | 無くなる |
| VRAM の書き | present 36.1 (614 KB) / 音つき 61.6 | **6.5〜10** | **11〜17** | 下: 26 KB/ms (TRI_BWCE_DESIGN §1 の 307 KB = 11.9 ms) 〜 上: present の率 17 KB/ms。音つきは ×1.71 |
| SET の決まった手間 | — | 0.5 以下 | 0.5 以下 | 【見】 |
| 音の復元・補充・読み | — | 読み 2.2 | 約 7 | 実測「4 つの外に 約 8 秒 ÷ 1799 枚」+ pump 0.5 + 読み 2.2 |
| **合計** | 75 (出せたのは 10.7 / 7 枚/秒) | **16〜22** | **25〜33** | 枠は 33.4 |
- 音なしは 30 枚/秒に入る (余り 11〜17 ms)。音つきは入る見込みだが、上の端では余りが無く、時々 1 枚飛ぶ (飛ばすのは今の mplay の決まり)。
- 残るのは音つきの VRAM の書き (11〜17 ms) と音の復元 (約 4.4 ms)。VRAM は 4:2:2 の 169 KB より減らせない。縮める手は §4 の原因だけ。
- 最初の SET は箱の 0 塗りと黒の面の写しを `vout_open` で済ませる (§5-2)。層を開く時は reset せず、VSYNC 待ちは 0 回。初回の所要時間は実機で測る。
- 720×480 (MPEG-2) は幅が 384 を超えるので回路に渡さず CPU で描く。VRAM の書きだけで 27〜40 ms の見積もりで、30 枚/秒は出ない (CPU の復元が先に足りない)。

## 4. 音を出すと present だけ 26 ms 延びる理由 (コードから言える範囲)
| 候補 | コードの事実 | 見立て |
|---|---|---|
| ① 音の DMA が PCI のバスを取る | CS4231 は 8237 の ch 1 を 16 KB の輪で回す (sys/dev/sound/cs4231/pcm_cs4231.c の `PCM_OP_DMA_SETUP`、`PCM_DMA_CHAN`・`PCM_RING_BYTES`)。44.1 kHz・16 bit・2 ch なら毎秒 176,400 回の DMA。present は BWCE を切った 1 語 1 回の PCI 書き (sys/platform/pc98/ra266_bwce.c `ra266_bwce_enter`、`gfxsync_row_write`) が 1 枚に 15 万回で、**PCI を使うのはこの段だけ** | 主記憶だけの段は +9〜15 %、present だけ +71 % という形に合う。26 ms ÷ 62 ms = 42 % を DMA が取るなら 1 回 約 2.4 µs。ブリッヂの調停はコードに無く【未】 |
| ② 割り込み・補充 | present の中に pump は無い。PLAIN では 1 語ごとの待ちも無い (`gfxsync_row_write`) | どの段にも同じ割合で乗るはずで、形に合わない |
| ③ BWCE | 音の有無で変わらない | 差の理由ではない。ただし 1 語 1 回の書きにしているので ① を受けやすい |
| ④ 音の装置が pcm86 だった時 | FIFO へ 1 バイトずつ outp (sys/dev/sound/pcm86/pcm86_io.c `pcm86_push`) | ② と同じ形。測った時の装置は記録に無い【未】 |
- **使い捨ての測り 1 つ** (約 1 分): 時間を取る版の mplay に旗を 1 つ足し、`-v` で「音の装置を開いて無音を補充し続ける (復元はしない)」を 10 秒。VRAM の書きが音つきの値 (×1.7) になれば ①、音なしの値のままなら復元の側 (キャッシュ)。9t-3 で、層の display の時間を同じ枠で取る。
- 音の側の手当て (DMA の回数を減らす等) はこの段でしない。

## 5. 変更の中身
### 5-1 trident.mod
- T/trident.h `struct tri_video_state` に `struct GfxSyncCtx *layer_sync; u32 layer_w, layer_h, layer_pitch, layer_skip; u8 face, faces;`。
- T/video.c の末尾に 3 つ (中の static を使うのでここに置く):
```c
bool tri_video_layer_fits(struct trident_device *d, u32 w, u32 h);   /* 同じ大きさの塊があれば真、無ければ V を返し 2 面、次に 1 面を試す */
int tri_video_layer_open(struct trident_device *d, u32 w, u32 h);    /* 塊 (2 面か 1 面)・gfxsync の結び。入らなければ TRI_E_CAP_TOO_SMALL */
int tri_video_layer_frame(struct trident_device *d, const u8 *yuy2, u32 src_pitch,
                          const struct tri_rect *src, const struct tri_rect *dst, u32 key, bool setup);
```
  - open: 大きさが同じで塊があれば何もしない。違えば `tri_video_stop(d, true)` → V を RAM に戻して解放 → `layer_pitch` = w×2 を 16 に切り上げ → `video_allocate` で 2 面、入らなければ 1 面を取り faces に面数を記録 → `tri_v_sync_bind` (off = 塊、刻み、cpp 2、幅 w、高さ faces × h) → `fix_frame = VIDEO_FIX_PERIOD`。
  - frame: 次 = `(face ^ 1) & (faces - 1)` → `gfxsync_write_rows(layer_sync, 0, 次 × h, w, h, yuy2, src_pitch)` → 面の頭 = 塊 + 次 × `layer_pitch` × h。
    - setup の時: `video_clip` (空ならそのまま戻る) → `layer_skip` = 上端 × `layer_pitch` + 左端の偶数のバイト → `video_fix_frame` → `video_display(TRI_VIDEO_YUY2, 面の頭 + 上端 × layer_pitch, layer_pitch / 2, …)` → 鍵が違えば `tri_video_set_key` → `status = TRI_VIDEO_ON`。 前の窓や番地の絵が一瞬出ないように、窓と番地を決めてから鍵を替える。
    - 毎枚: CR92〜94 に (面の頭 + `layer_skip`) ÷ 8 を書くだけ。
    - 最後に `face` = 次。`polling` は立てない。
  - `tri_video_stop` の shutdown の枝に、`layer_sync` があれば `gfxsync_unbind` して 0 にする 2 行 (モード替え・終了の今の呼び手がそのまま片付ける)。
- T/layer_video.c (新、約 75 行): 候補 → 上の 3 つへの橋。
  - check が HW を返す条件 (全部): `kind == 0`、`params.fmt == YUY2`、`params.filter == NEAREST`、`mode.valid` と `TRI_CAP_VIDEO`、w・h が 1024 以下、**元の絵の幅が 384 以下** (手本は後のチップだけ、384 を超える幅で行の緩衝を 2 倍にする。9682 にその設定は無い)、等倍か 16 倍未満の拡大 (縮めは渡さない、§9)、frame があれば `kva != 0` と `pitch >= 2w`、`tri_video_layer_fits`。frame なし・w = 0 (caps の探り) は前の 5 つだけ。
  - prepare: `r->device_res` = 動画の札 → `tri_video_layer_open`。入らない・結べないは `OS32_ERR_NOSPC` (HAL が SW に選び直す)。
  - display: `setup = !r->issued`。鍵は `key_mode ? key : 0`。終わりに `r->issued = 1`。
  - stop: `tri_video_stop(d, true)`。release: 何もしない。
- T/layer_cursor.c: `check`・`prepare`・`display` の頭で `kind == 0` を layer_video へ、`stop`・`release` は `device_res` の札で振る (約 12 行)。
- GD/gfxdiag_overlay.h `overlay_run`: VRAM の面が取れなければ SYSMEM で取り直す (約 2 行)。caps の `now_hw` が Trident で 1 になり、今のままでは VRAM を選んで落ちる。
### 5-2 vout (ML/vout.c)
- `overlay_open(v, fmt)` は形式から置き場を、`overlay_set` は面の形式からフィルターを決める。**NV12・VRAM・BILINEAR → I420・VRAM・BILINEAR → YUY2・主記憶・NEAREST** の順に試し、`check = 1` が HW を返した形式を使う。装置の名前では分けない (U155)。
- YUY2 で決まった時だけ、`vout_open` の中で面 0 を黒 (Y = 16、Cb・Cr = 128) で埋めて SET を 1 回出す。最初の SET (§3) を音が始まる前に済ませる。
- `overlay_show` は YUY2 の平面 0 を lock し、各行で `vout_uv_row(row + w, Cb, Cr, w/2)` (色は y/2 行目) と `vout_uv_row(row, Y, row + w, w)` で Y0・Cb・Y1・Cr に並べる。全行の後に unlock → 音があれば pump → SET。
- 後の呼び出しでは MMX は 8 画素、C は 2 画素の色を読んでから書く。x 画素を処理した時、出力の次の位置 2x は未読の色の先頭 w+x 以下 (x ≤ w)。幅は偶数なので最後も 2 画素単位で済む。
- ほかの装置: GeForce は 8 bit の画面でも YUY2・主記憶は SW のままで、今と同じ道。Rage 128・Cirrus・PEGC・of_fb も変わらない。hal_emu は VRAM の面が取れない時だけ YUY2・主記憶の HW になる。口は「主記憶の YUY2 の面を層が受ける」だけなので、Cirrus の動画の窓などは部品に同じ check・display を書けば vout を変えずに通る (この段では作らない)。
- CPU の道へ落ちる条件: 3 つとも HW でない (1 面も VRAM に入らない時を含む)、面が取れない。開いた後に HAL が SW へ落とした時 (カーソルの SW が箱に重なる) は今の GeForce・Rage 128 と同じ扱いで変えない。

## 6. 利用者に見える振る舞い
| 項目 | 形 |
|---|---|
| 縦横比・余白 | 的は今の `vout_open` の計算のまま。先に全画面を黒で塗って出すので余白は黒。箱の中は HAL が 0 に塗り、回路が絵を重ねる |
| 一時停止 | SET を呼ばなくなるだけ。回路は最後の面を出し続ける (見回り不要) |
| 終わり・中断 | `vout_close` → `OVERLAY_OFF` → 層の stop (鍵の色を普段の値へ → 塊を返す。回路は最後の状態のまま動かしておく) → HAL が箱を DRAW (黒) で出し直す → 主記憶の面 3 枚を返す。絵は残らない。プロセスが落ちた時は layer_head.c `gfx2_layer_owner_exit` が同じ道 |
| 画面モード | mplay は、今が 16・32 bit ならその深さから、8 bit なら 16 から試し (MPEG の復元を 16 bit で写せない装置は 32 も)、`vout_open` を呼ぶ (MEDIA_STAGE5_DESIGN §3-2)。元の幅が 384 を超える動画は大きさを替えず CPU で描き、384 以下も縮める時と面が足りない時は CPU。替えた時に前の層と塊は `tri_hal_mode` が片付ける。16・32 bit とも同じ道 |
| 256 色 | モードが替えられず 8 bit のままでも、回路は 8 bit の鍵 (番号 0) で重ねるので check は HW、絵は装置の色で出る【確: Ra266 の `gfxdiag overlay`。mplay では未確認】。216 色の表は CPU の道だけなので置かない (今の順のまま) |
| 次の FILE | 閉じて開き直す。帰線は待たない。次の黒の SET を含む。合間の長さは実機で測る |

## 7. ファイルごとの変更
| ファイル | 入る所 | 行 (見積もり) |
|---|---|---|
| T/layer_video.c (新) | trident.mod | +75 |
| T/video.c (末尾に足す + stop に 2 行) | trident.mod | +65 |
| T/layer_cursor.c、T/trident.h | trident.mod | +12、+8 |
| sys/conf/modules.mk (`MOD_trident_SRCS`)、build/sources/ownership.mk (`OWN_FILE` の行) | ビルド | +1、+1 |
| GD/gfxdiag_overlay.h | gfxdiag | +2 |
| ML/vout.c | mplay (libmedia) | §5-2 |
| tests/gfx/gfx2_trident_draw.py (`PARTS`) | 検査 | +1 |
| tests/support/fixtures/gfx2/gfx2_trident_layer.c、tests/support/fixtures/media/player.c | 検査 | +60、+45 |
| tests/registry.toml | 検査 | 変異 2 本。layer_cursor.c を sources に持つ 5 か所に layer_video.c |
| MEDIA_STAGE5_DESIGN §3-3〜3-5、GFX_LIB2_D5_DESIGN の「保持型動画」の行、TRIDENT_FULL_DESIGN §7。説明書は変えない | 文書 | +10 |
- カーネル本体は 0 行。trident.mod は 約 +1.1 KB、mplay は 約 +0.5 KB【見】。部品の import は増えない (gfxsync・tri_vram は今も使っている)。大きさの上限の検査に trident.mod の行は無い。

## 8. 検査と受入
- 触るので回す既存の検査: `gfx2_trident_layer`・`gfx2_layer_dac`・`trident_sync`・`gfx2_trident_draw`・`gfx2_trident_ge`・`gfx2_handoff_devices`・`ra266_bwce`・`gfx2_candidate_window`・`tri_cui`・`kdebug_display`・`gfx2_layer_park`・`gfx2_layer_module_inputs`・`media_core`・`ring3_instructions`・`include_layers`・`link_layers`。
- **変異の目印を壊さない**: T/video.c の `TRY(tri_video_set_key(d, video_idle_key(d)));` と `if (d->video.color_key != key) TRY(tri_video_set_key(d, key)` (`gfx2_layer_dac`・`trident_sync`)、T/layer_cursor.c の `device, false) ?` と `if (pair.pixel[i] !=` (`gfx2_trident_layer`)。同じ文字列を新しい行に書かない (鍵の比較は左右を逆に書く)。
- 直す固定: tests/support/fixtures/media/player.c の偽物 (`gfx2_video_create`・`gfx2_video_free`・`lock_plane`・`gfx2_draw_extended` の SET の filter と check) に YUY2・主記憶の道を通す。caps の `now_hw` を固定した登録検査は無い。
- 新しい物は **変異 2 本だけ** (登録検査は足さない):
  1. `gfx2_trident_layer` に動画の場面を足す (幅は 8 の倍数でない偶数): 主記憶の YUY2 を SET → HW、VRAM の裏の面の中身 = 絵、レジスタの列 (§1、CR90/91 = 刻み)、2 枚目は裏の面へ書いて CR92〜94 だけ、OFF で鍵の色だけを替え (CR は書かない) 塊を返却、1 面も入らない時は SW。変異 `tri_video_face`: 次の面の選びを壊す (出している面へ書く) → 「FAIL back face」。
  2. `media_core` の「装置を試す順」に、偽の装置が YUY2・主記憶・NEAREST だけ HW と答える場面: 3 回目で決まり、開いた時の黒の SET が 1 回、1 枚の面のバイトが Y0・Cb・Y1・Cr。変異 `yuy2_order`: Cb と Cr を入れ替える → 「FAIL yuy2 order」。
- 受入 (Ra266 の実機。利用者の入口だけ):
  1. **9t-1 の後、最初に**: `gfxdiag overlay` を実機ノートのカメラで見る。YUY2 の場面が映る・箱の位置・色・鍵の場面。映らなければ 9t-2 へ進まず PM へ。
  2. `mplay -v` で 352×240 の MPEG-1: 絵が出る・位置と縦横比が CPU の道と同じ・色が合う・横に割れない。終わりの「飛ばした枚数」が 0 に近い。
  3. 音つきの .mpg: 音が途切れない・絵と合う・飛ばした枚数。空白で止めて絵が残る → 再開。Esc で絵が残らない。続けて 2 本。
  4. GUI の端末から 1 回 (カーソルを箱に重ねる)。
  5. 時間を取る版で 1 枚の内訳 (§3 と比べる) と §4 の測り。
- エミュレータ: Trident の装置があるかは【未】。無い前提で、NP21/W は「ほかの装置の道が変わらない」(hal_emu で mplay の動画が今のとおり出る) の確かめだけ。Trident はビルドと PC の台 (上の 2 本) まで。GeForce の実機は、16 bit で今のとおり NV12 の道になる事を mplay 1 回で見る。

## 9. 段の分け方・読む節
| 段 | 中身 | 長さ |
|---|---|---|
| 9t-1 | trident.mod と gfxdiag (§5-1) + `gfx2_trident_layer` の場面と変異 → 受入 1 | 1 日 |
| 9t-2 | vout (§5-2) + `media_core` の場面と変異 + 文書 | 半日 |
| 9t-3 | Ra266 の受入 2〜5 と測り、帰線待ちを足すかの判断、hal_emu・GeForce の変わらない確かめ | 半日 |
- 候補は 1 つ (9t-1 と 9t-2 を合わせて)。
- この段が読む節: 本書、T/video.c 全部、T/layer_cursor.c、sys/dev/video/rage128/r128_cursor.c の `layer_*`・r128_overlay.c `r128_overlay_display`、V2/layer_private.h、V2/layer_head.c `address_only`・`transition`、V2/overlay.c `candidate`〜`set_video`、V2/layer_present.c `compose`、ML/vout.c `overlay_set`〜`vout_open`、MEDIA_STAGE5_DESIGN §3、TRI_BWCE_DESIGN §1・§4、TRIDENT_FULL_DESIGN §7、スキル os32-arch-sep (層に触るため)・os32-test-basis (変異)。

### 実機の結果 (Ra266、版 071b6aa、2027-01-01)
- `gfxdiag overlay` は 5 回とも完走し、YUY2 は 8 bit の画面で回路 (layer) の道。絵の色と位置は写真で正しい。1 回は、動画の後に電源を切らず再起動してから。
- `mplay -v` は 352×240 の 60 秒の MPEG-1 を 4 回最後まで再生し、飛ばした枚数の行は出ない。一時停止・再開・`q` で絵は残らない。写真では横の割れは見えない。
- 動画の後に GUI と CUI を 2 往復して、固まりも画面の化けも無い。
- 音つきの同じ動画は 2 回とも最後まで流れ、飛ばした枚数は 1799 枚のうち 245・246。音の途切れは未確認。GUI の端末からの再生の後も、窓の移動と Start で化けない。
- 720×480 は絵が不合格: 左から約 62 % に縦の継ぎ目があり、その右に左端の絵がもう一度出た。
- 640×480 を 640×480 の画面に等倍で出しても不合格: 左の 128 画素だけが横に 5 回くり返し、縦は 1/5 につぶれた。同じ画面で 352×240 は正しく出るので、画面のモードでなく動画の回路の側。横の縮めの値は拡大の値と読まれると見ている。幅 384 を超える動画と縮める動画は CPU の道へ回す。

### 1 行を 2 回に分けた実機の結果 (Ra266、使い捨ての版 87e00b7、2027-01-01)
- 640×480 の 1 行を 320 画素ずつ 2 回に分けて取り込ませると、縦は正しいが左右の半分が重なった。
- 奇数行だけ左右を入れ替えた素材では、上から約 80 行ごとに「左半分だけ・重なり・右半分だけ・重なり」と変わった。時間がたっても各帯の絵は変わらなかった。
- 幅 512 を 1 回で取り込ませると、絵として読めなかった。
- 取り込みの順が行を追うごとに少しずつずれ、左右を並べ替えても直せないと見ている。1 行を 2 回に分ける方法は採らない。

### 未確認 (実機で決まる)
- 32 bit の画面で mplay が回路の道を選ぶ事 (16 bit では選んだ)、幅 384 を超える動画と縮める動画が CPU の道で正しく出る事、拡大の質。
- 並べ替えの時間 (2〜4 ms)、音つきの VRAM の書きの伸びが 169 KB でも同じ割合か、最初の SET と FILE の合間の長さ。
- int-1231m の実測の時の音の装置 (CS4231 か pcm86 か)。
