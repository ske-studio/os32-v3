# Trident TGUI9682 の描画機能 (GE) を機能ごとに段で入れる — 設計 確定稿 (r3)

> 状態: **現行 (2026-12-24)** — 段の状態は票 `docs/tasks/realhw/TASK_TRIDENT_DRIVER.md` が持つ。
> 出所: ~/os32-tmp/run/tri-ge/DESIGN.final.md (r3、TASK_TRIDENT_DRIVER)。
> 基点 main bd100813f (2026-12-22)。起草 fable。r2 と採否 (Opus、36 項) を畳んだ 1 枚で、実装者はこれだけで書ける。設計だけ (製品・試験・実機に触っていない、ビルドもしていない)。
> 略号: T=sys/dev/video/trident、H=sys/hal/gfx/v2、手本 (MIT/X、~/os32-tmp/refs/trident/xf86-video-trident-1.3.8/xf86-video-trident-xf86-video-trident-1.3.8/src) の A=trident_accel.c・D=trident_driver.c・G=trident_dga.c・X=trident.h。[推] は手本と XAA の約束からの推定で、実機で決める所。

## 1 目的と基準
- 目的: Ra266 の内蔵 Trident で、手本が 9682 で使う GE の機能を、DRAW 宛の公開の命令 (sdk/include/os32/os32_gfx2.h) に結ぶ。HAL (H) は 0 行、カーネルの像は増えない。前例は sys/dev/video/cirrus/cirrus_draw.c (native が HOW_HW を返し、shim の kick は 0)。
- 基準 (ユーザー 2026-12-22): 「チップの描画機能は『バグがない限り実装』」「手本の実装で無い実装は無理に起こす必要もありません。ある場合は別の段で出します。」「速度を合わせる必要はありませんので。」→ 「今の使い手が無い」は外す理由にしない。速さは採否に使わない。
- VRAM は **2 MB (実測)**: Ra266 で 2026-12-22 に trident_mode.hwb mode=4 を 2 回。0・1 MiB は書いた値が読め、2・3 MiB は書いた値が残らず (0xFA7F3F6F か 0)、折り返しでもない。チップの申告 (SPR 0x7F) は 4 MB で、ドライバは今 4 MiB と数える (T/vram.c tri_usable_bytes・trident_capacity_plan)。2 MB より上への書きは画面を壊さないが消えるので、上限が無いと 2 MiB をまたいで取れた塊の中身が黙って失われる。上限 2 MiB を S1 で入れる。
- 手本の 9682 の条件 (今回 1.3.8 の実物で確かめた): NoAccel になる mode は **24 bpp だけ** (D:2277-2281)。ほかは mode に依らない設定 (Option NoAccel D:1217-1220、ShadowFB D:1367-1377、Rotate D:1379-1397、MMIO 無し D:1428、XAA が読めない D:2379-2386)。GE の pitch は 512/1024/2048/4096 B (D:2302-2308・2410-2423)。9682 は TridentAccelInit の枝 (D:3064)、HW クリップを切る (A:106-109)、色鍵あり (X:369、A:164)。DGA が結ぶのは塗りと写しだけ (G:110-111・228-272)、色鍵の口は `#if 0` (G:63-67・274-286)、写しの向きは G:263-264、像の高さ = 表示の高さで縦に動ける幅は 0 (G:149・155-156)。
- **実機の GE の画素は 1 つも測っていない (起草の時。結果は §7-1)。** 各段は既定 0 で main に入れ、実機 (§7) で合格した bit だけ既定にする。

## 2 機能の表
| # | 9682 の GE の機能 | 手本 | main の T/accel.c | 段・作らない理由 |
|---|---|---|---|---|
| 0 | 初期化と待ち (OPERMODE = 深さ \| pitch \| 0x100) | A:97-114・226-277 | tri_accel_init、tri_sync、tri_clear_sync | **S1** (土台) |
| 1 | 単色の塗り、ROP 16 種 | A:158-160・449-476 | tri_fill | **S1** (FILL。16 種とも HW) |
| 2 | 画面内の写し 4 向き、ROP 16 種 | A:162-169・280-325 | tri_copy、tri_copy_direction | **S2** (COPY。copy_rop の表に有る 16 種だけ HW、P に依る三入力は SW) と確定 (V → 表示面) |
| 3 | 軸平行の実線 | A:147・363-380 | tri_line の dmin==0 の枝 | **S3** (LINE、ROP 16 種。TH-1 で切れた線も長辺 1023 以下なら HW) |
| 4 | 斜めの実線 (Bresenham、誤差項 12 bit) | A:143-146・328-360 | tri_line | **S4** (切れた線は S3 と同じ上限) |
| 5 | 深さ: 8 bpp / 16 bpp (565) | D:2346-2357 | tri_accel_init | 8 bpp は S1 から、565 は **S5**。32 bpp は V が入らないので作らない (確定、§3)。24 bpp は手本も NoAccel |
| 6 | 単色 8×8 柄の塗り (透明あり) | A:171-181・509-562 | tri_pattern_upload、tri_pattern | **S6** (FILL + F_PAT、kind==1。色柄と幅を越える有効色は SW) |
| 7 | 色鍵つきの写し | X:369、A:164・291-300 | tri_copy の transparent | **S7** (SRCKEY だけ)。DSTKEY は作らない (手本に使い方が無い) |
| 8 | 破線 | A:149-156・383-446 | tri_line の dash の枝 | 作らない (公開の口が無い。LINE は CLIP だけ受ける、H/plan_actual.c fields) |
| 9 | 色 8×8 柄 / CPU からの 1 bpp 展開 | `#if 0` (A:183「Not convinced this works 100% yet」/ A:196「only seems to work 95% of the time」) | 無い | 作らない (手本が外す・不具合の注記) |
| 10 | HW クリップ・planemask / 画素の持ち込み・読み戻し・拡縮・α・ROP4 | 9682 はクリップを切る (A:106-109)・全部 NO_PLANEMASK / 登録が無い (A:118-222) | GE_NOCLIP / 無い | 作らない (切り取りは HAL、部分 mask は native に来ない / 手本に無い) |
| 11 | 画面の外の面 (窓の面を VRAM に) | A:131-134 | 置き場の道具だけ (T/vram.c) | 別の票の後の段 (§8) |
| 12 | 開始番地の書き (flip) | 書く道は有るが裏面の使い方が無い (G:149・155-156・214-224) | trident_adjust_frame | 作らない (手本に無い) |

## 3 面と画素の契約
形: **隠れた DRAW を VRAM (以下 V) に部品の私有で持ち、RAM の像は残す。** HAL には今と同じ SYSMEM の DRAW に見せる (bind_screen は pool=SYSMEM・pitch=w×cpp・**kva=NULL**。DRAW の読み書きは全部 ops->rows を通る: H/plan_actual.c surface_edge、H/lock.c gfx2_lock)。GE は V にだけ描き、確定は V → 表示面の GE の写し。退避 (RAM の CLIENT) のまま GE の pitch (8 bpp 1024 B、565 2048 B) と GE の初期化だけ入れる。**32 bpp は V が入らないので作らない (確定)**: pitch 4096 B だと表示面 1,966,080 B、残り 131,072 B に V (1,966,080 B) は入らない。
VRAM の配置 (2 MiB の中、塊は柄 64 B → カーソル 16,384 B → V の順に取れる): INDEX8 は表示 491,520 B、V は S1〜S4 で 1,253,376〜1,744,896 B (offscreen の先頭 1,228,800 B)、S5 以降は 516,096〜1,007,616 B。565 は表示 983,040 B、V は 1,015,808〜1,998,848 B (S5 の配置で初めて入る。S4 までは取れず今の道)。V の整列は pitch×8 (柄の位相を画面の原点に合わせる。行 = off÷pitch が 8 の倍数)。
```c
/* T/trident.h */
enum { TRI_GE_BASE = 1, TRI_GE_FILL = 2, TRI_GE_COPY = 4, TRI_GE_LINE_HV = 8, TRI_GE_LINE_BRES = 16, TRI_GE_D565 = 32, TRI_GE_PATTERN = 64, TRI_GE_SRCKEY = 128 };
#define TRI_GE_ALL 255  /* 8 bit の全部 (S1〜S7)。外の bit は mask が INVAL */
#define TRI_GE_DEFAULT (S1〜S4 の 5 bit = 31)      /* 2026-12-22 に 0 から (ユーザー「両方OK」、§7-1)。#ifndef で囲む (試験が -D で替えられる)。実機で合格した bit だけ PM が足す 1 か所 */
#define TRI_VRAM_LIMIT_BYTES 0x00200000u        /* 2 MB (実測)。SPR の申告は 4 MB */
/* 足す欄: tri_settings に u32 ge、trident_device に struct tri_draw *draw (V の持ち主、無ければ NULL) */
int tri_rop_index(u32 rop3, bool copy);  /* accel.c: copy ? copy_rop : pattern_rop の列番号 0..15、表に無ければ -1。tri_* へは番号だけ渡す */
int tri_v_sync_bind(struct trident_device *, const struct tri_surface *v, struct GfxSyncCtx **out); /* present.c */
void trident_draw_drop(struct trident_device *, bool pull);  /* trident_draw.c: d->draw が有れば v_drop */
/* T/backend_trident.c trident_backend_prepare の隣 (trident_backend_prepare) */
if (!device.res) device.settings.ge = TRI_GE_DEFAULT;        /* 最初の prepare だけ (device は .bss のまま) */
device.settings.vram_bytes = TRI_VRAM_LIMIT_BYTES;           /* 数えるのは既存の tri_usable_bytes。resources.c は触らない */
/* T/mode_640.c tri_mode_prepare と、仮の pitch T/backend_trident.c trident_backend_prepare (同じ式)。BASE・D565 は次の mode 設定 (GUI の起動) から効く */
bool ge_mode = (d->settings.ge & TRI_GE_BASE) && (m.bpp == 8 || (m.bpp == 16 && (d->settings.ge & TRI_GE_D565)));
if (d->settings.no_accel || m.bpp == 24 || (d->settings.ram_fallback && !ge_mode)) m.flags |= TRI_MODE_NOACCEL;
/* T/trident_draw.h — struct tri_draw に足す欄 (device・layers・surface・ram = RAM の像は今のまま)。bind_screen で 0 に */
    u32 mode_id;                               /* bind した mode (m->id)。bind は mode 設定の前に来る */
    struct tri_vram_block block;               /* V (TRI_VRAM_2D、pitch×h、整列 pitch×8) */
    struct tri_surface v; GfxSyncCtx *vsync;   /* V の面 (off=block.off、pitch=表示面と同じ) と V 宛の行書き */
    struct { u16 l, r; } stale[TRI_HEIGHT];    /* 行ごと: V が新しく RAM が古い画素の範囲 [l,r)。480 行 = 1,920 B */
static bool v_get(struct tri_draw *t)          /* T/trident_draw.c。V を取る 1 か所。呼ぶのは check_native が HW と答える直前だけ */
{
    struct trident_device *d = t->device; if (t->block.allocated) return true;
    if (!d->accel.initialized || d->draw || t->mode_id != d->mode.selected.id ||
        t->surface.cpp != d->mode.display.cpp || d->mode.display.pitch != d->accel.pattern_location) return false;
    if (tri_vram_alloc(d, &t->block, TRI_VRAM_2D, d->mode.display.pitch * t->surface.height,
                       d->mode.display.pitch * 8)) return false;
    if (v_start(t)) return true;   /* t->v を作る → tri_v_sync_bind → RAM の像の全面を V へ行書き → d->draw = t */
    v_drop(t, false); return false;            /* 失敗は取った物を返して SW へ。故障の注入試験は足さない */
}
static void v_drop(struct tri_draw *t, bool pull); /* pull なら全行を v_pull → gfxsync_unbind(vsync) → tri_vram_free → d->draw = NULL */
static int v_pull(struct tri_draw *t, const struct gfx2_rect *r); /* r と各行の stale の [l,r) の重なりを 4 B 単位で RAM へ引く (実機の MMIO の経路は LFB を直に 32 bit で読み、ほかは trident_read32)。stale の区間全体を引いた行だけ空にする。v_mark(t, r) は r の各行の stale に [x, x+w) を足す */
static int check_native(void *ctx, const struct gfx2_exec *ex, u32 *how)
{
    struct tri_draw *t = ctx; const GFX2_Op *op = ex->op; u32 need, f = op->flags & ~GFX2_F_CLIP, ones = t->surface.cpp == 1 ? 0xffu : 0xffffu;
    *how = GFX2_HOW_NOSUPPORT;                                 /* 外れたら HAL の SW (rows)。今と同じ道 */
    if (!ex->dst || ex->dst->role != GFX2_ROLE_DRAW) return 0;
    if (op->op == GFX2_OP_FILL && !f) {                                                             /* S1 */
        if (op->rop == GFX2_ROP_PATCOPY && ones == 0xffu && op->fg.v >= 256) return 0;  /* INVAL で断るのは今の HAL (H/plan_actual.c gfx2_plan_route) */
        need = TRI_GE_FILL;                                    /* FILL・LINE の rop は 16 種とも pattern_rop に有る (H/plan_actual.c fields) */
    } else if (op->op == GFX2_OP_FILL && f == GFX2_F_PAT && ex->pat->kind == 1 &&
               t->device->accel.pattern.allocated && ex->pat->fg.v <= ones &&
               ((ex->pat->bg.x & GFX2_CX_TRANSPARENT) || ex->pat->bg.v <= ones)) need = TRI_GE_PATTERN; /* S6: 柄の領域と、前景・背景の色の幅 */
    else if (op->op == GFX2_OP_COPY && ex->src == ex->dst && !f && tri_rop_index(op->rop, true) >= 0)
        need = TRI_GE_COPY;                                                                         /* S2 */
    else if (op->op == GFX2_OP_COPY && ex->src == ex->dst && f == GFX2_F_SRCKEY &&
             op->skey.v == op->skey.x && op->skey.v < ones) need = TRI_GE_SRCKEY;                   /* S7: 範囲鍵・全 1・幅を越える鍵・DSTKEY・両鍵・F_PAT は SW */
    else if (op->op == GFX2_OP_LINE)  /* 切り抜きで切れる線は見える所だけを描く (TRIDENT_2D_DESIGN §2-5) */
        need = (op->sx == op->dx || op->sy == op->dy) ? TRI_GE_LINE_HV : TRI_GE_LINE_BRES;          /* S3・S4 */
    else return 0;
    if ((t->device->settings.ge & need) && v_get(t)) *how = GFX2_HOW_HW;
    return 0;
}
static int run_native(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changed)
{   /* 座標は ex->clip (sys/dev/video/cirrus/cirrus_draw.c run_native と同じ)。同じ submit の中で check → run なので V は必ず有る */
    struct tri_draw *t = ctx; struct trident_device *d = t->device; const GFX2_Op *op = ex->op;
    struct gfx2_rect r = ex->clip; int rc; u32 off, ones = t->surface.cpp == 1 ? 0xffu : 0xffffu;
    if (op->op == GFX2_OP_FILL && !ex->pat)
        rc = tri_fill(d, &t->v, r.x, r.y, r.w, r.h, op->fg.v, tri_rop_index(op->rop, false));
    else if (op->op == GFX2_OP_FILL) {         /* S6: 毎回 upload。ex->pat は実行時の柄を指す (H/submit.c run_one) */
        const struct gfx2_pattern *p = ex->pat;
        rc = tri_pattern_upload(d, p->mono, &off);
        if (!rc) rc = tri_pattern(d, &t->v, off, r.x, r.y, r.w, r.h, p->fg.v,
                                  (p->bg.x & GFX2_CX_TRANSPARENT) ? -1 : (i32)(p->bg.v & ones), tri_rop_index(op->rop, false));
    } else if (op->op == GFX2_OP_COPY) {       /* S2・S7 */
        int sx = op->sx + r.x - op->dx, sy = op->sy + r.y - op->dy, key = op->flags & GFX2_F_SRCKEY;
        rc = tri_copy_direction(d, (sx < r.x && sy == r.y) ? -1 : 1, sy < r.y ? -1 : 1);   /* 毎回。向きは G:263-264 */
        if (!rc) rc = tri_copy(d, &t->v, &t->v, sx, sy, r.x, r.y, r.w, r.h, tri_rop_index(op->rop, true), key, op->skey.v);
        if (!rc && key) rc = tri_sync(d);      /* S7: OPERMODE の DST_ENABLE を戻す 1 回。tri_copy・tri_clear_sync は手本のまま */
    } else rc = v_line(t, op, &r);             /* S3・S4: 下の式。r に始点と終点の外接矩形を返す */
    if (rc) return OS32_ERR_IO;                /* HAL が adapter の喪失にする */
    /* 8 bpp の柄なし PATCOPY の FILL が GFX2_SW_ROW_BYTES 画素以下なら RAM にも塗り、stale は変えない。ほかは v_mark(t, &r) */
    changed->rect(changed->ctx, &r); return 0;
}
/* v_line: l = gfx2_px_line_init(op->sx - op->dx, op->sy - op->dy) (lib/gfx2_pixel.h gfx2_px_line_init)。l.major == 0 は何もせず 0。octant = (l.xmajor ? 0 : 1) | (l.sx < 0 ? 2 : 0) | (l.sy < 0 ? 4 : 0)。
 * tri_line_setup(d, op->fg.v, -1, tri_rop_index(op->rop, false), 0); tri_line(d, &t->v, op->dx, op->dy, l.major, l.minor, l.minor - l.major, l.major, octant, 0, 0);
 * minor == 0 は tri_line が軸平行の枝 (accel.c tri_line) を通る。SW は error > 0 で進む (2×minor−major から)。GE は SRC の増分を内部で 2 倍にし、レジスタの値から始めて 0 以上で進む [実機 Ra266 2026-12-22 の gfx2_ge line の記録 (傾き 5 種の段の番号と不一致の数) と合う式。手本の呼び方だけでは分からない]。最初の値は ge_dim が 1 引いて 2×minor−major−1。 */
```
| 境目 | 契約 |
|---|---|
| 正の画素 | V が生きている間は V が正、RAM は「stale でない画素は V と同じ」。V が無い時は RAM が正 (今の main)。 |
| rows の書き | RAM へ (今のまま)。V が有れば同じ矩形を gfxsync_write_rows(t->vsync, …) で V へも。stale は触らない (後で V から引けば書いた分も入る)。 |
| rows の読み | V が有れば先に v_pull(t, r)、その後 RAM から (今のまま)。下絵・READBACK・親の退避は全部ここを通る。 |
| 確定 (present) | V が有り COPY の bit が立つ時 (S2): tri_copy_direction(d, 1, 1) → tri_copy(V → d->mode.display、同じ矩形、rop 番号 3、鍵なし)。そうでなければ V が有れば矩形を v_pull してから今の tri_transfer (RAM → 表示面)。front_row は今のまま (CPU)。 |
| V 宛の同期 (tri_v_sync_bind) | trident_sync_bind と同じ鍵・sync_read・wait_port、va = lfb + v->off、**read32 = NULL**、flush は表示面の物。gfx2_sync_publish はしない。今の設定 (assets/gfx/sync.cfg pci:1023:*) は SHADOW・flush=NONE。ctx は 4 本のうち 2 本目 (sys/hal/gfx/sync/sync_bind.c gfxsync_bind)。 |
| 解放 (trident_draw_release) | V が有れば v_drop(t, false) の後、今の解放。 |
| 同じ画素 | GE が出す画素 = HAL の SW (H/sw_fill.c・sw_rop.c・sw_copy.c・sw_line.c・sw_ckey.c) が同じ命令で出す画素。host は fake GE、実機は gfx2_ge (§7)。合わない機能は bit を立てない。 |

## 4 同期・mode の切替・引き継ぎ・戻る道
| 相手 | 決まり |
|---|---|
| CPU と GE の順 | 待ちは手本と同じく命令の出口 (tri_fill・tri_pattern・tri_line は tri_sync、tri_copy は tri_clear_sync)。出口で必ず idle なので、V・表示面への行書き、v_pull、front_row の前に新しい待ちは足さない。遅延の待ちは作らない。GE の TIMEOUT は今の規則どおり adapter の喪失 (H/submit.c run_one) で、その後の復帰は作らない。 |
| カーソル | HW カーソルは別の塊と別のレジスタ。発行済みで画像のページ番号と色の世代が同じなら座標だけを書く (T/layer_cursor.c の same_cursor)。8 bpp で色の世代が替われば色番号も確かめ直す。SW カーソルに落ちた時は層の行になり、rows(読み) → 合成 → front_row (CPU)。GE の確定はその行を通らない (H/layer_present.c layer_present)。 |
| 親 → 子 → 親 | 親の退避は解放の前の rows(読み) (sys/hal/gfx/gfx_core.c capture_parent) で stale が引かれる → 解放は v_drop(引かない) → 子は RAM で bind、最初の該当の命令で V → 親の戻しは rows(書き) (sys/hal/gfx/gfx_core.c restore_packed_parent・restore_parent)。条件は「今の mode で V が取れる」だけ。 |
| mode 切替 | HAL の順は「次を bind → mode 設定 → 旧を解放」(H/modeset.c gfx2_mode_set)。tri_hal_mode の塊の検査 (T/backend_trident.c tri_hal_mode) の直前で trident_draw_drop(&device, true) (引く。失敗して旧が残っても RAM が新しい)。次の DRAW は切替の後の最初の該当の命令で V を取る。 |
| CUI へ戻る・leave・close | HAL が先に DRAW を解放する (gfx_core.c begin_display・stop_display)。return98 (T/lifecycle.c return98 の tri_sync の後) は残っていた時のための trident_draw_drop(d, false) (引かない、I/O なし)。 |
| 戻る道 | `tri ge mask <10 進>` (§7) でその bit を落とすと、次の命令から check_native が NOSUPPORT を返して HAL の SW。V と他の機能はそのまま。COPY を落とすと確定は RAM からの行書き。BASE は CUI でだけ変えられる (GUI 中は BUSY)。親の退避と復元で pitch・面の長さを一致させるため。BASE の変更は次の GUI の起動から効く。mask は再起動で既定 (TRI_GE_DEFAULT) に戻る。 |

## 5 段の表
TH-1 以降の線と柄の条件、動画の層に V を返す手順は [2D 設計](TRIDENT_2D_DESIGN.md) §2・§3 を参照。既定は 31、全機能の試験は mask 255。

各段は main に入っていて TRI_GE_ALL は 255。既定に無い bit の挙動は段の前と同じ (S1〜S4 の今の既定は §7-1)。S1 の上限 2 MiB だけは bit に依らず効き、動画の面も 2 MiB の下に取られる。止まれる区切りは各段の取り込みの後で、S1 は土台のコミットだけでも切り分けられる (実機の mask 1)。実機合格のたびに PM が TRI_GE_DEFAULT へ bit を足す (1 行 + 票) と、その機能が製品の既定になる。行は見積もり。
| 段 | bit | ファイルと足す行の目安 | 利用者から見える確かめ |
|---|---|---|---|
| S1 土台 + 2 MiB + V + 塗り | 1・2 | 取り込みは 1 段、コミットは 2 つ。**土台**: T/trident.h (+14)、T/backend_trident.c (+7: prepare の 2 行と仮の pitch)、T/mode_640.c tri_mode_prepare (+2)、sys/include/tri_command_contract.h (+1: TRI_TEST_GE_MASK = 11、版は上げない)、T/diag/trident_command_test.c (+10)、userland/shell/cmd_tri.c (+8)。**V と塗り**: T/trident_draw.h (+8)、T/trident_draw.c (+120)、T/accel.c (+9: tri_rop_index)、T/present.c (+14: tri_v_sync_bind)、T/backend_trident.c (+1)・T/lifecycle.c (+1) の drop、userland/diag/pc98/gfx2_ge.c (新設 約 180) と登録 6 か所 (§6)、試験 (約 520)。製品は約 195 行 | mask 1 の GUI の起動・窓・端末・子の往復・CUI への戻りが今と同じ。mask 3 で `gfx2_ge fill` が PASS、gshell の塗り・枠 (userland/gshell/src/gx.rs hline・vline・rect) が今と同じ |
| S2 写し + 確定 | 4 | T/trident_draw.c (+30)、gfx2_ge (+40)、試験 (+90) | 窓を掴んで動かして離した後 (userland/gshell/src/movecopy.rs copy_valid)・mdview のスクロールが今と同じ、`gfx2_ge copy` が PASS |
| S3 軸平行の線 | 8 | T/trident_draw.c (+28: LINE の枝・v_line)、gfx2_ge (+25)、試験 (+60) | hello_gfx・bench の縦横の線が今と同じ、`gfx2_ge hv` が PASS |
| S4 斜めの線 | 16 | T/trident_draw.c (+2: bit の分け。式は S3 の v_line)、gfx2_ge 8 象限 (+30)、fake と試験 (+70) | gshell の閉じるボタンの × (userland/gshell/src/chrome.rs line_in) が今と同じ形、`gfx2_ge line` が PASS。合わなければ bit を立てない |
| S5 565 | 32 | T/trident.h (+1: tri_vram_state に ledger_bytes)、T/vram.c (+6: ledger_bytes = tri_vram_display_max_bytes を 1 回だけ = 1,228,800、first_off = その mode の表示面の終わり pitch×vd)、configure の 2 か所 T/lifecycle.c client_init・T/backend_trident.c tri_hal_mode を ledger_bytes に (各 1 行)、mode の式 2 か所 (+2)、gfx2_ge の 565 (+15)、試験 (+70) | `gfx2_ge all 565` が PASS、その間の画面の目視 (gfx2draw に 565 の引数は無い) |
| S6 単色 8×8 柄 | 64 | T/trident_draw.c (+18)、gfx2_ge (+40)、fake と試験 (+80) | 今の使い手は居ない (基準により作る)。`gfx2_ge pat` の絵と合否 (§10 の 1)、GUI の絵が今と同じ |
| S7 SRCKEY の写し | 128 | T/trident_draw.c (+10)、gfx2_ge (+45)、fake と試験 (+70) | 今の使い手は居ない (鍵つき COPY の元は SYSMEM の絵、userland/lib/gfx/v2/sprite.c gfx2_draw_sprite_put)。`gfx2_ge key` が PASS、GUI の絵が今と同じ |

`tri ge mask <10 進>`: cmd_tri.c は tri_number で読み (16 進の解析は足さない)、trident_command_call は checked_ops の後・drawable の検査 (T/diag/trident_command_test.c trident_command_call) より前で `o->context` の settings.ge に書く (MMIO なし、CUI でも受ける。module は起動時に prepare 済み、sys/platform/pc98/kernel.c trident_module_load)。TRI_GE_ALL の外の bit は INVAL。kdebug の import・貸出表 (TridentDiagnosticOps) は変えない。
`gfx2_ge <fill|copy|hv|line|pat|key|all> [565]` (手本 userland/diag/gfx2_rh.c、CUI から起動、gfx2_draw_enter): 同じ命令を DRAW (gfx2_screen_surface の GFX2_ROLE_DRAW) と同じ大きさの SYSMEM の面へ出し、READBACK 同士を全画素で比べる。各例 8 回。**gfx2_check_actual が HOW_HW の時だけ合否**を出し、違えば `SKIP how=<n>` と明示する。照合の直前に FILL ROP 0xAA (D のまま) を全域へ出して stale にし、矩形の外側も V から読む (FILL の bit が立っている事が前提。§7 の mask は積み上げ)。不一致は `gfx2_ge pixel fn=<名> case=<n> x= y= want= got=`、終わりに `gfx2_ge PASS|FAIL|SKIP`。

## 6 段ごとの試験と変異・触る検査
置き場: 本体 tests/gfx/<id>.py (手本 gfx2_trident_draw.py)、fixture tests/support/fixtures/gfx2/ (新設 gfx2_trident_ge.c と fake GE の trident_ge_fake.c/.h)、登録 tests/registry.toml (新しい検査 `gfx2_trident_ge`、spec はこの確定稿を置く docs のパス)。fake GE は io の write8 を差し替える形 (tests/support/fixtures/gfx2/gfx2_trident_draw.c count_command の count_command と同じ) で、GE_COMMAND (0x2124) の書きで記録済みのレジスタから fake の VRAM (2 MiB、trident_device_fake.h の TRI_FAKE_REAL_BYTES) に実行する。期待は H の gfx2_sw_select を同じ命令で RAM の像に実行した結果。settings.ge は診断の表の context から入れる。
| 段 | 試験 | 変異 (2〜3 本) |
|---|---|---|
| S1 | (条件) ge=0 は全 mode が今の pitch・GE 初期化なし・NOSUPPORT。BASE だけは 8 bpp が pitch 1024・GE 初期化・V は取らない。565・XRGB は今の道。どの塊も 2 MiB の下。mask の未知の bit は INVAL (tri_cui)。(画素) FILL の ROP 16 種と clip つきが SW と一致、LFB の読みは stale の [左,右) だけ、rows(書き) は RAM と V の両方、GE → 部分の rows 書き → 読み、確定の後の表示面 = DRAW、INDEX8 の PATCOPY で fg≥256 は INVAL のまま。(寿命) mode 切替が BUSY にならず RAM が新しい、解放で塊が残らない、重ねの解除後に下絵 = DRAW | ROP の番号違い (tri_rop_index の表を取り違える)、clip 無視 (ex->clip でなく op の矩形)、v_mark を省く |
| S2 | 重なる写し 4 向き × ROP 2 種 (SRCCOPY と D に依る 0x66) が SW と一致、clip で欠けた時の元の座標、copy_rop に無い ROP (0xCA) は NOSUPPORT、確定は GE の写し 1 回で LFB の CPU 書き 0、層の行は CPU のまま | 向きを固定、確定の向きの設定を省く、元の clip のずらしを省く |
| S3 | mask 0・1・3・7 は線が SW、15 は軸平行線を GE へ。4 向き × 長さ 1・2・29、16 ROP が SW と一致 (終点を除く)、長さ 0 は何もしない。実機の hv は端から端も比較 | 長さを 1 多く、逆向きの起点の補正 (accel.c tri_line) を省く |
| S4 | 8 象限 × 傾き 4 種 (長辺 29 の誤差 0 を含む) が SW と一致。切り抜きで切れる線は [TRIDENT_2D_DESIGN](TRIDENT_2D_DESIGN.md) §2-5。GE の増分の 2 倍と同点の進み方は実機の記録で決めた (§3 の v_line) | 誤差項を ±1 ずらす、YMAJ を落とす |
| S5 | 565 で V が取れ表示面と重ならず終わりが 1,998,848 B、mode を替えても configure へ渡る長さは 1,228,800 B (切替が落ちない)、INDEX8 の V も 2 MiB の下 | first_off を固定のまま、configure に first_off を渡す |
| S6 | 位相 8×8 (起点を 8 通りずらす)、透明、1 回の submit に柄 2 つ、色柄は NOSUPPORT | 整列 pitch×8 を外す、upload を省く |
| S7 | 鍵と一致・不一致の画素、鍵の次の無鍵 COPY、範囲鍵・全 1 の鍵・DSTKEY は NOSUPPORT | 鍵の後の tri_sync を省く、範囲鍵を通す |

- gfx2_ge.c のビルド登録 (gfx2_rh.c の登録を全部引いた。6 か所): build/programs.mk DEFINE_TEST(gfx2_rh) の隣に `$(eval $(call DEFINE_TEST,gfx2_ge,$$(GFX2_OBJ),,userland/diag))`、build/targets/x86-pc98.mk gfx2_rh.c の並びに `userland/diag/pc98/gfx2_ge.c`、build/sources/ownership.mk OWN_COMPILE の隣に `OWN_COMPILE += userland/diag/pc98/gfx2_ge.c|pc98`、build/app.conf gfx2_rh の隣に `userland/diag/pc98/gfx2_ge 84 2097152 gfx`、userland/deploy.yaml gfx2_rh.bin の隣に 1 件 (/usr/bin/、tags は test)、tests/registry.config_sources.toml (2 か所。手で書かず `python3 -B -m tools.ci.config_sources` で作り直す)。tools/ci/replay/move_map.json は過去の移動の記録なので足さない。
- 触る既存の検査 (2026-12-22 に os32-touched-checks で引いた。実装段で引き直す): T の変更で gfx2_trident_draw (変異 tri_draw_pool・tri_draw_hw の目印 `.pool=GFX2_POOL_SYSMEM`・`*how = GFX2_HOW_NOSUPPORT` を残す)・gfx2_trident_layer・gfx2_trident_route・gfx2_handoff_devices・tri_cui の 5 本と、gfx2_candidate_window・gfx2_layer_dac・gfx2_layer_park・ra266_bwce・gfx2_layer_module_inputs、構造の c_dialect・include_layers・link_layers・gfx_provider_boundary・gfx2_r1_retired・x86_pcat_common_compile。診断の 3 ファイルで ring3_instructions。gfx2_ge の登録で build_sources・deploy_generation・diag_wait・src_owner・gfx2_gfxdiag_image・gfx2_mpeg_children・gfx2_mpeg_export・in2_diag_host・ppc_hdd_install_7450。上限 2 MiB は動画・カーソルの塊の番地の期待を動かし得る (gfx2_trident_layer・gfx2_layer_dac)。
- 週次専用の行 (実装者は回さず PM に報告): T の変更で kdebug_display (pc98)・trident_sync (pc98)。gfx2_ge の登録で collection_contract_regress (local)・mucom88_player・opna_rhythm_pack・usb_stat (pc98)・ppc_install_media (powermac)。
- 関門: 実装者は pc98 の `make all` と触った検査を変異つきで、PM が CI。NP21/W で確かめられない事: NP21/W に Trident は無いので、GE の画素・V の配置・pitch 1024/2048 の表示・mask の効き・斜線の同点・柄の透明と位相・SRCKEY の向き・2 MiB の上限の効きは全部実機だけ。pc98emu は既定の後端の GUI のスモーク 1 本 (H は 0 行)。受入は実機。

## 7 実機の手順 (Ra266、KDEBUG の像、ノートに頼む)
前提: 像を更新 → `gfxmode trident` → `reboot`。mask は CUI で打つ (BASE は GUI の起動で決まる)。`tri ge mask N` の成功は `tri: test=11 rc=0 reply_rc=0`。
| 段 | コマンドの順 | 判定 |
|---|---|---|
| S1 | CUI `tri ge mask 1` → GUI を起動して目視 → CUI に戻る → `tri ge mask 3` → `gfx2_ge fill` → GUI を起動して目視 → CUI `tri ge mask 0` → GUI | mask 1: 起動・窓・端末・子の往復・CUI への戻りが今と同じ (違えば BASE を立てない = 全段が止まる)。gfx2_ge: 全例 PASS (SKIP は不合格扱いで原因を見る)。mask 3 の目視が今と同じ。mask 0 で今の道に戻る |
| S2 | `tri ge mask 7` → `gfx2_ge copy` → GUI: 窓の移動、mdview のスクロール、SW カーソルの上での窓の移動 | PASS、目視で今と同じ |
| S3 | `tri ge mask 15` → `gfx2_ge hv` → GUI: hello_gfx・bench | 同上 |
| S4 | `tri ge mask 31` → `gfx2_ge line` → GUI: gshell の × | 8 象限とも PASS。不一致なら x・y・want・got を票に書き、bit を立てない |
| S5 | `tri ge mask 63` → `gfx2_ge all` (V の置き場が動くので 8 bpp も測り直す) → `gfx2_ge all 565` → GUI (カーソルの形・窓の移動・子の往復) → mask 31 で `gfx2_ge fill 565` が SKIP | PASS。gfx2_ge は画面に出さない (present しない) ので、565 の絵の目視は `gfxmode test 16` で行う |
| S6 | `tri ge mask 127` → `gfx2_ge pat` (位相・透明・柄 2 つ) | §10 の 1 の決めに従う |
| S7 | S6 より先に実施するため `tri ge mask 191` → `gfx2_ge key` → `gfx2_ge key 565` (S≠D の 3 組、一致・不一致) | PASS。合わなければ bit を立てず §2 の 7 を「作らない (実機の不一致)」に書く。向きの表は作らない |

- 通った bit だけ PM が TRI_GE_DEFAULT に足す。不具合の見つけ方: gfx2_ge の不一致、または利用者の絵の乱れ → `tri ge mask` でその bit だけ落として消えるかで機能を特定し、§2 のその行を「作らない (実機の不具合)」に書き換えてログの場所を票に書く。終わりは `gfxmode geforce` → `reboot`。

### 7-1 実機の結果 (Ra266、2026-12-22、main ea0b685・fbffc68・ef65fa6)
- TH-1〜3 の追加確認は `gfxdiag ge` で 8・16 bit の柄・鍵・切れた線を mask 255 と 63 で比べる。32 bit は SW 比較。実機での採否は [2D 設計](TRIDENT_2D_DESIGN.md) §7 に従う。
| 段 | 画素 (gfx2_ge) | GUI の目視 (カメラ) |
|---|---|---|
| S1 土台 (mask 1) | — | mask 0 と同じ |
| S1 塗り (mask 3) | PASS (105 秒) | 正常 |
| S2 写し (mask 7) | PASS (109 秒) | 窓の移動 (GRPH+SPACE)・重ねて閉じる・端末、正常 |
| S3 軸平行の線 (mask 15) | PASS (146 秒) | hello_gfx、正常 |
| S4 斜めの線 (mask 31) | 最初は FAIL 104/160 (増分を 2 倍で渡していた)。直しの後は 160/160 で PASS、`gfx2_ge all` も PASS (ef65fa6) | 端末・窓の移動・重ねて閉じる・Start・hello_gfx、正常。× の 1 画素の形はカメラで見分けられず未確認 |
| S5 565 (Ra266、main 12c3443、2026-12-22) | `gfx2_ge all 565` PASS (586 秒、line 160/160)、8 bpp の all も PASS | その後の GUI 正常、565 の絵の目視は未確認 |
- **既定は 31** (塗り・写し・軸平行と斜めの線、8 bpp。ユーザー「両方OK」2026-12-22)。565 (bit 32) は実機の結果を見てから。`tri ge mask 0` で今までの道に戻る (再起動で既定へ)。`tri` は kdebug が動く像の CUI だけの命令なので、`KDEBUG=0` の時は `kdebug on` → 再起動してから切るか、`gfxmode` で別の後端に替えて再起動する。
- 98 の文字の面の化け: VRAM の後ろの方に絵がある時に、98 へ戻ると偶数の升が画素の値に化ける (GE 無しの 16 bpp でも出る。書き手は未特定)。経路の出入りで退避・書き戻しをして、mask 0・1・3 と tri mode 3・5 で化け 0 を確かめた (fbffc68)。

## 8 作らない物と、別の票へ送る物
- 作らない (手本が外す・手本に無い): 破線、色 8×8 柄、CPU からの 1 bpp 展開、HW クリップ、planemask、画素の持ち込み・読み戻し・拡縮・α・ROP4、DSTKEY、flip (手本に裏面の使い方が無い。2026-12-12 の「8 bpp から実の flip を足す」は取り下げ — ユーザーへの報告に 1 行)。
- 作らない (確定・前提外・不要): 32 bpp の GE (V が入らない)、V の確保失敗の故障注入、TIMEOUT の後の復帰、遅延の待ち、速さの見積もりと測定、`tri ge` の照合命令と診断用の VRAM の塊、`tri present` の手順、cpu32 の条件の 1 行、return98 での引き戻し、VRAM の上限だけの段 (S0)、Trident 専用の GfxBackendV2 と段 E0〜E8。
- 動画の層との VRAM の取り合い: 層は塊を試す時と確保する時に `trident_draw_drop` で V を RAM に戻して譲る ([2D 設計 §3](TRIDENT_2D_DESIGN.md#3-v-と動画の層の取り合い))。
- 別の票の後の段: 窓の面を VRAM に持つ (画面の外の面、§2 の 11)。dirty と rows の速さは別の票。

## 9 像と常駐の予算
- カーネルの像は 0 (H・resources.c・kdebug の import は触らない)。trident.mod は今 44,724 B (12-18 の手元の build)、S1 で +1.5 KiB 前後、S7 までで +3.5 KiB 前後の見積もり。kdebug.bin (今 137,796 B) は mask の数行、shell は cmd_tri の数行。各段の最初と最後に size を測る。媒体は gfx2_ge.bin を /usr/bin に 1 本 (gfx2_rh.bin が 53,632 B なので同程度)。
- 常駐の RAM: bind ごとに stale 1,920 B と欄 約 48 B (RAM の像・CLIENT は今のまま。BASE で CLIENT の pitch が 1024/2048 B になるが、台帳の長さ 1,228,800 B の中)。VRAM: V が生きている間 +491,520 B (INDEX8) / +983,040 B (565)。

## 10 採否と合わなかった所
1. **採否 #17 と S6 (柄)**: 「gfx2_ge は gfx2_check_actual が HOW_HW の時だけ合否を出す」は、F_PAT の命令では成り立たない。gfx2_check_actual は空の柄で計画を作り (H/extended.c gfx2_check_actual)、gfx2_prepare_actual が kind==0 の F_PAT を INVAL で返す (H/plan_actual.c gfx2_prepare_actual)。S1〜S5・S7 の命令 (無柄の FILL・COPY・LINE・SRCKEY の COPY) は当たらない。本文は採否どおりに書いてあり、そのままだと `gfx2_ge pat` は HW かどうかを公開 API から確かめられない (how を見ずに比べると、bit 64 が落ちていても SW 同士で PASS する)。H を変える・観測を足すのは採否に無い仕組みなので決めていない。S6 を出す前に PM の判断が要る。
