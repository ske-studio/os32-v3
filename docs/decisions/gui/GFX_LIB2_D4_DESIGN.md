# gfx-lib2 詳細4　動画面・拡縮　第6稿

> 出所: gfx-lib2 の d4/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-11)** — 2026-12-05 の版が確定 (fixture 先行) (境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。2026-12-11 に、K1c・K1a・K1b・L0 と詳細3 の段 A・B-1 が入った後の main（5868cf5cd）に合わせて埋め直した（末尾の「今の main への埋め直し」）。承認と確定は 2026-12-05 の版に対する物。2026-12-06 の版は sol のレビュー r1〜r4（要修正）の直しと同じ日のユーザー決定 3 件を反映した物。同じ日に sol の照合 r1（要修正。P1 6・P2 6）と r2（要修正。P1 2・P2 5）の直しを入れた（末尾の「照合 r1→r2 の変更」「照合 r2→r3 の変更」）。2026-12-11 の埋め直しは確定 (2026-12-11、sol 照合 3 回)。

基点 main 3e9748338（2026-12-11 の埋め直しは main 5868cf5cd で確かめた）。段0は [公開 ABI・内部の表・不変条件](GFX_LIB2_DESIGN.md)、境目は [境目の表 v4](GFX_LIB2_SHARED.md)。

## r5→r6 の変更

- 4b の動画ヘッダ、コピー、部品 ABI、照会番号、GX 同期を [境目の表 v4](GFX_LIB2_SHARED.md) の行参照にした。
- 4a の前に host fixture と変異だけの段を置き、旧失敗 fence と新故障が重なる呼出しを対照にした。
- 5c の snapshot 割当先、4b に追従する既存検査を明記した。
- 現行 fence.c の公開 wait と refresh の欠けを台帳候補に分けた。

対象は PLAN_DETAILS の14・16。詳細3の転送・量子化と詳細1・2の DRAW/rows を使い、詳細5に標本化と snapshot、詳細6に Frame の型と動画面の割当を渡す。

> 完了の基準案　5入力の有効25組を能力照会→実面照会→実行で照合し、両機種で同じ既知フレームから同じ論理画素を得る。無効な最終 plane、部分 present を独立した fixture で判別する。

## 1　実物と設計の境目

以下の V は sys/hal/gfx/v2、H は sdk/include/os32/os32_gfx2.h、GF は sys/dev/video/geforce、U は userland/lib/gfx/v2。新しい名前は §2 以降で「新設」とした型・欄・数式・照会番号。W は段0の unsigned long、I は int、各4B。

|基点にある物|使う境目|
|---|---|
|sdk/include/os32/os32_gfx2.h（GFX2_OP_STRETCH・GFX2_F_FILTER・GFX2_FMT_PLANAR4・GFX2_Op・GFX2_SurfaceDesc・gfx2_check_op・gfx2_submit）。STRETCH の FILTER は1 bit、YUY2=9/UYVY=10、GFX2_Op は80B。GFX2_SurfaceDesc は単一 pitch/bytes。|raw の既存命令を維持。複数 plane と3番目のフィルタは新設動画 payload に載せる。|
|sys/hal/gfx/v2/surface.c（gfx2_surf_get・gfx2_surf_new・gfx2_surf_destroy・gfx2_surface_create・gfx2_surface_desc） の gfx2_surf_get/new/destroy、gfx2_surface_create/free/desc。sys/hal/gfx/v2/gfx2_int.h（gfx2_surf・GFX2_OWNER_SCREEN） は sid・世代・backing の所有者。sys/hal/gfx/v2/caps.c（gfx2_caps_from_v1） と sys/dev/video/geforce/gf_v2_ops.c（caps） は packed 面の集合。|各 plane に既存の packed 面を1枚割当て、動画命令中はセルのバイト列として扱う。単一 cpp の式に420全体を渡さない。|
|sys/hal/gfx/v2/plan_actual.c（gfx2_range・surface・gfx2_plan_actual） の USER 範囲・owner・view・転送寸法、sys/hal/gfx/v2/gfx2_int.h（gfx2_cpu_begin・gfx2_surf_quiesce） の gfx2_cpu_begin/end・gfx2_surf_quiesce、sys/hal/gfx/v2/lock.c（gfx2_lock・gfx2_unlock） の gfx2_lock/unlock。|全 operand を先に検証。時系列の完了には既存 fence と CPU 所有移行を使う。動画照会は待ちや lock 取得を行わない。|
|sys/hal/gfx/v2/sw_stretch.c（sample・blend・gfx2_sw_stretch） は422の偶奇、中心座標、8 bit 重み、2段の丸め。sys/hal/gfx/v2/format.c（gfx2_px_read・gfx2_px_write・gfx2_from_argb・gfx2_yuv_argb） は LE の packed 画素、量子化、整数 YUV→RGB。|422→対応 RGB の最近傍・双線形の採色・補間が一致する。同形式 nearest の raw コピーと INDEX8 の量子化は別経路（sys/hal/gfx/v2/sw_stretch.c（gfx2_sw_stretch）、sys/hal/gfx/v2/format.c（gfx2_from_argb））。packed 動画セルの隙間・上位バイトを色変換で消さない。|
|sys/dev/video/geforce/gf_v2_ops.c（caps・supported_surface・check・emit） と sys/dev/video/geforce/accel_scale.c（gf3_scale_emit） は形式制約のある SIFM。STRETCH が exact から外れる。sys/dev/video/trident/video.c（tri_video_query） は表示用 YUY2。|GF の RGB 加速、Trident の表示 hook を厳密 VIDEO_BLIT の now_hw に算入しない。|

### x86 と PowerPC

PC-98 の提供者列は sys/platform/pc98/gfx_selector.c（g_backend_list）、PowerMac の表示は sys/dev/video/of_fb/backend_of_fb.c（saved・of_fb_bind）。画面の提供者を選んだ後は、SDK→同じ拡張口→共通 HAL の planner・整数標本化→現 DRAW の転送→部分 present。機種別の動画面 API は増やさない。画素バイト順は両 CPU とも sys/hal/gfx/v2/format.c（gfx2_fmt_info・gfx2_px_read・gfx2_px_write） に従う。可変 DAC と of_fb の固定 CLUT は詳細2の論理色で照合する。
sys/dev/video/of_fb/of_fb_v2.c（shim_caps） は提供者の fmt_surface を INDEX8 に制限する。通常 S の形式は、詳細3 の段 C-2 が pool 別にした後の形を使う（sys/hal/gfx/v2/surface.c（gfx2_surf_new）。SYSMEM は提供者の caps に依らず形式 1..8、VRAM・GART は提供者の caps。公開の caps の和は sys/hal/gfx/v2/caps.c（gfx2_caps） が作る）。動画のセルの 3 形式（INDEX8・RGB565・XRGB8888）はその中にあり、全機種の S で作れる。4a は形式の判定に触らない。寸法の上限（caps の max_w・max_h・max_pitch と pitch_align）はVRAM・GART だけに掛かり、SYSMEM には掛けない。V/G の割当には元の装置集合を使い、scan の判定（fmt_scanout、of_fb の mode/scanout は INDEX8）も今のまま触らない。

### 10de:0221 の能力の出所と採否

E は envytools f102b82、X は xf86-video-nouveau 4ee596fb3a3f、N は xf86-video-nv 8234bce（E は MIT、X・N はファイル別）。E/docs/hw/pciid.rst:561 と gpu.rst:93,221、N/src/nv_driver.c:325 により AGP 6200 = 0221 = NV44A、Curie の選択は X/src/nv40_exa.c:572–590。NVIDIA 製品表 p.1 の AGP GeForce 6200 列はForceWare v158.18 以降の製品単位で、同じ6200名の別 PCI ID もある（E/docs/hw/pciid.rst:527,1769）。行名だけで0221の物理能力を立てない。[NVIDIA PureVideo Support Table](https://www.nvidia.com/docs/CP/11036/PureVideo_Product_Comparison.pdf)
X/src の引用ファイルの頭書きは nv40_exa.c:1–21 と nv_accel_common.c:1–21 がそれぞれ Ben Skeggs (2007)、nv04_xv_blit.c:1–21 と nouveau_xv.c:1–21 がそれぞれ Arthur Huillet (2007)、nv40_xv_tex.c:1–23 が Maarten Maathuis (2007–08)・Stephane Marchesin (2008)。各ファイルに MIT 許諾本文があり手本可。区分の台帳は refs/geforce6200/LICENSES.md:13。

|機能|0221 との結び付き・採否|
|---|---|
|422→RGB、最近傍・双線形|NVIDIA open-gpu-doc 9fdf5c4 classes/twod/cl0077.h:87–93,124–125 は422の2配列と ZOH/FOH の仕様例。NV44A は X/src/nv_accel_common.c:449–486 の NV_ARCH_40 → NV40_SIFM、通知/DMA/surface context→DITHER→SRCCOPY と sys/dev/video/geforce/accel.h（GF3_CLASS_SIFM） の class 0x3089 で照合。X/src/nv04_xv_blit.c:84–92,115–119,148–154 は422を FOH で発行。sys/dev/video/geforce/accel_scale.c（gf3_scale_emit） の同 class は filter=0 で最近傍、等倍は各軸の比1、FOH は filter bit を立てる。sys/dev/video/geforce/accel_surface.c（gf3_surface_check） の pitch は64B整列かつ65535以下、base 整列、422の面幅・src.x・src.w は偶数。この条件で物理能力を採用し、厳密 VIDEO_BLIT の実行は SW。|
|NV12→RGB、双線形・bicubic|X/src/nouveau_xv.c:2228–2230 の NV_ARCH_40 と X/src/nv40_xv_tex.c:211–242 の描画先→Y/UV テクスチャ→プログラム選択。同:193–202,220–242 は対応 RGB 宛先で各軸4096以下、UV は半幅・半高。bicubic は両軸とも出力が入力の2倍以上の時だけ選ぶ。これを満たす組の存在を hw に採用。OS32 はこの動画 shader を結線しておらず、係数と丸めの一致も未証明。実行は SW。|
|I420/YV12 の入力・UV 並べ替え|X/src/nouveau_xv.c:702–712,993–999,1301,1367 は CPU で NV12 に組み替える。独立した3 plane の直接 HW 入力の証拠は得られない。公開処理は両形式とも SW 直接読取り。|
|色補正|AGP 列は色補正✓。X/src/nouveau_xv.c:416–419 の属性初期値は NV44A の色補正回路の証明にならない。公開の補正は §2 の整数 RGB 行列を SW 提供。hw=0。|
|空間時間 deinterlace|AGP 列は SD✓、HD MPEG-2 空欄。NV12 の1フレーム参照はフィールド履歴を扱わない。0221 のフィールド順・履歴・方法の証拠まで SD/HD とも保留。普通の垂直拡縮をこの能力に数えない。|
|inverse telecine|AGP 列は SD/HD とも空欄。0221 の cadence 検出・時刻の出力契約を確認できず保留。|
|noise reduction、edge enhancement|AGP 列は SD の両項目とも✓。前者は履歴・強度、後者は輪郭係数の0221資料がない。各々保留。bicubic の負の係数を輪郭補正として報告しない。|
|TV 出力・保持型 overlay、圧縮復号|AGP 列は TV 出力✓、SD/HD の MPEG-2 復号・高品質拡縮✓。実ボードの物理出力は head/connector の検出（詳細2・5）。N/src/nv_video.c:295–306 は同ドライバで022xを専用 overlay に選ばない。頭書きなしのため読むだけ（refs/geforce6200/LICENSES.md:17）。MPEG-2 の係数・予測は詳細6。製品表の codec 名から本票の動画 blit に復号能力を加えない。|

## 2　割当、実面照会、公開 payload

割当の単位は「一つの plane = 本人の通常 sid 一つ」。全機種で初版は S（SYSMEM）を既定とする。専有 DRAW は動画 blit の宛先だけに使う。C=ceil(W画素/2)、R=ceil(H行/2)。ゼロ寸法は INVAL。次表の行バイト数は padding を含まない。

|形式 F（動画名前空間、新設）|有効 plane のメモリ順|各 sid の形式・セル寸法・行バイト|
|---|---|---|
|1 YUY2、2 UYVY|0のみ。4B が Y0,U,Y1,V または U,Y0,V,Y1。奇数幅の最終 Y1 は格納するが採色から除く。|XRGB8888 C×H、4C。上位バイトを含む生の4Bを保存。|
|3 I420|0=Y、1=U、2=V|INDEX8 W×H,W。INDEX8 C×R,C が2枚。|
|4 YV12|0=Y、1=V、2=U|同寸法。並びを公開形式で選ぶ。|
|5 NV12|0=Y、1=U,V の繰返し|INDEX8 W×H,W。RGB565 C×R,2C。UV はこの順の2バイト。|

公開 create/free は USER 専用（KAPI を CRT の kapi から直に呼ぶ。GX を取らない。WM は呼ばず、WM の plane は下の「SDK の入口」の段落のとおり段0 B の欄9〜11 で自分で作る）。plane の数とセルの寸法は、HAL と SDK が同じ 1 つの式を引く（新設 lib/gfx2_video.h。取り込み方は詳細3 の lib/gfx2_pixel.h と同じ）。

```c
/* 新設 lib/gfx2_video.h（4a-1）。V/video_plan.c と U/video_frame.c が取り込む。ポインタに依らない
   static inline だけを置き、取り込むのは os32_gfx2.h（GFX2_FMT_*）。 */
struct gfx2_video_plane { unsigned long fmt, w, h, row_bytes; };  /* セルの形式・寸法・1 行の有効バイト */
static inline unsigned gfx2_video_planes(unsigned long f, unsigned long w, unsigned long h,
                                         struct gfx2_video_plane p[3])
{   /* 呼ぶ側が先に f は 1..5、w・h は 1..65535 を確かめる（その後は 32 bit で溢れない）。戻りは plane の数 */
    unsigned long c = (w + 1) / 2, r = (h + 1) / 2;
    if (f <= 2) { p[0] = (struct gfx2_video_plane){GFX2_FMT_XRGB8888, c, h, 4 * c}; return 1; }
    p[0] = (struct gfx2_video_plane){GFX2_FMT_INDEX8, w, h, w};
    if (f == 5) { p[1] = (struct gfx2_video_plane){GFX2_FMT_RGB565, c, r, 2 * c}; return 2; }
    p[1] = p[2] = (struct gfx2_video_plane){GFX2_FMT_INDEX8, c, r, c};
    return 3;
}
```

gfx2_video_create(a,ag,F,w,h,pool,out) の順は次の 1 本（新設 U/video_frame.c、4a-2）。
1. out が NULL、pool が GFX2_POOL_SYSMEM・GFX2_POOL_VRAM・GFX2_POOL_GART 以外、F が 1..5 の外、w・h が 1..65535 の外は INVAL。元の unsigned long のまま比べ、KAPI は呼ばない。
2. gfx2_video_planes で plane の数とセルを求める。
3. KAPI の gfx2_adapter_gen(a,&cur) を 1 回呼ぶ（装置世代の専用の口。gfx2_session_info の session_info は読まない）。負ならその rc（a が無ければ INVAL）、cur が ag と違えば STALE。ここまで create は 0 回。
4. plane 順に gfx2_surface_create(a, セル幅, セル高, セル形式, pool, 用途, &sid)。用途は SYSMEM なら GFX2_USE_STAGING、VRAM・GART なら GFX2_USE_TEXTURE。adapter が ACTIVE でない時は最初の create が NOSYS を返すので、ACTIVE を別の口（gfx2_adapter_info）で先に確かめない。成功した sid は desc より先にローカルへ記録し、gfx2_surface_desc で gen を取って Ref を作る。
5. 全 plane が揃ってから *out = {a, ag, {F, w, h, Ref…}} を書く。
6. 途中の create・desc の失敗では、今回取得した sid を逆順に返す。Ref が揃った sid は gfx2_surface_free_ref(a,ag,sid,gen,&gone)、desc が失敗して gen の無い sid は既存の gfx2_surface_free(sid)。SDK は sid から世代を取り出さない（sid の中の世代の位置は sys/hal/gfx/v2/surface.c の私有で、公開の定義を足さない）。返却の戻りは見ず、最初の失敗の rc を返し、out は不変。新規未発行 S は scan/fence を持たない。

利用の例 (os32-userland の `vout_open`・`vout_show`。上はライブラリの作成の条件で、どの pool を使うかは再生側が選ぶ): 装置で復元せず I420 の重ね合わせが使え、GART の 3 面から表示用の面への COPY が HW の時は、CPU で復元した Y・U・V を GART から表示用の VRAM へまとめて送り、次の絵があれば先に送る。使えなければ主記憶からの転送を試す。

既存 gfx2_surface_free(sid) は sys/hal/gfx/v2/surface.c（gfx2_surf_get・gfx2_surface_free） で sid 内の世代と本人を照合し ACTIVE を要求しないが、引数に期待する a/alloc_ag がなく、同じ本人の別装置の生存 Ref への差替えを拒めない（§5 の4a実割当）。
gfx2_surface_free_ref(W a,W alloc_ag,W sid,W sg,W *gone) は K0a の版98で name/target とも gfx2_surface_free_ref、gone は out 4 B として生成済みで、今の実体は sys/hal/gfx/v2/extended.c の NOSYS の stub。4a-2 で stub を外し、実体を sys/hal/gfx/v2/surface.c（C4）に置く。面の作成の時の装置世代は struct gfx2_surf の新しい欄 alloc_ag に記録する（gfx2_surf_new が a->gen を書く）。active や現在 ag を要求しない。呼び手は既存の gfx2_surface_free と同じ gfx2_caller_get で取る。出力先 gone の範囲は生成 wrapper（sys/kapi/kapi_generated.c の wrap_gfx2_surface_free_ref）が先に確かめ、USER の書けない番地（4 B の最後の 1 B だけ書けない物を含む）は target に届く前に wrapper が呼び手を kill する（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1。戻りは無い）。target が自分で見るのは gone が NULL でない事だけ（kernel の中の直呼びの INVAL）。

|上から順に、最初に当たった物|rc|gone|
|---|---|---|
|gone が NULL（kernel の中の直呼び）|INVAL|書かない|
|呼び手を取れない（gfx2_caller_get の負）|その rc|書かない|
|sid が 0、slot が FREE、slot の sid が違う、面が既に CLOSING か QUAR（本人の手を離れた面）|STALE|1|
|alias（GFX2_SF_ALIAS）|INVAL|0|
|面の gen が sg と違う、面の adapter が a と違う、面の alloc_ag が alloc_ag と違う|STALE|0|
|面の owner が呼び手と違う|BUSY|0|
|LOCKED_RO・LOCKED_RW|BUSY|0|
|回収の本体が受理（破棄した。または scan 参照か未完の fence が残り CLOSING にした）|0|1|
|回収の本体の拒否（GFX2_SF_KEEP の面、LOST_HELD の間の V/G、unmap の失敗）|BUSY|0|

回収の本体は、今の gfx2_surface_free の末尾（scan 参照か未完の fence があれば CLOSING にして 0、無ければ gfx2_surf_destroy）を static の surf_release(s) に切り出した 1 つで、gfx2_surface_free と gfx2_surface_free_ref が共用する。gfx2_surface_free の入口の判定と戻り（alias は INVAL、lock 中は BUSY、CLOSING・QUAR は INVAL）は変えない。

```c
/* V/surface.c（4a-2）。V/gfx2_int.h の struct gfx2_surf に u32 alloc_ag を足し、gfx2_surf_new が
   s->adapter を書く所で s->alloc_ag = a->gen を書く。 */
static int surf_release(struct gfx2_surf *s)           /* gfx2_surface_free の末尾から切り出す */
{
    if (s->scan_ref || !surf_done(s)) { (void)gfx2_surf_state_set(s, GFX2_ST_CLOSING); return 0; }
    return gfx2_surf_destroy(s);
}
int gfx2_surface_free_ref(u32 a, u32 alloc_ag, u32 sid, u32 sg, u32 *gone)
{
    struct gfx2_surf *s = &gfx2_surfs[sid & (GFX2_MAX_SURFACES - 1)];
    struct gfx2_caller c;
    int rc;
    if (!gone) return OS32_ERR_INVAL;
    rc = gfx2_caller_get(&c);
    if (rc) return rc;
    *gone = 1;
    if (!sid || s->sid != sid || s->state == GFX2_ST_FREE ||
        s->state == GFX2_ST_CLOSING || s->state == GFX2_ST_QUAR) return OS32_ERR_STALE;
    *gone = 0;
    if (s->flags & GFX2_SF_ALIAS) return OS32_ERR_INVAL;
    if (s->gen != sg || s->adapter != a || s->alloc_ag != alloc_ag) return OS32_ERR_STALE;
    if (s->owner != c.owner) return OS32_ERR_BUSY;
    if (s->state == GFX2_ST_LOCKED_RO || s->state == GFX2_ST_LOCKED_RW) return OS32_ERR_BUSY;
    rc = surf_release(s);
    if (!rc) *gone = 1;
    return rc;
}
```

gfx2_video_free(a,ag,inout) の順: inout が NULL は INVAL。引数の a・ag が inout の a・ag と違えば INVAL で、KAPI は 0 回、Ref は全部残る（正は生成時に記録した a・ag で、引数は取り違えの確かめにだけ使う）。その後、Ref の sid が 0 でない plane を逆順に、呼出しの前に gone=0 として gfx2_surface_free_ref(inout の a, inout の ag, sid, gen, &gone) を 1 回ずつ呼ぶ。gone が 1 の Ref だけ 0 に消す。最初の負 rc を返す（全部 0 なら 0）。途中の負 rc で止めず、全 Ref を試みる。公開 Allocation は本人性や所属の証明に使わない。

実面の各 plane は sid/gen から面を解決し（順は下の「planner の拒否の順」）、面の pitch と bytes を使う。offset=0、セル寸法・形式は上表と完全一致（面は kernel が要求どおりに作るので、有効行末 (rows−1)×pitch+rowBytes ≤ bytes は形式と寸法の一致から成り立つ）。pool=S と同期 CPU 転送可能な通常 V/G に限る。V/G は当該 plane が CPU から読み書きできるかを個別に判定し、できなければ NOSUPPORT（下の「経路」）。plane と宛先に使えるのは通常面で、scan alias（DISPLAY・CLIENT の alias）はどちらにも使えず INVAL。宛先だけは専有か packed の DRAW の alias を受ける。通常面は自分の割当（S は sys_pfn、V は heap_off、G は GART の頁）だけを backing に持ち、別の sid と backing を共有しないので、plane 同士・宛先との重複は「同じ面か」で判定して INVAL。全書込先（UPLOAD の各 plane、BLIT.dst の通常面）は、面の scan_ref が非 0 なら BUSY。scan_ref は現 scan（sys/hal/gfx/v2/surface.c（gfx2_scan_ref_swap））と着地待ちの flip（sys/hal/gfx/v2/display.c（gfx2_flip））の両方が数えるので、全 head の scan_sid/pend_sid を領域で突き合わせる走査は足さない。DRAW は現 session/head/mode の有効 grant と bind を既存の口で確かめ（画面の持ち主は gfx2_surf_get の alias の枝、今の grant は sys/hal/gfx/v2/display.c（context） と同じ DISPLAY_V1_PRESENT_OK()、binding の世代は sys/hal/gfx/v2/draw_bind.c（gfx2_binding_get）。順は下の「planner の拒否の順」の 10）、物理 front から独立した DRAW にだけ書く。各 sid の adapter・owner・gen・lock・状態を検査する。

以下は新設の GNU89/C と Rust repr(C) 共通レイアウト。命令の数値欄は native endian。SDK の create/free は Frame と生成時の a/ag をまとめた Allocation を使う。UPLOAD は全フレーム、BLIT は指定矩形に作用する。ユーザーの連続バッファは共有 base と異なる offset、独立バッファは異なる base と offset=0 を指定する。

```c
typedef struct { W sid, gen; } Ref;                    /* 8 B */
typedef struct { W fmt,w,h; Ref p[3]; } Frame;         /* 36 B */
typedef struct { W base,offset,pitch,bytes; } Input;   /* 16 B, base は VA */
typedef struct { GFX2_ExtHeader h; W check; Frame f; Input in[3]; } Upload;
typedef struct { GFX2_ExtHeader h; W check; Frame f; Ref dst;
                 GXRect src, target; W op, filter, correct;
                 I matrix[12]; } Blit;
```

共通 prefix の check@8,fmt@12,w@16,h@20,p@24。UPLOAD の in@48。BLIT の dst@48,src@56,target@72,op@88,filter@92,correct@96,matrix@100。命令長と予約段の受付は [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-0、S-L-3、S-L-7。型を公開する 4a-1 が、sys/hal/gfx/v2/extended.c の番号ごとの正長（詳細3 の段 A が入れた command_bytes）に code 3 の 96 B と code 7 の 148 B を足す。4a-1 から実行を結ぶ枝番（code 3 は 4c-1、code 7 は 4d-2）までの間は、正長が NOSYS、8 B を含む他の長さが INVAL。check=0 は同期実行、check=1 は実面照会。未知値・使わない plane の非ゼロ欄・correct=0 の非ゼロ行列は INVAL。

**check の戻り。** raw の gfx2_extended と SDK の 2 口（gfx2_video_upload・gfx2_video_blit）で同じ値を返す。負は拒否（下の「planner の拒否の順」）。check=1 の 0 以上の戻りは実面の how で、GFX2_HOW_NOSUPPORT=0、GFX2_HOW_SW=1、GFX2_HOW_HW=2（[詳細5](GFX_LIB2_D5_DESIGN.md)・[詳細6](GFX_LIB2_D6_DESIGN.md) の check=1 と同じ表し方。初版は 2 を返さない）。check=0 の成功は 0。check=0 の順は、形と Ref の検証（負の拒否）→ BLIT の交差が空なら 0（転送できる経路が無い時も 0。待ち・転送・dirty は 0）→ 経路なしは NOSYS → 実行。check=1 は交差を見ず、経路から決めた how を返す（経路なしは 0）。payload に how の欄は足さない。§5 の表の「実面照会 NOSUPPORT」「実面照会 SW」は check=1 の戻りの 0 と 1 の事。

SDK の動画入口と公開の名前（新設 sdk/include/os32/os32_gfx2_video.h と sdk/rust/os32api/src/gfx2_video.rs、4a-1）。上の Ref/Frame/Input/Upload/Blit と SDK 専用の Allocation/BlitArgs は、公開では次の名前。W・I はこの文書の記法で、ヘッダには unsigned long・int と書く。新しいヘッダは os32_gfx2.h と os32_gfx2_draw.h を取り込み、os32_gfx2.h と os32api.h からは取り込まない（使うソースが名指しで取り込む）。大きさは os32_gfx2.h の gfx2_chk_ と同じ形の typedef で固定する。Rust は同じ綴りの repr(C) の型と pub const（u32）、extern "C" の 4 口を置き、sdk/rust/os32api/src/lib.rs に `pub mod gfx2_video;` を 1 行足す（既存の gfx2_ext2d と同じ形）。

```c
typedef struct { unsigned long sid, gen; } GFX2_VideoRef;                          /* 8 */
typedef struct { unsigned long fmt, w, h; GFX2_VideoRef p[3]; } GFX2_VideoFrame;   /* 36 */
typedef struct { unsigned long base, offset, pitch, bytes; } GFX2_VideoInput;      /* 16 */
typedef struct { GFX2_ExtHeader h; unsigned long check; GFX2_VideoFrame f;
                 GFX2_VideoInput in[3]; } GFX2_VideoUpload;                        /* 96 */
typedef struct { GFX2_ExtHeader h; unsigned long check; GFX2_VideoFrame f; GFX2_VideoRef dst;
                 GXRect src, target; unsigned long op, filter, correct;
                 int matrix[12]; } GFX2_VideoBlit;                                 /* 148 */
typedef struct { unsigned long a, ag; GFX2_VideoFrame frame; } GFX2_VideoAllocation;  /* 44。SDK 所有情報、raw ABI 外 */
typedef struct { unsigned long check; GFX2_VideoFrame f; GXRect src, target;
                 unsigned long op, filter, correct; int matrix[12]; } GFX2_VideoBlitArgs; /* 132。SDK 専用 */
#define GFX2_VIDEO_FMT_YUY2 1u       /* 以下 UYVY 2u、I420 3u、YV12 4u、NV12 5u */
#define GFX2_VIDEO_OP_UPLOAD 1u      /* CONVERT 2u、BLIT 3u */
#define GFX2_VIDEO_FILTER_NONE 0u    /* NEAREST 1u、BILINEAR 2u、BICUBIC 3u */
#define GFX2_VIDEO_CORRECT_NONE 0u   /* MATRIX 1u */
#define GFX2_VIDEO_CAP(op, f, k) (0x10000u + ((op) << 8) + ((f) << 4) + (k))      /* gfx2_ext_caps の細分（S-R-2 の B） */
#define GFX2_VIDEO_CAP_CORRECT 0x1000u                                             /* 補正ありの加算 */
int gfx2_video_create(unsigned long a, unsigned long ag, unsigned long fmt, unsigned long w,
                      unsigned long h, unsigned long pool, GFX2_VideoAllocation *out);                 /* 実体は 4a-2 */
int gfx2_video_free(unsigned long a, unsigned long ag, GFX2_VideoAllocation *inout); /* 実体は 4a-2 */
int gfx2_video_upload(GX *g, const GFX2_VideoUpload *cmd);                         /* 実体は 4e-1 */
int gfx2_video_blit(GX *g, GXSurface *dst, const GFX2_VideoBlitArgs *args);        /* 実体は 4e-1 */
```
4a-1 が置くのは型・定数・宣言で、4a-1 の検査は大きさと offset だけを見て、宣言した関数を呼ばない。

**SDK の入口（4e-1、新設 U/video_draw.c）。** 同期の口は U/queue.c の gx_sync（詳細3 の段 F-2 の後の形。所有 GX の queue を flush し、保存 f を 1 回待つ。借用 GX は同じ queue を引く。[境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1、S-Q-2）。順は 2 口とも「ハンドルの照合 → check=1 なら同期せず、check=0 なら gx_sync → gfx2_extended を 1 回」。ハンドルの照合で落ちた時は queue に触らず、gfx2_extended は 0 回。同期が負を返した時はその rc で、gfx2_extended は 0 回。gfx2_extended は GX_CALL（U/gx_internal.h）で、USER は KAPI の gfx2_extended、常駐は WM の表の欄23 を 1 回呼ぶ。
- gfx2_video_upload(g, cmd): gx_live(g) の負はその rc。cmd が NULL、check が 2 以上は INVAL。cmd を私有の 96 B へ写して h を {GFX2_EXT_VIDEO_UPLOAD, 96} に書き直し（呼び手の h は読まない）、g の a・ag で gfx2_extended を呼ぶ。Frame の Ref は呼び手の物をそのまま渡す。
- gfx2_video_blit(g, dst, args): gx_live(g)、gx_surface_live(dst) の負はその rc。args が NULL、check が 2 以上、dst の GX の所有 GX が g の所有 GX と違う（同じ queue を引かない組）は INVAL。受け入れるのは「g と dst の GX が同じ所有 GX の系統」の 1 つで、どちらかが借用でも通る。a・ag と Blit.dst は gx_bound_identity(dst)（U/surface.c）の a・ag・sid・面世代から組み、h は {GFX2_EXT_VIDEO_BLIT, 148}、残りは args から写す。
- 欄23（sys/kern/exec/shell_service.c の wm_extended）が持つ文脈の確かめ（戻り番地が常駐 shell の text の中か、WM の handler の中）は今のまま通す。常駐は libos32gfx2.a を静的にリンクしているので、SDK の中からの呼出しは shell の text の中になる。この確かめを外す段は詳細8 の「後で削る候補」のままで、詳細4 は触らない。
- WM は gfx2_video_create/free を使わない。WM の文脈で plane が要る時は、段0 B の欄9（surface_create）・欄10（surface_desc）・欄11（surface_free）を直に呼び、セルは同じ gfx2_video_planes で求め、Ref は desc の sid・gen から組む。回収は欄11 の逆順で、戻りは既存の gfx2_surface_free の物（0・BUSY・INVAL・STALE）。WM の表に free_ref の欄は足さない（S-P-3）。製品の WM（gshell）は動画を使わないので、この手順を通すのは 4e の host fixture だけ。V の plane は欄9 に GFX2_POOL_VRAM を渡して作る（提供者が通常 V を持つ時だけ）。
- 動画の SDK の口は専用のこの 2 つで、詳細3 の gfx2_draw_extended（code 1・2 の口）に code 3・7 の枝は足さない。詳細5 が gfx2_draw_extended の code 3・7 の枝を詳細4 に委ねている記述は、この 2 口への読み替えになる（詳細5 の側の直しは PM が詳細5 に送る）。
- PC-98 の GUI の shlib（userland/libos32gui.shlib）の公開の表に動画の欄は足さない（S-P-1 の版と件数は M2 と 6a の値のまま）。動画の口を使うプログラムは、C も Rust も libos32gfx2.a を静的にリンクする（PC-98 は build/programs.mk の GFX2_OBJ、PowerMac は build/ppc-user.mk の PPC_GFX2）。

呼び手の照合は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1、先行 fence は S-F-1〜S-F-4。payload と有効入力行は呼出しから復帰まで保持する。

操作 op（新設）は 1=UPLOAD、2=CONVERT（src と target 同寸、filter=0）、3=BLIT（filter=1 nearest,2 bilinear,3 bicubic）。UPLOAD は命令番号が op を決め filter=0。CONVERT の標本は物理源の (src.x+i,src.y+j)。BLIT の出力寸が等しい場合も指定した filter に従う。src は非空・全域内、target は非空で宛先との交差を取る。各幅高さ ≤65535、端点と積は拡張整数で計算。空交差は同期成功、dirty=0。

宛先は INDEX8、RGB565、XRGB8888、ARGB8888 の通常面、または有効な専有か packed の DRAW。宛先の転送形式 T は、通常面なら面の fmt、DRAW なら binding の screen.transfer_fmt（packed は INDEX8・RGB565・XRGB8888 のどれか。専有4面は screen.display_fmt が GFX2_FMT_PLANAR4 で、rows に渡すのは 1 画素 1 B の番号）。色表と有効色数は、詳細3 の段 C-1 が置く gfx2_session_colors(a,&pal,&colors)（sys/hal/gfx/v2/session_palette.c）の 1 か所から取る（専有は16色、INDEX8 表示は256色、TrueColor 時の通常 INDEX8 は既定論理256色）。T が番号（INDEX8 と専有4面）の時は、詳細3 の共有整数関数（lib/gfx2_pixel.h の量子化。(argb, pal, colors) を受けて番号を返す 1 つ。[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3「色表」）に RGB と有効 N 色を渡す。RGB 二乗距離の最小、同点は最小番号。RGB565・XRGB8888・ARGB8888 は sys/hal/gfx/v2/format.c（gfx2_from_argb） に A=255 の ARGB を渡す。その他の正当な宛先形式（XRGB1555・ARGB1555・A8・L8）は NOSUPPORT。correct=1 はRGB各成分に対する3×4行列。各行の先頭3項は Q8.8 [-1024,1024]、末項は同じ Q8 のバイアス [-65280,65280]。補間後のRGBに各行を適用し floor((和+128)/256) を0..255へ飽和して一度量子化。A=255。単位行列の対角は256。行列外れは INVAL。

**raw の 422（詳細3 から送られた分）。** 動画の 422 は上の F=1・2（XRGB8888 のセル）で受け、raw の形式 9・10（GFX2_FMT_YUY2・GFX2_FMT_UYVY）の通常面は初版では足さない。raw の作成は詳細3 の段 C-2 の規則のまま、どの pool でも NOSYS（既知の形式でその pool に無い物）。面が無いので、raw の PUT・GET（HOSTDATA・READBACK）と 422 元の raw STRETCH は実面では届かない。動画の PUT に当たる物は UPLOAD、GET に当たる物はセルの面への raw の READBACK で、どちらも 422 の 4 B を色変換せずに運ぶ。sys/hal/gfx/v2/check_op.c（check） の 422 の判定（元は STRETCH だけ、宛は不可）と sys/hal/gfx/v2/sw_stretch.c（sample） の 422 の採色、形だけの照会（gfx2_check_op）の戻りは今のまま残し、詳細4 の枝番は触らない。422 元と SRCKEY の組の INVAL は詳細3 の規則のまま。詳細3 §2.1 の S の行にも、raw の形式 9・10 を初版で作らない事と作成の NOSYS を 1 文で書いた。GeForce の raw STRETCH を exact に数えない事も今のまま。

### 能力照会と装置側の根拠

基本・細分の登録と集計は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1、S-R-2。隣接する overlay・MPEG の登録は S-R-3、S-R-4。§1 の装置資料から物理能力を採る組を次表に示す。
|初版の完了時点|hw, now_hw, now_sw, exact（順に各0/1）|
|---|---|
|全5形式、UPLOAD|0,0,1,1。全 plane の USER 入力→実面の同期転送。単独 DMA の能力を含めない。|
|0221、無補正422 CONVERT、422 BLIT nearest/bilinear|1,0,1,1。無拡縮の422→RGBは同じ SIFM。bicubic は0,0,1,1。|
|0221、無補正NV12 CONVERT、NV12 BLIT bilinear/bicubic|1,0,1,1。CONVERT は等倍の色変換。独立した nearest の証拠を採らず0,0,1,1。|
|他の有効組、補正あり、他装置の本票操作|0,0,1,1。Trident の持続表示は詳細5。保留項目は有効組を割り当てない。|

**gfx2_ext_caps の入口と集計（4b-3、新設 V/video_caps.c）。** sys/hal/gfx/v2/extended.c の gfx2_ext_caps_for は、adapter_status の後、番号が動画の物（基本 3・7 と、0x10000 以上 0x12000 未満の細分）なら担当 gfx2_video_caps（型は V/extended.h の gfx2_ext_query）へ渡し、成功の時だけ 16 B を out へ写す。担当が INVAL を返した時は out に書かない。細分は GFX2_VIDEO_CAP(op,F,k) と補正の加算から番号を組み直して一致する物だけが有効で、op=1〜3 の 45 個（F=1..5 のそれぞれに (op,k)=(1,0),(2,0),(3,1),(3,2),(3,3) の 25 個と、op=2・3 の 20 個に GFX2_VIDEO_CAP_CORRECT を足した 20 個）。それ以外の細分は INVAL（op=4 は 5c が自分の担当を足すまで INVAL。op=5 の MPEG の細分は、6e のソフト復元の後も raw gfx2_ext_caps の予約の値のままで、詳細6 が装置の経路を出す段で担当を足すまで INVAL。S-R-4）。

|番号|hw|now_hw|now_sw と exact|
|---|---|---|---|
|細分（45 個）|adapter の表の video_hw が NULL でなければ video_hw->query(a->ctx, video_pci_id, 番号) の 0/1。NULL なら 0|0（初版）|その op の実行が結ばれていれば 1、まだなら 0|
|基本 3（VIDEO_UPLOAD）|op=1 の 5 個の各欄の OR|同じ|同じ|
|基本 7（VIDEO_BLIT）|op=2・3 の 40 個（補正ありを含む）の各欄の OR|同じ|同じ|

基本の値は「その欄が立つ組が 1 つ以上ある」の意味で、個々の組は細分で引く（[詳細3](GFX_LIB2_D3_DESIGN.md) の gfx2_ext_caps の code 1・2 と同じ集め方）。「実行が結ばれている op」は V/video_caps.c の中の 1 つの定数（op の bit の和）で持ち、4b-3 は 0、4c-1 が op=1 の bit、4d-2 が op=2・3 の bit を足す。枝番ごとの値は次のとおり（hw は装置の列。0221 は上の表で 1 の 9 個、ほかの装置と表なしは全部 0）。

|枝番の後|op=1 の 5 個|op=2・3 の 40 個|基本 3|基本 7|
|---|---|---|---|---|
|4b-3|(0,0,0,0)|(hw,0,0,0)|(0,0,0,0)|(hw の OR,0,0,0)|
|4c-1|(0,0,1,1)|(hw,0,0,0)|(0,0,1,1)|(hw の OR,0,0,0)|
|4d-2|(0,0,1,1)|(hw,0,1,1)|(0,0,1,1)|(hw の OR,0,1,1)|

**装置側の表（4b-3）。** 表の型は V/video.h の先頭に置く。query が返すのは「その装置に、その組（op・F・フィルタ・補正の有無）の回路がある」の 0/1 で、寸法や整列は渡さない（NV12 の bicubic が両軸 2 倍以上の時だけ使える、422 の面幅が偶数、といった条件は「組の存在」の中に入れず、寸法ごとの可否は実面の how が持つ。初版の実面の how は HW を返さない）。

```c
/* V/video.h の先頭（4b-3）。sys/include/gfx_hal.h は struct gfx2_video_hw_ops を前方宣言し、
   GfxBackend の末尾（native_release の後）に次の 2 欄を足す。持たない提供者は NULL と 0。 */
struct gfx2_video_hw_ops { u32 (*query)(void *ctx, u32 pci_id, u32 code); };   /* 0/1 */
    const struct gfx2_video_hw_ops *video_hw;
    u32 video_pci_id;                     /* vendor が下位 16 bit、device が上位 16 bit。0221 は 0x022110de */
```

GF/gf_v2_ops.c に gf_video_hw_ops を定義し（query は pci_id が 0x022110de で番号が上の 9 個の時だけ 1。ctx は使わない）、GF 部品が既存の GfxBackend（sys/include/gfx_hal.h）の末尾の video_hw・video_pci_id の欄で渡す。extern の宣言は GF/gf_v2.h に置く。部品の表の初期化子（GF/backend_geforce.c の geforce_backend_ops。OS32_GEFORCE_MODULE の側の、native_ops を入れている行）に `.video_hw = &gf_video_hw_ops` を足す。装置 ID は部品の初期化（GF/geforce_body.c の geforce_module_init）が、`*out = geforce_backend_ops;` の直後に `out->video_pci_id = p->resources->identity.device;` で入れる（値の出所は GF/geforce_platform.c が台帳に渡している同じ欄）。HAL は登録済みの adapter の a->v1 からこの 2 欄を読む。組込の GeForce の表（OS32_GEFORCE_MODULE でない側）と、ほかの提供者は欄を入れない。動画表は query の関数ポインタだけを持ち、版・size の欄を置かない。loader と HAL は表の版・size・全域・callback の text 番地を確かめない。部品の読み込み時の module ABI の世代の照合（sys/kern/module/module_image.c の module_image_header、module_abi_gen と ops_version）で足りる。世代の入力には、V/video.h を tools/prototypes/geforce_imports.def の contracts と build/geforce-module.mk の GEFORCE_DEF_SOURCES に足す（[境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。K1b が V/draw_bind.h を足した形と同じ）。V/video.h は V/gfx2_int.h・sys/include/redir_access.h・os32_gfx2_video.h を取り込む（GF 部品は今も V/gfx2_int.h を取り込んで組まれている）。sys/include/gfx_hal.h は 3 部品とも contracts に入っているので、欄を足した枝番で 3 部品の世代が進み、同じ木から組み直される。部品の解除では adapter の登録が消え、照会は S-R-1 の未登録の拒否になる。動画照会だけを閉じる状態は持たない。

### 発行順と整数処理

1. 入口。K0 から [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5 の形で命令を受ける。詳細3 の段 C-3 の後の sys/hal/gfx/v2/extended.c の gfx2_extended_for（adapter_status → header 8 B の写し → 番号ごとの正長の照合 → 担当）に、code 3 の担当 gfx2_ext_video_upload（4c-1）と code 7 の担当 gfx2_ext_video_blit（4d-2）を結ぶ（新設 V/video_ext.c。型は V/extended.h の gfx2_ext_command の 3 引数）。担当は原 cmd の番地から自分の正長（96・148 B）を copy_caller_bytes で video_request の cmd へ 1 回写し、写せない時と、写した header の code・bytes が自分の物でない時は INVAL（待ち・発行の前）。video_request の caller は入口の access、a/ag は入口が確かめた adapter の index と gen。入口の状態判定は S-R-1、caller は S-C-1。WM の欄23 は詳細3 の段 C-3 が gfx2_wm_enter で包んだ形のまま使い、面の解決の中の gfx2_caller_get は固定の WM の呼び手を返す。

```c
/* 新設 V/video_ext.c（4c-1 の形。UPLOAD だけを結び、video_blit は参照しない）。 */
static int video_run(struct video_request *req, u32 check)
{
    struct video_plan plan;
    int rc = video_plan(req, &plan);                    /* check が 2 以上の INVAL も video_plan の文法 */
    if (rc) return rc;
    if (check) return (int)plan.how;                    /* 0/1/2。待ち・確保・転送・dirty は 0 */
    if (plan.how == GFX2_HOW_NOSUPPORT) return OS32_ERR_NOSYS;
    return video_upload(req, &plan);
}
int gfx2_ext_video_upload(const struct gfx2_ext_caller *c, struct gfx2_adapter *a, const GFX2_ExtHeader *cmd)
{
    struct video_request req = {.caller = c->access, .a = a->index, .ag = a->gen,
                                .code = GFX2_EXT_VIDEO_UPLOAD};
    if (!copy_caller_bytes(&c->access, cmd, &req.cmd.upload, sizeof(req.cmd.upload)) ||
        req.cmd.upload.h.code != GFX2_EXT_VIDEO_UPLOAD ||
        req.cmd.upload.h.bytes != sizeof(req.cmd.upload)) return OS32_ERR_INVAL;
    return video_run(&req, req.cmd.upload.check);
}
/* 4d-2 が、同じ形の担当 gfx2_ext_video_blit（cmd.blit と GFX2_EXT_VIDEO_BLIT）を足し、
   video_run の「if (check)」の行から後を次の 4 行に替える。
    if (check) return (int)plan.how;
    if (req->code == GFX2_EXT_VIDEO_BLIT && (!plan.clip.w || !plan.clip.h)) return 0;  空の交差は経路の拒否より先
    if (plan.how == GFX2_HOW_NOSUPPORT) return OS32_ERR_NOSYS;
    return req->code == GFX2_EXT_VIDEO_UPLOAD ? video_upload(req, &plan) : video_blit(req, &plan); */
```

2. planner（video_plan）は全 Ref・矩形・補正・Input を先に検査する。拒否は次の順で、最初に当たった物を返す。check=1 の画素コピー・確保・wait・dirty は0。

|順|見る物|戻り|
|---|---|---|
|1|payload の文法のうち Frame の外の欄。check が 0・1、使わない plane の Input が 0。BLIT は op が 2・3、filter が op=2 で 0・op=3 で 1..3、correct が 0・1、correct=0 の行列が全部 0、correct=1 の行列が範囲の中、src が非空で Frame の中、target が非空で幅・高さ 65535 以下、CONVERT は src と target が同寸|INVAL|
|2|video_plan_input の先頭。Frame の形（F が 1..5、w・h が 1..65535、使わない plane の Ref が 0）は INVAL。セルの計算（gfx2_video_planes）はこの後に呼ぶ。次に a と ag（a の adapter が無い、ag が今の世代と違う）。video_snapshot を直に呼ぶ経路も同じ検証を通る|INVAL、STALE|
|3|plane ごと、plane 順（video_plan_input）。既存の gfx2_surf_get(sid, caller の owner) が NULL なら、その rc が INVAL の時は BUSY（別の持ち主。sys/hal/gfx/v2/plan_actual.c の surface と同じ写し方）、ほかは STALE。Ref の gen が面の gen と違う|BUSY、STALE|
|4|同じ plane の続き。alias。面の adapter が a と違う|INVAL|
|5|同じ plane の続き。LOCKED_RO・LOCKED_RW（読むだけの plane も）。IDLE でない（CLOSING・LOST・QUAR）|BUSY、STALE|
|6|同じ plane の続き。前の plane と同じ面。面の fmt・w・h がセルの表と違う|INVAL|
|7|UPLOAD。plane の scan_ref が非 0|BUSY|
|8|UPLOAD の Input の形。base が 0、rowBytes>pitch、offset+(rows−1)×pitch+rowBytes>bytes、base+offset か最終バイトが UINT32_MAX を超える（64 bit で計算）|INVAL|
|9|UPLOAD の入力と宛先の map の重なり（下）。有効行の read の probe（下）|INVAL|
|10|BLIT の dst。3〜5 と同じ解決。ただし alias は DRAW だけ受け、DRAW でない alias は INVAL。DRAW は次の順: gfx2_surf_get の alias の枝（呼び手が画面の持ち主でなければ INVAL が返り、3 のとおり BUSY に写る）→ 今の grant（sys/hal/gfx/v2/display.c の context と同じ DISPLAY_V1_PRESENT_OK() が偽なら BUSY）→ binding が今の世代でなければ gfx2_binding_get の STALE。dst が plane と同じ面は INVAL。通常面の dst の scan_ref が非 0 は BUSY|左のとおり|
|11|経路。どれかの view が VIDEO_NONE、宛先の転送形式が対象外|rc=0、how=NOSUPPORT|
|12|上のどれにも当たらない|rc=0、how=SW|

   **入力と宛先の map の重なり（順 9）。** 宛先の plane の面が map を持つ時（map_as が非 NULL。G は作成の時から、S・V は lock の後）、その [map_va, map_va+map_npages×4096) と、どれかの plane の入力の範囲（base+offset から最終バイトまで）が交われば INVAL（入力を直に読むので、書きながら読む事になるため）。見るのは宛先の plane 自身の map の 3 欄だけ（通常面は backing を共有しないので、同じ backing の別の面は無い）。WM の入力は kernel の番地で map の帯（sys/include/memmap.h の MEM_GFX2_MAP_BASE から上）に入らないので、当たるのは USER だけ。lock 中の宛先は順 5 の BUSY が先に返る。

   **read の probe（順 9）。** 今の sys/kern/exec/redir_access.c の caller_range は static で、公開の口は書込み方向の check_caller_write_range だけなので、4b-1 がその隣に `int check_caller_read_range(const struct caller_access *c, const void *src, u32 len)`（caller_range を read 方向で呼ぶ 1 行。宣言は sys/include/redir_access.h）を足す。planner は plane ごと・有効行ごとに、行の先頭の番地と rowBytes で 1 回呼び、偽なら INVAL。pitch の隙間と使わない行は probe しない。USER は本人の AS、WM は固定の TRUSTED の呼び手で同じ口を通る。

   **経路（順 11）。** 通常面の view の path は次の 1 つ。面に GFX2_SF_KEEP の印があれば VIDEO_NONE。kva があれば VIDEO_KVA（S は必ず、V は提供者の kva が番地を返した時）。kva が無く、既存の gfx2_cpu_visible（sys/hal/gfx/v2/lock.c）が真（本人の map があり、現 CR3 がその AS）なら VIDEO_AS_MAP。ほかは VIDEO_NONE。読取りと書込みで判定を分けない（kva と map はどちらも読み書きできる）。照会で map を作らない。DRAW の dst は VIDEO_DRAW_ROWS。

3. 経路なし（how=NOSUPPORT）の実行は待たずに NOSYS を返す。画素取得・CPU begin・転送は0。交差が空の BLIT は、その前に入口（video_run）が 0 を返す（経路が無くても成功の空操作）。SW UPLOAD は入力の snapshot を取らない。呼出しの間アプリは走らないので、probe 済みの有効行を待ちの後に入力の番地から直に読む（USER は自分の PD の上、WM は全 PD に見える常駐の番地。copy_caller_bytes で一時域へ写さない）。一時ページを確保しないので NOSPC の出口は無い。

4. CPU アクセスは既存の gfx2_cpu_begin（sys/hal/gfx/v2/fence.c）を plane 順に呼ぶ。書込みは面の last_write と last_read、読取りは last_write を待つ（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-2）。期限は GFX2_VIDEO_DL_US（1,000,000 µs。sys/hal/gfx/v2/submit.c の GFX2_SUBMIT_DL と同じ値）。待ちの戻りは動画の側の 1 つの口 video_begin(s, access)（V/video_plan.c）で揃える: 0 は 0、STALE はそのまま（前の故障で内容を失った面。adapter は変わらない）、ほかの負（提供者の TIMEOUT を含む）は IO（当回の新しい故障。既存の fence.c が失敗を記録して adapter を LOST にしている。S-I-3）。sys/hal/gfx/v2/fence.c は変えない（詳細3 の submit の走査 2 と同じ分け方）。待ちが負の時、書込みは0。UPLOAD は全 plane の begin が成功してから plane 順に有効行だけを書き、plane ごとに gfx2_cpu_end(s, GFX2_CPU_W, 面全体) で書込みの完了を通知する。CPU の同期コピーは probe の後は途中で失敗しない。部分書込みの出口と、面を LOST にする経路は持たない。

5. BLIT は、交差（clip）が空なら入口が先に 0 を返しているので video_blit には届かず、begin も end も呼ばれない。空でなければ、source の全 plane に video_begin(読取り)、通常面の dst に video_begin(書込み)、DRAW の dst に詳細3 の段 D-c の gfx2_draw_wait(binding)（負は video_begin と同じ分け方）を先に揃える。その後、HAL の video_blit が clip の中を帯ごとに標本化・補正・量子化し、同期で書く。
   - 帯は clip の 1 行の中の、左から GFX2_VIDEO_BAND（64）画素ごとの区間（最後は端数）。行は上から。作業域は呼出しのスタックの ARGB 64 語と出力 256 B で、確保はしない。
   - 通常面の dst は video_bytes で書く。全部の帯の後に、source の各 plane に gfx2_cpu_end(読取り)、dst に gfx2_cpu_end(dst, GFX2_CPU_W, clip) を 1 回ずつ呼ぶ。通常面への CPU 書込みは途中で失敗しない。
   - DRAW の dst は、帯ごとに binding の ops->rows(binding->screen.ctx, 1, 帯の矩形, 出力, 帯の行バイト) を呼ぶ。0 が返った帯だけ、その場で gfx2_dirty_mark(binding, 帯の矩形) を 1 回呼ぶ（詳細1/2の dirty）。rows が負を返したら、その rc の種類に依らず gfx2_adapter_lost(adapter, 0) を呼び、IO を返して、後続の帯を書かない（詳細3 の「始めた後の負は LOST と IO」と同じ。成功済みの帯は通知済みのまま）。以後の present・再送は adapter の状態で IO か STALE になる。動画の側に DRAW ごとの隔離の状態を持たない。DRAW に end の処理は無い。
   - 成功後の物理表示は明示の present で行う。

各 tap は src 内の最近の端へ clamp してから絶対座標 (x,y) で採る。422 は floor(x/2)、420 は floor(x/2),floor(y/2) に属するクロマを使用。奇数原点の crop でも元フレームの位相を保つ。各 tap で §1 の gfx2_yuv_argb と同じ C=Y−16,D=U−128,E=V−128、R/G/B の分子 298C+409E,298C−100D−208E,298C+516D を用い、floor((分子+128)/256) を飽和。RGB にしてから各成分を補間する。

各軸 i は clip **前**の target 原点から数える。n は src 長、m は target 長。nearest は floor((2i+1)n/(2m))。双線形は q=clamp(floor((2i+1)n×32768/m)−32768,0,(n−1)×65536)、k=floor(q/65536)、t=floor((q mod 65536)/256)。横→縦の順に floor((a(256−t)+bt+128)/256)。積は64bit。
bicubic は同じ k,t、端反復の Catmull–Rom 4 tap (k−1,k,k+1,k+2)。Q=256 とし重みの共通分母 L=2Q³、分子は以下。各軸の加重和を floor((sum+L/2)/L) として横→縦に丸め、横の負値と255超を保持し縦の後で飽和。符号付き64 bit、負値の floor を C のゼロ方向除算で代用しない。

```
w[-1] = -t*Q² + 2*t²*Q - t³
w[ 0] = 2*Q³ - 5*t²*Q + 3*t³
w[ 1] =  t*Q² + 4*t²*Q - 3*t³
w[ 2] = -t²*Q + t³
```

部品境界（新設 V/video.h。cmd は固定コピーの code に従い対応する union メンバーだけを使う。Upload・Blit・Frame は公開ヘッダの GFX2_Video の型、W は u32、I は i32）。
```c
#define GFX2_VIDEO_DL_US 1000000u          /* 待ちの期限 */
#define GFX2_VIDEO_BAND  64                /* BLIT の帯の画素数 */
union video_cmd { Upload upload; Blit blit; };
enum video_path { VIDEO_NONE, VIDEO_KVA, VIDEO_AS_MAP, VIDEO_DRAW_ROWS };
struct video_request { struct caller_access caller; W a,ag,code; union video_cmd cmd; };
struct video_view { struct gfx2_surf *s; W row_bytes,rows,pitch; enum video_path path; };
struct video_plan { struct video_view plane[3],dst; W n,how; GXRect clip;
                    struct gfx2_binding *binding;       /* dst が DRAW の時だけ。rows・ctx・dirty の元 */
                    W dst_fmt; const W *pal; W colors; };/* 宛先の転送形式 T と色表（BLIT だけ） */
int video_plan(const struct video_request *req,struct video_plan *out);
int video_plan_input(W a,W ag,const struct caller_access *caller,const Frame *f,struct video_plan *out);
int video_begin(struct gfx2_surf *s,W access);          /* gfx2_cpu_begin の戻りを 0・STALE・IO に揃える */
int video_bytes(const struct caller_access *caller,const struct video_view *v,W write,W row,W off,u8 *buf,W len);
int video_upload(const struct video_request *req,struct video_plan *p);
int video_blit(const struct video_request *req,struct video_plan *p);
struct video_read_view { W fmt,w,h,n; struct video_view live[3]; const u8 *snapshot[3]; W pitch[3]; W alloc_owner,pfn,npages; };
int video_snapshot(W a,W ag,const struct caller_access *caller,const Frame *f,W layer_owner,struct video_read_view *out);
int video_snapshot_fill(const struct video_plan *p,const Frame *f,W layer_owner,struct video_read_view *out);
                                                        /* 解決と待ちが済んだ plan から確保と写しだけ */
int video_drop_snapshot(struct video_read_view *v);
int video_sample_row(const struct caller_access *caller,const struct video_read_view *src,
                     const Blit *b,I x,I y,W count,W *argb);
int gfx2_ext_video_upload(const struct gfx2_ext_caller *,struct gfx2_adapter *,const GFX2_ExtHeader *cmd);
int gfx2_ext_video_blit(const struct gfx2_ext_caller *,struct gfx2_adapter *,const GFX2_ExtHeader *cmd);
int gfx2_video_caps(const struct gfx2_ext_caller *,struct gfx2_adapter *,W code,GFX2_ExtCaps *tmp);
```
宣言は使う枝番が足す（4b-1 が型と video_plan・video_plan_input・video_begin・video_bytes、4b-2 が struct video_read_view と snapshot の 3 口、4b-3 が表の型と gfx2_video_caps、4c-1 が video_upload と upload の担当、4d-1 が video_sample_row、4d-2 が video_blit と blit の担当）。video_plan の binding の欄は、確定稿の struct native_screen *screen を置き換えた物（rows は binding の ops、ctx は binding の screen.ctx、dirty は binding 自体を取るので、screen だけでは呼べない）。video_hold・video_own_holds と、面ごとの R/W の保持の表は置かない。口は同期で、戻った時に終わっている。呼出しをまたいで残るのは面の fence（last_write・last_read）と scan 参照だけ。Frame の解決は video_plan_input の1口で、全 plane の形・世代・本人・lock を入口で1回検査する（S-I-1。順は上の「planner の拒否の順」の 2〜6）。
planner は形・caller・既知故障の拒否を負 rc で返し、有効な形なら rc=0 と out.how=NOSUPPORT/SW（初版は HW を返さない）。UPLOAD は宛先 plane 配列のみ、BLIT は全 source、dst、target と面の交差（clip。端点は 64 bit で計算）、dst の転送形式と色表を返す。video_plan の UPLOAD の部は 4b-1、BLIT の部（dst の解決・交差・転送形式と色表）は 4d-2 が足す。各通常 plane の path は上の「経路」のとおり。video_bytes は VIDEO_KVA なら kva、VIDEO_AS_MAP なら面の map_va に、row×pitch+off を足した番地と同期コピーする。map は kernel 自身が gfx2_map で作った物なので、PTE・PA・cache 属性の突き合わせと、そのための paging の照会口は足さない。offset+len≤面 bytes は planner の形の検査で済んでいる。caller の判定は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1。
DRAW は bind 済み head/mode と transfer_fmt、native_ops.rows が揃う時だけ VIDEO_DRAW_ROWS。binding の screen.ctx と帯の矩形・転送形式の行バイトを rows に渡す。専有は1画素1番号。通常面には rows を呼ばない。422の4Bと NV12 の2Bは packed 色関数を通さず保存する。 DRAW の begin は先行依存の待ち（詳細3 の段 D-c の gfx2_draw_wait。backing が S の DRAW は待つ物が無く 0）だけで、grant は planner が入口で確かめた物を使う。DRAW に end の処理は無い。sys/hal/gfx/v2/fence.c（gfx2_cpu_end） の gfx2_cpu_end は通常面だけに使う。DRAW の dirty は rows 成功直後の交差通知1回、DIRECT flush・SHADOW の追加 dirty は0。
video_sample_row の x・y は b の target と同じ座標系の点（同期の BLIT は宛先の面の座標、詳細5 の layer は head の画面の座標。target の原点は負でもよい）で、標本の位置は i=x−target.x、j=y−target.y から下の式で求める。count 画素分の ARGB を argb に返す。値は補間の後、b の correct が 1 なら行列を掛けた後で、量子化の前（A=255）。量子化は呼ぶ側が 1 回行う。戻りは 0 で、途中の失敗は無い。src の snapshot[0] が NULL なら live[] を video_bytes で読み（caller を渡す）、非 NULL なら詰めた snapshot の行（pitch[]）から同じ位置を採る。snapshot から採る時は caller を使わないので、layer は NULL を渡す（present・色の交換・親の復帰は、SET を呼んだ呼び手の文脈の外で走る）。
### 4b の保持・snapshot と利用側の結線

V/video.h の Frame の解決は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1、待ちは S-I-2、待ちの故障は S-I-3、snapshot/drop は S-I-4、owner の終了は S-I-7。詳細5の実呼出しはこのヘッダを include する。詳細6のソフト復元は SDK の中で本人の lock を使うので、このヘッダを使わない。同期 BLIT は live[] を video_bytes で読み、layer の video_sample_row は詰めた snapshot 行から同じ位置を採る。

V/video_snapshot.c（4b-2）は、確保と写しの本体 video_snapshot_fill と、それを包む S-I-4 の video_snapshot を持つ。

video_snapshot_fill(p, f, layer_owner, out) は、Frame の解決（video_plan_input）と読取りの待ちが済んだ plan を受けて、次の順。解決も待ちも行わない。どの失敗でも out は不変。
1. どれかの plane の path が VIDEO_NONE なら NOSYS（CPU から読めない面は写せない）。
2. 量は Σ(rowBytes×rows) を 64 bit で足し、4096 B のページに切り上げる。ページ数が int に入らなければ NOSPC。
3. pgalloc_alloc_n_owner(layer_owner, ページ数, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE, pgalloc_limit_pfn(), LEDGER_BOTTOM_UP, &pfn) で連続ページを取る（sys/hal/gfx/v2/sysmem.c の通常 S と同じ範囲と向き）。0 が返ったら NOSPC。layer_owner は RAM を取れる owner（AS か PERSIST の種別）で、DEVICE の種別は pgalloc が拒むので NOSPC になる。
4. 番地は P2V(pfn×4096)。plane 順に有効行だけを詰めて写す（snapshot[i] は前の plane の量の後、pitch[i] は rowBytes）。
5. view に fmt・w・h・n・live[]・snapshot[]・pitch[]・alloc_owner・pfn・npages を記して 0 を返す。

video_snapshot(a, ag, caller, f, layer_owner, out) の署名は S-I-4 のまま変えない。順は、video_plan_input（負はその rc）→ plane 順に video_begin(読取り) で先行の書込みを待つ（負はその rc。STALE か IO）→ video_snapshot_fill → 各 plane に gfx2_cpu_end(読取り)。解決と待ちをまだ済ませていない呼び手が使う。詳細5 の SET は、自分の入口の検証で video_plan_input を 1 回、遷移の中で待ちを 1 回済ませた plan を video_snapshot_fill に渡し、解決と待ちを繰り返さない。

video_drop_snapshot は、npages が 0 なら何もせず 0。そうでなければ pgalloc_free_n_owner(alloc_owner, pfn, npages) を 1 回呼び、戻りに依らず view を空にする。返却が偽なら IO を返すだけで、pin・返却待ち・再試行・隔離の記録は持たない。snapshot の後は元の面に何も保持しない。元の面の UPLOAD と free はそのまま通り、表示は取得済みの画素のまま。同じ sid の再 SET は新たに取得した画素を使う。基点は sys/kern/mm/pgalloc_owner.inc の pgalloc_alloc_n_owner と pgalloc_free_n_owner。

|担当|接続と確認先|
|---|---|
|4b|V/video_snapshot.c は snapshot の確保と返却だけを持つ。UPLOAD・BLIT は呼出しの中で終わるので、owner の終了で4bが回収する物は無い。|
|5c|VIDEO_LAYER の照会の登録は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-3。layer が確保する snapshot の layer_owner は常駐の LEDGER_OWNER_KERNEL（sys/kern/mm/pgalloc.h。K0b の session の退避像と同じ置き方で、sys/hal/gfx/gfx_core.c が同じ owner で連続ページを取っている）。確定稿の LEDGER_OWNER_GFX は DEVICE の種別で、今の pgalloc は RAM の確保を拒むので使えない。SET は解決と待ちを済ませた plan を video_snapshot_fill に渡して写しを取る。SET・OFF・owner の終了で、表示を止めてから旧 snapshot を video_drop_snapshot で1回返す。owner の終了は gfx2_owner_release（sys/hal/gfx/v2/owner_release.c）が layer の停止口を直に呼ぶ（S-I-7）。走査対象と停止順は S-O-1。|
|6e|MPEG のソフト復元は SDK の中で動き、kernel に登録・保持・停止口を持たない（[境目の表 v4](GFX_LIB2_SHARED.md) の S-R-4）。装置経路を出す段で、照会の装置側実体に MPEG code を加える。|
## 3　部品の大きさ

面の常設量は Σ(desc.pitch×rows)。UPLOAD は一時領域を取らない。layer の snapshot は Σ(rowBytes×rows)（640×400 NV12 は384,000 B、4 KiB ページ94枚。192 KiB kernel heap の外）。BLIT は例として64画素帯のARGB 256 B と出力最大256 B、行列・plane view は呼出しローカル。全画面 RGB 複製・永続診断表は不要。PC-98 の vmkernel.lz4 508 KiB、起動 FD 空き64 KiB、kdebug.bin の image/mem 各256 KiBはビルドの既存上限で確認。共通コードを含む MINIMAL と PowerMac のリンクも確認する。

## 4　ファイルごとの変更と段

各行は半日〜1日の実装単位（段の中の枝番が 1 単位）。V は sys/hal/gfx/v2、GF は sys/dev/video/geforce（§1 と同じ略記）、U は userland/lib/gfx/v2。実装の最初の段（§5 冒頭の host の fixture と変異だけ）は main に入っている（tests/registry.toml の gfx2_video_order・gfx2_upload_copy）。製品の変更は 4a-1 から始める。

**基点（始める SHA の条件）。** **2026-12-13 の改め (ユーザー決定「OK」):** 4a-1 から 4e-1 までの基点は「詳細3 の全段 (E を除く) と詳細8 の M2-準 が main に入った SHA」に緩め、M2 の統合の枝と並行する。4a-2 は M2a-2 より先に入れ、M2a-2 の shell 交代の片付けは 4a-2 の surf_release の上で書く。V/extended.c・gfx2_draw_abi・gfx2_reserved_status を触る段は 1 本ずつ取り込む。M2a-2 も gfx2_draw_abi・kdebug_display を触るので、統合の枝は main を取り込むたびに、その時点の枝番の host fixture と両機種の make all を回し直す。4e-2・4e-3 は M2c の後のまま。以下の元の文は、M2 の段の条件を除いて生きている。 順は 波 0 → … → 詳細3 → M2 → 詳細4〜6 → R1。4a-1 の基点は、詳細3 の段 B-2・C-1〜C-4・D-a〜D-d・F-1a・F-1b・F-2・F-3a〜F-3d（E は持越しで要らない）と、詳細8 の M2-準・M2a-1〜M2b-6・M2-統合・M2c-1〜M2c-7 が main に入った SHA。その SHA は依頼文に PM が書く。枝番が直に使う先行の物は次のとおり（どれも上の基点に含まれる）。

|枝番|使う先行の物|
|---|---|
|4a-1|詳細3 の段 A の番号ごとの正長（V/extended.c の command_bytes）と公開ヘッダの置き方（os32_gfx2_ext2d.h）。|
|4a-2|詳細3 の段 C-2（通常 S は提供者の caps に依らず形式 1..8）。|
|4b-1|K1c・K1b の binding（V/draw_bind.h）と scan 参照。|
|4b-3|K1b の部品の contracts の形（V/draw_bind.h を足した所）。|
|4c-1|詳細3 の段 C-3（gfx2_ext_command が 3 引数、gfx2_ext_copy が無い、wm_extended が gfx2_wm_enter で包まれている）。|
|4d-2|詳細3 の段 C-1（lib/gfx2_pixel.h の量子化、gfx2_session_colors）と段 D-c（gfx2_draw_wait、GeForce の DRAW が V）。|
|4e-1|詳細3 の段 F-2（U/queue.c の同期の規則）、詳細8 の M2-準（GX の契約）。|
|4e-2|詳細8 の M2c-2 の fixture の土台（実 SDK と実 HAL を標準4面と of_fb の模型に結ぶ形）。|
|4e-3|詳細8 の M2c-1 の gfxdiag（userland/system/gfxdiag.c と両像の登録）。|

**登録の規則（今の main）。**
- V の新しい .c は、build/sources/common.mk と build/sources/order.mk の wildcard（sys/hal/gfx/v2/*.c）で実行集合に入る。build/sources/ownership.mk には `OWN_FILE += sys/hal/gfx/v2/<名前>.c|共通実装|-` の 1 行を足す（今の plan_actual.c・draw_bind.c の行と同じ形）。V は両機種で組まれるので ppc_common_compile も回す。
- U の新しい .c は、build/libs.mk の GFX2_SRC と build/ppc-user.mk の PPC_GFX2_SRC の wildcard で両 CPU の libos32gfx2.a に入る。archive の規則は足さない（PowerPC の archive は main にある）。ownership.mk に `OWN_COMPILE += userland/lib/gfx/v2/<名前>.c|pc98|powermac` を足す。
- sdk/ と lib/ の新しいヘッダは置き場の規則（ownership.mk の OWN_DIRECTORY の sdk・lib）に入るので、行を足さない。Rust は sdk/rust/os32api/src/lib.rs に pub mod の 1 行。
- GF の変更は既存のファイルだけで、新しい .c を足さない（build/geforce-module.mk の GEFORCE_OBJS は変えない）。変えるのは GEFORCE_DEF_SOURCES と tools/prototypes/geforce_imports.def の contracts の各 1 行。
- host の fixture は tests/support/fixtures/gfx2/ に C、tests/gfx/ に runner、tests/registry.toml に検査。新設の検査の spec はこの文書の「各実装段の画素・資源・結合試験」、載せ替える 2 つ（gfx2_video_order・gfx2_upload_copy）の spec は今の「5　順序 + host の fixture の試験」のまま。registry の sources には、組むソースと取り込むヘッダを今の並べ方で足す（V/extended.c を sources に持つ検査が os32_gfx2_ext2d.h を並べている形）。
- V/extended.c が新しい V のファイルを呼ぶようになる枝番（4b-3 の video_caps.c、4c-1 の video_ext.c・video_plan.c・video_upload.c、4d-2 の video_blit.c・video_sample.c）は、V/extended.c を組む runner にも同じ変更で手を入れる。V の .c を名前で並べて V/extended.c を組む runner（今は tests/gfx/gfx2_packed_core.py の一覧）には、新しい .c の名前を足す。V の .c を glob で組む物（tests/gfx/gfx2_pc98_bind.py の一覧と、それを使う検査）は自動で入る。どちらも、新しいファイルが引く記号（check_caller_read_range など）が土台に無ければ §5 の冒頭の止まり方で一覧にする。tests/support/gfx2_host.py の BACKING_SOURCES には足さない（V/extended.c を含まない一覧で、約 100 件の検査の入力になっている）。動画の新設の fixture は、BACKING_SOURCES に動画のファイルを runner の中で足して組む。V/extended.c だけを組む 3 つ（tests/support/fixtures/gfx2/wm_endpoint.h を使う gfx2_reserved_status・gfx2_mpeg_wait・gfx2_mpeg_prefix）は、gfx2_ext_caps の担当は実物の V/video_caps.c を runner の一覧に足し、gfx2_extended の 2 つの担当は wm_endpoint.h に trap の模型を足す（この 3 つは code 3・7 の正長を送らない）。
- 実 kernel の表を通す既存の探針（tests/gfx/gfx2_draw_abi.py の slot の探針）は、runner が並べた kernel のソースだけで組まれ、V/surface.c と動画のファイルを並べていない。実体が移る・増える枝番が、同じ変更でその一覧に足す: 4a-2 が sys/hal/gfx/v2/surface.c（gfx2_surface_free_ref の実体）、4b-3 が video_caps.c、4c-1 が video_ext.c・video_plan.c・video_upload.c（check_caller_read_range は tests/support/fixtures/gfx2_draw_abi/slots.c に、今の copy_caller_bytes と同じ形の模型。slots.c の copy_caller_bytes の模型は今 header の 8 B しか受けないので、4c-1 が 96 B、4d-2 が 148 B の全体の写しを受ける分を足す。足さないと正長の探針が Ref の判定の前に INVAL になる）、4d-2 が video_blit.c・video_sample.c。下位で並べていない物は V/a0_weak.c の弱い既定が受け、残る未定義は §5 の冒頭の止まり方で一覧にする。足すファイルが持つ実体と同じ名前の強い定義が探針の fixture にある時は、同じ変更で fixture の側を外す（4a-2 は tests/support/fixtures/gfx2_draw_abi/slots.c の gfx2_find_alias の trap の定義。V/surface.c が実体を持つ）。
- 触る検査は、枝番の差分に .claude/skills/os32-touched-checks/touched_checks.py を回して引く（§6 は 2026-12-11 の main で引いた一覧）。新設・変更した検査は --mutate も完走する。完了の条件は触った機種の make all と触った検査（[詳細3](GFX_LIB2_D3_DESIGN.md) §4 と同じ）。

|枝番・依存|触るファイルと概算行数|
|---|---|
|4a-1　公開の型と長さ（基点の後）|新設 sdk/include/os32/os32_gfx2_video.h 約70行、sdk/rust/os32api/src/gfx2_video.rs 約75行、sdk/rust/os32api/src/lib.rs に pub mod の 1 行、新設 lib/gfx2_video.h 約25行（§2 の断片）。V/extended.c は os32_gfx2_video.h を取り込み、command_bytes に code 3 の sizeof(GFX2_VideoUpload) と code 7 の sizeof(GFX2_VideoBlit) を足す（約4行）。実行は NOSYS のまま。製品の振る舞いの違いは「code 3・7 の 8 B が INVAL、96・148 B が NOSYS」だけ。|
|4a-2　割当と free_ref（4a-1）|V/gfx2_int.h の struct gfx2_surf に alloc_ag の 1 欄、V/surface.c 約30行（gfx2_surf_new の 1 行、surf_release の切り出し、gfx2_surface_free_ref の実体。§2 の断片）、V/extended.c の NOSYS の stub を外す。tests/gfx/gfx2_draw_abi.py の slot の探針の一覧に sys/hal/gfx/v2/surface.c を足し、slots.c の gfx2_find_alias の定義を外す（上の規則。二重の定義で両 CPU のリンクが止まるため）。新設 U/video_frame.c 約80行（gfx2_video_create・gfx2_video_free）と ownership.mk の OWN_COMPILE の 1 行。KAPI の表・版（98）・生成物は変えない（gfx2_surface_free_ref は生成済み）。|
|4b-1　Frame の解決と UPLOAD の planner（4a-2）|新設 V/video.h 約45行（§2 の部品境界のうち、型・video_plan・video_plan_input・video_begin・video_bytes）、新設 V/video_plan.c 約150行（video_plan_input、video_plan の文法と UPLOAD の部、video_begin、video_bytes）。ownership.mk に OWN_FILE の 1 行。read の probe は、この枝番では V/video_plan.c が check_caller_read_range を呼ぶ形で書き、口の実体（sys/kern/exec/redir_access.c の 1 関数と sys/include/redir_access.h の宣言、計 3 行）もこの枝番で足す（製品の経路から呼ばれるのは 4c-1 から）。製品の入口からはまだ届かない（gfx2_extended は NOSYS のまま）。fixture の載せ替え（§5、§6）。|
|4b-2　snapshot（4b-1）|新設 V/video_snapshot.c 約80行（§2 の順。video_snapshot_fill・video_snapshot・video_drop_snapshot）、V/video.h に struct video_read_view と 3 口の宣言。ownership.mk に OWN_FILE の 1 行。呼ぶのは 5c からで、この枝番の受入は fixture の直呼び。|
|4b-3　能力照会（4b-1。4b-2 と並行可）|新設 V/video_caps.c 約70行、V/video.h の先頭に表の型と gfx2_video_caps の宣言、V/extended.c の gfx2_ext_caps_for に動画の番号の枝 約5行。sys/include/gfx_hal.h に前方宣言と末尾の 2 欄。GF/gf_v2_ops.c に gf_video_hw_ops 約20行、GF/gf_v2.h に extern の 1 行、GF/backend_geforce.c の初期化子に 1 行、GF/geforce_body.c に 1 行。tools/prototypes/geforce_imports.def の contracts と build/geforce-module.mk の GEFORCE_DEF_SOURCES に V/video.h を各 1 行。ownership.mk に OWN_FILE の 1 行。3 部品（Cirrus・Trident・GF）の世代が進むので、両機種の make all で組み直す。|
|4c-1　UPLOAD の入口と実行（4b-2・4b-3。載せ替える gfx2_upload_copy が実 V/video_snapshot.c を組む）|新設 V/video_ext.c 約35行（video_run と upload の担当。§2 の断片）、新設 V/video_upload.c 約60行（§2 発行順 3・4）、V/extended.c の code 3 の枝 2 行、V/video_caps.c の op=1 の bit、V/video.h に宣言。ownership.mk に OWN_FILE の 2 行。入口の対照の載せ替え（gfx2_upload_copy）と既存の追従（§6）。|
|4c-2　UPLOAD の経路と画素の受入（4c-1。4d-1 と並行可）|製品のソースは触らない。新設 fixture gfx2_video_upload（§5）。|
|4d-1　整数の標本化（4b-2。struct video_read_view を使う。4b-3・4c と並行可）|新設 V/video_sample.c 約145行（video_sample_row と、採色・nearest・bilinear・bicubic・補正の static）、V/video.h に宣言。ownership.mk に OWN_FILE の 1 行。製品の入口からは 4d-2 まで届かない。受入は fixture の直呼び（新設 gfx2_video_sample）。|
|4d-2　BLIT の入口と実行（4c-1・4d-1）|V/video_plan.c に video_plan の BLIT の部 約50行（dst の解決、交差、転送形式と色表）、新設 V/video_blit.c 約95行（§2 発行順 5）、V/video_ext.c に blit の担当と video_run の末尾の差し替え（空の交差と code の分け。§2 の断片）約15行、V/extended.c の code 7 の枝 2 行、V/video_caps.c の op=2・3 の bit、V/video.h に宣言。ownership.mk に OWN_FILE の 1 行。新設 fixture gfx2_video_blit と既存の追従（§6）。|
|4e-1　SDK の 2 口（4d-2）|新設 U/video_draw.c 約60行（§2「SDK の入口」）と ownership.mk の OWN_COMPILE の 1 行。新設 fixture gfx2_video_gx（実 U/video_draw.c・queue.c と、KAPI と WM の表の stub）。|
|4e-2　両機種の全組の受入（4e-1）|製品のソースは触らない。新設 fixture gfx2_video_sdk（実 SDK と実 HAL を、標準4面の模型と of_fb の模型に結ぶ。全 45 組、部分 present。WM の欄9〜11 の S と V は、CPU から見える V を持つ模型の提供者の走行で見る）。|
|4e-3　gfxdiag とゲスト（4e-2）|userland/system/gfxdiag.c に動画のサブコマンド video 約70行（§5 の「gfxdiag video」）。両像の登録・包装・収録は M2c-1 の物をそのまま使い、足さない。両機種の make all と像の上限、ゲストの受入。持越し GFX2-D4-PROXY-TO-PRODUCT（docs/tasks/DEFERRED_TESTS.md）は 4b-1・4b-2・4c-1 の載せ替えで閉じる（台帳の更新は PM）。詳細5/6への引渡し。|

4a の割当・寸法変異、4b の planner・能力番号変異、4c の最終行 probe 変異、4d の採色・補間・dirty 変異、4e の全組・共有 queue 変異は各担当の枝番で受入する。各枝番は tests/support/fixtures/gfx2/ の担当 fixture と tests/registry.toml の検査・変異を同じ変更で登録する。
## 5　順序 + host の fixture の試験

最初の段（main に入っている）で、下表の各変異が対応する観測を壊すことを確かめた。その時の fixture は、まだ無い製品の代わりに fixture の中の代理（hold・own_holds・resolve・休止組・返却待ち、4 引数の残部コピー）を採点している。4b-1・4b-2・4c-1 が、同じ観測を製品の実体（V/video_plan.c・V/video_snapshot.c・V/video_ext.c）に結び直し、代理とその変異を外す（下の「載せ替え」）。

host fixture のリンクで設計に無い未定義の記号や模型が要る時は、実装者は埋めず、1 つごとに止まりもしない。リンクを最後まで流し、未定義の記号の全部を 1 枚の一覧で報告する。設計者が 1 回で埋める（[詳細1](GFX_LIB2_D1_DESIGN.md) §5 の冒頭と同じ止まり方）。製品の振る舞いを変える物だけ通常の往復に戻す。

|順序・期待の出所|host fixture の対照|変異|
|---|---|---|
|4の実呼出し（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-1、S-I-2）|V/video.h を使い、未完の先行書込みを持つ plane を読む（4b-2 の snapshot）。待ち完了時に元を17から93に変え、読んだ値は93。世代違いの Ref は STALE、別の持ち主と lock 中は BUSY、いずれも転送0（4b-1）。|begin を省いて読む、plane 0 の世代だけを見る。|
|待ちの故障（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-3）|UPLOAD（4c-2）と BLIT（4d-2）の先行 fence の待ちを故障させる（提供者の待ちが TIMEOUT を返す場合を含む）。当回は IO、adapter は LOST、標本化・格納は0、宛先の画素は不変。既に失敗の区間に入っている f を持つ面は STALE で、adapter は変わらない。|待ちの失敗の後も転送を続ける。|
|5c の実呼出し（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-4、S-I-7、S-O-1）|5c の fixture が採点する（詳細4 の枝番は代理を置かない）。5c に載せる観測: SET→owner の終了で、SET を呼んだ owner の組の停止口が1回呼ばれ、snapshot の pfn/n が1回返る。面の owner や snapshot の alloc_owner では組を引かない。休止組を含む走査。|owner の終了で停止口を呼ばない。|
|SET/OFF の確定→旧 snapshot の返却（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-4）|5c の fixture が採点する。5c に載せる観測: SET→再 SET と SET→OFF で、旧 snapshot の pfn/n の返却を各1回。表示は新しい画素または OFF。snapshot の後に同じ sid へ UPLOAD しても、再 SET まで表示は旧画素のまま。|旧 snapshot を返さない、旧 snapshot を表示に残す。|
|gfx2_extended の入力（[境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5）|USER/WM で誤長は INVAL、末尾不足は INVAL で待ち・発行0、正常な非整列入力は成功（4c-1。製品の V/video_ext.c の担当を通す）。|末尾不足のまま発行する。|

### 各実装段の画素・資源・結合試験
|項目・順序|fixture の観測|変異|
|---|---|---|
|4a ABI 配置|i386/PPC の C/Rust で prefix・全 offset と [境目の表 v4](GFX_LIB2_SHARED.md) の S-L-3、S-L-7 の長さを照合（4a-1）。code 3・7 は 8 B が INVAL、96・148 B が NOSYS で、USER と固定 WM の両方（4a-1）。生成 slot の実 wrapper→target→C4 を呼び、gone の前後番兵と4B値を成功・拒否で照合（4a-2）。4B の最終1Bが書けない USER の番地は wrapper が kill し、target の回収0（wrapper の出力範囲の探針。4a-2）。|target を旧 free に替える、out を1Bに縮める、plane の offset をずらす、code 7 を 8 B で受ける。|
|4a 割当→desc|幅5×高3、全5形式で上表の sid 数・寸法・行末。第三面割当失敗で既割当を解放、out 不変。|420 の切上げを切捨て。|
|4a 両機種の実割当|各提供者の実 caps と実 HAL の surface_create を用い、全5形式が S で成功（標準4面の shim の caps、GeForce の caps（pitch_align 64）、of_fb の実 caps（提供者の fmt_surface は INDEX8 だけ）の 3 通り。pitch は面ごとに違ってよい）。of_fb の RGB scanout は拒否（今の mode と同じ寸法・同じ SCANOUT の用途で作った 2 つの S を、提供者の mode_set（of_fb の表の口）に同じ INDEX8 の mode で渡し、INDEX8 の面は成功、RGB565 の面は今の of_fb の INVAL。違いが面の形式だけの対照にする。公開の gfx2_mode_set は RGB565 を HAL で先に拒むので、of_fb 自身の形式の判定を見るには使わない）。幅65537、古い ag は create 0回。最終 desc 失敗は最後の sid まで逆順回収（gen の無い sid は既存の free）。装置世代が進んだ後の free は本人の旧割当だけ解放。free の引数の a・ag が Allocation と違えば INVAL で呼出し0。同じ本人の別 adapter の生存 Ref に差替え STALE、他 owner の生存 Ref に差替え BUSY。いずれも両面と拒否 Ref は存続。既に free した sid は STALE で gone=1。|先に u16 にキャスト、desc 成功後に sid を記録、adapter 照合と owner 照合を個別に外す。|
|owner→各 plane→実面 planner|最後の UV が別 owner/別世代/lock中/転送不能の順に BUSY/STALE/BUSY/NOSUPPORT（check=1 の戻りが 0）。同じ面を 2 つの plane に置く・alias を plane に置くは INVAL。発行口との比較は4c/d。照会で alloc・wait・発行・dirty がゼロ（4b-1）。|plane 0 の判定を全 plane に流用。|
|4b scan|内部 fixture で通常面を pending の flip の参照（scan_ref と pend_sid）に注入し、次に現 scan に着地させる。両状態で UPLOAD の書込み planner は BUSY（4b-1）、BLIT の dst も BUSY（4d-2）、front 不変。表示停止・復元は詳細5の結合試験。|alias bit だけで判定。|
|4b snapshot|未完の先行書込みを持つ面から snapshot を取る。待ち完了時に元を17から93に変え、snapshot は全行93。ページ不足は NOSPC、out の番兵不変。drop で同じ pfn/n を1回返す。snapshot の後に fixture が元の面の画素を直に書き換え、次に free しても snapshot の画素は不変で、free は成功。書き換えの後の 2 つ目の snapshot は新しい画素で、1 つ目は旧画素のまま（4b-2）。解決と待ちを済ませた plan を video_snapshot_fill に渡すと、解決と待ちの回数は増えない。fmt が 0 の Frame や使わない plane の Ref が 0 でない Frame を video_snapshot に直に渡すと INVAL で、out は不変・確保 0。snapshot を取った面への実 UPLOAD との対照（plane は新しい値、snapshot は旧い値）は 4c-1。|先行書込みを待たずに写す、drop で返さない。|
|4b 能力|25組と補正付き20組を [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-2 と §2 の枝番ごとの値に照合。GF 部品の実物の初期化（GF/geforce_body.c の geforce_module_init）を、ID 0x022110de の resources を持つ fixture の context で呼び、出てきた表を実 gfx2_adapter_register で登録する。登録済みの a->v1 の video_hw が実物の gf_video_hw_ops、video_pci_id がその ID で、gfx2_ext_caps が query を呼び §2 の 9 個だけ hw=1。resources の ID を別の値にすると全部 0（fixture は表と ID を手で入れない）。video_hw が NULL の提供者は hw=0。有効でない細分は INVAL で out 不変（4b-3）。|video_hw が NULL でも hw=1 を返す、基本の値を AND で集める、now_sw を常時1（実行を結んでいない op が残る 4b-3 と 4c-1 の間だけ検出できる。全 op が結ばれる 4d-2 で製品と同じ値になるので、4d-2 が外す）、部品の表の初期化子から video_hw を外す、部品の初期化の ID の代入を外す。|
|全範囲検査→待ち→転送|非連続 VA、異なる pitch/offset、最終行末がページ端。最後1B不足・VA wrap・短 pitch で全 sid と padding 不変（planner の拒否は 4b-1、実行の不変は 4c-2）。|最後の plane の範囲検査を省く。|
|4c 入力と経路|check=0/1 双方で短 pitch・最後1B不足・末尾ページ読取不可は INVAL、非整列の完全 payload は成功（4c-1）。S・可視 V と USER の実 gfx2_map で作った G（通常 lease 未登録）で実面照会 SW→UPLOAD→実 map 読戻し（4c-2）。4d は同じ G を source/dst として読書きする。map の無い G と kva の無い V は実面照会 NOSUPPORT、実行 NOSYS、転送0。map の無い G は製品の入口では作れない（G は作成の時に map される）ので、fixture が作成の後に既存の gfx2_map_detach で map を外して作る。入力が宛先の G の map の中を指す時は INVAL。各経路で422上位バイトと UV の番兵を往復。|末尾行の probe を省く、4Bセルの上位を消す、map の無い G に書く。|
|422/420採色→等倍変換|Y=81,U=90,V=240 → RGB(255,0,0)。U/V交換、Y0/Y1差、奇数 crop・最終行・最終奇数列で個別 plane の番兵を比較（4d-1）。|YV12 を I420 と同じ順に読む。|
|CONVERT→各 BLIT→clip|中性クロマと Y=[16,235] を2→4。nearest=[0,0,255,255]、linear=[0,64,191,255]、cubic=[0,52,203,255]。縦1→多、2軸の非対称入力、左端を切った部分が全体の同位置と一致（4d-1）。live の面から採った行と、同じ画素を詰めた snapshot から採った行が一致。|bicubic を linear に交換、または clip 後に座標を起算。|
|補間→色補正→量子化|R/B交換行列で既知の赤が青、負バイアス飽和（4d-1）。RGB565 の LE バイトと INDEX8 の同距離時最小番号、専有の番号≤15、対象外の宛先形式は実面照会 NOSUPPORT（4d-2）。|補正を量子化の後に移す。|
|先行 fence→書込み→失敗|最初の fence 失敗は IO、宛先保存、再送回数0。宛先 rows の負 rc は IO、再送回数0（UPLOAD は 4c-2、BLIT は 4d-2）。|IO の後に全命令を SW 再送。|
|4d 帯ごとの確定|模型の DRAW へ幅 130 の target を出す（1 行が 64・64・2 画素の 3 帯）。第1帯成功後、第2帯の rows が負 rc なら dirty 通知は第1帯だけ、当回は IO、adapter は LOST で世代が進み、第3帯以降の rows は0。空交差は rows・待ち・dirty が 0 で戻りは 0（転送できない経路の面でも 0。同じ面の空でない交差は NOSYS）。画面の持ち主でない呼び手と、grant の無い時（DISPLAY_V1_PRESENT_OK が偽）の DRAW 宛は BUSY で rows 0。通常面の dst は clip の外が不変（4d-2）。|rows 前に dirty、失敗の後も次の帯を書く、grant の確かめを外す、空の交差より先に経路の NOSYS を返す。|
|両機種の同じ SDK→upload→blit→部分 present|host の物理 front を比較し、交差だけ更新、外の未確定画素を次回まで保持（4e-2。標準4面の模型と of_fb の模型）。ゲストは両像の gfxdiag video で同じ frame・引数・論理出力と復帰を確認（4e-3）。|blit の末尾で全面 present。|
|4e 全25組と補正付き20組|各機種の模型・各 F でまず UPLOAD の4欄→実面照会 SW→既知 YUV の実 UPLOAD→全 plane の生バイト確認（raw の READBACK）。同じ面で CONVERT と BLIT 3種を各々無補正／補正の順に4欄→実面照会 SW→実行→独立計算の画素照合。標準4面と of_fb は全 hw=0、now_hw/now_sw/exact=0/1/1。0221 の hw=1 の 9 個は 4b-3 の fixture で見る。不可視 pool は照会 NOSUPPORT、実行は待たずに NOSYS、転送0。旧世代 STALE（4e-2）。|GF 以外にも hw を返す。|
|4e SDK 結合（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1、S-Q-1、S-Q-2、S-F-1〜S-F-4）|USER/WM の実リンクで満杯 flush→空 queue→借用 GX の動画実行を通し、先行描画の後に動画の画素が載る事を照合する。check=1 は flush/wait 0 で gfx2_extended が 1 回。先行の同期が失敗した時は extended 0。dst が別の所有 GX の面は INVAL で呼出し 0。常駐は欄23 だけ 1 回で隣の欄22・24 は 0（4e-1）。WM は欄9〜11で S/V を準備・回収し（CPU から見える V を持つ模型の提供者で、欄9 の作成 → 欄10 の desc → 欄23 の UPLOAD と BLIT → 欄11 の逆順の回収）、他 owner の生存 USER G を指定した照会・実行は BUSY（4e-2）。|借用ごとに queue を作る、失敗後にgfx2_extendedを呼ぶ、check=1 で flush する、他 owner 判定を経路判定の後へ移す。|

### 枝番ごとの検査と載せ替え

新設の検査は host（qemu-user の i386。今の gfx2 の host の検査と同じ環境）で、runner は tests/support/gfx2_host.py の run_host を使う。両 CPU で見る物は、既存の gfx2_draw_abi の探針（cross の gcc で組み qemu-user で走らせる形）に足す。

|枝番|検査|組む実物と土台|登録する変異の掛け先|
|---|---|---|---|
|4a-1|既存 gfx2_draw_abi に、7 つの型の大きさと全 offset の探針（tests/support/fixtures/gfx2_draw_abi の C の静的な探針と probe.rs。両 CPU）。|新しいヘッダ 2 つ。|os32_gfx2_video.h の欄の入替（plane の offset をずらす）、V/extended.c の code 7 の正長。|
|4a-2|新設 gfx2_video_alloc（2 構成。pc98 は下の土台、powermac は of_fb の模型で、今の gfx2_of_session と同じ組み方）。既存 gfx2_draw_abi（slot の探針の一覧に V/surface.c を足し、実 kernel の表の gfx2_surface_free_ref の期待を「死んだ sid は STALE で gone=1、前後の番兵は不変」に。Rust の 4 口の宣言の受け渡しを probe.rs と receiver.c に足す）。既存 gfx2_kapi_guard（gfx2_surface_free_ref の gone の 4 B の探針）。|実 U/video_frame.c と、BACKING_SOURCES の実 HAL。fixture の KernelAPI の gfx2_adapter_gen・surface_create・surface_desc・surface_free・surface_free_ref の欄に実 HAL の同名の関数。|lib/gfx2_video.h の切上げ、U/video_frame.c の寸法の確かめと sid の記録の位置、V/surface.c の free_ref の adapter と owner の各 1 文、sys/kapi/kapi_generated.c の gfx2_surface_free_ref の target と出力の長さ。|
|4b-1|既存 gfx2_video_order を載せ替える（下）。|実 V/video_plan.c と、今の土台（gfx2_backing.c と BACKING_SOURCES）。check_caller_read_range は fixture の模型（読める上限を fixture が決める）。|V/video_plan.c の世代の照合、owner の写し方、scan_ref の判定、map の重なり、最後の plane と末尾行の probe。|
|4b-2|gfx2_video_order に snapshot の場合を足す。|実 V/video_snapshot.c。ページの確保は土台の実 pgalloc。|V/video_snapshot.c の待ちと返却。|
|4b-3|新設 gfx2_video_caps。|実 V/video_caps.c・V/extended.c・V/backend_reg.c と、GF 部品の実物（部品の定義で組む GF/geforce_body.c・GF/backend_geforce.c・GF/gf_v2_ops.c。GF/gf_v2_ops.c を組む単位は詳細3 §6 の D-b の規則のまま。土台は、部品の表を kernel の側の表へ写して登録している今の gfx2_gf_route の組み方で、手で写している所を実物の geforce_module_init に替える）。部品の初期化が引く下位（production の用意など）は fixture の模型。|V/video_caps.c の表なしの枝と集計と now_sw（4d-2 で外す）、GF/gf_v2_ops.c の ID の比較、GF/backend_geforce.c の初期化子、GF/geforce_body.c の ID の代入。|
|4c-1|既存 gfx2_upload_copy を載せ替える（下）。|実 V/extended.c・V/video_ext.c・V/video_plan.c・V/video_upload.c・V/video_snapshot.c と土台。|V/video_ext.c の正長の写しと照合（末尾不足のまま発行する）。|
|4c-2|新設 gfx2_video_upload。|4c-1 と同じ実物。V と G は土台の模型の提供者（今の gfx2_gart_visible・gfx2_backing_submit と同じ作り方）。|V/video_upload.c の待ちの後の続行、セルの写しの幅、V/video_plan.c の path の判定。|
|4d-1|新設 gfx2_video_sample。|実 V/video_sample.c と実 V/video_plan.c（live の面の読取りに使う video_bytes の実体）。入力は fixture が組む struct video_read_view（詰めた snapshot の行と、kva を持つ fixture の面の live）。snapshot の走行は caller に NULL を渡し、target の原点が負の場合を含める。|V/video_sample.c の plane の順、フィルタの選択、座標の起算、補正の位置。|
|4d-2|新設 gfx2_video_blit。|実 V の動画の全ファイルと土台。DRAW は fixture の native_ops（rows が配列へ書き、呼出しの回数・矩形・注入した失敗を持つ）で、専有の番号の DRAW と packed の RGB565 の DRAW の 2 つ。|V/video_blit.c の dirty の位置と失敗の後の続行、V/video_plan.c の dst の scan・持ち主・grant の判定、V/video_ext.c の空の交差と経路の拒否の順。|
|4e-1|新設 gfx2_video_gx。|実 U/video_draw.c・queue.c・context.c・surface.c と、KAPI の stub・署名別の WM の表の stub（今の gfx2_draw_l0 と同じ作り方）。|U/video_draw.c の check=1 の枝、同期の失敗の後の呼出し、所有 GX の照合。借用の queue は U/context.c。|
|4e-2|新設 gfx2_video_sdk（構成は詳細8 の M2c-2 の gfx2_sdk_golden と同じ 2 つ）。|実 SDK と実 HAL を、標準4面の host の I/O 模型と of_fb の模型に結ぶ。WM の欄9〜11 の S と V は 3 つ目の走行で、CPU から見える V を持つ模型の提供者（gfx2_backing.c の土台）と実 WM の表（sys/kern/exec/shell_service.c。wm_endpoint.h の取得の形）。|V/video_caps.c の表なしの枝（GF 以外にも hw を返す）、V/video_blit.c の末尾（全面の確定を足す変異）。|
|4e-3|既存 gfx2_gfxdiag_image（変えない）と、両像の make all・ゲスト。|実 gfxdiag。|無い（ゲストの受入）。|

**載せ替え（4b-1・4b-2・4c-1）。**
- gfx2_video_order（4b-1・4b-2）: tests/support/fixtures/gfx2/gfx2_video_order.c の代理（struct hold・resolve・own の除外・group の休止と隔離・返却待ちと再試行・表示の模型）を全部外し、実 video_plan・video_plan_input・video_snapshot・video_drop_snapshot を呼ぶ場合に書き直す。観測は上の表の「owner→各 plane→実面 planner」「4b scan」「全範囲検査」「4b snapshot」の行と、最初の表の S-I-1・S-I-2 の行。今の変異 22 件（gfx2_video_alias_by_sid から gfx2_video_retain_reader まで）は代理の文に掛かっているので全部外し、上の表の掛け先の変異に替える。runner の「4b lifetime hold not connected to free」の期待 RED を外す（snapshot の後の free は成功が正）。registry の expect・limits・sources を今の形に直す。層の停止と旧 snapshot の返却（今の exchange・suspended・owner_drain の場合）は 5c の fixture へ送り、ここには残さない。
- gfx2_upload_copy（4c-1）: fixture の 4 引数の代理（fixture_upload・wait_plane・issue_upload）と、runner が V/extended.c を書き換えて代理へ渡す仕掛けを外し、実 gfx2_extended（USER は gfx2_extended、WM は固定の呼び手の gfx2_extended_for）から実 V/video_ext.c を通す。観測は「誤長（95 B・8 B）は INVAL」「正長で読める範囲が 95 B まで（末尾不足）は INVAL で、待ち・書込み 0」「奇数番地の完全な 96 B は成功し、実 S の plane に 4 B のセルが載る」「snapshot を取った面へ実 UPLOAD すると、plane は新しい値、snapshot は旧い値のまま」。読んだ回数（先頭 1 回・残部 1 回）は数えない（S-I-5）。変異は gfx2_upload_short_wait・gfx2_upload_short_issue の 2 件を V/video_ext.c の写しの文に掛け直し、回数の 3 件（gfx2_upload_header_reread・gfx2_upload_peer_recopies_header・gfx2_upload_tail_recopies_header）を外す。期待 RED「4c upload handler missing」を外す。
- gfx2_mpeg_wait（4b-1）: 「4b の resolver・stop_lost・逆順解除」は設計から外れているので、fixture の期待 RED の 1 行（EXPECTED_RED）とその上の説明の注釈を外し、registry の limits を直す。その前の観測（code 6 の 412 B は header の後に拒否され、待ち・停止・画素の変化が 0）は通常の合格の条件として残す（戻りの値は詳細6 の 6a が NOSYS に替える）。待ちが読取りだけを見る事と、書込みの待ちが故障した後に読取りを待たない事は、同じ fixture の gfx2_cpu_begin の直呼びの 2 つの場合と変異 2 件（gfx2_mpeg_wait_read_only・gfx2_mpeg_wait_continue_after_fault）で今のまま見る。

### gfxdiag video（4e-3）
gfxdiag の項目は `display|owner|surface|mode|rotate|video|overlay|mpeg|3d|dev|scroll|legacy [step]`。重ね合わせの 9 場面は [GFX_OVERLAY_DIAG](GFX_OVERLAY_DIAG.md) を参照。


詳細8 の M2c-1 の gfxdiag（userland/system/gfxdiag.c。両機種で同じソース）に、引数 video のサブコマンドを足す。ほかの項目と同じく、成功は「gfxdiag video OK」と終了 0、失敗は「gfxdiag video FAIL <段の名前> rc=<値>」と終了 1。機種の分岐は入れない。
1. gfx2_draw_enter(0) と gfx2_draw_screen で DRAW を得る。a は gfx2_adapter_info の flags に GFX2_AF_ACTIVE が立つ番号、ag は gfx2_adapter_gen。gfx2_session_info の colors が 0 でない時（番号の色表を使う session）だけ、gfx2_draw_palette で 0〜15 に既定の 16 色を入れる。
2. 能力: 基本 3・7 と細分 45 個を gfx2_ext_caps で引き、hw=1 の細分の数を「gfxdiag video caps hw=<数>」の 1 行で出す（判定には使わない。装置の物理の違いが出る行）。now_sw と exact が全部 1 でなければ FAIL caps。
3. 基準の色: DRAW の (16,48) と (24,48) の 1 画素に gfx2_draw_fill で GX_COLOR_ARGB の赤 (255,0,0) と白 (255,255,255) を描き、gfx2_draw_get で生の値 R・W を読む。
4. F=1..5 の順に、幅 16×高 8 の Frame を gfx2_video_create で作る。入力は、列 0〜7 が Y=81・U=90・V=240（赤）、列 8〜15 が Y=235・U=128・V=128（白）。gfx2_video_upload を check=1（戻りが 1）→ check=0 の順に呼ぶ。
5. 同じ Frame を DRAW へ 4 回出す（どれも check=1 が 1 → check=0）。x0=16+(F−1)×48 として、CONVERT は target (x0,64,16,8)、BLIT の nearest・bilinear・bicubic は src 全体を target (x0,80,32,16)・(x0,104,32,16)・(x0,128,32,16)。補正は無し。
6. 照合: 各 target の左の領域の中心（16×8 は (x0+3, y+4)、32×16 は (x0+6, y+8)）の生の値が R、右の領域の中心（(x0+12, y+4) と (x0+26, y+8)）が W。gfx2_draw_get で読む。境目から離れた点なので、どのフィルタでも同じ値になる。外れは FAIL pixel。
7. 確定: gfx2_draw_present で F=1〜3 の列の矩形 (16,48,144,96) だけを確定し、次に F=4・5 の列の矩形 (160,64,80,80) を確定する。
8. gfx2_video_free を 5 回、gfx2_draw_close。

### 実装の依頼に添える送り項目

sol の照合 r3（確定可）が、枝番の依頼に添えるよう挙げた物。本文の該当の行にも入れてある。

|枝番|添える事|
|---|---|
|4a-2|of_fb の RGB scanout の対照は、公開の gfx2_mode_set でなく提供者の mode_set に同じ INDEX8 の mode を渡し、面だけ INDEX8 と RGB565 で替えて取る（公開の口は RGB565 を HAL で先に拒むので、of_fb 自身の形式の判定が消えても検出できない）。|
|4c-1・4d-2|gfx2_draw_abi の slots.c の copy_caller_bytes の模型は今 8 B しか受けない。4c-1 が 96 B、4d-2 が 148 B の全体の写しを受ける模型を足す（足さないと、正長の探針が Ref の判定の前に INVAL になる）。|
|4d-1|gfx2_video_sample の runner は、実 V/video_sample.c に加えて実 V/video_plan.c も組む（live の面の読取りに使う video_bytes が未定義になるため）。|
|4a-2 の後 (2026-12-13、sol の 4a-2 のレビューの P3)|変異 gfx2_video_late_sid は返却の呼び出しを消すので、返却の回数だけで RED になる。sid の記録を desc の成功の後へ移す変異に直し、失敗した面が生き残ることを実 HAL の surface_desc で見る。次に gfx2_video の検査を触る段で直す。|
|4b-3 の後 (2026-12-13、sol の 4b-3 のレビューの P3)|集計の `|=` を `&=` に変える変異は、0221 の細分 9 組の hw も 0 にしてしまう。基本の 3・7 の集計の時だけ AND に変える変異に直し、細分の期待値が保たれる事も見る。次に gfx2_video_caps の検査を触る段で直す。|

### ゲストと実機

|観測|担当|
|---|---|
|全 45 組の画素、部分 present の front、WM の借用|host の gfx2_video_sdk（4e-2）と gfx2_video_gx（4e-1）。|
|0221 の hw=1 の 9 個と、ほかの ID・表なしの 0|host の gfx2_video_caps（4b-3。部品の実物の初期化から登録済みの a->v1 までを通す）。|
|両像の利用者の入口|4e-3。PC-98 は NP21/W の標準4面で、PowerMac は qemu の of_fb で、シェルから `gfxdiag video` を走らせる。期待は両機種で同じ「gfxdiag video caps hw=0」「gfxdiag video OK」と終了 0、画面は 5 列×4 段の赤と白の塊。実装者は NP21/W を操作せず、走行は取り込みの後に PM が頼む（詳細1 の K1a-ゲストと同じ進め方）。|
|実 GF の部品での登録（caps の行が hw=9）|4e の受入には入れない。実機 Ra266 の GeForce 6200 で gfxdiag video を走らせれば見える。実機の操作は個別承認で、持越しに載せるかは PM が決める。|

## 6　触る既存の検査と固定

枝番ごとの「触る既存の検査」は、2026-12-11 の main（5868cf5cd）で .claude/skills/os32-touched-checks/touched_checks.py から引いた直接の物。詳細3 と M2 が入った後の基点では数が変わるので、実装者は枝番の差分に同じ道具を回して引き直す。全枝番に共通の物は src_owner、build_sources、include_layers、link_layers、ppc_common_compile、c_dialect、ring3_instructions。

|枝番|触る既存の検査|直す期待と固定|
|---|---|---|
|4a-1|V/extended.c を sources に持つ 20 件（gfx2_cirrus_draw・gfx2_draw_abi・gfx2_gf_display・gfx2_gf_route・gfx2_mpeg_prefix・gfx2_mpeg_wait・gfx2_packed_core・gfx2_pc98_bind・gfx2_pc98_pixels・gfx2_pc98_window・gfx2_pegc_draw・gfx2_planar_budget・gfx2_planar_landing・gfx2_reserved_status・gfx2_trident_draw・gfx2_upload_copy・gfx_provider_boundary ほか）。sdk の側は kapi_sync・ring3_instructions・gfx2_abi・gfx2_caps_size・gfx2_format_id。|code 3・7 を 8 B で渡して NOSYS を見ている所を「8 B は INVAL、96・148 B は NOSYS」に直す: gfx2_draw_abi の fixture（変異 gfx2_reserved_last は code 7 の 148 B の NOSYS で今のとおり RED になる）、gfx2_reserved_status の side_effects（code 1・2 と同じ形で 3・7 を足す）と upload_boundary（header の 96 が正長になるので、読める範囲が 95 B でも 96 B でも NOSYS、header の読み 1 回・残部の読み 0。期待 RED の文は 4c の結線待ちのまま）、gfx2_upload_copy（代理なしの走行は 8 B が INVAL・96 B が NOSYS・残部の読み 0、代理ありの走行は 8 B が INVAL）。V/extended.c を sources に持つ検査の sources に os32_gfx2_video.h を足す。GFX2_Op=80、SurfaceDesc=32、fmt0拒否など既存の型の探針は変えず、新 payload の offset/size は gfx2_draw_abi の探針に置く。|
|4a-2|V/surface.c を sources に持つ 42 件（gfx2_alloc_rollback・gfx2_alias_owner・gfx2_alias_update・gfx2_surface_state・gfx2_scan_release・gfx2_free_order・gfx2_owner_release・gfx2_video_order ほか）、V/gfx2_int.h の 126 件、V/extended.c の 20 件、gfx2_kapi_guard。|既存の期待は変えない。gfx2_surface_free の入口の文と、切り出す surf_release の中の、scan_ref と surf_done を見る if の文の綴りは今のまま保つ（gfx2_scan_release の変異 gfx2_scan_release_early と gfx2_video_order の gfx2_video_free_always_busy が掛かる）。単一面の rollback（gfx2_alloc_rollback の 2 変異）の文は動かさない。gfx2_draw_abi は、slot の探針の一覧に V/surface.c を足して slots.c の gfx2_find_alias の trap の定義を外し（実体が V/extended.c から移るので、足さないとリンクできず、足すと同名の定義が二重になる）、gfx2_surface_free_ref の期待を NOSYS・出力不変から「死んだ sid は STALE で gone=1」に直す。|
|4b-1|V/video_plan.c を glob か名前の一覧で組む物（gfx2_pc98_bind の系統、gfx2_packed_core）、sys/include/redir_access.h の 36 件、sys/kern/exec/redir_access.c の kapi_range、gfx2_video_order、gfx2_mpeg_wait。|§5 の「載せ替え」（gfx2_video_order の代理と変異 22 件、gfx2_mpeg_wait の期待 RED）。gfx2_owner_release、gfx2_register_twice、gfx2_module_abi、gfx2_module_text は既存の期待を保つ。|
|4b-2|gfx2_video_order。gfx2_pin、gfx2_pin_limit、gfx2_pin_skip は触らない（snapshot は pin を使わない）。|gfx2_owner_release の単体リンクに layer の停止口の stub を足すのは、5c がその口を結ぶ段。4b-2 は足さない。|
|4b-3|sys/include/gfx_hal.h の 60 件、GF/gf_v2_ops.c の 14 件（gfx2_gf_channel・gfx2_gf_range・gfx2_gf_readback・gfx2_how・gfx2_layer_issue・gfx2_register_twice ほか）、GF/backend_geforce.c の gfx2_gf_scan・kdebug_display ほか、GF/gf_v2.h の 20 件、tools/prototypes/geforce_imports.def と build/geforce-module.mk の gfx2_layer_module_inputs・gfx2_gf_detach・gfx2_final_i1〜i3、V/extended.c の 20 件。|既存 STRETCH の exact 除外を維持。GF の物理能力定数を理由に既存 command の期待を緩めない。新しい動画の表に版・size・text の検証を足さない。gfx2_gf_scan は fixture の定義を足さない（部品の表の初期化子の `&gf_video_hw_ops` は、今の `&gf_draw_ops`・`&gf_backend_v2` と同じ初期化子の中にあり、同じ扱いでリンクから落ちる。落ちずに未定義になった時は §5 の止まり方）。kdebug_display（tests/gfx/kdebug_display.py の verify_probe_build）は GF/backend_geforce.c を部品の定義で前処理するので、GF/gf_v2.h の extern が製品・診断の両方の構成で読める事を見る。gfx2_layer_module_inputs の sources に V/video.h を足す（V/draw_bind.h と同じ並べ方）。gfx2_reserved_status の gfx2_ext_caps は、基本 3・7 の値が全 0 のまま（表なしの提供者）で、細分の INVAL を見ている番号が動画の有効な 45 個に当たっていれば別の無効な番号に替える。V/extended.c だけを組む 3 つの runner の一覧と、gfx2_draw_abi の slot の探針の一覧に V/video_caps.c を足す。|
|4c-1|V/extended.c の 20 件、gfx2_upload_copy、gfx2_reserved_status、gfx2_draw_abi、wm_endpoint.h を使う 3 つ。|§5 の「載せ替え」（gfx2_upload_copy）。gfx2_reserved_status は upload_boundary の場合と期待 RED、変異 gfx2_reserved_status_reread_upload、観測 6 を外し（入口の対照は gfx2_upload_copy が持つ）、side_effects の code 3 は誤長の INVAL だけにし、gfx2_ext_caps の基本 3 の期待を (0,0,1,1) に直す。gfx2_draw_abi は、slot の探針の一覧に video_ext.c・video_plan.c・video_upload.c、slots.c に check_caller_read_range の模型と 96 B の全体の写しを受ける copy_caller_bytes の模型を足し、code 3 の 96 B の期待を「文法の正しい payload で plane の sid が 0 → STALE」に直す。wm_endpoint.h に gfx2_ext_video_upload の trap の模型。|
|4c-2|無い（新設の fixture だけ）。|gfx2_batch_snapshot、gfx2_submit_scan、gfx2_backing_submit、gfx2_sync_lock は既存の期待を保つ。|
|4d-1|無い（新設の fixture だけ）。|gfx2_sw_stretch、gfx2_format の形式範囲、中心座標の変異点は既存のまま（V/sw_stretch.c と V/format.c は触らない）。|
|4d-2|V/extended.c の 20 件、gfx2_reserved_status、gfx2_draw_abi、wm_endpoint.h を使う 3 つ、V/video_plan.c を組む物。|gfx2_reserved_status は side_effects の code 7 を誤長の INVAL だけにし、gfx2_ext_caps の基本 7 の期待を (0,0,1,1) に直す。gfx2_draw_abi は、slot の探針の一覧に video_blit.c・video_sample.c を足し、slots.c の copy_caller_bytes の模型が 148 B の全体の写しも受けるようにし、code 7 の 148 B の期待を「文法の正しい payload で plane の sid が 0 → STALE」に直す（変異 gfx2_reserved_last は INVAL になって RED）。wm_endpoint.h に gfx2_ext_video_blit の trap の模型。gfx2_video_caps の変異「now_sw を常時1」は、全 op が結ばれて製品と同じ値になるので外す。gfx2_surface_state の状態遷移の変異点は既存のまま。|
|4e-1|U を sources に持つ gfx2_draw_l0・gfx2_mpeg_prefix。|既存の期待を保つ（U/queue.c・U/context.c は触らない）。|
|4e-2|無い（新設の fixture だけ）。|詳細8 の gfx2_sdk_golden の土台を共用する所は、土台の側の期待を変えない。|
|4e-3|gfx2_gfxdiag_image、c_dialect と ring3_instructions のプログラムの一覧（M2c-1 が登録済み）、配備の定義の検査（make check-manifests・make check-packages-host）。|収録と包装は変えない。最終ソースで両機種の make all と像上限（物理の上限 520,192 B）、PC-98 の静的リンクと PowerMac の静的リンクで同じ SDK 入口を確認。|

fence の検査（gfx2_fence_wrap、gfx2_fence_failure、gfx2_fence_order、gfx2_cpu_end）は今の期待のまま回す。待ちの負 rc を IO に揃えるのは動画の側の video_begin で、V/fence.c の戻りは変えない（確定稿の「CPU begin で backend TIMEOUT の期待を IO に更新」は取り下げ）。
## 既存の直し (台帳の候補)

- 0件。sys/hal/gfx/v2/fence.c の gfx2_fence_wait_k は失敗区間の判定を先に行い、[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1・S-F-2 の順になっている（詳細3）。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- P2・§5（S-I-1）・fixture の行の追加・snapshot 完了→同じ sid の UPLOAD 成功→再 SET まで現表示は旧画素を維持、再 SET で新画素を確認する。snapshot の後の元の面の free は成功し、表示は取得済みの画素のまま。

**ユーザーの選択の反映 (2026-12-05)**　初期は動画のソフト本体を NOSYS スタブとする。以下の4a〜4eの実装・受入は先行する4面・packed・2Dの後。装置別の実体は module に置く。

## シングルタスクの棚卸し (2026-12-06)
ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。本文は書き換え済み。

| 節 | 削った物 | 代わりに足りる物 |
|---|---|---|
| §2 割当 | create の最後の ag の再照合、desc の寸法・形式の照合 | 入口の1回の確認。面は kernel が要求どおりに作る |
| §2 割当 | free_ref の「動画 hold 中は BUSY」 | lock 中の BUSY と scan 参照 |
| §2 能力照会 | 動画表 gfx2_video_hw_ops の版・size・全域・text 番地の検証、detach で動画照会だけを閉じる状態、旧 callback の呼出しを数える試験 | 部品の読み込み時の module ABI の世代の照合（V/video.h を GF の contracts に足す）。部品の解除で adapter の登録が消える |
| §2 発行順 3 | 経路なしの実行の前の待ち専用口（video_wait_ref、gfx2_fence_record） | 待たずに NOSYS。既知の故障は入口の adapter の状態で IO |
| §2 発行順 3 | UPLOAD の入力の snapshot（owner のページの確保・NOSPC・返却・返却失敗の台帳） | 呼出しの間アプリは走らないので、probe 済みの行を USER から直に読む |
| §2 発行順 4 | video_hold の R/W の access、hold 同士の BUSY、own_holds の除外、writer 待ち→再照合→reader 待ち→再照合、resolve の callback | 既存の gfx2_cpu_begin が面の last_write・last_read を待つ。口は同期で、戻った時に終わっている |
| §2 発行順 4・5 | 部分書込みで全構成面を LOST にする経路（video_frame_lost）、DRAW の隔離（video_isolate_draw）と present の拒否の状態、rows 前の準備失敗の枝 | CPU の同期コピーは途中で失敗しない。装置の故障は既存の gfx2_adapter_lost で adapter が LOST |
| §2 部品境界 | paging_gfx2_page、gfx2_map_bytes、本人 AS・CR3・PTE・PA・cache 属性の突き合わせ | 既存の gfx2_cpu_visible。map は kernel 自身が作った物 |
| §2 部品境界 | DRAW の begin の grant の再解決 | planner の入口の1回 |
| 4b の保持・snapshot | 寿命だけの hold（保持中の free は BUSY）、LOST の時に backing の重なる組を止める通知（stop_lost） | snapshot の後は元の面に依存しない。LOST の adapter の口は IO か STALE |
| 4b の保持・snapshot | snapshot の予約の記録・pin・pin 付き返却（pgalloc_release_snapshot）・返却待ち・再試行・隔離 | pgalloc_alloc_n_owner と pgalloc_free_n_owner を各1回 |
| 4b の保持・snapshot | consumer の登録の表（video_consumer_register・unregister、has_holds、同じ ops の再登録、別 ops は BUSY）、video_release_owner | owner の終了は gfx2_owner_release が layer の停止口を直に呼ぶ。MPEG は kernel に状態を持たない |
| §5 | hold の own・競合の行、writer 待ち中の LOST の解除順の行、休止組と登録解除の行、drop の失敗と再試行の行、先頭の再読0の行、保持組と台帳の行、loader の早期拒否の行、待ちの間に入力を書き換える行、PDE・PTE・cache 属性の行、Ref の失効の再解決の行 | 画素・返り値・返却の回数の行に置き換えた |
| §5 | 公開 wait の入口（S-F-1・S-F-4）と新故障の検出（S-F-2）の 2 行、4e の元登録の差替えの照合と wait・extended の回数の数え | 持ち主の詳細3 の gfx2_fault_refresh の 1 回。先行描画の後に画素が載る事 |
| §6 | 新しい表への module 版・text の検証の追従、pin 付き返却の照合 | 既存の検査の期待をそのまま保つ |

### 埋めた欠け
- §2 発行順 4: 待ちの口の持ち主が詳細6の宣言（S-I-2）にあり、詳細4の本文に手順が無かった → 既存の gfx2_cpu_begin と gfx2_cpu_end を plane 順に呼ぶと決めた。
- §2 発行順 5: rows の負 rc の後に DRAW を誰がどう戻すかが未決だった → 何も戻さない。当回は IO を返し、装置の故障は adapter の LOST に任せる。
- 4b の保持・snapshot: video_snapshot と video_drop_snapshot の宣言が境目の表にしか無く、確保と返却の手順の持ち主が無かった → 宣言を §2 の部品境界に置き、V/video_snapshot.c の手順を書いた。
- 4b の保持・snapshot: owner の終了を 4b と 5c のどちらが受けるかが登録の仕組み越しで曖昧だった → 5c が gfx2_owner_release に layer の停止口の呼出しを結ぶ。4b は受けない。
- §2 部品境界: kva の無い G の面を kernel がどう読書きするかが新設の口の検証に依っていた → 既存の gfx2_cpu_visible が真の時だけ map_va を使い、偽なら NOSUPPORT と決めた。

### 後で削る候補（実装済みのコードと試験）
棚卸しの時点ではコードと試験を直していない。2026-12-11 の埋め直しで、外す枝番を決めた（§5 の「載せ替え」）。
- tests/registry.toml の gfx2_video_order と tests/support/fixtures/gfx2/gfx2_video_order.c: hold の R/W・own_holds・resolve・休止組・隔離・返却待ちの模擬と、その変異 22 件（gfx2_video_alias_by_sid・gfx2_video_free_always_busy など）。4b-1・4b-2 が全部外し、今も有効な重なりの制約（scan alias・plane 同士・宛先との重複の INVAL、lock 中の BUSY、入力と宛先の map の重なりの INVAL）と snapshot の画素の観測を、新しい判定（video_plan_input・video_snapshot）の試験に書き直す。旧表示の模型（gfx2_video_restore_old）は 5c の fixture へ送る。
- tests/registry.toml の gfx2_upload_copy: 変異 gfx2_upload_header_reread・gfx2_upload_peer_recopies_header・gfx2_upload_tail_recopies_header と「先頭 1 回・残部取得 0」の期待。4c-1 が外す。短い長さの 2 件は製品の担当の文に掛け直して残す。
- tests/registry.toml の gfx2_mpeg_wait: resolver・stop_lost・逆順解除の結線を待つ期待 RED だけ。4b-1 が外す。待ちが読取りだけである事を見る gfx2_mpeg_wait_read_only は残す。

## 今の main への埋め直し (2026-12-11)

この文書は 2026-12-05 の main 3e9748338 に合わせて書いた。その後 K1c・K1a・K1b（全提供者）・L0 と詳細3 の段 A・B-1 が main に入り、HAL（sys/hal/gfx/v2）・WM の表・SDK の GX・GeForce の部品の形が変わった。sol が読み取りだけで照合した「実装に出したら止まる所」39 件（~/os32-tmp/run/gfx2-d4-gaps/GAPS.md。リポジトリの外）を、設計者が今の main（5868cf5cd）のコードで確かめて 1 回で埋めた。ユーザー決定 2026-12-06（実装者に設計を埋めさせない）による。詳細4 は詳細3（段 B-2〜F-3d は確定済みで main に入る前）と詳細8 の M2 の後に出すので、その 2 つが入った後の形（詳細3 の確定稿と、詳細8 の 2026-12-11 の埋め直し）を前提にした。確定本文の方針・ユーザー決定・境目の表の公開の形は変えていない。変えたのは HAL の内部の型と関数の形、SDK の内部の手順、段の割り付け（4a〜4e を 12 の枝番に）、検査の追従で、下の表の「決めた事」のとおり。境目の表への問いは 0 件のまま（S-R-5 の「4b: V/video.h を GF」と query の引数、S-I-4 の 2 口の署名、S-I-5 の担当の写し方、S-R-2 の段ごとの値はそのまま使った）。

詳細1〜3・8 から送られた物の受け皿は次の所。詳細3 §2.1 の「422 元の色変換・plane 制約は詳細4」「詳細4の422 raw PUT/GET は独立の形式規則」「422 の作成・転送は詳細4の対応分」→ §2「raw の 422」（28）。詳細3 の通常 S の形式・色表・量子化・同期の口 → §1 の段落（07）、§2 の宛先の段落（29）、§2「SDK の入口」（35）。詳細2 の GeForce の厳密性（拡縮を exact に数えない）→ §1 の表と §2 の能力の表（今のまま）。詳細8 の WM の表・GX・診断 → §2「SDK の入口」（33〜36・38）、§5「gfxdiag video」（37）。詳細8 の R1 は下流なので、詳細4 に旧口の後方互換の試験は足さない。

|GAPS|直した箇所|決めた事|
|---|---|---|
|01|§5 冒頭・最初の表・「載せ替え」、§4 4b-1・4b-2|gfx2_video_order は 4b-1・4b-2 で実 video_plan・video_snapshot に結び直し、代理と変異 22 件を外す。snapshot の後の free は成功が正（期待 RED を外す）。層の停止と旧 snapshot の返却（SET を呼んだ owner、再 SET・OFF）は 5c の fixture が採点し、載せる観測を §5 の最初の表に書いた。|
|02|§5「載せ替え」、§4 4a-1・4c-1、§6|予約長の切替は 4a-1（gfx2_upload_copy・gfx2_reserved_status・gfx2_draw_abi の code 3・7 の期待）。コピー規則の切替は 4c-1（4 引数の代理と回数の変異 3 件を外して実 V/video_ext.c へ。gfx2_reserved_status の upload_boundary と回数の変異 1 件も外す）。詳細3 の C-3 は代理の読み方を copy_caller_bytes の直呼びに替える所まで。|
|03|§5「載せ替え」|4b-1 が gfx2_mpeg_wait の期待 RED を外す（結線する物が設計に無い）。読取りだけの待ちと、故障の後に読取りを待たない事は、同じ fixture の gfx2_cpu_begin の直呼びと変異 2 件で残す。code 6 の戻りを替えるのは 6a。|
|04|§4「基点」と先行の物の表|4a-1 の基点は、詳細3（E を除く全段）と M2（M2-準〜M2c-7）が main に入った SHA。枝番ごとに直に使う先行の物を並べた。gfxdiag は M2c-1 の物に足す。|
|05|§2 割当（create の順 3・4）|世代は専用の gfx2_adapter_gen を 1 回読む（gfx2_session_info は読まない）。ACTIVE は別に確かめず、最初の create の NOSYS に任せる。順は 形の INVAL → adapter_gen の負 → STALE → create の rc。|
|06|§2 割当の断片、§4 4a-1|plane の計算は lib/gfx2_video.h の static inline の 1 つ。HAL の V/video_plan.c と SDK の U/video_frame.c が取り込む。確定稿の V/video_layout.c は作らない。|
|07|§1「x86 と PowerPC」の段落|通常 S の形式は詳細3 の C-2 の物（SYSMEM は 1..8、公開の和は gfx2_caps）。4a は形式の判定に触らない。寸法の上限は今のとおり全 pool に caps の値。scan の判定も触らない。|
|08|§2 割当（gfx2_surface_free_ref の段落・表・断片）、§5「4a ABI 配置」|target は V/surface.c、呼び手は gfx2_caller_get、出力の範囲は wrapper（USER の書けない番地は kill で戻らない）、target が見るのは NULL だけ（INVAL）。kill は wrapper の出力範囲の探針（gfx2_kapi_guard）、target の拒否は実 kernel の表（gfx2_draw_abi）と gfx2_video_alloc で見る。|
|09|§2 の free_ref の表|順と rc・gone を表にした。回収の本体は surf_release の 1 つを共用。CLOSING・QUAR は STALE で gone=1、KEEP は BUSY で gone=0、alias は世代と owner の照合より先に INVAL。|
|10|§2 割当（create の順 6、free の順）|SDK は sid から世代を取り出さない（共用の定義を足さない）。gen の無い sid は既存の free で返す。free の引数の a・ag が Allocation と違えば INVAL で呼出し 0、Ref は残る。|
|11|§2（命令長の段落）、§4 4a-1、§5「4a ABI 配置」|3・7 の正長の切替は 4a-1（V/extended.c の command_bytes）。8 B は INVAL、正長は NOSYS で、USER と WM の対照も 4a-1。|
|12|§2「SDK の動画入口と公開の名前」|GFX2_Video を頭に付けた 7 つの型、定数（FMT・OP・FILTER・CORRECT・CAP）、4 口の宣言を 4a-1 に置く。実体は create/free が 4a-2、upload/blit が 4e-1。|
|13|§4 の登録の規則と 4a-2、§5「枝番ごとの検査」|archive は足さない（wildcard に入る）。OWN_COMPILE の 1 行。両 CPU の ABI は gfx2_draw_abi の探針（slot の探針の一覧には、実体が移る・増える枝番が V のファイルを足す）、割当は新設 gfx2_video_alloc、消費側の実リンクは 4e-3 の gfxdiag。|
|14|§2 発行順 1 と断片|担当は code ごとに 2 つ（gfx2_ext_video_upload・gfx2_ext_video_blit、新設 V/video_ext.c）。正長を 1 回写して request を組み、video_plan の後、check=1 は how、check=0 は実行。|
|15|§2「check の戻り」|check=1 は 0 以上が how（0・1・2）、負が拒否。check=0 の成功は 0。空交差は check=1 が how、check=0 が経路の拒否より先に 0。payload に欄は足さない。|
|16|§2「planner の拒否の順」|面の解決は既存の gfx2_surf_get に固定の呼び手の owner を渡し、INVAL を BUSY に写す（80B の planner と同じ）。DRAW は 画面の持ち主（同じ口の alias の枝）→ 今の grant（DISPLAY_V1_PRESENT_OK）→ gfx2_binding_get の順。順を表にした。|
|17|§2（実面の各 plane の段落）|通常面は backing を共有しないので、重複は「同じ面か」、scan は面の scan_ref で見る。全 head の走査と base の比較は足さない。|
|18|§2「経路」、planner の順 5|KEEP は NONE、kva があれば KVA、無ければ gfx2_cpu_visible で AS_MAP、ほかは NONE。読み書きで分けない。lock 中は BUSY、IDLE でない面は STALE。|
|19|§2 発行順 4、§6 の末尾|IO に揃えるのは動画の側の video_begin（STALE はそのまま、ほかの負は IO）。V/fence.c と fence の 4 検査は変えない。期限は GFX2_VIDEO_DL_US（1 秒）。|
|20|§2 の video_snapshot の順|通常 S と同じ範囲と向きで連続ページを取り、番地は P2V。量は 64 bit で足してページに切り上げ、入らなければ NOSPC。どの失敗でも out は不変。確保と写しは video_snapshot_fill の 1 つで、S-I-4 の video_snapshot と詳細5 の SET が共用する。|
|21|§2「gfx2_ext_caps の入口と集計」と枝番ごとの値の表|基本 3 は op=1 の 5 個、基本 7 は op=2・3 の 40 個の各欄の OR。4b-3・4c-1・4d-2 の後の値を表にした。無効な細分は INVAL で out 不変。MPEG の細分は詳細6 が装置の経路を出す段まで INVAL。|
|22|§2「装置側の表」|query は (ctx, pci_id, code) で 0/1 を返し、「組の回路の存在」だけを答える。寸法の条件は入れない。実面の how は HAL の planner が持ち、初版は HW を返さない。|
|23|§2「装置側の表」|型は V/video.h、extern は GF/gf_v2.h、初期化子は GF/backend_geforce.c の部品の側、ID は GF/geforce_body.c の geforce_module_init が表を写した直後に入れる。HAL は a->v1 から読む。|
|24|§2「装置側の表」、§6 4b-3|型は V/video.h の先頭（GF 部品は今も V/gfx2_int.h を取り込んで組まれる）。contracts と DEF_SOURCES に V/video.h。gfx2_gf_scan は fixture の定義を足さず、kdebug_display は extern が両構成で読める事を見る。|
|25|§2「read の probe」、発行順 3|公開口 check_caller_read_range を 4b-1 が足す。probe の後は USER も WM も入力の番地の直読。|
|26|§2「入力と宛先の map の重なり」|見るのは宛先の plane 自身の map の 3 欄。lock 中の BUSY（順 5）が重なりの INVAL（順 9）より先。|
|27|§5「4c 入力と経路」|可視の G は USER の実作成、map の無い G は fixture が gfx2_map_detach で作る。kva の無い V は模型の提供者。|
|28|§2「raw の 422」|raw の形式 9・10 の面は足さない（作成は C-2 の NOSYS）。動画の 422 は F=1・2 で受ける。check_op.c と sw_stretch.c の 422 と GeForce の raw STRETCH の exact は今のまま。担当の枝番は無い。詳細3 §2.1 にも同じ事を 1 文で書いた。|
|29|§2 の宛先の段落|T は通常面の fmt か binding の transfer_fmt。色表は gfx2_session_colors、番号は lib/gfx2_pixel.h の量子化、RGB は gfx2_from_argb。専有は 16、INDEX8 表示は 256、TrueColor の通常 INDEX8 は既定の 256 色。|
|30|§2 部品境界（video_plan の binding）、発行順 5|plan は binding を持つ。帯は 1 行の中の 64 画素。rows に渡す pitch は帯の行バイト。dirty は rows の成功の直後に gfx2_dirty_mark(binding, 帯)。|
|31|§2 発行順 5、§5「4d 帯ごとの確定」|rows の負は種類に依らず gfx2_adapter_lost と IO。受入に adapter の LOST と世代の進みを足した。|
|32|§2 発行順 5|通常面の dst は全部の帯の後に gfx2_cpu_end を 1 回。空交差は begin も end も呼ばない。DRAW は rows と dirty だけ。|
|33|§2「SDK の入口」|WM は欄9〜11 を直に呼び、回収は欄11 の逆順（戻りは gfx2_surface_free の物）。free_ref の欄は足さない。製品の WM は動画を使わず、通すのは 4e の fixture（S と、CPU から見える V）。|
|34|§2「SDK の入口」|受け入れるのは g と dst の GX が同じ所有 GX の系統の時（借用も可）。順は ハンドルの照合 → check=1 は同期なし・check=0 は gx_sync → gfx2_extended。照合で落ちた時は queue に触らない。|
|35|§2「SDK の入口」、§5「4e SDK 結合」|同期の口は F-2 の後の U/queue.c の gx_sync。check=1 の同期 0 と、同期の失敗の後の extended 0 を gfx2_video_gx で採点する。確定稿の「gfx2_fault_refresh の 1 回」は HAL の検査の名前なので、この口に読み替える。|
|36|§2「SDK の入口」|欄23 の文脈の確かめは今のまま通す（常駐は SDK を静的にリンクしていて、呼出しは shell の text の中）。外す段は詳細8 の候補のまま。host は表の stub（4e-1）と wm_endpoint.h（4c・4d の入口の対照）。|
|37|§4 4e-3、§5「gfxdiag video」|userland/system/gfxdiag.c にサブコマンド video を足す。frame・target・照合の点・出力の文言を決めた。両像の登録は M2c-1 の物を使う。|
|38|§2「SDK の入口」、§6 4e-3|確認先は静的リンク（両機種の gfxdiag）。shlib の公開の表に動画の欄は足さない。|
|39|§5「枝番ごとの検査」「ゲストと実機」|host は 4b-3（0221 の hw）・4e-1（GX）・4e-2（標準4面と of_fb の模型の全組）、ゲストは 4e-3 の gfxdiag video。部品の初期化から a->v1 までの結線は 4b-3 の host、実機の GF は受入の外。|

GAPS の外で、照合の途中に見つけて直した物。
- §2 の 4b の保持・snapshot の表の 5c の行: 確定稿の layer_owner（LEDGER_OWNER_GFX）は DEVICE の種別で、今の pgalloc（sys/kern/mm/pgalloc_owner.inc の owner_ram）は RAM の確保を拒む。K0b の session の退避像と同じ LEDGER_OWNER_KERNEL に直した。詳細5 §2.2 の同じ記述は、詳細5 の埋め直しで直す。
- §1 の表の sys/hal/gfx/v2/submit.c の関数名: 判定は詳細3 の段 B-1 で sys/hal/gfx/v2/plan_actual.c へ移っているので、参照を直した。
- §6 の fence の検査の期待: 確定稿は「backend TIMEOUT の期待を IO に更新」としていたが、詳細3 が V/fence.c を変えない形で確定しているので、同じ形（呼ぶ側で IO に揃える）に揃えて取り下げた。

ユーザーへの問い: 0 件。

PM へ送る物。
- GFX2-D4-PROXY-TO-PRODUCT（閉鎖済み）: 4b-1・4b-2・4c-1 の載せ替えで閉じる。代理が持っていた層の走査（S-O-1）と SET・OFF の返却の観測は 5c の fixture へ送ったので、台帳の行を 5c の側に分けるかは PM が決める。
- 通常 S の寸法の上限は提供者の caps の値のまま（shim の提供者は今の mode の幅と高さ、GeForce は 4096）。画面より大きいフレームは、shim の提供者では gfx2_video_create が INVAL を返す。詳細6（MPEG-2）の再開の時に、要る大きさと合わせて見直す。
- 実機 Ra266 の GeForce 6200 での gfxdiag video（caps の行が hw=9）は受入に入れていない。回すなら個別承認。

### 照合 r1→r2 の変更 (2026-12-11)

sol の照合 r1（~/os32-tmp/run/gfx2-d4-fill-rv1/REVIEW.r1.log。リポジトリの外。要修正、P1 6・P2 6）の直し。sol が可とした所（create の ACTIVE の照会の省略、desc 失敗の sid の既存の free、free_ref の判定の順、how の返し方、同じ面と scan_ref の判定、動画の側での IO、64 画素の帯、rows の LOST と IO、binding、LEDGER_OWNER_KERNEL）は変えていない。反論は 0 件。

- P1 4c-1 の断片: video_run は UPLOAD だけを結ぶ形にし、video_blit の参照と code の分けは 4d-2 が足す（§2 発行順 1 の断片、§4 4d-2）。
- P1 4d-1 の依存: struct video_read_view を使うので 4b-2 の後にした（§4）。
- P1 snapshot の共用の口: 解決と待ちが済んだ plan から確保と写しだけを行う video_snapshot_fill を 4b-2 に置き、S-I-4 の video_snapshot はそれを包む（署名は不変）。詳細5 の SET は video_snapshot_fill を使う。video_sample_row は snapshot の時に caller が NULL でよく、座標は target と同じ系（layer は head の画面の座標）と書いた（§2 部品境界・snapshot の順、§5）。
- P1 空の交差: check=0 は、形と Ref の検証の後、空の交差を経路の NOSYS より先に 0 で返す（§2「check の戻り」、発行順 3・5、断片、§5 の 4d の行）。
- P1 DRAW の grant: dst の DRAW の解決を、画面の持ち主（BUSY）→ 今の display.c の context と同じ DISPLAY_V1_PRESENT_OK()（BUSY）→ binding の世代（STALE）の順にした（§2 の planner の順 10、§5 の 4d の行と変異）。
- P1 gfx2_draw_abi のリンク: slot の探針の一覧に、4a-2 が V/surface.c、4b-3 が video_caps.c、4c-1 が video_ext.c・video_plan.c・video_upload.c と probe の模型、4d-2 が video_blit.c・video_sample.c を足す（§4 の登録の規則、§5、§6）。
- P2 4b-2 の受入: 元の面の書換えは fixture の直の書込みにし、実 UPLOAD との対照は 4c-1（gfx2_upload_copy）へ移した（§5）。
- P2 of_fb: 「両機種の実割当」に、of_fb の実 caps で 5 形式が S で成功する事と、RGB scanout の拒否を戻した。gfx2_video_alloc は 2 構成（§5）。
- P2 部品の結線: 4b-3 の fixture は、部品の実物の初期化（geforce_module_init）から登録済みの a->v1 までを通し、表と ID を手で入れない。初期化子と ID の代入の変異を足した（§5）。
- P2 WM の V: 4e-2 に、CPU から見える V を持つ模型の提供者で欄9〜11 の作成・使用・逆順の回収を見る走行を足した（§4、§5）。
- P2 raw の 422: セルの方式のまま。詳細3 §2.1 の S の行の 1 文に、raw の形式 9・10 を初版で作らない事と作成の NOSYS を書いた（§2「raw の 422」）。
- P2 MPEG の細分: 登録は 6e でなく、詳細6 が装置の経路を出す段。それまで INVAL（§2「gfx2_ext_caps の入口と集計」）。

### 照合 r2→r3 の変更 (2026-12-11)

sol の照合 r2（~/os32-tmp/run/gfx2-d4-fill-rv1/REVIEW.r2.log。リポジトリの外。要修正、P1 2・P2 5）の直し。sol が可とした所（video_snapshot_fill の共用、GeForce の実初期化から実登録まで、割当の 2 構成、WM の S/V の第 3 の走行）は変えていない。反論は 0 件。

- P1 slot の探針の二重の定義: 4a-2 が V/surface.c を足す時に、slots.c の gfx2_find_alias の trap の定義を外す。後の枝番も、足すファイルと同名の強い定義が fixture にあれば同じ変更で外す（§4 の登録の規則と 4a-2、§6）。
- P1 4c-1 の依存: 載せ替える gfx2_upload_copy が実 V/video_snapshot.c を組むので、4c-1 は 4b-2 の後にした（§4）。
- P2 Frame の形の検証の場所: 形式・寸法・使わない plane の Ref の検証を video_plan_input の先頭に置いた。video_snapshot の直の呼出しも通り、セルの計算はその後（§2 の planner の順 1・2、§5 の 4b snapshot の行）。
- P2 of_fb の RGB scanout の対照: 同じ寸法・同じ SCANOUT の用途の S で、INDEX8 は成功、RGB565 は拒否、の対にした（§5）。
- P2 「now_sw を常時1」の変異: 実行を結んでいない op が残る 4b-3 の gfx2_video_caps に登録し、全 op が結ばれる 4d-2 で外す。4e-2 には置かない（§5、§6）。
- P2 詳細3 §2.1 の演算の行: 422 元の STRETCH と raw の PUT/GET の委譲を、セルの方式と raw の形式 9・10 の見送りに揃えた（詳細3 のその行だけ）。
- P2 詳細5 との食い違い: 動画の SDK の口は専用の gfx2_video_upload・gfx2_video_blit で、gfx2_draw_extended に code 3・7 の枝は足さない、と §2「SDK の入口」に 1 行書いた。詳細5 の参照の直しは PM が詳細5 に送る。

### 照合 r3 の後 (確定、2026-12-11)

sol の照合 r3（~/os32-tmp/run/gfx2-d4-fill-rv1/REVIEW.r3.log。リポジトリの外）は確定可（P1 なし）。4b-3〜4d-2 で足すファイルと同名の強い定義が探針の fixture に無い事も sol が確かめた。枝番の依頼に添える 3 件と詳細3 の 1 文を反映して確定した。

- P2 4a-2: of_fb の RGB scanout の対照は、提供者の mode_set に同じ INDEX8 の mode を渡して面だけ替える（§5 の「4a 両機種の実割当」と送り項目）。
- P2 4c-1・4d-2: slots.c の copy_caller_bytes の模型に、96 B と 148 B の全体の写しを受ける分を足す（§4 の登録の規則、§6、送り項目）。
- P2 4d-1: 標本化の runner は実 V/video_plan.c も組む（§5 の枝番ごとの検査、送り項目）。
- P3 詳細3 §2.1 の STRETCH の行: 422 元を詳細4 に委ねる文を、raw の 422 の面は初版で作らず動画はセルの方式、に直した（詳細3 のその 1 文だけ）。
- **4e-3 の採取点と表示の順 (2026-12-14、PM が設計者として決定、sol の推奨)**: `gfxdiag video` は 2 回目の部分 present の直後に、詳細8 の M2c-1 の `gfxdiag owner` と同じく両機種とも `kbd_getkey()` でキーを待つ (受入はその間に画面を撮る)。能力照会の結果の `caps` の行は、描画のセッションの中では出さず、close の後に `OK` または `FAIL` の直前で出す (PC-98 の文字面が区画に重ならないように)。
