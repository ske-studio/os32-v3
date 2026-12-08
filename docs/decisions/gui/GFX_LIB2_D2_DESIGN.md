# gfx-lib2 詳細2 r5　packed 描画面、部分確定、転送と表示切替

> 出所: gfx-lib2 の d2/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-06)** — 2026-12-05 の版が確定 (fixture 先行) (境目の表 SHARED v4 に合わせた r5、sol の確かめ CHECK.r5、PM が末尾の行を反映)。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。承認と確定は 2026-12-05 の版に対する物。この版は sol のレビュー r1〜r4（要修正）の直しと 2026-12-06 のユーザー決定 3 件を反映した所で、確定は再レビューの後。



## r4→r5 の変更

- 共用契約の記述を [境目の表 v4](GFX_LIB2_SHARED.md) の行参照に替えた。
- mac99 の ext2 HDD には静的リンクの探針を収録する。

照合基点 main 3e9748338。範囲は PLAN_DETAILS 詳細2（06・07・08・10・12）。[段0](GFX_LIB2_DESIGN.md) の A/B/C を実装する。完了条件は §5 の画素・返り値・参照の全項目が一致し、両機種の利用者入口を通ること。本票は設計段で、試験結果は実装段が記録する。

## 1　実物の確認

以下で HAL は sys/hal/gfx/v2、P は sys/platform/pc98/video、O・C・T・G は順に sys/dev/video/of_fb、cirrus、trident、geforce の各ディレクトリ。既存箇所の参照は r4 の基点 7c2a38d0e のもの。新設の名称は公開契約を除き内部専用。

HAL の接続点は v1_bridge.c（raw alias）、surface.c（owner と pin）、submit.c（実面 dispatch）、display.c（確定と poll）。装置別の現経路と変更箇所は §2・§4 に示す。

**ハードの出所。** 本段が新設するのは面指定と同期結果の受渡し。初期化列・レジスタ番号は既存装置に置く。

- PEGC のタイミングは NEC『PC-9800 Technical Databook HARDWARE』1993 年版 pp.160,350–351。これは CRT 同期の根拠で、公開 vblank 完了の根拠にはしない。sys/platform/pc98/video/backend_pegc_timing.inc（pegc_wait_vsync_edge・pegc_wait_vsync） と現在の窓選択・確定先を用いる。
- Cirrus は CL-GD5430 の既存 CLIENT→VIS COPY と pattern 塗りを使う。根拠は sys/dev/video/cirrus/backend_cirrus.c（cirrus_present_rect・cirrus_fill_rect・cirrus_blit） と sys/dev/video/cirrus/wab_cirrus.c（blt_setup・blt_go）。寸法・別々の pitch・両 base を設定して起動し idle を確認する既存列は sys/dev/video/cirrus/wab_cirrus.c（blt_setup・blt_go・wab_cirrus_copy）。CL-GD5446 専用塗りは採らない。[Cirrus Logic Alpine VGA Family Technical Reference Manual 第4版、1995年、BitBLT registers](https://bitsavers.computerhistory.org/components/cirrusLogic/graphics/Alpine_VGA_Family_CL-GD543X_4X_Technical_Reference_Manual_4ed_Feb95.pdf#page=89)
- Trident 9682 は MIT/X11 xf86-video-trident 1.4.0 trident_driver.c:3263–3276 の byte pitch と同 1.3.8 src/trident_accel.c:97–181,226–561 の setup→座標/寸法→command→sync を用いる。根拠は sys/dev/video/trident/accel.c（ge_xy・ge_replicate・ge_poll・tri_clear_sync）。旧 hook の INDEX8 制限と GE 自体の 8/16/32bpp を分ける。
- Ra266 の PCI 10de:0221 は参照目録 ~/os32-tmp/refs/geforce6200/INDEX.md:1,7,11。NVIDIA 著 MIT xf86-video-nv 8234bce src/nv_hw.c:938,983–1053,1243,1384 の 0x0220 系初期化、MIT xf86-video-nouveau 4ee596fb3a3f src/nv04_exa.c:31–85,170–215,386 以下の ROP 設定・同形式 COPY・M2MF が手本。OS32 は自装置の route と確保済み DMA 範囲を選ぶ。別チップの head 数やメソッドだけから物理能力を推定しない。
- of_fb は firmware 引渡しの CLUT・pitch・bytes を利用する。OSRI と保護行は OS32 の契約で、物理 DAC・CRTC 操作の手本を要しない。

[HW3] の適用範囲。PEGC は sys/platform/pc98/video/backend_pegc_present.inc（pegc_present_rect・pegc_set_palette） の検出済み窓への行転送、sys/platform/pc98/video/backend_pegc.c（pegc_pal8・pegc_palette_init） の DAC 成分順を使う。上記 NEC の頁はタイミングについての資料で、別 D からの同期や RGB888 の完了判定は OS32 の試験対象。
Cirrus はメーカー第4版 §9.34–37 の宛先／元 pitch と開始番地、§9.40 の GR31 を sys/dev/video/cirrus/wab_cirrus.c（blt_setup・blt_go） に対応させる。X.Org の AlpSetupForScreenToScreenCopy は同一画面 pitch を GR24–27 に書き、AlpSubsequentScreenToScreenCopy はその stride から両アドレスを作り、autoStart 無効時だけ GR31 に 2 を書く。WAB の別面 COPY は各面の byte pitch を GR24–27 に別々に書き、GR31 に 0→2 を書いて起動、BUSY 解除を有限待ちする。この 0→2 は OS32 の列で、sys/dev/video/cirrus/wab_cirrus.c（blt_setup・blt_go） は前回の START(bit1) が残っても立上りを作り RESET(bit2) を立てない根拠を記す。CL-GD5430 実機では idle 後の GR31 と各起動前後の START/BUSY を記録し、異なる pitch と非零 offset の2行目、連続2回の START、guard 不変を観測する。照合した blob は b3ddd64c2b217e2372fdee09e769692a9e3a3671。[X.Org の版固定ソース](https://github.com/freedesktop-unofficial-mirror/xorg__driver__xf86-video-cirrus/blob/df389885adf71ed3b045c2fde9fd3ba4329e1a58/src/alp_xaa.c#L51-L135)・[Alpine 第4版](https://dosdays.co.uk/media/cirrus_logic/Alpine_VGA_Family_CL-GD543X_4X_Technical_Reference_Manual_4ed_Feb95.pdf#page=11) Trident の ProVidia 9682 資料の公開抜粋で確認できるのは 8・15/16・24/32 bpp の ROP 能力。byte pitch、座標、command と sync の順序は前記 MIT/X11 実装に基づく。sys/dev/video/trident/present.c（trident_present・trident_sync_bind） の LFB 端の読戻しと別 base の同期は実機で3種の cpp を照合する。[Trident ProVidia 9682 資料の抜粋](https://www.datasheetarchive.com/?q=providia9682) GF の M2MF は NVIDIA cl0039.h（NV03_MEMORY_TO_MEMORY_FORMAT 0x39）:46–62,111–120 の DMA in/out、offset、pitch、行幅、行数、通知に対応する。メーカー資料は method の単位、上記 nouveau は発行順の根拠。0221 の着地判定は sys/dev/video/geforce/display/flip.c（gf4_flip_complete・gf4_flip） と実機の base/vblank で確かめる。[NVIDIA class 0039](https://raw.githubusercontent.com/NVIDIA/open-gpu-doc/master/classes/memory-to-memory-format/cl0039.h)

PC-98 と PowerMac は共通 SDK で enter→DRAW の PUT/GET→部分 present→leave を通る。of_fb の GET は未確定の論理番号も返し、物理提示にだけ CLUT・保護領域を適用する。4面は詳細1、画素演算は詳細3、窓通知は詳細8が所有する。

## 2　境界、転送先と処理順

### 2.1　bind と実面

登録は段0 B の native_ops と不透明 provider の対。渡す場所は全提供者で 1 つで、既存の GfxBackend（sys/include/gfx_hal.h）の末尾に足す 3 欄（[境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5）。組込（4面・PEGC・of_fb）も部品（Cirrus・Trident・GF）も GfxBackend を持ち、HAL は登録済みの提供者の v1 からこの欄を読む。Cirrus・Trident が kernel の gfx2_v1_shim（software_ops）で登録される事は変えない。命令の発行は shim のまま、native の 6 欄だけを部品の表から呼ぶ。HAL は native_ops が NULL でない時に 6 欄と native_release が NULL でない事だけを見る。見るのは登録の時の 1 回で、gfx2_adapter_register（sys/hal/gfx/v2/backend_reg.c）の中の、shim で登録される提供者（Cirrus・Trident）も通る所に置く。既存の be_check は v1 が自分の v2 の表を持つ時だけ通るので、その中には置かない。欠けていれば INVAL で登録を拒む。表ごとの版・size・全域・callback の番地は確かめない。宣言の違う部品は、読み込み時の module ABI の世代の照合（sys/kern/module/module_image.c（module_image_header））が拒む。世代の入力は、各部品の tools/prototypes の cirrus_imports.def・trident_imports.def・geforce_imports.def の contracts に並べたヘッダの本文（tools/gen_sqlite_imports.py）。gfx_hal.h は 3 部品とも入っている。native_ops の型を宣言する draw_bind.h は、K1b の各部品の段が自分の contracts と、build の cirrus-module.mk・trident-module.mk・geforce-module.mk の *_DEF_SOURCES に足す。これで欄の追加と表の宣言の変更の両方が世代に入る。HAL が native_mode を呼ぶのは fmt=0（専有4面の列）の時だけ（詳細1 §2.1）。packed の提供者の native_mode は fmt=0 の列を持たないので INVAL を返す。packed の列と ID・scan_pool は、既存の enum_mode が今のとおり返す。bind_screen の一時出力を成功時だけ採用。head/mode/adapter_gen が一致する間だけ ctx を使う。packed に PLANAR4 の専有印を付けない。各 module と組込が同じ表を登録する。

```c
/* 新設 HAL/draw_bind.h。段0 B の型（native_changes・native_screen・native_ops）と binding を宣言。 */
struct gfx2_binding {             /* head ごとに1つ、HAL 所有 */
    const struct native_ops *ops;
    struct native_screen screen;  /* bind_screen の成功出力 */
    struct gfx2_surf *alias;      /* DRAW の sid */
    u32 generation, mode_id;
    u8 *dirty;                    /* 1 bit/画素、bind 時に確保 */
};
/* 既存 GfxBackend (sys/include/gfx_hal.h) の末尾に追加。全提供者で共通。 */
const struct native_ops *native_ops; void *native_provider;
void (*native_release)(void *ctx); /* bind_screen が作った ctx を返す */
```

表示の取得・切替・復帰は実装済みの経路を使う。enter・leave・全画面の子への譲渡と親の復帰は K0b の session（sys/hal/gfx/v2/session.h（gfx2_session_ops）、sys/hal/gfx/gfx_core.c（capture_parent・restore_parent））。公開の mode_set と flip は既存の gfx2_mode_set（sys/hal/gfx/v2/modeset.c）と gfx2_flip・gfx2_flip_poll（sys/hal/gfx/v2/display.c）。bind する時点は詳細1 §2.1 と同じ 3 つ。(a) owner が screen_surface(DRAW) を最初に呼んだ時。(b) binding を持つ head への公開 mode_set。(c) binding を持っていた親の復帰（restore_parent の中、grant を開く publish_display の前）。enter は bind しない。
HAL の bind の順は次のとおり。①物理を変える前の確かめ。raw の DISPLAY/CLIENT の alias に map か lock が残っていれば BUSY（専有4面は加えて v1 の DISPLAY の lease、詳細1 §2.1）、raw の alias に解除の失敗の印（GFX2_SF_KEEP）があれば IO。既存の gfx2_flip_poll を 1 回呼び、head の pending が残っていれば BUSY（AGAIN で返った flip の退役を待たずに DRAW を取る呼出しは、退役の後にやり直す）。②dirty と DRAW の alias の枠を確保する。③bind_screen(provider,head,mode,&tmp) を呼ぶ。mode は、(b) では要求の mode、(a)(c) では head の今の mode の欄から既存の mode_find で引いた物。tmp.draw の adapter・head・role は、成功の後に HAL が自分の値で上書きする（詳細1 §2.1）。packed の bind_screen は DRAW の backing を確保して 0 で埋めるだけで、物理に触らない。④旧 binding があれば共通の解放（下）で返す。⑤空の dirty と DRAW の sid を公開する。bind は front に触らず、色も変えない。画面は、owner が最初に present_draw を呼ぶまで前のままで、その時も dirty の画素だけが変わる（ユーザー決定 2026-12-06「最初の present まで残す」）。front を読み戻して DRAW を初期化する口は持たない。mode_set の後の bind では、front は提供者の mode の設定が作った状態のまま。専有4面の順は詳細1 §2.1（同じ決定。mode の切替を伴う時だけ起動の列が画面を消す）。
binding の解放は 2 手で、どちらも HAL/draw_bind.c（詳細1 §2.1 と同じ物） に置く。**失効**は、DRAW の sid を失効させ（以後 STALE）、dirty を返す（CPU だけの物で、失敗しない）。DRAW の lock は READONLY も含めて全部 NOSYS（K1c-bind が v2/lock.c の汎用の ALIAS の分岐の前で role=DRAW を分ける。DRAW を lock する呼び手は SDK に無く、読むのは READBACK の rows）なので、解く map は無い。どちらの手も戻り値を持たない（今の void のまま、sys/hal/gfx/v2/draw_bind.c（gfx2_binding_invalidate・gfx2_binding_release）。詳細1 §2.1 と同じ）。binding が無い head では何もしない。**返却**は、ctx を native_release で返す（DRAW の backing もここで返る）。返却は、装置の停止を確かめた後にだけ呼ぶ。adapter が OK の間、DRAW 宛の命令は同期で終わっている（§2.4）ので、失効の後すぐ返せる。adapter が LOST_HELD（装置の停止を確かめられない。GF の私有 V の DRAW を装置がまだ触り得る）の間は呼ばず、ctx と backing を残す（既存の scan の参照と同じ扱い。後で返し直す道は持たない）。この規則に例外は無い。呼ぶ所は 5 つ。(1) session の stop_display（sys/hal/gfx/gfx_core.c）。失効を既存の v1_bridge_retire の隣で呼び、返却を既存の停止（be->stop）の成功の後に呼ぶ。停止の失敗は今のとおり LOST_HELD と IO で、返却は呼ばない（sid の失効と dirty の返却は済んでいる）。(2) CUI の leave の gfx_shutdown（sys/hal/gfx/gfx_core_shutdown.inc）。USER の門の後で、その時の active の adapter を局所の a0 に取る（今 else の枝にある gfx2_active の呼出しを上へ動かすだけ）。失効は今のまま、面の取消（gfx_reinit_surfaces(0)）の前に a0 で呼ぶ。dirty はここで必ず返る。返却は、v1 の leave・shutdown の直後では決めない。既存の v2 の停止の判定（sys/hal/gfx/v2/backend_reg.c（detach_stopped_heads））が a0 に済んだ後の 1 点で決める。その 1 点は rebind の合流で、面の再生成（gfx_reinit_surfaces(1)）の前。98 へ戻る枝で登録が失敗して早く戻る所は、失効の前に binding があった時だけ、返却を呼ばずに IO を返す（v2 の停止の判定が a0 に済んだかどうかをこの枝では決められないので、a0 が OK に見えても停止の確かめの代わりにしない。ctx と backing は残し、失効は済んでいる）。console が scanout を持っていて rebind へ直行する枝は、v1 の停止を呼ばず a0 は OK のままなので、OK の間の規則（DRAW 宛の命令は同期で終わっている）で返却する。判定は a0 の state を見る。LOST_HELD なら返却を呼ばず IO、そうでなければ a0 の返却を呼ぶ。この IO は解放に伴う物で、失効の前に a0 に binding があった時だけ返す（失効を呼ぶ前に、a0 の head に binding があるかを局所の値に取る。失効の手の戻りは変えず、新しい欄も足さない）。binding が無かった leave は、a0 が LOST_HELD でも今のとおり 0 を返す。DRAW を持たない raw の owner の CUI の leave で装置の停止だけが失敗した時の戻りを変えないため（K1c の間の packed は今の動きのまま）。raw の停止の失敗を公開の leave の IO にするかどうかは、K1b-核が決める（詳細2 §4）。98 へ切り替わった後も、その時の active ではなく必ず a0 を見る。括った static の関数の戻りはこの IO で、gfx_leave_for の CUI の枝は今のとおりその戻りをそのまま返す（詳細1 §2.4。文字画面に戻れたかどうかは戻りに足さない）。新しい状態・欄、be->stop の呼び直し、GF の私有の記録を HAL から読む口、後で返し直す道は足さない。(3) 部品の解除の gfx2_adapter_unregister（sys/hal/gfx/v2/backend_reg.c）。既存の gfx2_adapter_lost が停止を試みた後に失効を呼び、LOST_HELD でなければ返却を呼ぶ。LOST_HELD の時は ctx と backing を残し、unregister は IO を返す（今は void なので、K1b-核が int に直す。本体と宣言のほか、代替の定義の sys/hal/gfx/v2/a0_weak.c と tests/support/fixtures/gfx2/trident_sync_fake.c も合わせる）。既に解除済みの adapter（be が lost の表）への 2 回目の呼出しの早い戻りは、LOST_HELD なら IO、そうでなければ 0。登録されていない提供者（adapter が見つからない）への呼出しは、片付ける物が無いので 0（GF の detach は今のとおり先へ進む。登録の前かどうかを detach の側で区別しない）。この戻りを見るのは GF の detach（sys/dev/video/geforce/geforce_module.c（geforce_detach））だけで、負なら解除を拒否して text を保つ（資源の残りで拒否する今の枝と同じ戻り）。Cirrus と Trident の detach は、選択中の間は今のとおり先に拒否するので、binding を持ったまま unregister に届かない。K1b-核はこの 2 つの detach を触らない。Trident の v1 の shutdown は既に unregister を呼ぶので、(2) の中で返却が 2 回呼ばれ得るが、2 回目は binding が無く何もしない。(4) 再 bind。失効を呼び、返却はほかの所と同じ規則で、LOST_HELD なら呼ばずに残す（既存の mode の設定が LOST_HELD の停止を確かめる）。(5) start_display（sys/hal/gfx/gfx_core.c）の先頭。binding を持つ owner の再 enter が start_display に届いた時（届くのは CUI の owner とシェル。GUI の子の 2 回目の enter は既存の claim の BUSY で届かない）。失効を呼び、返却は同じ規則（直前の故障で LOST_HELD のままの再 enter では、呼ばずに残す）。enter の戻りは増やさず、DRAW は owner が取り直す。
(a) の①の BUSY・IO と②③の NOSPC は、何も変えずにその rc を返す。raw の表示はそのまま。(b) は、①②③を既存の gfx2_mode_set の物理の設定（提供者の mode_set）の前に行う。③の bind_screen には新 mode を渡す。packed の bind_screen は確保だけなので、mode が切り替わる前に呼べる。ctx は front の位置を持たず、rows と present の時に提供者の今の head の front を引く。①②③の失敗は物理を変える前の拒否で、旧 binding と旧表示はそのまま。提供者の mode_set が負 rc を返した時は、③の ctx を native_release で、②を返してから、その rc を返す（切替の前の拒否なら旧のまま、装置の故障なら LOST。§2.5 の表）。成功の後は④⑤だけで、ここに失敗の出口は無い。表示だけ新 mode になって DRAW が無い結果は無い。(c) の失敗は、この復帰で作った binding を解放してから restore_parent が IO を返し、session が既存の console の枝に入る。grant は開かない。提供者ごとの切替の表（prepare・stop・start・issue・observe・restore）、切替の tx、着地の状態、段ごとの期限は持たない。
binding を持つ親の退避と復帰は、capture_parent・restore_parent に足す。K1c が足すのは head 0 の 4面の親（詳細1 §2.1）で、この段の head ごとの退避と復帰（mode・scan・色 256 件）は K1b-核が足す。WM は子に譲る直前に自分の描画を全部確定する（詳細8 §2.2、ユーザー決定 2026-12-06「譲る前に全部確定」）ので、capture の時点で dirty は空で、WM が空の DRAW に全面を書いていれば front と DRAW は同じ（一部だけ描いた親は詳細1 §2.1・§5 R）。capture は enabled の head ごとに、mode_id・conn_mask と scan の種類を写す。scan が通常の V（GF の候補）の時は、その面の参照を既存の gfx2_scan_ref_get（sys/hal/gfx/v2/surface.c）で 1 つ取って持ち、復帰か親の終了で返す。固定の scan と home（表示の alias）は sid を保存しない。alias の sid は切替のたびに作り直されるので、復帰の時の今の alias を使う。binding を持つ head は、DRAW を rows(read) で写した像 1 枚も写す。色の影の 256 件（実効の表）は adapter に 1 つ（§2.6）なので、head ごとではなく 1 回だけ写す。lease 前の元色と有効な lease は WM が持つので、kernel は写さない（詳細8 §2.5）。enabled の head は、提供者の enum_head が attached=1 を返す head。head の今の mode の欄（mode_id・conn_mask）は、K1c（K1c-bind。K1c-登録の像では、欄を書くのは今の gfx2_mode_set の成功だけ。詳細1 §4）が標準4面の adapter で start_display の成功の後に実 mode へ入れ直し（packed の adapter への適用は K1b-核。K1c の間の packed は今の書き手（公開の gfx2_mode_set と、文字コンソールの gfx_console_open）のままで、停止でも消さない。PowerMac の of_fb なら、文字コンソールを開いていない経路の初回 enter は 0、開いた後の初回のアプリの enter は 1）、stop_display の head の detach と同じ所で 0 に戻す。CUI の通常の leave は stop_display を通らず gfx_shutdown に直に入るので、標準4面の adapter では gfx_shutdown が gfx2_detach_stopped_heads で head を切り離した後にも同じく 0 に戻す（共通の gfx2_head_detach と packed の gfx2_head_restore_v1 には足さない）。親の復帰の失敗（start_display の後の bind・確定・色の失敗）で gfx_display_failed に入った時も、標準4面では同じく 0 に戻す（この時は LOST でも stop_display でもないので、ここで戻さないと CUI の leave まで親の DRAW が再び bind に届く）。0 に戻すのは帳簿（head の mode_id・conn_mask の欄）で、公開の head_info の connector_mask は、今の gfx2_head_info のとおり、帳簿の conn_mask が 0 の時は提供者の enum_head の値（標準4面は 1）を返す。止まっている間は「帳簿 0・公開 1」で、停止を表す値は mode_id=0（既存の列挙の意味と gfx2_enum_bounds の期待を変えない）。leave の後の head_info は mode_id=0、次の enter までの screen_surface(DRAW) は NOSYS で bind は 0 回（adapter が OK の時。LOST の間は STALE が先、詳細1 §2.1 の (ii)。標準4面では今は gfx2_mode_set の成功だけが書くので、enter の後に前の持ち主の値が残る）。入れる値は、提供者の enum_head が mode_id を返せばそれ（GF）。0 なら、mode_find と同じ列挙（fmt=0 は native_mode、1 以上は enum_mode）を回し、v1 の選択中の mode（sys/include/gfx_hal.h（gfx_backend_mode））と幅・高さ・形式が一致した id。見つからなければ 0 のまま。conn_mask は enum_head の connector_mask。確定画素を front から読む口は持たない。binding を持つ head では K0b の raw の確定画素の退避を行わず、その head に raw の present で出した画素は退避しない（正本は DRAW）。binding を持たない head 0 は K0b の既存の退避のまま。binding を 1 つも持たない親（raw 親）の復帰は実装済みの restore_parent のままで、色も既存の機種の口（display_provider_restore_palette の 16 件）のまま。下の「全 head の mode → 色を 1 回」の順は binding を持つ親だけに足す。native 表を持たない提供者（of_fb は K1b の of_fb の段まで）には binding を持つ親が無い。
restore は既存の start_display の後、enabled だった head ごとに次を行う。今の head の mode_id・conn_mask・scan が保存と違えば、既存の mode の設定を 1 回行う（gfx2_mode_set の本体の quiesce から head の欄の更新までを 1 つの static 関数に括り、公開口と restore の両方から呼ぶ）。渡す面は、通常の V なら保存した面、固定と home なら今の表示の alias。ここまでを全 head で先に済ませる（DRAW を持たなかった head の画素は scan の面が持っている）。次に、保存した色を adapter に 1 回適用する。N が非 0 なら、保存した実効の表を提供者の既存の palette の口（head を取らない）に 0 から N 件、直接渡し、成功した後に session の表（色の影）をその表で確定する。失敗した時は影を適用の前のままにする（§2.6 の更新と同じ完了点）。N が 0 の時は、書込み先が無いので表だけを戻す。全 head の mode を先に戻すのは、色の書込み先（INDEX8 の head）が揃ってから 1 回で当てるため。その後、binding を持っていた head ごとに bind し、像を rows(write) で DRAW に戻し、全面を present で確定する。head を選んで色を戻す口は足さない。全部が終わってから publish_display を呼ぶ。途中の失敗は、この復帰で作った binding を共通の解放で返し、保存した面の参照を返してから IO を返して console の枝。復帰の後の画面は DRAW の像（全面を書いた親では譲る前と同じ）で、dirty は空。of_fb は present が saved と保護行を扱うので、同じ順で戻る。
部品が渡す表と loader の照合は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。登録は既存の gfx2_adapter_register（sys/hal/gfx/v2/backend_reg.c）のまま。登録の差し替えを候補で準備して一括で切り替える仕組みは持たない。
HAL は head ごとに DISPLAY/CLIENT（既存の raw view と従来 usage）と DRAW の 3 role を持つ（DRAW の usage は、packed（K1b-核）では tmp.draw の ALIAS のみで SCANOUT/V1 を除く。標準4面は共通の helper と desc の SCANOUT|V1 のままで、flip の INVAL は scan_sid=0 による。どちらも context の先の検査（LOST の間の IO、詳細1 §2.1・境目の表 S-F-2）を通った後の戻り、詳細1 §2.1・§5 B）。screen_surface は現 binding の該当 role だけを返す。raw mode/flip は DRAW を INVAL（mode_set は context を通らず §2.4、adapter が OK で先の検査を通った時の戻り。flip は context などの先の検査を通った時の戻り）。HeadInfo は通常 GF V が scan ならその通常 sid、固定 scan/home は公開 DISPLAY sid。SHADOW の raw DISPLAY が CLIENT を指す時は内部の scan で物理宛先を解決する。scan の参照（pin・hold。GF の通常 V、of_fb の S、固定 scan/home）の持ち方と退役は、既存の sys/hal/gfx/v2/surface.c（gfx2_scan_ref_get・gfx2_scan_ref_swap）と sys/hal/gfx/v2/display.c（gfx2_flip_poll・gfx2_head_detach）のまま。mode の切替で旧 3 role は失効する。通常の要求 sid の世代・owner は維持する。公開の free は scan 使用中も受け付ける（既存の sys/hal/gfx/v2/surface.c の gfx2_surface_free のまま: scan 参照があれば CLOSING にして 0、参照が外れてから backing を解放。HAL_V2_DESIGN §7-3、詳細8 §2.3 の close の行と同じ。内部の gfx2_surf_destroy の BUSY とは別の入口）。of_fb も同じ帳簿を通り、提供者ごとに帳簿を分けない。mode_set と flip に渡した S は、既存の gfx2_mode_set・gfx2_flip_poll が head の scan として控える（scan_sid と scan の参照。今のコードのまま）。物理の scan は固定 FB で、提供者が S を読むのは全面コピーの間だけだが、head_info の scanout_sid はその S で、SDK の「scanout_sid 以外を free」は GF と同じに当てはまる（最後に渡した候補を持ち、前の候補を返す）。scan に載っている S の free は CLOSING で 0。次の flip・mode_set・head の切離しが参照を落とす。free 済みの S の backing はその場では残り、その後の既存の gfx2_closing_sweep（sys/hal/gfx/v2/surface.c。gfx2_fence_query・gfx2_vblank_wait・submit の終わりで回る）が回収する。参照が落ちた時にその場で解放する手は足さない。head の scan の面があるので、続けて別の S で flip できる。文字画面の S（sys/kern/console/gfx_console.c（gfx_console_open））も同じ帳簿に載り、console が scanout を持つかの判定（sys/platform/powermac/console_text.c（display_provider_console_owns_scanout）。head の scan_sid が console の S）と文字の描画は今のまま。head の scan_sid が console の S でなくなった時（既存の差し替えと切離し）に console の所有が外れる。of_fb のために、コピーの後に参照を外す口や console だけの別の帳簿は足さない。SHADOW の CLIENT alias に物理参照を足さない。
check_native の rc=0 で how が HW/SW の場合だけ run_native へ進む。NOSUPPORT の実命令は発行前 NOSYS。run_native の成功時は書いた密な矩形または疎な行区間を native_changes.rect へ渡し、読取り・全透過は通知0。戻り時には同期完了している。再送は [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-3・S-Q-2。

display_fmt と transfer_fmt は packed では同形式。write=0 は DRAW→帯、1 は帯→DRAW。幅×cpp バイトを各行で扱い、呼出側 pitch と実面 pitch は独立。面の範囲、最終行の末尾、整列・CPU 可視性、VA 長を発行前に検査し、符号や積の桁あふれで範囲を広げない。空交差は I/O 0。rows は caller の帯を保持せず同期完了する。非同期 HW を使う通常 submit は従来の emit/kick/fence に渡す。

|装置・mode|描画元（GET/PUT）|確定画像と選択 front|使える通常面・確定手段|
|---|---|---|---|
|PEGC head 0 INDEX8|独立 S shadow|選択済み線形窓の確定画素|通常 S。同期先を bind して行ごとに shadow→選択窓。未登録・失効時は成功を返さない。|
|Cirrus head 0 INDEX8|旧 CLIENT と非重複の私有 V（再結線時は S 可）|可視 VIS V、offset 0|通常 S。D の密な素塗り/同面 COPY だけ合致時 BLT、rows は非表示窓。確定は非表示→可視の交差 BLT→idle。発行前に BLT 不適合なら検証済み CPU 各行転送。|
|Trident head 0、SHADOW・DIRECT、I/565/XRGB|独立 S|device.mode.display の V|通常 S。D と表示の pitch/base を別々に使う。DRAW は SHADOW でも DIRECT でも S に置き、VRAM に私有の V を持たない。DRAW 宛の描画は SW、確定は S→表示 V の CPU 行転送。|
|GF RAM、enabled head ごとの I/565/XRGB|独立 S（RAM 描画用）|その head の実 scan、home off=0 または予約 V|S/V/G。off=0 は検証済み CPU 窓＋同期、予約 V は HOSTDATA→fence。幅・cpp・src/dst pitch は実 mode から得る。head 1 に head 0 の選択先を使わない。|
|GF DIRECT、同形式|独立した D=V 優先、S 代替|raw DISPLAY=現 front、raw CLIENT は従来の意味|D は 0 で始まり、front を読まない（画面は最初の present まで前のまま）。D の非可視 V と front V は適合時 COPY、S は PUT。GET は常に D。|
|of_fb head 0、firmware INDEX8|独立 S shadow|saved は確定番号、物理 FB は固定 CLUT の索引|通常 S。saved の論理 pitch は幅。物理 pitch と origin は表示側だけに適用。同期全面コピーの flip は SW。bind は、backend が既に持つ saved（sys/dev/video/of_fb/backend_of_fb.c）をそのまま確定画像として使い、書き換えない。|

旧 gfx_*・raw CLIENT/DISPLAY は従来の backing と確定経路を使用。SHADOW の両 alias が同じ CLIENT を指しても D と重ならない。各 present はそれぞれの元から確定先だけを更新し、相手の未確定内容を保存する。Cirrus は VIS・旧 CLIENT・pattern と別の VRAM 範囲を予約し、通常 bind の確保不能は NOSPC。旧 D を残す再結線では新 D に一時 S を予約し、S→VIS は CPU 行転送。旧 V の退役後もその binding の S を使える。GF の DIRECT では次の代替がある（Trident の DRAW は常に S）。

V の候補は同形式 PUT/GET 双方向、非可視、front/hold/DMA 予約と非重複の全条件を満たす時に採用。不足／事前不適合なら S を試す。S も確保不能なら NOSPC。装置故障は IO。通常面の V/G 能力を装置私有の CLIENT V から推定しない。

|列挙・既定（enter 0）|mode_set / flip の要求面と実 scan|
|---|---|
|PEGC・Cirrus、既定表0＝公開 ID 1、固定640×480 INDEX8|scan_pool=0。同じ固定 mode と現表示用 sid の組だけを受け、設置済み窓／VIS を選ぶ。別面への再配置・raw flip は提供者の NOSYS。公開の gfx2_flip は、head に scan の面が無い間（enter の直後など）は提供者に届く前の既存の INVAL で、NOSYS は提供者まで届いた時の値（§2.5 の公開 flip の行）。旧 set_mode=NULL を呼ばない。|
|Trident、検出後の default_mode が指す hw_mode|scan_pool=0。対応 mode は切替の後の mode.display。現表示の alias で固定 scan の選択を要求する。任意 sid の差替え・物理 flip は NOSYS。サイズ検査は選ぶ mode の実面で行う。|
|GF RAM/DIRECT、head の route に属す preferred_mode_id|要求の適合 V を pin して物理 base/pitch を照合。home は head 0 の保持済み route/mode/front を照合する。head 1 は自 head の予約 V。|
|of_fb、固定 ID 1、firmware 寸法|適合 S は全面置換の入力。mode_set と flags=0 の flip が saved を更新し、物理の scan は固定 FB。HAL の帳簿では、渡した S が head の scan（scanout_sid と参照。§2.1 の 3 role の段）。S を物理 FB の alias にはしない。|

### 2.2　表示機能の報告

表の「不可」は当該提供者の現在の物理口で提供できない操作。「未結線」は低層の機能があっても now_hw=0。SW の同期提示は画素を全部写し終えた後の成功を指す。待ち時間を作って物理 vblank を模擬しない。存在しない head、範囲外 EDID block は INVAL、有効な物理要求の未対応は NOSYS。

|提供者|head／connector・EDID|gamma／DPMS|vblank／flip|
|---|---|---|---|
|PEGC|probe 済み head 0、固定接続の論理表示。EDID 取得不可。|物理 ramp・電源制御不可。INDEX 色は DAC。|GDC edge は内部用、公開 wait は未結線。単一 front に同期提示。raw 物理 flip 不可。|
|Cirrus|検出した WAB の head 0、固定接続、EDID 取得不可。|DAC のみ。gamma・DPMS の公開物理路なし。|wait の物理路なし、独立したページ flip 不可。raw CLIENT と DRAW は各非表示面から BLT present。|
|Trident 9682|head 0。DDC1 の1試料は EDID block でない（sys/dev/video/trident/ddc1.c（tri_ddc1_read））。|gamma 未結線。DPMS は sys/dev/video/trident/dpms.c（trident_dpms_set） と sys/dev/video/trident/backend_trident.c（tri_hal_dpms） の有効な状態のみ物理。|sys/dev/video/trident/video.c（video_vblank） の内部待ちは公開 wait 未結線。現在の scan に同期提示、物理 flip の hook なし。|
|GF 0221|sys/dev/video/geforce/gf_v2_enum.c（gf_v2_enum_head・gf_v2_edid） の head 状態、DCB route/head_mask と DDC の有効 block。未接続・読出し不能を合成しない。|sys/dev/video/geforce/display/gamma.c（gf4_lut_load・gf4_gamma） の enabled TrueColor ramp、INDEX8 は palette。DPMS は route の実装・結果に従う。|sys/dev/video/geforce/gf_v2_display.c（gf_v2_flip・gf_v2_flip_done・gf_v2_vblank_wait） の有効 head の待ちと実 front 切替。着地確認・期限内の復帰を公開口に結ぶ。|
|of_fb|firmware から得た単一 head/固定 mode、EDID 取得不可。|可変 DAC・gamma・DPMS 不可。INDEX 色は SW 再写像。|物理 vblank/flip 不可。flags=0 の全面コピーは SW flip、vblank 指定は NOSYS（sys/dev/video/of_fb/of_fb_v2.c（shim_flip））。|

|公開値（未使用欄・reserved は0）|固定接続（PEGC/Cirrus/Trident/of_fb）|GF|
|---|---|---|
|Caps.heads/connectors、gamma_bits、flip_vblank/vblank_irq|1/1、0、0/0。palette_entries は可変 DAC=256、固定 CLUT=0。|2/検出 route 数、8、1/0。現在使用可能かは head ごとに照合。|
|HeadInfo、ConnectorInfo|head=id=0、attached=connector_mask=possible_heads=clone_mask=1、ON、edid_blocks=0。mode_id/w/h は実 mode、scanout_sid は確認済み表示 binding、preferred は上表。|enabled 時 attached=1、mask=1<<route、実 mode と確定 scan。無効時 attached=mask=scanout_sid=0。possible_heads=route.head_mask&3、clone_mask=0、status と block 数は sys/dev/video/geforce/gf_v2_enum.c（gf_v2_enum_conn・gf_v2_enum_mode） の検出値。|
|EDID|有効 connector の block 0 は NOSYS、1以上は INVAL。|検出 block 数が正なら範囲外 INVAL。有効範囲の読出し故障 IO。未検出 block 0 は NOSYS。|
connector/head 不正・block>255 は先に INVAL。sys/hal/gfx/v2/enum.c（gfx2_connector_edid） は block 0 の無能力を先に分け、128 B の一時出力を成功時だけ転記。GF wait/flip は channel running・epoch 一致・ready・heads/wanted_heads の該当 bit・head enabled・DPMS ON を検査する。OFF/無効な表示への要求は発行前 NOSYS、現世代の channel 故障は IO、seen と公開 scan は失敗時不変。 GF は route/接続世代ごとに最後の有効な検出 block 数を保持し、独立した sense の valid→切断、DCB route の再構成（connector/i2c/type/head_mask の変更）、adapter の detach/reprobe で世代を替えて破棄。sys/dev/video/geforce/gf_v2_enum.c（gf_v2_enum_conn） の一時 DDC 障害で初期値 digital OFF や DPMS OFF を切断証拠にせず、独立 sense のない DVI では DDC 失敗時 status=UNKNOWN・既知範囲保持とし、既知 block の今回の失敗は IO。新世代は有効な base EDID の取得成功で block 数を再設定する。HAL は enabled かつ同じ adapter_gen/head の公開 binding にだけ mode/scan を反映し、無効 head は scanout_sid=0。

走査形式は [境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1。実面入口は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1・S-C-1。T を選べる GX は同期 READBACK→整数 SW→HOSTDATA とし、rows の中から T を呼ばない。
mode_get の scan_pool は GeForce で GFX2_POOL_VRAM、of_fb の固定 INDEX8 mode で GFX2_POOL_SYSMEM。PEGC・Cirrus・Trident は0で現表示 sid を要求する。専有4面も0を返し、fmt=0 で識別する（S-H-2、PM 決定 2026-12-05）。

### 2.3　詳細3に渡す適合境界

- Trident の旧フックを再使用できるのは INDEX8・GE 初期化済み・対応 feature・実 src/dst がその CLIENT と同一 base/pitch/形式の場合（raw の CLIENT の旧描画だけ）。DRAW は常に S なので GE の対象外で、DRAW 宛の描画は SW。DRAW のための面引数付きの GE の低層は作らない。
- GF の通常 V は scan の3形式と通常 ARGB の対応入力だけ。G→V/V→G は同形式の素 COPY（ROP=0xcc、鍵・filter・pattern・alpha なし）に限り、DMA handle、双方の offset/bytes/pitch、行幅、行数を check と emit で共有。G→G はこの HW 路なし。S は CPU、S→V は HOSTDATA、V→S は READBACK。G と帯との転送は本人 AS の同期 CPU access が可能ならその mapping、ほかは予約 V を介す。帯→V→G、G→V→帯の各辺で前の fence を待つ。片方向だけ可能な V を GX の再利用面に選ばない。
- GF の V→V COPY は同形式・範囲・重なり方向を事前判定。STRETCH は sys/dev/video/geforce/accel_scale.c（gf3_scale_emit） の形式と DMA 重複条件を満たし、詳細4の filter/端の厳密性が立つ時だけ。mask 固定の通常 fill/copy を拡張 MASKED_ROP の任意 mask に使わない。GF の最初の状態設定後に拒否された場合を詳細3の発行境界試験に渡す。

lock/map、staging V を介す帯転送でも [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1 を入口で適用する。
GF の純粋判定 gf_plan(ctx,ex,how) は check_actual と emit の両方から呼び、HAL/check_op.c は負 rc を保持する。部分発行・完了・再送は [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1〜5・S-Q-2。
Trident 新設 int tri_transfer(struct trident_device *d,const struct tri_surface *src,u8 *src_ram,const struct tri_surface *dst,u8 *dst_ram,const struct gfx2_rect *r)。RAM は実ポインタ、V は off/bytes。DRAW は S なので、使うのは S→表示 V の確定。両 pitch/cpp、decode・mapping 範囲を全行事前検査→新設 tri_packed_sync(d)→帯→dst.off/pitch 用 sync target の write_rows・flush/readback 完了。SHADOW 既定の read を front 読出しに使わない。この転送は CPU の store だけで、途中で失敗しない。旧フックの GE の idle 待ちは既存の sys/dev/video/trident/accel.c（ge_poll・tri_sync）の上限のまま。

### 2.4　部分確定と窓コピー

新設の binding ごとに実画素の dirty を bitset（1 bit/画素、bind 時に確保）で持つ。DRAW を使う口（screen_surface(DRAW)、DRAW の sid の gfx2_surface_desc、DRAW を含む submit、present_draw、copy_window、DRAW の lock）は、binding を引く 1 つの関数を通る。present_draw だけは、その前に raw の present と同じ context の確かめを通るので、LOST の間は IO が先に返る（詳細1 §2.3 の手順 1）。この関数は、binding の generation が adapter の今の世代と違えば STALE を返す。gfx2_adapter_lost（sys/hal/gfx/v2/fence.c。部品の解除もここを通る）は世代を進めるので、装置の故障の後や登録のやり直しの後に、旧 binding で描く事も確定する事も無い。回復は既存のとおり mode_set の成功（gfx2_adapter_recovered）で、その時 §2.1 の (b) で bind し直す。of_fb と標準4面は別で、回復は leave→enter（4面の提供者は set_mode を持たず、shim の mode_set は今の NOSYS。fmt=0 の分け目に入るのは adapter が OK の時だけ、詳細1 §2.1）。of_fb の stop は saved と mode の列を消す（sys/dev/video/of_fb/backend_of_fb.c（of_fb_unbind））ので、LOST の後の公開 mode_set は提供者に届かない。今のコードでは、入口の grant の判定（PowerMac の display_provider_present_ok が adapter の OK を条件に含む）が mode_find より先で、同じ owner でも BUSY が返る（mode の列が消えた事による mode_find の INVAL には届かない）。K1c はこの順を変えない。enter の登録のやり直し（sys/hal/gfx/v2/backend_reg.c（gfx2_adapter_register）の ACTIVE の登録）が装置を用意し直して gfx2_adapter_recovered を呼ぶ（今のコード）。mode_set 単独で装置と mode の列を用意し直す口は足さない。世代を引数に持たない raw の表示の口（gfx2_present・gfx2_flip・gfx2_palette など、sys/hal/gfx/v2/display.c の context を通る口）は、K1c が context に 1 行足して、adapter が LOST の間は IO を返す（SHADOW の raw present が CPU の転送へ進むのを止める）。1 行は非 ACTIVE の NOSYS の後、既存の owner と grant の BUSY の前に置く（詳細1 §2.3 の手順 1。grant の判定が adapter の OK を条件に含む機種でも IO が返る）。mode_set は context を通らず、回復の口として残る。gfx2_fence_wait は今のコードのまま。HAL は run_native が 0 を返した呼出しの native_changes.rect の通知を dirty に OR する。通知は呼出しの間に直に OR してよい。失敗は装置の故障で adapter が LOST になり、その dirty はもう使われない。通知の仮保存と DRAW ごとの隔離の状態は持たない。DRAW を含む命令は同期経路限定。sys/hal/gfx/v2/submit.c（surface） と sys/hal/gfx/v2/lock.c（gfx2_lock） の汎用 ALIAS 分岐より前に role=DRAW を分ける（gfx2_unlock は今のまま。DRAW の lock は成功しないので、生きた DRAW の unlock は今の状態の検査で INVAL。詳細8 §2.3）。GET/PUT は D の rows。DRAW の lock は READONLY も含めて全部 NOSYS。raw は元の lock 経路。
|HAL の入口・検査|同期実行と dirty の反映点|
|---|---|
|実面 check_native が HW/SW|HAL は ex->src/dst 各々の role/head/gen から binding または通常 view を解決。dst が DRAW なら dst.ctx、src だけ DRAW なら src.ctx で B を呼び、実装が ex の両面を扱える場合だけ native。成功通知は宛先座標で、宛先 DRAW にだけ dirty を反映。|
|検証済み HOSTDATA／READBACK|この 2 つの op で DRAW が相手の時は、check_native・run_native を呼ばず、how は SW で、HAL が rows を呼ぶ（全提供者で同じ）。int rows(ctx,write,r,p,pitch)。成功 PUT は実際に書いた区間だけを OR（SRCKEY の無い PUT は clip 済みの矩形 1 つ、SRCKEY で穴ができた行は残った連続区間ごと。詳細1 §2.2 と同じ）、GET は更新0。|
|共通 SW|新設 packed_sw(src_binding,dst_binding,ex,changed)。K1c は作らない。K1c の間、DRAW が相手で check_native が NOSUPPORT の命令は、361 が how=NOSUPPORT、submit が NOSYS（§2.2）。通常面は sv/dv、各 DRAW は自分の rows を読む／書く。同一 backing の重複 COPY で dy>sy は下から、他は上から行を処理し、横重複は書く前に元行全体を帯へ読む。単純な行順で保てない演算は必要な元範囲を最初に退避。D→S は S にだけ書き、D の通知0。D 宛は実 store 区間だけ通知。|
|画面の許可|GX は所有 handle のみ mode/flip/leave、借用 GX は描画だけ（SDK の中の区別）。kernel の各口は adapter_gen・現 head・active grant の owner を入口で 1 回照合する（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1）。別の owner は BUSY、旧 void thunk は書込み0で終了。切替は 1 回の呼出しの中で終わるので、仮所有中の拒否の状態は持たない。|
Cirrus の BLT の idle 待ちが失敗したら IO で、adapter は LOST になる。発行前の不適合 NOSYS は CPU の行転送へ回す。CPU の行転送（PEGC・of_fb・Trident の LFB）は途中で失敗しない。front への転送で IO が出た時の区間の退避・復元・再提示、復元用の全面の予約、emergency CUI は持たない。止まった画面はアプリの終了か leave で戻す。

列挙は詳細1 §2.3 と同じ 1 本（draw_dirty.c）。要求と画面の交差（dirty の外接ではない）の全画素が dirty なら 1 矩形、それ以外は 1 行の連続区間（上の行から下へ、行の中は左から右）で、区間ごとに完了を判定する。最初の負 rc で止め、その区間と残りは dirty に残す（どの rc で LOST にするかは詳細1 §2.3）。dirty が空なら転送0。present 前に DRAW の writer fence を既存の gfx2_surf_quiesce で待つ。成功した span だけ dirty から消す。穴には raw front で変更した画素を含み得る。下絵を保持する詳細5には成功区間だけを反映する。

of_fb の各行は clip 済み [x,right) の番号だけ saved に写す。物理行を (row−origin+height)%height とし、保護行は書込み0。OSRI 表示中の保護行直下 400 行の [0,640) を除外する。物理語は [x&~3,(right+3)&~3) について各 lane を更新済み saved から写像し、保護対象 lane は現物を保持。端 padding は触らない。PPC のメモリ順に4 byteを組み、ホストの u32 シフト順に依存しない。origin 変更・OSRI 解除・色変更は saved を再提示する。新しい確定番号は隠れている間も保存する。 初回 packed bind から解除まで osri_transfer(pixels=NULL) は packed binding の saved を transfer(NULL,…) で再提示する。external_scanout が0でも shadow から saved を更新しない（sys/dev/video/of_fb/of_fb_osri.inc（osri_transfer））。

窓 COPY は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2。src/dst の範囲外と、寸法が 0 以下の src は INVAL で、clip はしない（詳細1 §2.4）。kernel は形式を変換しない。窓の S の形式は bind の時に DRAW の transfer_fmt と同じ事を確かめ、違う S は bind できない（詳細1 §2.4）。宛先は head 0 の binding の DRAW。

### 2.5　全 packed 提供者の enter・公開 mode_set・flip の順序

|局面|順と公開条件|
|---|---|
|enter・leave|K0b の session（実装済み）のまま。bind しない。|
|screen_surface(DRAW) の最初の呼出し|§2.1 の (a)。確保の失敗は NOSPC で raw はそのまま。順は、既存の入口の確かめ → adapter が OK でなければ STALE → OK で提供者の native_ops が NULL の head は mode が引けても NOSYS（詳細1 §2.1）。|
|親の復帰|§2.1 の (c)。失敗は IO で console の枝。|
|公開 mode_set|既存の gfx2_mode_set。K1c が入れるのは fmt=0（専有4面）の mode の分け目だけで（詳細1 §2.1）、この行の packed の分は K1b-核。scan_pool=0 の mode（固定の scan。PEGC・Cirrus・Trident・専有4面）は、sid が現 head の表示 sid である事だけを見て、既存の「面の寸法・形式と mode の一致」の比較より前に分ける。Trident の寸法の違う mode を現表示 sid で指定できる。binding を持つ head は、§2.1 の①②③（確かめと確保）を物理の設定の前に、④⑤を成功の後に行う（§2.1 の (b)）。提供者の mode_set の負 rc は下の表の 2 つに分ける。旧表示への巻戻しは足さない。|
|公開 flip|binding を持つ head は BUSY（4面の専有と同じ。DRAW の確定は present_draw の 1 本）。この 1 行は K1b-核が入れる（4面の head は scan の面を持たず、既存の INVAL が先に返るので K1c では届かない）。確かめる所は、既存の sid の確かめ（sys/hal/gfx/v2/display.c（gfx2_flip）の SCANOUT の usage）の後、fence の待ちの前。その前の既存の戻りは変えない。DRAW の sid は context などの先の検査を通った後に既存の INVAL で返り（packed は SCANOUT が無いため、標準4面は scan_sid=0 のため）（詳細1 §2.1）、head に scan の面が無い時（mode_set を通っていない固定 scan の head）も既存の INVAL が先に返る。binding を持たない head は既存の gfx2_flip・gfx2_flip_poll のまま（段0 A）。|
|固定面（PEGC・Cirrus）|固定の scan（scan_pool=0。専有4面・Trident も同じ）の head で、要求の mode_id と conn_mask が head の今の欄と同じで、sid が現表示用 sid の時は、adapter が OK の間に限り、HAL が提供者の mode_set も bind も呼ばずに 0 を返す。sid・binding・dirty は保持。adapter が LOST の間は早く返さず、既存の停止の確かめと回復の経路を通す。PEGC・Cirrus が列挙しない mode の ID は、既存の mode_find の INVAL（提供者に届く前）で、提供者まで届いた拒否の NOSYS とは別。|
|Trident|mode の切替は既存の配置（sys/dev/video/trident/resources.c（configure））をそのまま使う。仮配置・ticket・旧配置への巻戻しは持たない。DRAW は S なので、切替の時に VRAM に DRAW の block は無く、既存の tri_hal_mode（sys/dev/video/trident/backend_trident.c）の reset 前の検査に掛からない。tri_hal_mode の戻りは K1b が 2 点直す。reset の前の video の停止の失敗は BUSY。reset の後の失敗（mode_failure）は rc の値に依らず IO。|

公開 mode_set の結果と、その後の扱いは次の表のとおり。SDK の候補があるのは scan_pool が非零の GF と of_fb だけ。

|結果|表示と scan|DRAW|SDK の候補|raw の口|
|---|---|---|---|---|
|切替の前の拒否（引数・owner・世代の INVAL/BUSY/STALE、§2.1 の①の BUSY・IO、dirty・alias の枠・新 DRAW の確保の NOSPC、専有4面の取消の IO、提供者の mode_set の INVAL・NOSYS・BUSY・NOSPC）|旧のまま|旧のまま|新候補を free。旧候補は持つ。|有効|
|成功|新 mode。GF の head の scan は新候補。of_fb の物理の scan は固定 FB のままで、候補は入力の写しに使うだけ（sys/dev/video/of_fb/of_fb_v2.c）だが、帳簿の scan は新候補（§2.1）。|新 DRAW（0 で始まる）|旧候補を free（GF も of_fb も同じ。新候補は scanout_sid なので持つ）。|有効|
|提供者の mode_set がそれ以外の負 rc（IO・TIMEOUT。装置の故障）|不定。HAL が gfx2_adapter_lost で LOST にして、その rc を返す。scan の参照は既存の LOST_HELD の扱いのまま、停止を確かめるまで持つ。|使えない（STALE）|free しない。|表示の口は IO、世代を持つ口は STALE（§2.4）|

提供者は、旧表示が生きている時にだけ INVAL・NOSYS・BUSY・NOSPC を返す。物理を変える前の拒否と、物理に触った後で旧表示に戻せた時。戻せなかった時は IO。今の gfx2_mode_set は提供者の負 rc をそのまま返すだけなので、K1b-核が「この 4 つ以外は gfx2_adapter_lost を呼ぶ」1 行を足す（K1c の間は今のまま）。GF は、旧 encoder を止めた後の PLL の選択が BUSY になり得て、旧表示への復帰も失敗した時に元の BUSY を返す（sys/dev/video/geforce/display/transaction.c（tx_failed））。K1b の GF 表示の段が gf_v2_mode_set（sys/dev/video/geforce/gf_v2_display.c）で、切替が負 rc を返した時に既存の失敗の後の状態（gf4_ctx の recovery_rc が非零）を見て、その時は rc の値に依らず IO を返す。復帰できた時は元の rc のまま。物理を変えた後の失敗を旧表示のままとして扱う行は無い。

SDK は mode_set が返った後、まず世代を確かめる。既存の gfx2_adapter_gen（sys/hal/gfx/v2/backend_reg.c。LOST の間も読める。gfx2_adapter_lost が世代を進める）が GX の値と違えば LOST で、候補は free しない。今の gfx2_head_info は LOST を見ずに scan_sid を返すので、head_info を先に読まない。世代が同じ時だけ head_info を 1 回読み、持っている候補のうち scanout_sid でない物を free する。この 1 つの規則で上の 2 行を扱う（実装済みの userland/lib/gfx/v2/context.c（retire_candidates））。head_info が読めない時は free せず、close の leave の後に free する。mode_set が負 rc の時、SDK は screen_surface(DRAW) を呼ばない（詳細8 §2.3）。

期限は既存の定数（sys/hal/gfx/v2/modeset.c（GFX2_MODESET_DL）、GF の stage の待ち）のまま使う。入口で採った絶対期限を全部の低層へ引き回す仕組み、行ごと・LUT の entry ごとの期限の確かめは足さない。提供者の装置の待ちが上限で切れた時は、提供者の rc（TIMEOUT か IO）をそのまま返す。HAL は旧表示への復元をしない（段0 A）。of_fb は origin、保護行、OSRI 表示状態を保ったまま saved を再提示する。

### 2.6　色表と DAC

|scan|N、lease_mask/first/count|入力・読戻し・更新先|
|---|---|---|
|PEGC/GF INDEX8|256、0/16/240|RGB888、M=255。GF は enabled INDEX8 head 全部に同じ更新を完了させる。|
|Cirrus/Trident INDEX8|256、0/16/240|M=63。RGB888 各成分 c を q=(c*M+127)/255 に一度だけ丸め、DAC に q を書く。論理表は (q*255+M/2)/M。|
|of_fb INDEX8|256、0/16/240|要求 RGB888 を保存し palette_get で返す。実効 RGB は固定 CLUT 上の二乗距離最小、同距離は最小索引。GET は番号。確定済み saved だけを再写像。|
|565/XRGB|0、0/0/0|物理 palette/lease の非空更新は NOSYS。GX 通常 INDEX8 の既定論理256色は先頭16色=既定 RGB444×17、残り黒。|

色数照会は段0 A slot356 の first=count=0、rgb=NULL で N を返す。enter で提供者が初期化した全色を session の表に取り込む（表は adapter に 1 つ。下の段）。新設の session 更新に raw gfx2_palette、WM palette_replace、移行中の旧 slot 88/174（提供者の apply_palette が NULL の間は今のコードのまま、下の段）を接続し、旧89は同表を最近 RGB444 に戻す（成分ごとに (c+8)/17。詳細1 §2.4）。旧入力のみ ×17（各成分の下位 4 bit を取ってから。今の旧口と同じ、詳細1 §2.4）。owner/grant→全範囲/値検証→要求の範囲を提供者の palette の口で適用（旧 lease の復元分と新 lease の適用分を重ねた表は WM が作って渡す。head は選ばない。GF は enabled の全 INDEX8 head に同じ値を書く）→詳細5 の層の再表示→表を確定（kernel は通知を送らない。lease の交換と通知は、欄31 が 0 で戻った後の WM、詳細8 §2.5）。完了点はこの 1 つで、全対象 head の書込みと層の再表示が終わった後。その前に DAC・LUT の書込みか層の再表示が失敗したら、色の影を旧のままにして、その rc を返す。INVAL・NOSYS・BUSY・NOSPC 以外の負 rc は装置の故障で、HAL が gfx2_adapter_lost を呼ぶ（詳細1 §2.3 と同じ規則）。先に書いた head の DAC は戻さない。色の巻戻しの像は持たない。旧 void の失敗は旧値を保って戻るだけ。GF 内部の palette cache も成功と同時に公開する。

初期値は既存の色の影（sys/hal/gfx/v2/palette_state.c（gfx2_pal_set））から取り、更新は既存の GfxBackendV2 の palette（組込は apply_palette）で書く。apply_palette が NULL の間の旧口（旧 88/174）は今のコードのままで、機種の口に書いて同じ影を更新する（詳細1 §2.4）。of_fb は v2 の palette が NOSYS なので、K1b の of_fb の段が色の口を結ぶまで、v2 の更新口は今の NOSYS、旧口は今のとおり通る。PEGC/Cirrus は初期化と以降の DAC 書込み成功値を全256色記録、Trident は d->dac の6 bit を展開、GF INDEX8 は adapter に 1 つの表（提供者の cache）、of_fb は初期恒等写像時の firmware CLUT と以降の要求 RGB を保持する。色の表は adapter に 1 つ。kernel の session が持つのは、実効の表（色の影）・N・貸せる範囲（lease_mask/first/count）の 1 組だけで、head ごとには持たない。実効の表の実体は今の影の 1 配列（gfx2_pal。システムに 1 つ）で、ACTIVE な adapter は同時に 1 つなので、それがその時の adapter の表になる。enter の gfx_init_mode が今のとおり影を既定に戻すので、非 ACTIVE の登録の色を取っておいて再 enter で戻す事はしない（詳細1 §2.4。K1c は配列を足さない）。lease 前の元色と有効な lease は WM が持ち（詳細8 §2.5）、WM は mode の切替と leave の前に lease を解くので、kernel が控える表は lease 前の色になっている。公開の色の口（gfx2_palette・gfx2_palette_get）と提供者の palette の口は、どちらも head を取らない今の形のまま。2 つの head が別々の色を持つ事は無い。packed の N は、enabled の head に INDEX8 が 1 つでもあれば 256（head 0 が TrueColor で head 1 が INDEX8 でも 256、貸せる範囲は 0/16/240）、無ければ 0。専有4面の N は 16 のまま（詳細1 §2.4）。357 の colors と lease の 3 欄は、K1b-核からこの値（K1c の間は head 0 の今の mode の fmt から決まる値、段0 A）。A→B は A の元色まで一旦戻した像に B を重ね、返却は B と A が重なる位置も元表に戻す。最後の INDEX8 の head が TrueColor になる時は、表を控えたまま N=0 と貸せる範囲 0/0/0 を公開する。INDEX8 の head が 1 つも無い所から INDEX8 の head ができる時は、控えた表（初回は provider の初期全色）を適用して N=256 と貸せる範囲 0/16/240 で再開する。ほかに INDEX8 の head がある間に head が INDEX8 になる時は、その head は今の有効表になる。GF は提供者の mode の設定が自分の cache から当てる（既存の sys/dev/video/geforce/gf_v2_display.c（gf_v2_mode_set））ので、HAL は何もしない。表・lease・N は変えない。ほかに INDEX8 の head が残る TrueColor 化も、表・lease・N とほかの head の DAC を変えない。INDEX8 同士の切替は同じ有効表を引継ぐ。親復帰は親の旧表を復元する（§2.1。提供者に当てて成功した後に影を確定し、N=0 の時は表だけを戻す）。K1c の間、量子化するのは 4面（M=15）だけで、ほかの形式は今の gfx2_palette と同じく要求値をそのまま提供者の口に渡して影に入れる（詳細1 §2.4）。上の表の M=63・255 の丸めと、enter の時の初期 256 色の取り込みは、K1b の各提供者の段が入れる。それまで、影の 16 番以降は書いた番号だけが実 DAC と一致する。GF の今の実装は共通の表と 3 点で合わない（sys/dev/video/geforce/gf_v2_display.c（gf_v2_mode_set・gf_v2_palette））。home の alias への復帰が head 0 に古い home の色を書いて cache を無効にする。mode の設定が LUT の書込みの失敗を記録だけして成功を返す。色の更新が全 head の書込みの前に cache を書く。この 3 点は K1b の GF 表示の段が直す。home への復帰でも今の cache の表を当てて cache を保つ。mode の設定の LUT の失敗は IO で返す（物理を変えた後なので、§2.5）。cache は全 INDEX8 head の書込みが成功した後に確定する。K1c は GF の中を触らず、それまで GF は今の動きのまま。

## 3　部品の大きさの見積もり

共通の bind・確定・切替は K1c 全体枠の text/rodata +3〜6 KiB、各提供者 +1〜2 KiB を設計予算とする（未実測）。GF/Cirrus/Trident は各装置の module、PEGC は x86、of_fb は PPC に入る。全画面の静的配列を kernel・MINIMAL・kdebug.bin に置かない。
動的 RAM は head ごとに D=draw_pitch×height（旧 CLIENT と別領域）、dirty は ceil(width×height/8) B。640×480 INDEX8、pitch=640 の独立 D は 300 KiB、bitset は 37.5 KiB。色表は1表1 KiB 以下。親の退避の像は K0b の実装（CLIENT と確定画素）に、binding を持つ親では head ごとの D の像と色 256 件が加わる。of_fb の saved は既存 width×height B を使う。kernel 圧縮像508 KiB、FD 空き64 KiB以上、kdebug.bin image/mem 各256 KiBの既存条件を実装段で確認する。Cirrus 1 MiB は VIS・CLIENT・D で 921600 B＋pattern。再設定で4枚目の V（合計1228800 B）を要求せず、再結線時の新 S に RAM 307200 B を見込む。

## 4　ファイルと段の分け方

各行の新設 .c は同じ段で build/sources/ownership.mk と対象実行集合に登録。共通は build/sources/common.mk と order.mk、PEGC は PC-98 の列、of_fb は build/platform/powermac.mk、装置は build/{cirrus,trident,geforce}-module.mk と対応組込集合。既存ファイルには入口・状態所有に必要な変更だけを入れる。行数は概算。

|段（各0.5〜1日単位）|新設ファイル・担当機能|既存の接続点と変更目安|
|---|---|---|
|詳細2の最初の段（実装済み）|§5「順序 + host の fixture の試験」の fixture と変異。2026-12-06 の棚卸しで、切替の tx・候補表・期限・退避の fixture は設計から外した。|登録済みの検査は末尾の「後で削る候補」。|
|K0、詳細1/2/8共通|段0の ABI。両 CPU の探針と製品包装は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1〜2。|段0 確定時の申し送りに従い、実 calls/returns が一致してから後続を開始する。|
|K1c bind（K0後、詳細1と共通）|HAL/draw_bind.h に段0 B の型、HAL/draw_bind.c に head に結ぶ native 表と D の生存管理。fmt=0（標準4面）の (a)(b)(c) の bind（詳細1 §2.1）と、binding を引く 1 つの関数（世代の照合）、解放の 2 手をここに置く。packed の枝は置かない。|sys/include/gfx_hal.h の GfxBackend の末尾に 3 欄。357 の実体と WM の表の欄 2〜22 の thunk（詳細1 §4 の K1c-登録、詳細8 §2.3 の表）。HAL/enum.c、modeset.c（fmt=0 の mode の分け目だけ）、display.c（context の LOST の 1 行）、surface.c、sys/hal/gfx/gfx_core.c（head 0 の 4面の binding を持つ親、stop_display・start_display の解放）、sys/hal/gfx/gfx_core_shutdown.inc（gfx_shutdown の解放）。段の割りと行ごとの中身は詳細1 §4 が正。|
|K1b-核（K1c の後、各提供者の段の前。K1a と並行可）|HAL/draw_bind.c に packed の枝（§2.1 の packed の順、(b) の提供者の mode_set の前後、(c) の head ごとの復帰）。下の「K1b-核が設計の往復で決めること」を先に決めてから実装に出す。|HAL/modeset.c（固定 scan の分岐、packed の早い 0、mode の設定の本体の括り出し、提供者の負 rc の 2 分け）、display.c（binding を持つ head の flip の BUSY）、backend_reg.c（解除の時の解放と int の戻り。a0_weak.c・trident_sync_fake.c も）と GF の detach の確かめ、sys/hal/gfx/gfx_core.c（capture_parent・restore_parent の head ごとの mode・scan・色 256 件）、session の色の head をまたぐ規則（§2.6 の N）。各10〜35行。|
|K1c 確定|HAL/draw_dirty.c 約90行、正確な dirty と同期 present（詳細1 §4 と同じファイル）。|HAL/check_op.c、submit.c、display.c 各10〜45行。実面判定、通知を接続。K1c の中の段の割り（登録・bind・発行・確定）は詳細1 §4 が正で、check_op.c・submit.c は発行、display.c は確定、lock.c の DRAW の NOSYS は bind。|
|K1b PEGC|P/pegc_draw.c 約75行、shadow/同期窓。|P/pegc_v2.c、backend_pegc.c、backend_pegc_present.inc 各5〜20行。status 付き部分転送、RGB888。|
|K1b Cirrus|C/cirrus_draw.c 約110行、私有非表示 V と同期 BLT。|C/backend_cirrus.c、wab_cirrus.c、cirrus_body.c の entry/export、cirrus_module.c 各10〜30行。旧 void hook と新同期口は同じ装置処理から結果を得る。cirrus_module.c が組む GfxBackend に 3 欄を入れ、tools/prototypes/cirrus_imports.def の contracts と build/cirrus-module.mk の CIRRUS_DEF_SOURCES に draw_bind.h を足す。|
|K1b Trident|T/trident_draw.c 約80行、S の DRAW の rows と S→表示 V の確定。|T/backend_trident.c（tri_hal_mode の戻りの 2 点、§2.5）、present.c、palette.c、resources.c、trident_body.c の entry/export、trident_module.c 各10〜30行。trident_module.c が組む GfxBackend に 3 欄を入れ、tools/prototypes/trident_imports.def の contracts と build/trident-module.mk の TRIDENT_DEF_SOURCES に draw_bind.h を足す。|
|K1b of_fb|O/of_fb_draw.c 約65行、rows/確定の native 表。|O/backend_of_fb.c 約45行で saved と整列語の更新、of_fb_osri.inc、of_fb_v2.c と sys/platform/powermac/display_provider.c 各10行で登録。色の口（apply_palette、§2.6 の of_fb の行）の結線と、LOST の回復（leave→enter）の受入もこの段。|
|K1b GF 転送|G/gf_draw_transfer.c 約130行、S/V/G と head 指定 front。|G/backend_geforce.c、gf_v2_ops.c、accel_copy.c、accel_scale.c 各10〜35行、check/emit の適合判定を共用。|
|K1b GF 表示（転送後）|G/gf_draw_bind.c 約80行、head ごとの front と D の bind。|G/gf_v2_display.c（gf_v2_mode_set が復帰できなかった切替を IO で返す直し（§2.5）と、共通の色の 3 点の直し（§2.6）を含む）、gf_v2_enum.c、geforce_body.c の entry/export、geforce_module.c 各10〜25行。geforce_module.c が組む GfxBackend に 3 欄を入れ、tools/prototypes/geforce_imports.def の contracts と build/geforce-module.mk の GEFORCE_DEF_SOURCES に draw_bind.h を足す。|
|K1c 色・窓（K1c-確定）|window_copy.c、session_palette.c と旧色入口への共通接続は詳細1が一度実装する（S-C-3）。|詳細2は packed 提供者の色適用・同期 rows、詳細8は WM の BIND/COMMIT と lease/issued の通知を接続。|
|各段の試験|tests/support/fixtures/gfx2/ に操作別 fixture（1機能1本）、tests/gfx/ の runner と tests/registry.toml に同段登録。|各 fixture 約50〜150行。対象装置の段は K1b-核の後に並行可。共通ファイル変更は先に K1c と K1b-核、最後に両像の統合受入。|

**K1c の間の packed（PEGC・Cirrus・Trident・GF・of_fb）は今の動きのまま（2026-12-06 に K1c の範囲を絞った）。** K1c は共通の核と標準4面だけを持ち（詳細1 §4 の冒頭）、packed の提供者の中と、fmt が 1 以上の mode への gfx2_mode_set を触らない。この文書の §2.1〜§2.6 の packed の順は、上の表の K1b-核と各提供者の段が入れる設計で、K1c の実装者は組まない。共通の HAL の変更が K1c の間の packed に見せる違いは次の物だけ。(1) native 表が無いので screen_surface(DRAW) は、adapter が OK の間は NOSYS、OK でない間は STALE（順は詳細1 §2.1）で、binding は作られず、親は raw の経路（実装済みの capture_parent・restore_parent）。(2) 公開 mode_set・flip・部品の解除は今のコードのまま。例外は (3) だけで、context を通る raw の口（flip・present・色の更新など）は、adapter が LOST の間は提供者に届く前に IO を返す。CUI の leave の戻りも今のまま（解放の IO は binding があった時だけで、K1c の間の packed には binding が無い。詳細1 §2.1 の (2)）。mode_set と flip に渡した面の scan の帳簿（GF の V、of_fb の S、文字画面の S）も既存のまま（§2.1）。(3) raw の表示の口は、adapter が LOST の間は IO（context の 1 行、§2.4）。LOST の回復は今のとおりで、of_fb は leave→enter（§2.4）。(4) 色は、v2 の更新口（gfx2_palette・欄31）が今の提供者の口（of_fb は今の NOSYS）、旧口と raw 親の復帰が今の機種の口（§2.6）。照会の 356 は影を読むだけで、詳細1 §2.4 の順のまま通る。(5) 357 は head 0 の今の mode の fmt から決まる値で、mode の出所が無い間は owner_app と adapter_gen だけ（段0 A）。head をまたぐ色数の規則（§2.6）は K1b-核から。(6) scan の面を持たない固定 scan の head（PEGC・Cirrus・Trident。K1c-登録が sys/platform/pc98/gfx_selector.c の提供者の表に立てる印で見分ける）の head_info は、scanout_sid に DISPLAY の alias の sid を返す（詳細8 §2.3）。GF と of_fb は印が無く、今の値のまま（scan の面があれば GF の V・of_fb の S、無ければ 0。of_fb で文字コンソールを開かない初回の enter と GF の無効 head は 0）。(7) 361・362 は NOSYS の stub から実体になり（binding の無い head の 362 は STALE）、submit に他人の面を渡した時は BUSY（詳細1 §2.2 の読み替え。今は INVAL）。旧 gfx_get_palette と旧 shadow は変えない（詳細1 §2.4）。K1c の受入に packed だけの行は無く、PC-98 の packed の構成と PowerMac は make all と既存の検査が通る事を見る。§5 の「製品接続後の受入」の表は K1b の受入。

**K1b-核が設計の往復で決めること（K1c の 8 回目の停止で挙がった packed の 5 件と、sol の照合で挙がった⑥。今は決めない）。** ①scan_pool の値を返す担当（今の列挙は GFX2_ModeInfo の末尾を 0 で返すので、固定 scan の判定をそのまま掛けると GF の V・of_fb の S の通常面も拒む）と、固定 scan の判定を掛ける提供者の範囲。②packed の mode の切替で、旧 raw の sid（DISPLAY・CLIENT）を失効させる担当と時点（今の v1_bridge_rebind は shim の提供者だけ）。③GF の head 1 の raw の role の出所（今の raw の alias は role ごとに 1 枠で head 0）。④提供者の mode_set が装置の故障で負を返し、停止も確かめられなかった時の、未公開の新 ctx と旧 binding の返却の順。⑤of_fb の LOST の間の公開 mode_set の戻りの受入（今のコードは入口の BUSY が先、§2.4）。⑥binding を持たない raw の owner の leave で、装置の停止だけが失敗した時（元の adapter が LOST_HELD）に、公開の leave を IO にするかどうか（今のコードは 0）。

段0の値渡し探針は x86 で NP21/W、PPC で QEMU mac99 を使う。PC-98 は静的/shlib、PowerMac は静的で C→Rust・Rust→C を個別記録する。包装・版は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1〜2。
PPC 受入は IDE 有効の mac99 に APM の ext2 HDD を IDE 接続し、RAM root image を渡さず pm_root_boot の HDD 分岐で / を mount する。build/ppc-user.mk で描画ライブラリを静的リンクした探針を同じ root に収録する。

## 5　順序と受入 fixture・変異

### 順序 + host の fixture の試験（最初の実装段）

最初の段で作った fixture は 7 本（gfx2_endpoint_restore、gfx2_candidate_window、gfx2_packed_lease、gfx2_tmds_budget、gfx2_packed_prefix、gfx2_candidate_generation、gfx2_packed_recovery）。どれも試験側の模擬で、旧停止・新始動・旧側復元の tx、Trident の仮配置、入口の期限の引き回し、候補表の一括採用、present の全面退避の順序を確かめる。2026-12-06 の棚卸しでこれらの仕組みを設計から外したので、製品の経路はこの順序を持たない。K1c・K1b の実装者はこの 7 本を実装の手本にしない。検査は製品に結線していないので通り続ける。削るかどうかは末尾の「後で削る候補」。

### 製品接続後の受入

この表は K1b（K1b-核と各提供者の段）の受入。K1c の受入は詳細1 §5 の表で、K1c の間の packed は上の §4 のとおり今の動きのまま。行の頭の「K1c」は、共通の bind を通る事を指していた旧い印で、packed の bind は K1b-核が入れる。

|段・入力順|host／ゲストの合格条件|検出する変異|
|---|---|---|
|固定 packed の mode 設定（PM 決定 2026-12-05）|PEGC・Cirrus・Trident の scan_pool=0。現 head の表示 sid で選択し候補の確保・返却0回。|固定 packed に V の候補を要求。|
|K0 値渡し。GXRect={−3,5,11,17}、GXColor={0,0x81a203f4}、欄29 の window=7、dx=23、dy=−29を上記の各リンク境界へ渡す。|6通りで callee の全フィールド、後続の dx/dy、返り値 −19 が一致。|PPC 静的リンクの C→Rust だけ、次は Rust→C だけをポインタ渡しにし、各片方向の不一致を検出。|
|K1b-核と各提供者の段。各 head/mode を列挙→enter→旧 present で画面に C を出す→screen_surface(DRAW) の bind 失敗→成功→detach。|末尾 INVAL。enter だけでは binding なし・D の確保0。失敗 out の採用0、失敗は NOSPC で raw 有効・物理不変。成功 D が実 head/gen に帰属し、D は 0、dirty 空、front は C のまま（bind の転送0）。1 画素 PUT→present_draw でその画素だけ変わる。GF で flip を AGAIN で残したままの screen_surface(DRAW) は、poll で退役すれば成功、残れば BUSY で物理不変。|失敗 out の採用、enter で bind する、front を読んで D を初期化する、bind で front を消す、pending を見ずに bind する。|
|各 packed 提供者の D に2矩形 PUT→先の矩形 present→残りを GET/present。|先の交差だけが選択 front に現れ、未確定分を D で読める。GF は head と off=0/予約 V、Trident は SHADOW/DIRECT、各対応 cpp で guard/padding も一致。|head 0 固定、cpp=1 固定、古い pitch、dirty 全消去。|
|疎な MONO・同色鍵 COPY→飛ばされた穴の raw DIRECT 色を変更→矩形指定→次の矩形。|離れた実区間だけ確定。穴の raw 色と矩形外の旧 front を保存し、外側の dirty を次回確定。全透過は転送0。|外接矩形化、raw 色を D で上書き。|
|PEGC 同期窓の選択失敗→再 bind、Cirrus BLT の事前不適合→CPU。|窓無しで clean しない。CPU は交差のみ。|void return を成功扱い。|
|Trident INDEX8/565/XRGB の SHADOW と DIRECT で D に描く→present→D を持ったまま寸法の違う mode へ切替。|旧 hook は INDEX8 の raw CLIENT 限定。D 宛は SW で GE の発行0、front は present 前のまま。切替は成功（VRAM に D の block が無い）。video の停止を失敗させると BUSY・旧表示のまま、reset の後を失敗させると IO・LOST。|D を V に置く、D 宛に GE を発行する、reset の後の失敗を旧表示のままとして返す。|
|of_fb の幅4の語内で x=1,w=1 を確定、未確定の両隣・異 pitch の padding を置く。origin を回して保護行、OSRI の x=639/640 境界をまたぎ、色変更→OSRI 解除。|saved は対象番号だけ更新。保護画素・padding に書込み0。解除後の物理値は最新 saved の最近索引。shadow の隣番号は漏れない。|丸めた幅を saved に複写、origin 前に保護判定、再表示元を shadow に変更。|
|窓 BIND 後、COPY 非対応の D で COMMIT と SCROLL。|異 pitch の帯転送を [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2 で照合。|帯幅を pitch に置換。|
|GF RAM/DIRECT・of_fb の enter→DRAW の取得→mode_set。|切替前の失敗は旧 sid/grant/画素を維持。成功時に新 D は 0、dirty 空、旧画面 alias=STALE、front は mode の設定の後のまま（bind の転送0）。of_fb も新候補が scanout_sid になり、SDK は旧候補だけを free する（scan 中の新候補の free は CLOSING・0）。新 DRAW の確保を NOSPC にすると、提供者の mode_set の呼出し0・旧 mode・旧 DRAW が有効で、SDK は新候補を free する。提供者の mode_set を BUSY にすると、確保した新 DRAW の解放1回・旧のまま。負 rc の後の screen_surface(DRAW) の呼出し0。提供者の mode_set を IO にすると adapter は LOST・IO・候補の free 0（SDK は世代を先に見て head_info を読まない）。GF で旧 encoder の停止の後の PLL の選択を BUSY、復帰も失敗にすると IO・LOST。復帰が成功する対照は BUSY・旧表示・LOST にならない。GF の binding を持つ head の flip は、scan の V の sid なら BUSY、DRAW の sid なら INVAL。固定の Trident で寸法の違う mode を現表示 sid で指定して成功。|初期化前に公開、確保の前に提供者の mode_set を呼ぶ、提供者の拒否の後に新 DRAW を残す、寸法の比較を固定 scan にも掛ける、提供者の IO の後に LOST にしない、復帰できなかった BUSY をそのまま返す、世代を見る前に head_info で候補を返す。|
|binding を持つ親。GF で head 0 を既定でない mode、head 1 も有効（DRAW なし、通常 V）にし、色を変え、D に画面を描いて全部確定する→子 enter（子が mode と色を変える）→leave。固定 scan の Trident でも同じ往復。|head ごとの mode・scan・D の像と、adapter の色 256 件が戻り、画面は譲る前と同じ、dirty 空。head 1 は保存した V が scan に戻る。固定 scan は復帰の時の今の alias で戻る。grant は全 head の後。色の適用を失敗させると IO・console の枝（binding はまだ無い）で、session の色の影は適用の前のまま。head 0 の bind を失敗させると（確保の NOSPC）、作った binding が無いので解放0回・IO・console の枝。bind の後の全面の確定を、装置の故障でない負 rc で失敗させると、その binding の解放1回・IO・console の枝。head 0 が TrueColor・head 1 が INDEX8（DRAW なし）の親でも、head 1 の色が戻る。of_fb は保護行の下の番号も戻る。|head 0 だけ戻す、既定の mode で戻す、色を 16 件だけ戻す、色を全 head の mode を戻す前に適用する、提供者に当てる前に影を親の表にする、head ごとに色を適用する、保存した alias の sid を引き直す、bind より先に grant を開く、失敗で binding を残す。|
|binding を持ったまま CUI の leave、部品の解除（GF）、同じ owner の 2 回目の enter。DRAW の lock（READONLY・RW・DISCARD）。|native_release は各1回で、部品の解除では解除が戻る前。2 回目の enter の後は旧 DRAW の sid が STALE。DRAW の lock は全部 NOSYS で、面の状態は変わらない。GF で v1 の停止だけを失敗させ（既存の geforce_backend_stop_bind の差替え）、98 への route は戻れた CUI の公開の leave は、戻りが IO、元の GF の adapter が LOST_HELD、active は PC-98、D の sid は STALE、dirty の返却1回、native_release 0回。GF で停止を失敗させた部品の解除は、D の sid が STALE・dirty の返却1回・native_release 0回・unregister は IO・detach は拒否で text が残る。|gfx_shutdown で解放を呼ばない、部品の解除の後に native_release を呼ぶ、停止の前に ctx を返す、解放の IO を CUI の leave に渡さない、停止を確かめずに解除で ctx を返す、停止の失敗の枝で dirty を返さない、v1 の shutdown の直後の state で返却を決める、切替の後の gfx2_active() の state で返却を決める。|
|D への HW の発行を故障させて adapter を LOST にする→present_draw、D を含む submit、screen_surface(DRAW)、D の lock、D の desc、raw の gfx2_present（SHADOW）・gfx2_flip。|present_draw と raw の表示の口は IO（既存の context の確かめが先、詳細1 §2.3 の手順 1）、ほかの D を使う口（submit・screen_surface(DRAW)・lock・desc）は STALE、front への転送0。mode_set の成功の後は新しい D（0）で再開する（GF）。of_fb は LOST の後の mode_set が提供者に届かず（今のコードは入口の BUSY）、leave→enter の後の screen_surface(DRAW) が新しい D（0）を返す（K1b の of_fb の段の受入。戻りの値は K1b-核が決める）。|binding の世代の照合を外す、LOST の間に raw の present を通す。|
|GF の INDEX8 の 2 head で色を更新し、2 つ目の head の LUT の書込みを失敗させる。|IO、adapter は LOST、色の影・lease は旧のまま、通知0。1 つ目の head の DAC は戻さない。|1 つ目の成功で通知する、失敗の後に色の影を更新する。|
|G→V→帯と帯→V→G。両面で offset・pitch を変える。|行端・guard を含む byte 一致、範囲外は発行0。|双方に dst pitch を使う。|
|GF 無接続/有効 EDID、Trident DDC1、各固定 mode の gamma/DPMS/vblank/flip を照会・要求。|§2.2 の検出・SW 提示・未対応が一致。of_fb の全面 copy は完了後成功、vblank 指定は NOSYS。|固定 head に EDID 合成、SW copy を物理 flip と報告。|
|各 DAC に 0,1,127,128,254,255→GET。離れた旧 lease と新 lease。|§2.6 の論理値・実効色、of_fb 同距離時の最小索引、TrueColor N=0。|8bit を RGB444 経由、早期通知。|
|統合ゲスト。両機種とも同じ enter→PUT/GET→部分 present→palette_get→leave。|同じ入力に同じ論理番号・status と CUI 復帰。装置の物理差は §2.2/2.6 と一致。PC-98 の各利用可能提供者と PowerMac の of_fb で確認。未搭載の実機は対象構成を記して持越し。|GET を front 読みに変更、PPC のみ呼び手で色を変換。|
|各固定 mode に別 sid、GF RAM の別 head。GF 通常 V で flip、次に DRAW sid を mode/flip へ。of_fb 通常 S もコピー後に lookup。SHADOW で公開 DISPLAY=RAM CLIENT、内部 scan=別 V を detach|要求不適合は拒否。of_fb は要求 S から saved を更新。通常 sid と世代は同じ。GF の scan の参照は退役まで、of_fb の S の参照は次の mode_set・flip・切離しまで（scan 中の free は CLOSING・0、続けて別の S で flip 成功、head_info はその S。free 済みの前の S の backing の解放まで見る時は、参照の退役の後に gfx2_fence_query を 1 回通してから数える）。DRAW は INVAL・発行0。V hold/pin だけ1回退役、CLIENT の物理参照操作0|要求 sid を無条件公開。DRAW に SCANOUT を付与、通常 sid を alias と一緒に失効。|
|同じ app の借用 GX の mode/flip、異なる owner|借用 GX の切替は SDK が拒否、別 owner は BUSY（旧 void は書込み0）。物理・dirty・世代不変|app ID だけで許可、旧口で grant 省略|
|各 provider で旧描画→DRAW PUT→raw present→DRAW GET/present、各 role で lock|旧書込みは D に漏れず DRAW の未確定画素も raw 経路に漏れない。RW DRAW=NOSYS、raw は従来値。SW/rows/native の実区間のみ clean|CLIENT 共用、汎用 alias unlock、SW touched を採用|
|異 pitch の D→S と、行ごとに異なる D を右下へ重複 COPY（透過穴あり）|退避元から計算した全画素と guard が一致。前者の D 通知0、後者は宛先実区間だけ|常に dst.ctx で読む、上から走査、穴を通知|
|of_fb の同色に写る別番号、OSRI 下の番号を 初回 enter→隠れた番号を present→flip せず解除|GET と saved は各番号を区別、origin/OSRI・物理保護域と解除後の番号一致|external_scanout=0 で shadow を再コピー、物理 CLUT 索引から D 再構成|
|INDEX8↔TrueColor、重なる A/B と離れた B を切替・返却|他 head の INDEX 色・lease 保持。成功返却は全色 A 前と一致、N と通知数一致。head 0 を TrueColor にして head 1 の色を変えてから head 0 を INDEX8 に戻すと、2 つの head は同じ今の表で、N は 256 のまま。|A 適用色を元色に採用、INDEX8 に戻る head に古い表を当てる。|
|固定 connector block 0/1、GF 有効 block 読出し故障、DPMS OFF と ON で flip/wait。GF で2 block 検出→同一 DDC 故障を反復→detach/reprobe で再接続し1 block 検出|順に NOSYS/INVAL/IO、OFF は発行前 NOSYS、ON は base/vblank 条件で成功。失敗時出力 sentinel 不変。旧 block 1 は毎回 IO、再検出後は INVAL|block 数で一律 INVAL、enabled だけで flip。digital 初期 OFF で範囲を捨てる、再接続後も旧範囲を流用|
|CUI から Trident 明示非既定→異寸法の DIRECT mode|新 pitch/幅/最終行一致|旧幾何で読む|
|Cirrus 1 MiB で dirty を残し同じ mode、続いて所有移行の再結線。S 予約失敗／成功|同一設定は発行0・sid/dirty 不変。失敗は旧 V/表示保持、成功は S から異 pitch の VIS へ正確に確定|4枚目の V 必須、先に旧 V を解放|
|実 provider の初期 DAC/cache/firmware CLUT に先頭・中間・末尾の異なる値を与え初回 enter→全256色 GET|各 entry が装置初期値の §2.6 の展開値。GF は 2 つの head が同じ表|16色以降を黒|

## 6　既存検査と固定

既存の gfx2_format_id、同期転送の行端・flush、GF の range/readback・hold、二重登録の検査を維持する。r4 で既存ソースへの直接一致を確認した検査は次表のとおり。実装時には装置の転送本体を新 fixture の sources に含める。

|変更群|直接一致した検査 ID|
|---|---|
|共通 HAL|gfx2_final_i1、gfx2_final_i3、gfx2_enum_bounds、gfx2_present_retry、gfx2_scan_release、gfx2_register_twice、gfx2_quiesce、gfx2_modeset_failure、gfx2_alloc_rollback、gfx2_alias_owner、gfx2_alias_update、gfx2_surface_state、gfx2_detach_failure、gfx2_fence_wrap、gfx2_fence_failure、gfx2_fence_order、gfx2_owner_release、gfx2_batch_snapshot、gfx2_submit_scan、gfx2_pattern、gfx2_unsupported、gfx2_shim、gfx2_module_abi、gfx2_module_text、gfx2_quarantine_owner、gfx2_sync_publish、gfx2_rebind、gfx2_cpu_end、gfx2_lost、gfx2_how、gfx2_free_order、gfx2_gart_visible、gfx2_backing_submit|
|PEGC|pc98_present_measure|
|Cirrus|直接一致なし。装置 fixture を新設。|
|Trident|trident_sync、kdebug_display|
|GF|gfx2_gf_flip、gfx2_register_twice、gfx2_gf_ring、gfx2_gf_home、gfx2_gf_palette、gfx2_gf_start、gfx2_gf_stop、gfx2_lost、gfx2_gf_channel、gfx2_gf_range、gfx2_gf_scan、gfx2_gf_readback、kdebug_display|
|of_fb・PowerMac|gfx_provider_boundary|

実装時は最終差分のヘッダ・build 入力・fixture 本体も登録簿と突き合わせる。変更・追加した検査は --mutate、層は src_owner/build_sources/include_layers/link_layers、共通は ppc_common_compile。対象機種 make all と kernel/FD/module の上限検査は最後の変更後の完走を採用する。本票では設計だけを作成し、ゲスト・実機およびこれらの検査は実行していない。

## 既存の直し (台帳の候補)

- HAL/enum.c の v1 shim の形式集計を [境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1 に合わせる。
- HAL/display.c の完了観測で NOSYS を成功着地として扱う枝を外す。
- G/gf_v2_ops.c が現世代の装置故障を NOSYS に変える枝を [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1 に合わせる。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r5 より)
- 2026-12-06 の棚卸しで、fixture の行の追加 2 件（新始動の途中 IO、候補拒否時の動画照会の閉鎖順）は対象の仕組みごと設計から外した。

**ユーザーの選択の反映 (2026-12-05)**　PowerMac は描画ライブラリを静的リンクし、段0の値渡しを静的境界で確かめる。

## シングルタスクの棚卸し (2026-12-06)
ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。本文は書き換え済み。

| 節 | 削った物 | 代わりに足りる物 |
|---|---|---|
| §2.1 | native_ops の版・size・6欄の所在・module の常駐範囲の検査、packed_candidate と候補の一括採用 | 部品の読み込み時の module ABI の世代の照合。表は既存の GfxBackend の末尾の欄で渡し、型のヘッダを部品の contracts に足す |
| §2.1・§2.5 | packed_display_ops の 11 欄、k0_packed_switch、切替の tx、landing の 4 状態、started/restored の記録 | K0b の session と既存の gfx2_mode_set・gfx2_flip。成功の後の bind の 1 手 |
| §2.5 | 入口の絶対期限 3 段（発行・作業・終了）の引き回し、rows_until・lut_until、GF の stage の期限の付け替え | 既存の定数の期限（GFX2_MODESET_DL、GF の stage の待ち） |
| §2.5 | Trident の仮配置（reserve/publish/discard の ticket）と旧配置への巻戻し | 既存の configure の配置 |
| §2.4 | 通知の仮保存の bitset、範囲不明の IO の後の DRAW の隔離と新 DRAW の再 bind | adapter の LOST（既存の gfx2_adapter_lost） |
| §2.4 | present の区間の退避（front_undo）・復元・全面の予約・emergency CUI | CPU の行転送は失敗しない。装置の IO は LOST |
| §2.4 | session_access の仮所有中の BUSY、全入口の列挙の照合 | 各口の入口の owner/grant の照合 1 回。切替は 1 回の呼出しの中で終わる |
| §2.6 | 色の途中失敗の巻戻し、GF の gf_color_undo、palette_snapshot/apply の表 | DAC・LUT の失敗は IO で LOST。既存の色の影と提供者の既存の palette の口。完了点は全 head と層の再表示の後の 1 つ |
| §5 | 最初の段の fixture 7 本の行、期限・着地不明・復元・版/size の受入の行 | 利用者に見える画素・返り値の行だけ |

### 埋めた欠け

- §2.1・§2.4・§2.6（2026-12-06、K1c の洗い出し 35 件。詳細1 の同じ日の項目と同じ基準）: head の今の mode の欄の書き手は K1c-bind。停止で 0 に戻すのは帳簿で、head_info の connector_mask は提供者の値のまま。LOST の間の screen_surface(DRAW) は STALE が先。「front と DRAW は同じ」は全面を書いた親。dirty の 1 矩形は要求と画面の交差が全部 dirty の時だけで、列挙は上から下・左から右。窓 COPY の寸法 0 以下は INVAL。旧色入口は下位 4 bit を取って ×17。色の影はシステムに 1 配列のまま。
- §2.1・§2.4・§4（2026-12-06 の総点検、詳細1 と同じ基準）: 標準4面の LOST の回復は of_fb と同じ leave→enter（shim の mode_set は NOSYS）、K1c の間の packed に見える違いに 361・362 の実体と submit の BUSY を足した、start_display に届く再 enter は CUI の owner とシェルだけ。
- §2.1・§4（sol の照合の P1 の直し 2026-12-06）: CUI の leave の解放の IO は、失効の前に binding があった時だけ（raw の owner の leave の戻りを変えない）。§4 の (2) に、context の LOST の IO が raw の flip にも及ぶ例外を書いた。K1b-核の「決めること」に⑥（raw の停止の失敗を leave の IO にするか）を足した。
- §2.1・§2.4・§2.5・§2.6・§4・§5（K1c の範囲を絞った 2026-12-06、8 回目の停止）: packed の bind・mode の切替・raw の失効・head ごとの復帰・部品の解除を K1c から外し、K1b の最初の段（K1b-核）に置いた。K1c の間の packed は今の動きのまま（§4）。packed の 5 件は K1b-核が設計の往復で決める物として名前を残した。of_fb の LOST の間の公開 mode_set は、今のコードでは mode_find の INVAL ではなく入口の BUSY が先（事実の直し）。context の LOST の IO は owner と grant の BUSY より前。§5 の表は K1b の受入。
- §2.1・§2.5・§2.6・§4・§5（sol の照合の直し 2026-12-06）: of_fb の前の S の backing は、参照が落ちた後の既存の closing sweep が回収する（その場では残る）。screen_surface(DRAW) の順（非 OK の STALE が native 表の NOSYS より先）。色の「v2 の入口」を「v2 の更新口」に（照会の 356 は別）。
- §2.1・§2.2・§2.4・§2.5・§2.6・§4・§5（K1c の停止 2026-12-06（7 回目）の 11 件の直し）: of_fb の S の scan の帳簿は既存のまま（コピーの後に参照を外す設計をやめた。文字画面の S も同じ帳簿）。of_fb の LOST の回復は leave→enter。固定 packed の raw flip の NOSYS は提供者の値で、公開口は scan の面が無い間は既存の INVAL。apply_palette が NULL の間の旧口は今のコードのまま、raw 親の復帰の色も既存の口。native 表の無い head の screen_surface(DRAW) は NOSYS。K1c の間の of_fb の範囲を §4 に書いた。
- §2.5・§5（K1c の停止 2026-12-06（4 回目）の直し）: 受入と本文の突き合わせ。binding を持つ head の flip は BUSY、DRAW の sid の flip は INVAL の 2 つが同じ head で重なるので、順を決めた（既存の sid の確かめが先で INVAL、その後に BUSY。既存の戻りは変えない）。親の復帰の bind の失敗は解放0回、bind の後の確定の失敗は解放1回に分けた。
- §2.1・§2.4・§2.5・§2.6・§4・§5（sol の照合 r1 の直し 2026-12-06）: 親の復帰の順（全 head の mode → 色を 1 回 → DRAW の書戻しと確定 → grant）、GF の共通の色の 3 点の担当段、packed の N と 4面の 16 色、6 欄の確かめを置く所、同じ mode の早い 0 は OK の間だけ、列挙しない ID は INVAL、PUT の OR は実際に書いた区間、解放の規則（再 bind・再 enter・98 の登録失敗・2 回目の unregister）。
- §2.1・§2.2・§2.4・§2.5・§2.6・§4・§5（K1c の総点検 2026-12-06）: DRAW の lock は全部 NOSYS（READONLY の snapshot と失効の map の解除を外した）、解放を呼ぶ所に 2 回目の enter、unregister の戻りを見るのは GF の detach だけ、head の今の mode の欄の入れ直しと enabled の判定、同じ mode の mode_set は HAL が 0、native_mode を呼ぶのは fmt=0 だけ、6 欄の NULL の確かめは登録の時、HOSTDATA・READBACK は rows 直結、present の列挙の単位と負 rc の規則、窓 COPY は範囲外 INVAL・変換なし、kernel が持つ色は実効の表・N・貸せる範囲だけ、K1c の間の量子化は 4面だけ。
- §2.1・§2.6・§5（K1c の停止 2026-12-06（3 回目）の直し）: 親の復帰で色を対象の head だけに戻す口が無かった → 色の表は adapter に 1 つと決めた。公開の口と提供者の palette の口は head を取らないまま。head が INDEX8 に戻る時の表と N の決まりを adapter 単位に書き直した。
- §2.1: 部品が native 表を渡す形が、検証を求める S-R-5 と宣言とで食い違っていた（K1c の停止 3 件目）。全提供者が持つ既存の GfxBackend の末尾に 3 欄を足す形に決め、世代の入力（contracts と *_DEF_SOURCES）に型のヘッダを足す段を書いた。Cirrus・Trident は shim の登録のまま。
- §2.1: 表示の切替の持ち主が、実装済みの K0b（session の 6 欄）と設計（packed_display_ops）とで二重だった。K0b と既存の口を正とし、K1c は成功の後の bind だけを足すと決めた。
- §2.1: mode_set の後に DRAW の取り直しが失敗した時の形（L0 で実装者が埋めた所）。bind の確保を物理の設定の前に行うと決め、表示だけ新 mode で DRAW が無い結果を無くした。mode_set の負 rc は切替の前の拒否か LOST のどちらか。
- §2.1・§2.5: bind する時点（3 つ）、bind の順、D の初期値（0 で始まり front を読まない）、binding を持つ親の head ごとの退避と復帰、mode_set の結果ごとの候補の扱いの表、固定 scan の mode の寸法の比較の分岐、binding を持つ head の flip（BUSY）を書いた。
- §2.1・§5（sol のレビュー r5 の直し、fable reviewer の方向 2026-12-06）: CUI の leave の返却は、既存の v2 の停止の判定が元の adapter（a0）に済んだ後の 1 点で、a0 の state で決める。受入と変異 2 つを足した。
- §2.1（sol のレビュー r4 の直し）: 返却は停止を確かめた後だけ。部品の解除も止まっていなければ ctx と backing を残して detach を拒否する。dirty は失効で必ず返す。
- §2.1・§2.5（sol のレビュー r3 の直し）: 解放の 2 手（失効と返却）の順と LOST_HELD の扱い。GF の復帰できなかった切替は IO。SDK は世代（gfx2_adapter_gen）を見てから head_info で候補を返す。
- §2.4: LOST の後に旧 binding を使わせない所。binding を引く 1 つの関数の世代の照合に決めた。raw の表示の口は context の 1 行で IO。
- §2.1・§2.5（sol のレビュー r2 の直し）: bind は front に触らない（ユーザー決定）。binding の解放を呼ぶ 4 か所。復帰は保存 sid を引かず、固定 scan は今の alias、通常の V は保存した参照。提供者の mode_set の負 rc の 2 分け（拒否と LOST）。of_fb の候補は入力の写しだけ。Trident の DRAW は常に S（私有 V が mode の切替を BUSY にするため）。bind の前に flip の pending を 1 回 poll。
- §2.6: 色の初期値と更新の口の持ち主。既存の色の影と GfxBackendV2 の palette（組込は apply_palette）に決めた。

### 後で削る候補（実装済みの試験）
- tests/registry.toml の gfx2_endpoint_restore、gfx2_candidate_window、gfx2_packed_lease、gfx2_tmds_budget、gfx2_packed_prefix、gfx2_candidate_generation、gfx2_packed_recovery のうち、切替の tx・候補表の一括採用・期限の引き回し・全面退避という順序に固有の期待だけ。旧表示・色・参照（sid の失効、scan の参照、画素）の観測は残す。
