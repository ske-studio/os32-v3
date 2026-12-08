# 詳細8 確定稿（全体レビュー反映）　WM・描画ライブラリの移行と旧 KAPI の引退

> 出所: gfx-lib2 の d8/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-06)** — 2026-12-05 の版が確定 (fixture 先行) (境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。承認と確定は 2026-12-05 の版に対する物。この版は sol のレビュー r1〜r4（要修正）の直しと 2026-12-06 のユーザー決定 3 件を反映した所で、確定は再レビューの後。
基点 main 3e9748338。

## r5→r6 の変更

- 退出・表示の予約、呼出文脈、mode ID、GX の待ち、窓 COPY、製品包装の契約を [境目の表 v4](GFX_LIB2_SHARED.md) の行に集約した。
- 同一 POLL の面交換を最初の host fixture と変異にした。C/Rust の窓別失敗通知と手動 POLL の移行先を定めた。
- K0a の両機種の試験媒体と原本の比較条件を定め、Trident shim の欠けを台帳候補にした。

[段0](GFX_LIB2_DESIGN.md) A/B/C を採用する。完了条件は両像の同一利用者手順、全23スロットの移行元ゼロ、旧世代のロード拒否、§5 の正常系・失敗系・変異の完走。R1 は詳細1〜7と全呼び手の受入後に行う。本稿に記す試験は実装段の合格条件である。

## 1　実物の確認

|境目|基点の根拠と実装で変える点|
|---|---|
|所有・貸出|sys/kern/exec/appslot.c（appslot_trim_epoch・appslot_gfx_claim_check・appslot_gfx_claim・appslot_gfx_resource_snapshot・appslot_gfx_owner_exit_if） の claim 判定・owner 更新・資源世代。判定引数は GUI 状態、caller、CPL、宣言。親の譲渡と子の exec 世代は引数にない。sys/kern/exec/exec_entry_commit.inc（exec_enter_prepared） は準備済み子と launcher と両世代を扱う。|
|WM 往復|userland/gshell/src/fullscreen.rs（palette・arm・observe） は48Bの色と arm を resident に保持。userland/gshell/src/lib.rs（main・run_program・restore_screen・after_exec・switch_cui） の初期化・起動・復帰経路を区別する。旧復帰には再 init がある。分類は userland/gshell/src/os32x.rs（classify・classify_path） の CUI 優先を保つ。|
|終了|sys/kern/exec/exec_finish.inc（exec_teardown_app・exec_notify_owned・exec_finish） の AS 解放・通知・正常/異常の枝、sys/kern/exec/exec_schedule.inc（exec_kill_one） の park 済み STOP。sys/kern/gui.c（gui_call・gui_owner_exit） は USER 呼出・内部終了・trim の分岐。|
|resident|sys/kern/exec/shell_service.c（shell_plain_context・shell_read_context・shell_service_publish・shell_service_retire・shell_service_wm_mark） と userland/gshell/src/ffi.rs（ShellService・__os32_aux・shell_service_state） の世代付き service。sys/hal/gfx/v2/backend_reg.c（gfx2_caller_get） の caller 解決を USER/WM の入口に分ける。|
|実面と発行|sys/hal/gfx/v2/surface.c（gfx2_surf_new・gfx2_surf_alias・gfx2_surf_alias_update・gfx2_surf_destroy・gfx2_surface_create・gfx2_surface_free・gfx2_surface_desc・gfx2_screen_surface） が実面/alias の寿命を扱う。sys/hal/gfx/v2/submit.c（surface・check_one・run_one・gfx2_submit） が owner lookup・検査・発行。別 owner の窓コピーのために通常 lookup を緩めると本人制限が消える。|
|描画 SDK|sdk/include/os32/os32_gfx2.h（GFX2_Op・GFX2_SurfaceDesc・GFX2_ModeInfo・gfx2_adapter_count・gfx2_present） に Op、SurfaceDesc、ModeInfo、raw 群。userland/lib/gfx/v2/color.c（gfx2_color_pack） の色 packing を共用。段0 A の GX/GXSurface/GXRect/GXColor・draw 群・354〜363、B の WM 表は新設。以下の draw 名は A の gfx2_draw_ 接頭辞を省く。|
|窓|sdk/include/os32/os32_gui_shared.h（GUI_PROTO_VERSION・GUI_OP_NONE・GUI_OP_TRIM_DONE・GuiRgb・GuiSlotHeader・GuiWinSpec・GuiReqLease・GUI_OP_SCROLL） と sdk/rust/os32api/src/gui/proto.rs（GUI_OP_NONE・GUI_OP_OWNER_EXIT）。userland/gshell/src/handler.rs（gshell_gui_handler・TABLE・op_init・emit_configures・op_wait・wake_ready・op_commit・op_lease_palette）、同 userland/gshell/src/multiapp.rs（derived_ready・ready） が版・待ち・issued を扱う。現 INIT は arg=0 を許す。現 COMMIT の arg=0 は本人全窓。|
|色・描画先|userland/gshell/src/lease.rs（request・range_ok・reconcile・reapply・apply・release_window） は絶対 index を16要素に制限し連続区間ごとに更新する。userland/rust/libos32gui/src/gstate.rs（refresh_screen_info）、userland/rust/libos32gui/src/client.rs（commit・lease_palette）、userland/rust/libos32gui/src/shlib.rs（os32gui_shlib_init・os32gui_commit・os32gui_lease_palette） が旧画面情報・COMMIT・lease を公開する。|
|実表示|sys/hal/gfx/gfx_core_init.inc（gfx_init_mode）、sys/hal/gfx/gfx_core_shutdown.inc（gfx_shutdown） は旧モード経路。sys/hal/gfx/gfx_present.c（gfx_present_raster） は機種の raster 経路に渡す。sys/dev/video/of_fb/backend_of_fb.c（saved・of_fb_bind・transfer・of_fb_copy・of_fb_present） は保存画像と物理 FB を扱う。詳細1・2の提供者が scan/色/rows の物理実装を所有する。詳細8で操作する HW レジスタは0個。[HW3] の根拠は詳細1「[HW3] の適用範囲」（詳細1 §1）、詳細2「ハードの出所」（詳細2 §1）を各票の確定稿の同節へ引き継ぐ。|
|両 CPU|build/libs.mk（GFX_SRC・$(LIBDIR)/libos32gfx.a・ALL_LIB_ARCHIVES）、build/programs.mk（$(RESIDENT_OUT)/gshell.elf・programs・userland/libos32gui.elf・userland/libos32gui.shlib） は x86 の静的・resident・shlib。build/ppc-user.mk（PPC_USER_APPS・PPC_GUI_LIB・$(PPC_USER_OUT)/gshell.elf・$(PPC_USER_OUT)/gshell.bin） は PPC のアプリ一覧、resident の最終リンクと GFX 包装。x86/PPC とも共通 GX/GUI をリンクし、装置差は詳細1・2の提供者で吸収する。別 CPU 用の WM を作る理由はない。|

## 2　境目と順序

### 2.1　K0 の最初の ABI 試験

SDK C は GNU89、Rust は repr(C)/extern "C"、両 CPU は ILP32・native endian。354〜363 は容量384、機能版98。引数・コピー長・rc ごとの out・実 target は A を生成元へ転記する。363 は4aまで NOSYS・out 不変。361/362 の予約 stub は初段のみ NOSYS、K1c で同じ型の実装を結ぶ。359/360 の thunk は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5、番号・長さは S-L-0〜S-L-8、S-L-32〜S-L-42、登録と実面照会は S-R-1〜S-R-4 を試験の基準にする。

```c
/* 新設。W=unsigned long、I=int。関数表の全32欄と順序は段0 B。 */
typedef struct WmGfx WmGfx;
I (*gfx_table_get)(W version,W required,const WmGfx **out); /* ShellService の末尾 */
I gx_enter_wm(const WmGfx *table,W mode,GX **out);          /* resident 専用 */
I (*copy_window)(W window,GXRect src,I dx,I dy);           /* 欄29 */
```

外側の ShellService は sys/kern/exec/shell_service.h（SHELL_SERVICE_MAGIC・SHELL_SERVICE_SIZE） の版2/32Bから版3/36Bとし、C/Rust とも共通先頭の magic@0 と version@4 を読み、3 なら固定36Bの契約で offset 32 の取得口を読む。異版は VERSION。内側の WM 表は独立した版である。WM 表の版と大きさは取得口 gfx_table_get(version, required) が 1 回だけ照合する。resident は自分が使う最後の欄までの長さを required に渡す。取得した後に欄ごとの size を確かめない。WM の呼び手の確かめは、この取得口を通れた事で足りる。thunk ごとに shell の text・service の世代・handler/pump の文脈を確かめない（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1）。WM 表の追加欄は S-P-3 に従う。

fixture は C/Rust 間の PC-98 静的/shlib・PowerMac 静的 の各実行境界で A の全型と B の全32 offset を照合する。呼ぶ側と受ける側を別 TU/crate にし、負 x、正 y、異なる w/h、kind/value、矩形直後の dx/dy と負 rc をビット照合。C→Rust と Rust→C の copy_window、fill を通す。PC-98 の shlib は実 stub→export 表→本体を通す。offset 合格だけでは先へ進めない。K0a の tests/support/fixtures/gfx2_draw_abi/ に各言語の受信本体（引数を記録し負 rc を返す）と呼出側を置き、両機種の静的像と PC-98 の探針 shlib・依存付き子 OS32X を生成する。製品の SDK 宣言、WM 欄29、表の呼出規約、stub の検証と間接分岐を共用し、探針専用 export は試験像だけに収録する。

新設 mkshlib --gui-probe <表定義> は --entries（音源）と排他。GUI base のまま探針の版・順序付き symbol/署名から export/stub を生成し、包装は同じ names/version/nfunc を製品と共通の ELF 番地・text 範囲・件数検算へ渡す（tools/mkshlib.py（main・fix））。探針の初期化と包装値は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1、製品包装との接続は S-P-2。値渡しの後続欄は負 rc を返す。依存子は対象 CPU の通常の子 flags で GUI 単独依存を刻む（sys/kern/exec/os32x_hdr.c（os32x_layout_check））。製品 WM 表の未実装欄は各欄と同型の NOSYS thunk（out 不変）を指し、試験表だけ受信本体を使う。

PC-98 は既存 loader を使い、登録・子への map・stub の検証・終了時解除を確かめる。値渡しが成立しない境界は段0レビューへ戻す。
PC-98 は試験 ext2 root の /sys/lib/libos32gui.shlib の有無だけを変え、同じ依存子の起動と入口前の拒否を照合する。
PC-98 は試験 NHD、PowerMac は mac99 の APM/IDE HDD の ext2 に /bin の探針を収録する。PowerMac は静的リンクした探針で値渡しの両方向を照合する。

### 2.2　表示の取得・切替・復帰

親 GX の flush は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1〜S-Q-2 に従う。全画面起動は親で、WM の描画の全部の確定→flush→開いた CPU access を unlock→arm→起動の順。「全部の確定」は、溜まっている damage を全部合成して DRAW に描き、DRAW の全面を present_draw で確定する事で、終わった時 dirty は空（ユーザー決定 2026-12-06「譲る前に全部確定」）。持ち主は WM の全画面の予約（userland/gshell/src/fullscreen.rs の reserve）で、M2 が足す。present_draw が確定するのは dirty の画素だけなので、譲る時に DRAW が WM の全面を持っている事を次の順で作る。WM は空の DRAW を得た時（起動の時の最初の取得と、WM 自身の mode_set の成功の後）の最初の描画で、まず画面の全面を下地で塗り（窓の外形も抜かない）、続けて既存の全面の合成（userland/gshell/src/wm.rs の composite_full）を通して全面を present_draw で確定する。これで DRAW の全画素が 1 回は書かれ、front と一致する。以後 DRAW の画素は WM の描画と窓の COPY で上書きされるだけなので、「全部の確定」の後は front と DRAW が全画素で一致し、復帰で出す DRAW の像は譲る直前の画面と同じになる。親の復帰（内部80の実復元 bit）では全面を塗らない。kernel が戻した DRAW の像をそのまま引き継ぎ、a/ag が変わっていても同じ。再 BIND を待つ窓の client の画素は戻された像のまま残る（既存の composite_full は窓の client の画素を描かない）。一つでも失敗なら起動0件で、確定に失敗した時も子を起動しない。arm してから子の終了の通知を受けるまで、WM は自分から描画しない。kernel の側に親の受付を閉じる状態は持たない。親の色・表示の退避は、子が画面を取得する時に kernel が行う。子の未送信 queue は親から読まない。

既存 claim と exec commit に同じ親/子宣言・CPL・世代を与え、親の flush/unlock/arm 成否だけを変える fixture を先に置く。sys/kern/exec/appslot.c（appslot_gfx_claim_check・appslot_gfx_claim） と sys/kern/exec/exec_entry_commit.inc（exec_enter_prepared） の入力は両起動で一致するため、[境目の表 v4](GFX_LIB2_SHARED.md) の S-P-3 にある handoff_arm を用いる。親 WM が grant 照合→enable=1 で一件予約（成功0、重複/別 owner は BUSY）。直後の正規全画面起動の commit 成功点だけで親世代と子 ID/exec_gen に結ぶ。準備失敗・commit 未達・起動取消は親の launch 後始末が enable=0（本人の空予約も0）して元の起動 rc を返す。commit 後の未取得終了は exec の解放前 hook がその子の予約だけを取消し0、親に終了種別を通知し、親 WM は resident の arm を解除する。別 launch へ持ち越さない。新 enter と旧 init は同じ一件を消費し、二重・別人は BUSY。旧 init の宣言違反は既存 abort 通知を保つ。

表示の予約・親退避は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-4、全出口と面・動画の回収は S-O-1〜S-O-3 を参照する。明示 close は flush/unlock、正常終了・STOP・fault は未送信を破棄する。復元待ちの親には gfx_resume_parent の結果を内部80で渡す。窓だけの子は親の scan/grant を維持する。復元不能なら IO を返し、grant を開かずに既存の console の枝（gui_display_failed）に入る。

取得前に子が park したら予約を保持し、WM は描画を止めたまま子の再開を待つ。再開した子は同じ予約で取得できる。取得しないまま終了した場合は、カーネルが予約を取り消し、WM は終了を受けて描画を再開する。この待ちに期限・取消・再開のための状態は足さない（ユーザー決定 2026-12-05「行儀が悪いアプリは問題無用で固まれば良い」）。旧 init で宣言済みの子に有効な予約が無い場合は、予約が無い旨を通知する。親の退避はカーネル所有のページ資源を使う。binding を持たない親（今の WM）は K0b の実装のとおり、CLIENT と（4面では）確定画素を別々に保存する。binding を持つ親（M2 の後の WM）は、譲る前に全部確定しているので、head ごとの mode・色と DRAW の像 1 枚を保存し、復帰の時にその像を出す（詳細1・詳細2 §2.1）。どちらも内部の物理復元と bind を済ませてから現装置世代の grant を公開する。退避像は CPU だけが読む物なので、復帰の成否によらず譲渡の終わりに 1 回返す。

親の復帰の持ち主と手順。退避と復元は sys/hal/gfx/gfx_core.c の capture_parent・restore_parent・drop_parent が持つ。session（sys/hal/gfx/v2/session.c の gfx2_session_start・gfx_resume_parent）がそれを 1 回ずつ呼ぶ。退避する物は、親の CLIENT（未確定の画素を含む）、確定画素（提供者に session_read_scan がある時）、16色、dirty の待ち行列、200行かどうか。PC-98 標準4面では加えて、表示の原点（行）、表示ページ、SAD を最後に設定した時のページ。復元は次の順で行う。(1) 親の mode で表示を始め直す。(2) 色を戻す。(3) 4面では親の原点と SAD のページで SAD/SL（display_scroll）を先に設定する（書き戻しの 2 回の flip の時点で親の PRAM になっている事。gfx2_session_switch の case 34 と変異 gfx2_session_late_scroll が固定。この順は K0b の持越し ORIGIN-FOLLOWUP の直しで、K1c の枝に載って main に入る。それまでの main の restore_parent は 2 回の flip の後に SAD/SL を設定する）。(4) 確定画素を旧原点の行対応で両ページへ書き戻し（gfx_present_restore、2 回の flip）、最後に 4面では表示ページを戻して DP/WP（display_flip_pages）を再設定する。(5) 親の CLIENT と dirty を戻す。(6) 現装置世代の grant を親へ公開する。SAD の base・SL の式と行の転送先は [詳細1](GFX_LIB2_D1_DESIGN.md) §2.3 が正。4面以外の提供者は (3) と (4) の DP/WP を持たない。これは binding を持たない親の順。binding を持つ親の順は詳細1・詳細2 §2.1 の (c) で、(3)(4) の代わりに、全 head の mode → 色を 1 回 → binding を持っていた head の bind・DRAW の像の書戻し・全面の dirty の印・全面の確定の順で行う（書戻しは提供者の rows を直に呼ぶので、印を付けないと確定の転送が 0 になる）（(2) の色はこの位置に移る）。4面の復帰の直後は DP=1/WP=0 で、(4) の表示ページの復元は通さない（詳細1 §2.1）。途中で失敗した時は、作った binding を返してから IO にする。途中の失敗は IO とし、CUI へ落とす。CUI へ戻る時の Ra266 の route は詳細1 §2.4。cell の確かめが失敗した時は console を閉じる（以後の文字画面への出力は既存の門が止める）。leave の戻りは今のまま変えない（2026-12-08 の決定）。

PM 決定 2026-12-05（S-O-2・S-O-3）。子の backing を走査・DMA しない provider では stop の 0 を停止の証拠とする。読む provider が出来た時に停止の確認の口を足す。GeForce は既存の gf_v2_stop を使う（PM 決定 2026-12-05）。ここでいう backing は子の AS に属する物理ページを指す。装置 VRAM を子の VA に公開しても、VRAM の所有は変わらない。

PM 決定 2026-12-05。全画面の子は既存の stop を使う。窓だけの子は当人の面に発行済みの命令を既存の fence 待ち（gfx2_surf_quiesce）で待ち、終われば親の scan/grant を保ったまま回収する。待ちの期限切れと stop の IO は装置の故障で、adapter は LOST になる（sys/hal/gfx/v2/fence.c の gfx2_adapter_lost）。その時は当人の GART 面とその PFN・AS を解放せずに残す。残した物を後で解放し直す経路は持たない。

|現行 provider|走査・DMA が子の backing を読むか|製品経路の根拠|
|---|---|---|
|PC-98 標準4面（v1 shim）|読まない|CPU が各バックバッファから装置の4面へ書く（`sys/platform/pc98/video/gfx_vram.c` の `_flush_dirty_queue`）。shim の stop は 0 を返す（`sys/hal/gfx/v2/v1_shim.c` の `shim_stop`）。|
|PEGC|読まない|表示窓を転送先にし、CPU が行をコピーする（`sys/platform/pc98/video/backend_pegc_present.inc` の `pegc_present_rect`）。stop は 0 を返す（`sys/platform/pc98/video/pegc_v2.c` の `pegc2_stop`）。|
|Cirrus|読まない|BLT の入力と出力はカード VRAM の CLIENT と表示面のオフセット（`sys/dev/video/cirrus/backend_cirrus.c` の `cirrus_present_rect`）。|
|Trident|読まない|直接 VRAM の CLIENT は同期だけで帰る。RAM CLIENT は CPU が表示面の LFB に行転送する（`sys/dev/video/trident/present.c` の `trident_present・trident_sync_bind`）。|
|GeForce（製品 v2）|**読む（DMA）**|子の owner で GART 面を作り、その AS に map する（`sys/hal/gfx/v2/surface.c` の `gfx2_surface_create・gfx2_surf_new`）。owner の PFN を pin・bind し（`sys/hal/gfx/v2/gart.c` の `gfx2_gart_alloc`）、GPU のページ表に書く（`sys/dev/video/geforce/gf_v2_gart.c` の `gf_v2_gart_bind`）。COPY は GART を入力 DMA ハンドルとして M2MF に渡す（`sys/dev/video/geforce/gf_v2_ops.c` の `surface・emit`）。製品 backend がこの v2 表を登録する（`sys/dev/video/geforce/backend_geforce.c` の `gfx_backend_geforce`）。|
|PowerMac（OF framebuffer）|読まない|shadow の所有者は BOOT、表示面は装置 MMIO（`sys/platform/powermac/display_provider.c` の `display_provider_boot_reserve`）。CPU が表示先に書く（`sys/dev/video/of_fb/backend_of_fb.c` の `transfer`）。未対応時の none は描画口を持たない（`sys/platform/powermac/display_provider.c` の `gfx_backend_unsupported`）。|

GeForce は既に対象に該当する。既存の `gf_v2_stop` は停止未確認を IO とし、稼働中のチャネルでは fence を待つ（`sys/dev/video/geforce/gf_v2_life.c` の `gf_v2_stop`）。退出では停止成功後に回収する。IO なら adapter を LOST とし、参照 PFN と依存 AS を解放せずに残す。

解放前と親復元の C 境界（K0b で実装済み、sys/hal/gfx/v2/session.h）。HAL session が退避像と復元待ちを所有し、exec が AS の解放と通知を担当する。
```c
int gfx_exit_stop(int id, u32 gen);                    /* 当人の表示を止める。対象なしは 0 */
int gfx_resume_parent(int parent, int child, u32 gen); /* 1=実復元、0=対象なし、IO=復元失敗 */
```
退出の順（sys/kern/exec/exec_finish.inc の exec_reclaim_child・exec_teardown_app・exec_notify_owned）。(1) gfx_exit_stop で当人の表示を止める。(2) FD・音源などの子の資源を閉じる。(3) exec_teardown_app が当人の lease を取り消し（lease_revoke_all）、当人の面と map を回収し（sys/hal/gfx/v2/owner_release.c の gfx2_owner_release）、AS を解放する。(4) exec_notify_owned が gfx_resume_parent で親を復元し、結果を内部80で WM へ渡す。input_display_restore_drain と IME・入力文脈の後始末は notify に残す。明示 leave/旧 shutdown の後も当人の残った資源だけを回収する。

退出の中の lease の取消（旧 shutdown 相当の面再初期化から呼ぶ lease_revoke_surface と、退出の lease_revoke_all）は、最後の DISPLAY lease を返す時でも旧 restore_on_leave を呼ばない。物理の復元は gfx_resume_parent の 1 回だけにする。退出の外の単独 release は従来どおり（sys/kern/exec/lease.c（lease_release・lease_revoke_all））。
明示 close の書戻しは、切離しの前の flush/unlock で終える。退出の取消は旧面の CPU access を捨てる。token と旧面のロック・参照だけを落とし、現 DISPLAY alias を引く bridge_end、DIRECT 転送、dirty 通知を呼ばない（親の復元より先に子の中身を画面へ出さない）。unmap の失敗に回復の経路は持たない。起きた時は取消が IO を返し、その面・PFN・AS を解放せずに残す。残す印は実装済みの held_as と GFX2_SF_KEEP（sys/hal/gfx/v2/owner_release.c（retain_surface））で、印の付いた面は free・再 map・再利用を拒み、その AS は解放しない。停止を確認していない backing が次のアプリに渡る事を防ぐための物で、やり直しのための物ではない。
park した子を WM が kill する時、現在の PD は WM の AS で、子の AS の map を解けない（[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2）。exec_kill_one（sys/kern/exec/exec_schedule.inc）は子の資源を閉じ、id と AS を控えて戻る。master PD に戻った最初の入口（exec_finish.inc の exec_drain_parked）で、exec_kill_on_master が上の退出の順を 1 回行う。master PD の上で kill した時はその場で行う。gfx_resume_parent は親の復帰の文脈で呼び、内部80の arg 下位は既存 kind、bit31 は戻り1の時だけ立てる。0 は子だけ回収、IO は表示の故障の通知（gui_display_failed）。
シェル（APP_ID_SHELL）の終了では、gfx_exit_stop が表示を止めて CUI へ戻す。明示 close/旧 shutdown で既に戻っていれば何もしない。gui_owner_exit のシェル分岐は登録・callback・入力/IME を解除し、旧 gfx_shutdown を外す（sys/kern/gui.c（gui_owner_exit））。shell_service_retire で閉じる。
fixture は 2 つ。binding を持たない親（今の WM。K0b、実装済みの gfx2_session_switch）は、親が別の 32 画素の語にある 2 画素を CLIENT に書いて未確定のまま（今の fixture のとおり、x=320 は未登録の変更、x=480 は登録済みの dirty。旧 dirty は x を 32 画素の境界に広げるので、同じ語の隣り合う 2 画素は raw の present では分けられない）→全画面の子の取得/描画/終了→CLIENT は両画素とも新色、実 scan は旧色→親の次の旧 present→登録済みの側だけ新色、未登録の側は旧確定値のまま、と照合する（隣り合う画素を別々に確定する受入は DRAW の側に置く。詳細1 §5 P 部分確定。この x=320/x=480 と次の旧 present（gfx_present_dirty）で登録済みの側だけが出る照合は、標準4面の case 34 が持つ。K1c からは、gfx2_session_switch の case 2・22 は今の packed の模型の観測（x=0,1 を変えて明示の矩形 gfx_present_rect(0,0,1,1) で x=0 だけを出す）を保ったまま、取得する役を製品の CLIENT の sid に替えて世代の交代と画素・grant を照合し、native 表の無い提供者の DRAW の取得は NOSYS と照合する。製品変異 gfx2_session_switch_skip は、K1c ではこの DRAW の NOSYS の照合で落とし（変異は screen_surface の入口で INVAL を返す）、実際に bind する標準4面の詳細1 §5 R は製品の提供者を結ぶ K1a-統合で足して、そこでも落とす。case 23〜25 の復元の失敗の後は、失敗の前に取れていた raw の alias の失効（STALE）と、親に戻って CLIENT を取り直せない事の両方を照合する。case 34 はそのまま）。binding を持つ親（M2 の後の WM）は、全部確定してから譲り、復帰の後の表示と DRAW の GET の画素番号が譲る前と同じ、標準4面の色は影の 16 色、dirty は空、と照合する（詳細1 §5 R・§5 P）。

### 2.3　L0 の GX と呼出文脈

```c
/* 新設の内部境界。queue の宣言は SHARED v4 の S-Q-1。 */
I gx_enter_wm(const WmGfx *ops,W mode,GX **out);
I gx_screen_refresh(GX *owner); /* session_info → screen_surface(DRAW) → desc */
I gx_bound_identity(GXSurface *s,W *a,W *ag,W *sid,W *sg); /* SDK/GUI 内部 */
```

enter→session_info→screen(DRAW)、途中失敗は取得済み session を同じ表で leave。session_info（KAPI 357）の実体と、WM の表の予約の欄は、下の「WM の表の欄の担当」のとおり K1c が入れる。それまで GX の通常の enter は製品では通らない。attach は本人の通常面だけ。screen/free、別 AS の borrow、借用の mode/leave を拒否。借用 close は flush と返却。所有 mode/leave は借用を無効化し、物理成功の後に新 sid を取り直す。初期 out は全手順成功時にだけ書く。面の帰属は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1。SDK は呼出しのたびに呼び手を照合し直さない。WM の G 作成は、AS が無いので既存の INVAL（sys/hal/gfx/v2/surface.c（gfx2_surf_new））。GART 操作は NOSYS。

**WM の表の欄の担当。** 今の表（sys/kern/exec/shell_service.c）は、欄 0・1・23・24・32・33 だけが実体で、残りは予約。予約の欄は下の表の段が thunk に差し替える。呼び手の確かめは、取得口 gfx_table_get の 1 回だけ（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1）。新しい thunk は、戻り番地や文脈を確かめ直さず、固定の WM の呼び手（TRUSTED、APP_ID_SHELL、owner は LEDGER_OWNER_GSHELL、kernel の PD、AS なし）を HAL の static の 1 欄に置いて、同名の公開の関数を呼び、戻る前に欄を空に戻す。handler の中の fault kill で thunk から戻らなかった時のために、既存の ring3_context_clear（sys/kern/exec/exec.c。直接の終了と例外からの移譲が、資源の回収・親の表示の復元・WM への終了の通知より前に通る）に、thunk が使う同じ設定の口でこの欄を空に戻す 1 行を足す。syscall の入口には足さない（fault から次の syscall までの間に欄が残るので、入口だけでは足りない。clear に入れれば入口の分は要らない）。設定の口は HAL（sys/hal/gfx/v2/backend_reg.c）に置き、代替の定義（sys/hal/gfx/v2/a0_weak.c）にも空の物を足す。gfx2_caller_get（sys/hal/gfx/v2/backend_reg.c）は、この欄が空でなければその呼び手を返す。USER の保存 frame を読むか固定の呼び手を返すかの分け目はこの 1 か所で、gfx2_caller_get を呼ぶ共通の判定（sys/hal/gfx/v2/display.c の context など）は呼び手の出所を見ない。呼び元は変えない。gfx2_submit の入力の範囲の検査は今のコードのまま（USER からの呼出しの時だけ行う形で、WM の文脈では今も通らない。K1c が変える所は無い）。走るのは 1 本なので欄は 1 つで足りる。関数ごとに呼び手を引数に取る版（_for）は足さない。実装済みの実体の欄（0・1・23・24・32・33）が持つ文脈の確かめは今のままで、この段では触らない（末尾の「後で削る候補」）。実体の関数がまだ予約の stub の間は、thunk はその NOSYS をそのまま返す。thunk に差し替えた欄は、thunk 自身の文脈の照合では呼出しの位置で戻りが変わらない（予約の欄の「表の中の文脈は NOSYS、外の文脈は INVAL」は thunk には無い）。呼ぶ先の実体が今持つ USER の入力の範囲の検査（ring3_call_from_user が真の時、submit.c の done/fence、extended.c と check_one の柄）はそのまま残る。通常の shell・handler・pump の呼出しは TRUSTED で通り、syscall の中で WM の外（wm_depth=0）から WM の帯を渡した欄15・16 は今のとおり INVAL・出力不変。この予約の文脈の期待を欄2 で見ている既存の gfx2_draw_abi は、K1c-登録が 2 つに分ける。欄2 は装置の登録の状態と出力（呼出しの位置に依らない）、5d まで予約のままの欄 25 は文脈ごとの rc だけ（欄 25 は出力の引数を持たないので、番兵の照合は無い。詳細1 §6）。欄 12 の lock は、呼び手が AS を持たない時（WM）は gfx2_map を呼ばず、面の kva を返す。既存の lock の状態（LOCKED）・pitch・CPU の同期（gfx2_cpu_begin）はそのまま通す。WM の作業帯の S は kva を持つ（sys/hal/gfx/v2/sysmem.c）。kva の無い面（GF の通常 V など）は NOSYS。unlock は今のコードのまま（通常面の unlock は map を解かない）。AS を持たない呼び手の alias の lock は、staging を確保する前に NOSYS。この NOSYS は既存の alias の確かめ（DIRECT でなければ INVAL、sys/hal/gfx/v2/lock.c（gfx2_lock））の後ろに置くので、DIRECT の ctx を出さない標準4面では、WM の alias の lock も今の INVAL のまま（詳細1 §2.3）。DRAW の lock は呼び手に依らず NOSYS（詳細2 §2.4）。WM が lock するのは作業帯の S だけ。WM が欄 9 で作った面（owner は LEDGER_OWNER_GSHELL、AS なし）は、WM が自分で free する。shell の交代で残った分を片付ける 1 関数（その owner の面を既存の gfx2_surf_destroy で返す）は、gshell が欄 9 を使い始める M2a が shell_service_retire（sys/kern/exec/shell_service.c）に入れる。K1c は入れない（gshell が今使う欄は handoff_arm だけ）。

|欄|名前|thunk に差し替える段|それまでの戻り|実体の関数|
|---|---|---|---|---|
|0・1|display_enter・display_leave|K0b（実装済み）|—|sys/hal/gfx/gfx_core.c（gfx_enter_for・gfx_leave_for）|
|2|adapter_gen|K1c-登録|NOSYS|sys/hal/gfx/v2/backend_reg.c（gfx2_adapter_gen）|
|3|caps|K1c-登録|NOSYS|sys/hal/gfx/v2/caps.c（gfx2_caps）|
|4|session_info|K1c-登録|NOSYS|gfx2_session_info。KAPI 357 の実体で、K1c-登録が v2/session.c に置く（今は v2/extended.c の予約の stub）。中身は段0 A。|
|5・6|mode_count・mode_get|K1c-登録|NOSYS|sys/hal/gfx/v2/enum.c（gfx2_mode_count・gfx2_mode_get）|
|7|mode_set|K1c-登録|NOSYS|sys/hal/gfx/v2/modeset.c（gfx2_mode_set）。binding を持つ head の再 bind は、fmt=0 の mode の分を K1c-bind が、packed の分を K1b-核が同じ関数に入れる（詳細2 §4）。|
|8|screen_surface|K1c-登録|NOSYS|sys/hal/gfx/v2/surface.c（gfx2_screen_surface）。DRAW の role の bind は K1c-bind が同じ関数に入れる。|
|9・10・11|surface_create・surface_desc・surface_free|K1c-登録|NOSYS|sys/hal/gfx/v2/surface.c（gfx2_surface_create・gfx2_surface_desc・gfx2_surface_free）|
|12・13|lock・unlock|K1c-登録|NOSYS|sys/hal/gfx/v2/lock.c（gfx2_lock・gfx2_unlock）。WM は kva（上の段）。|
|14|check_op|K1c-登録|NOSYS|sys/hal/gfx/v2/check_op.c（gfx2_check_op）|
|15|check_actual|K1c-登録|NOSYS|gfx2_check_actual。KAPI 361。今は予約の stub で、実体は K1c-発行（詳細1 §4）。|
|16|submit|K1c-登録|NOSYS|sys/hal/gfx/v2/submit.c（gfx2_submit）|
|17・18|fence_wait・fence_query|K1c-登録|NOSYS|sys/hal/gfx/v2/fence.c（gfx2_fence_wait・gfx2_fence_query）|
|19|palette_get|K1c-登録|NOSYS|gfx2_palette_get。KAPI 356。今は予約の stub で、実体は K1c-確定（session の色、詳細1 §2.4）。thunk は生成 wrapper を通らず本体を呼ぶ。本体の context は gfx2_caller_get が返す固定の WM の呼び手で通る（USER の frame は要らない）。|
|20|palette|K1c-登録|NOSYS|sys/hal/gfx/v2/display.c（gfx2_palette）|
|21|present|K1c-登録|NOSYS|sys/hal/gfx/v2/display.c（gfx2_present）|
|22|present_draw|K1c-登録|NOSYS|gfx2_present_draw。KAPI 362。今は予約の stub で、実体は K1c-確定。入口の context（owner の照合つき）は、欄19 と同じく固定の WM の呼び手で通る（詳細1 §2.3 の手順 1）。|
|23・24|extended・ext_caps|K0a（実装済み）|—|sys/hal/gfx/v2/extended.c（gfx2_extended_for・gfx2_ext_caps_for）|
|25・26・27|cursor_image・cursor_move・cursor_show|詳細5 の 5d|NOSYS|sys/hal/gfx/v2/display.c（gfx2_cursor_image・gfx2_cursor_move・gfx2_cursor_show）。カーソルの本体（cursor_layer.c）を入れる 5d が、3 口の委譲と一緒に差し替える。5d が済むまでは予約のまま。K1c と 5c は触らない。|
|28・29・30|bind_window・copy_window・unbind_window|K1c-確定|NOSYS|gfx2_bind_window・gfx2_copy_window・gfx2_unbind_window。K1c-確定が新設する v2/window_copy.c（詳細1 §2.4）。公開の KAPI は無く、呼べるのはこの表だけ。bind_window は 7 引数のままで、S の持ち主を照合しない（§2.4）。|
|31|palette_replace|K1c-確定|NOSYS|gfx2_palette_apply を first=0 で呼ぶ。入口の本体は v2/display.c（context を通す口は display.c に置く。K1c-確定が新設する v2/session_palette.c は表の側で、context を呼ばない。詳細1 §2.4）。thunk は count を N と比べず、範囲の確かめは apply の今の 1 回だけ（count=N は WM が守る前提）。|
|32・33|handoff_arm・head_info|K0b（実装済み）|—|sys/kern/exec/appslot.c（appslot_gfx_arm）、sys/hal/gfx/v2/enum.c（gfx2_head_info）|

K1c が差し替える欄は 2〜22（K1c-登録、21 欄）と 28〜31（K1c-確定、4 欄）の 25 欄。K1a・K1b・詳細3・L0・M2・R1 は WM の表の欄を触らない（M2 は呼ぶ側の gshell だけを移す）。

GX は種別（所有/attach/借用）、呼出表、AS、a/ag、queue の所有元、現 head/connector mask/scan sid/DRAW sid・面世代を持つ。USER は head_info の attached head（複数なら最小番号）、connector_mask、scanout_sid を読む。WM の head_info は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-3。両入口の形式と ID 解決は S-H-1。列挙の負 rc はそのまま、全列に一致なしは INVAL とし候補確保・mode_set は0件。
公開の mode_get は GFX2_ModeInfo 末尾 reserved に scan_pool を返す（40B・既存 offset 維持、C/Rust 同時更新）。値を入れるのは提供者の列挙ではなく HAL の列挙の 1 か所で、出所は提供者の登録の印（struct gfx_provider の scan_pool。詳細2 §4 の決定①、2026-12-09）。scan_pool=0 は現 head の表示 sid を使用する。fmt=0 は専有4面、packed fmt は PEGC・Cirrus・Trident の固定 scan。どちらも候補を確保・返却しない。GeForce は V、of_fb は固定 id=1・実寸・INDEX8・S（PM 決定 2026-12-05）。scan_pool が非零の時の候補取得は USER/WM 各表の mode_get→surface_create(a,w,h,fmt,scan_pool,GFX2_USE_SCANOUT,&candidate)、返却は同表の surface_free。提供者指定の pool と、同一 owner・装置・寸法・fmt・alignment を満たす候補を mode_set の sid とする（sys/hal/gfx/v2/modeset.c（gfx2_mode_set））。候補確保失敗なら旧表示を保つ。候補を返す規則は 1 つ。mode_set が返った後に head_info を 1 回読み、GX が持っている候補のうち scanout_sid でない物を free する。成功なら旧候補、切替の前の拒否なら新候補が返る。head_info が読めない時は free せず、close の leave の後に返す。adapter が LOST の時は free せずに残す。結果ごとの一覧は詳細2 §2.5 の表。leave も head 切離し後に GX 所有分を返す。専有 fmt=0 も固定 packed と同じく head_info の scanout_sid（公開の DISPLAY の sid）を入力する。HAL は owner/grant/head と、sid が現 head の表示 sid である事を検証し、head が binding を持てば変更先 mode に bind_screen する（詳細1 §2.1）。DRAW の sid は mode_set に渡さない（adapter が OK の間は INVAL。LOST の間は role を見ない既存の経路のまま、詳細1 §2.1）。固定 scan の head は実際の scan の参照を持たないので、今の gfx2_head_info（sys/hal/gfx/v2/enum.c）は scanout_sid に 0 を返し、SDK がそれを渡すと面の解決で STALE になる。K1c-登録が gfx2_head_info を次の 3 つの場合に分ける。①head の scan_sid が 0 でない時は今の値のまま（GF の通常 V、of_fb の S、今の gfx2_mode_set が DISPLAY の alias を scan に控えた後の固定 packed）。②scan_sid が 0 で、その adapter の提供者に固定 scan の印（下）がある時は、既存の DISPLAY の alias の sid（screen_surface(DISPLAY) が返すのと同じ値）を返す（返す値だけで、head の scan_sid は書かない）。alias がまだ無い時（非 active の登録の直後など）は今のとおり成功で sid=0。③scan_sid が 0 で印が無い時（GF・of_fb）は、DISPLAY の alias があっても今のとおり 0。PowerMac で文字コンソールを開かずに初めて enter した時（DISPLAY の alias は sys/platform/powermac/display_provider.c の display_provider_register_selected の登録でできるが、通常の S を mode_set するまで head の scan_sid は 0）と、GF の無効 head（詳細2 §2.2）は、今の 0 のまま。固定 scan の印は、sys/include/display_provider.h の struct gfx_provider に足す bool の 1 欄 fixed_scan（既存の shutdown_on_switch・stop_before_detach の並びに置き、構造体の大きさは変わらない）。立てるのは sys/platform/pc98/gfx_selector.c の g_backend_list の 4 行（pc98・pegc・cirrus・trident）で、同じ表の geforce の行と、sys/platform/powermac/display_provider.c の of_fb の提供者には書かない（0）。読むのは gfx2_head_info のこの 1 か所で、adapter が登録の時から持つ provider の欄から読む。登録の口（gfx2_adapter_register）と公開の欄は変えない。新しい欄にするのは、今ある欄ではこの 4 つと 2 つが分かれないため（adapter の表が gfx2_v1_shim かどうかでは、自分の表 pegc_backend_v2 を持つ PEGC が外れる。v1 の v2 の欄と software_ops の有無は PEGC と of_fb が同じ。列挙の scan_pool は今は全部 0 で、共通の HAL は機種・装置の kind の定数を読まない）。この印を読むのは head_info だけ（PM 決定 2026-12-06）。scan_pool の値は HAL が登録の印から入れ、mode_set の固定 scan の判定は fmt が 1 以上で scan_pool が 0 の mode（PEGC・Cirrus・Trident）にだけ掛ける（詳細2 §4 の決定①、2026-12-09。K1b-核が入れる）。通常 create で専有面を作らない。mode_set の成功の後は §2.3 の refresh を行う。取り直しが失敗した時（session_info・head_info・screen_surface の負 rc）は、旧 screen と借用を失効させてその rc を返す。その GX が以後に受けるのは close だけで、ほかの操作は STALE。scan に載っていない候補は上の規則で返し終えている。scan 中の候補は close の leave の後に返す。次の mode で候補を返し直す道は持たない。mode_set が負 rc の時の扱いは下の表の「所有 mode」の行（設計者 fable の決定 2026-12-06。L0 で実装者が置いた形を単純にした）。

|GX の操作|USER / WM とハンドル遷移|
|---|---|
|attach / borrow / close|attach は adapter_gen を取得し本人の面操作のみ。close は flush→自己所有資源返却、leave なし。borrow は[境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1 に従い、close 成功で借用だけ失効。所有 close は閉じた印を付ける→flush→unlock・本人の面の free→leave、成功で画面ポインタの使用期限が終わる。借用 GX は借り手が close するまで操作に STALE を返す（PM 決定 2026-12-05）。flush が 0 の時は今のとおりで、unlock・free の負 rc はそのまま返して取得状態を保つ。flush が STALE か IO を返した時（失効・装置の故障。やり直しても通らない）は、未送信を捨て、その後の unlock・free が負 rc を返しても止まらずに leave まで進む（残った面は kernel が owner の終了で回収する）。close は最初の負 rc を返す。flush のほかの負 rc は rc を返し取得状態を保つ。leave が IO を返した時も close は 1 回で終わる。SDK は候補の free を 1 回呼んで記録を捨て、leave の rc を返す。scan の参照が残る面は、既存の gfx2_surface_free（sys/hal/gfx/v2/surface.c）が CLOSING にして 0 を返し、backing の解放は参照が外れるまで保留する（同 gfx2_closing_sweep。実装済みの形）。借用 GX は STALE。close をやり直す状態は持たない（設計者 fable の決定 2026-12-06）。|
|所有 mode|現 head を照合し flush/unlock→mode_set。scan_pool=0 の mode に渡す sid は、fmt に依らず head_info の scanout_sid（専有4面も固定 packed も同じ）。返った後は、まず世代を確かめる（既存の gfx2_adapter_gen。USER は KAPI、WM は表の欄2）。GX の値と違えば adapter の LOST で、候補を free せず、旧 screen と借用を失効させて元の rc を返し、以後は close だけを受ける。同じなら head_info で候補を処理する（持っている候補のうち scanout_sid でない物を free、詳細2 §2.5 の表）。成功は session_info/DRAW/desc を再取得し、旧 screen・借用を失効させ（同じ固定 mode と表示 sid の再指定で HAL が早い 0 を返し、DRAW の sid と世代が変わらない時は、今の gx_screen_refresh のとおり同じ screen と借用を保つ。空の flush の呼び手の照合は今の gx_live のまま残し、adapter_gen の呼出しだけを外す（境目の表 S-Q-2）。どちらも L0 の結合の段）、新 screen を所有 GX に公開して 0。負 rc で世代が同じなら切替の前の拒否で、screen_surface(DRAW) を呼ばず、旧 screen は有効のまま元の rc を返す（今の userland/lib/gfx/v2/context.c の gfx2_draw_mode は rc に依らず gx_screen_refresh を呼ぶので、L0 と詳細1〜3 の結合の段でこの順に合わせる。それまでの間、世代が同じ拒否の後は今の gx_screen_refresh が screen_surface(DRAW) を呼ぶが、旧 binding が残っていて同じ sid が返り、bind は起きない。世代が進む故障の後は今も呼ばない。K1b の受入（詳細2 §5）は、拒否の後を呼出しの数でなく旧 sid の維持と候補の返却で判定する。同じ段で、登録済みの gfx2_draw_l0 の case 8（session_info の失敗の後に新旧の候補を close まで保持する期待）と変異 gfx2_draw_l0_drop_pending をこの節に合わせて書き直し、head_info が成功した後の session_info の失敗と head_info 自体の失敗を分けて、候補の返却数と owner の STALE（追加の create 0 回）を照合する。また、gfx2_draw_close が gx_sync の負 rc で leave の前に返る所と、空の queue の flush が queue.c の registration で adapter_gen を呼ぶ所も、この節の所有 close と空の flush の順に合わせる。K1c の HAL はこの差を補わない）。世代が同じ負 rc で表示だけ新 mode に変わっている結果は無い（bind の確保は物理の設定の前、詳細2 §2.1）。物理の切替の後の⑤の失敗は IO と LOST で、上の世代の違いの枝に入る（詳細1 §2.1）。旧表示への巻戻しは無い。旧 screen の照合用記録は所有 GX の生存中保持し、その間の旧 screen 操作に STALE を返す。|
GX の実面適合は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1・S-C-1、queue の連結と未回収分は S-Q-1〜S-Q-2、公開 fence と再送の判定は S-F-1〜S-F-4 に従う。resident の CPU 作業帯は表の S create/lock/unlock/free、PUT/GET は表の submit。等価 SW なし＋後続 PUT は NOSYS→空 flush（送信0、付随入力0）→新命令1件だけ成功を照合する。 1 回の呼出しの中で、待ち・照会・発行の前後に登録・世代を繰り返し照合しない。kernel の各口が入口で世代を見て STALE を返す 1 回で足りる。空の queue の flush は送信も adapter_gen の呼出しもせず、呼び手の照合（USER は今の gx_live の caller_identity の KAPI 1 回、WM は手元の照合）が通れば 0、通らなければその rc を返す。装置の故障や登録のやり直しは、次に kernel を呼ぶ口が STALE を返す事で分かる。DRAW を使う口は binding の世代で STALE になる（詳細2 §2.4）ので、故障の後に旧 DRAW を確定する事は無い。

queue は64命令・入力8192B。put/mono は入力を戻る前に所有バッファへ複製、満杯は先行分を flush。大入力は pitch と行境界を保ち帯に分割し、1行が帯を越せば画素/mono bit 境界で横分割。get は先行描画と読出しの完了後に戻る。内部 pack_n(fmt,color,pal,n,out) は INDEX 色なら有効範囲の番号をそのまま使い、範囲外は INVAL。ARGB→番号は n=16/256 件のみ RGB 距離二乗を調べ同点は小番号。TrueColor の番号は論理256表で RGB を引いて pack。既存 gfx2_color_pack は256件用 wrapper とする。fixture は同 RGB の番号維持、16色末尾と同距離、TrueColor 番号と ARGB を各々検査する。色依存描画は enqueue 前に session 表を取得して量子化する。色変更前は共有 queue を flush。enter/attach、mode、WAIT/POLL、lease 通知後に複製を失効させる。fixture は64/65件、8192/8193B、入力変更、途中失敗、resident 表の各欄の戻りを照合する。

### 2.4　GUI protocol 3 と窓

wire は native endian、16KiB slot 内の byte offset。共通配置は req@16、resp@528、ring@1040。版は INIT で 1 回だけ確かめる。INIT 以外の公開 op は、kernel が渡す呼び手の ID で本人の slot を引く（今の gshell_gui_handler と同じ）。slot を持たない呼び手は dispatch の前に負 rc で返す。op ごとにヘッダの版を確かめ直さない。C/Rust 同時更新。新設26/27、19の置換を含む各 op の扱いは以下の通り。保持する既存 payload は基点の C/Rust 共有型を使用する。

|op|要求・応答と行先|
|---|---|
|0 NONE|予約の無操作番号。dispatch しない。|
|1 INIT|arg=3 のみ。割当前に異版を VERSION。version@0:u16、adapter/ag/fmt@528/532/536、戻り slot 0..3。client は次の call 前に複製。|
|2 POLL、3 WAIT|各々保持。復帰後は描画前に全存続窓の27を確認。WAIT は timeout に加え再結線待ちでも即時復帰。|
|4 COMMIT|保持。arg は本人の単一 ID、0 は INVAL。アプリの一括入口は本人の生存窓を列挙し各 ID で op4、成功分だけ進め、最初の負 rc で停止し失敗窓の残部と後続窓を次回へ残す。新しい req 矩形は設けず、要求対象の issued と現在 visible を交差。|
|5 INVALIDATE、6 STATS|5 は client 座標の damage。6 は廃止・永久予約、v3 からは NOSYS、応答不変。C 定数を予約名にし Rust client::stats と C/Rust import を外す。診断は gfxdiag/kdebug へ。shlib 表の旧統計位置16/47は型に合う予約 stub とし番号は再利用しない。|
|7 LEASE_PALETTE|保持。arg=0、req@16 に first/count:u16 と RGB 三つ組×16。本人の focus 窓へ保存。詳細は §2.5。|
|16 WIN_CREATE|arg=0、GuiWinSpec@16 (54B)、result@528、window@532。窓 ID を返し、未 bind。client rect を取得し INIT の fmt で本人 S を作る。4面の窓も INDEX8。|
|17 WIN_DESTROY|arg と req@16 は同じ窓 ID。本人確認→unbind→破棄。成功応答後 client free。未 bind の作成失敗でも破棄可能。|
|18 MOVE、20 SHOW、21 SET_TITLE、22 CLIENT_RECT、23 RAISE、24 SET_FOCUS、25 SET_TEXT_CURSOR|各々保持。18/20/23 は現在 visible を更新、21 は chrome、22 は client 寸法、24 は次の lease 候補、25 は窓内の text cursor。|
|19 WIN_RESIZE|arg=0、req@16 は window,a,ag,sid,sg,w,h の7×u32、result@528:i32。現在有効な本人窓の新 client 寸法と新 S を一括交換。|
|26 WIN_BIND|新設。arg=0、19 と同じ wire、result@528:i32=戻り値。空の登録へ一度、二重は BUSY。本人の窓（WM の owned_index）・a/ag・sid/sg・pool=S・正寸法・fmt 一致で kernel の台帳の行に控える（参照は数えない）。S の持ち主は照合しない（§2.4）。|
|27 WIN_BIND_INFO|新設。arg=0、req window@16、resp a/ag/fmt/w/h/bound@528..548 の6×u32。本人世代付き ID、成功0。bound は WM が持つ窓ごとの値（§2.4 末尾）。|
|32 SURF_CREATE、33 SURF_DESTROY|各々廃止・永久予約。現 handler はともに NOSYS。client は GX の create/free に移す。v3 の直接呼出は NOSYS。|
|48 TIMER_SET、49 TIMER_KILL、64 MODAL_OPEN、65 MODAL_RESULT、66 SESSION_REQUEST|各々保持。タイマー登録/取消、モーダル起動/結果、shell 要求の引数と通知を維持。|
|80 OWNER_EXIT|kernel 内部のみ。USER は INVAL。WM は INIT/slot 検査前に処理し子 owner を回収し、実復元 bit が立っていれば §2.4 末尾の手順で各窓の bound を更新する。|
|81 TRIM_DONE|USER→kernel の完了応答を今のまま保持する。kernel が WM を経由せずに exec_trim_done(arg) を呼び、既存の trim の epoch を確かめて epoch 消費→heap trim→pages を返す（sys/kern/gui.c（gui_call））。slot・版・身元の照合と WM の callback は足さない。公開 gui_register(handler,pump) は2引数のまま。|
|82 SCROLL|client は S を動かす前に既存 PAINT の描画を flush/unlock→本人窓 op4。負 rc なら移動せず返す。成功後、S 内の rect と bounds を元/先対で clip し、自己重複安全な copy→flush/unlock→82。WM は移動前の有効元=rect∩visible∩bounds から dirty/issued・overlay を除き、delta を足して現 visible・rect・bounds で切り、対応する元も同量切る。切った区間を [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2 の copy_window で S から画面へ写して確定する。露出・無効元は damage に戻し、PAINT で描き直させる。client の S の移動が失敗した時と、82 が負 rc を返した時は、client が INVALIDATE(rect)（op5）を 1 回出して元の rc を返す。5 も失敗したらその rc を返す。再描画待ちの記録・5 の再試行・82 の再送は持たない。owner 回収は窓破棄→slot 返却の順（userland/gshell/src/wm.rs（reclaim_owner））。fixture は未 COMMIT の PAINT と横/縦の重複 scroll、先行4失敗で S 不変、82 の負 rc の後の 5→PAINT→4 の画素を照合する。|

```c
/* 新設・段0 B、全て i32 を返す。window は世代付き ID。 */
I (*bind_window)(W window,W a,W ag,W sid,W sg,W w,W h);
I (*copy_window)(W window,GXRect src,I dx,I dy);
I (*unbind_window)(W window);
```

19/26 の C req は {u32 window,a,ag,sid,sg,w,h;}（28B、相対0..24を4刻み）、resp は {i32 result;}（4B）。27 は {u32 window;}（4B）と {u32 a,ag,fmt,w,h,bound;}（24B、相対0..20）。Rust は同順 repr(C)、req 基点16・resp 基点528。fixture は本人 slot の誤 arg→INVAL、他人窓→INVAL（owned_index の今の戻り）で19/26は result=rc、27の out は不変。slot を持たない呼び手には応答を書かない。
WM 発 resize（最大化・復帰・kbd を含む）は実現可能な外形・maximized・restore 矩形の組を旧確定状態から作り、窓ごとに未配送の次案と配送済みの一案を別に持ち、Configure の sub=1（提案、sub=0 は確定）と rect で client 寸法を本人へ伝える。旧外形・visible・BIND・issued は有効。C/Rust の低水準 POLL 共通処理は、実際に複製した件数だけ head を進め、そのバッチ内の全 sub=1 を先に処理する。候補 S を作り内部の応答用19で交換してから、交換前の同窓の Configure/PAINT を除き、残りを元の順で返す。on_overflow、on_raw、個別 callback と直接 POLL の利用者はいずれもこの処理後にだけイベントを受け取る。client が提案を読む前（記録した sub=1 の位置が未読）の19と、提案と寸法が違う19は、通常の自発 resize として扱い、配送済み案を消費しない。提案を読んだ後で寸法が一致する19は、交換成功時だけ3項目を一括適用して Configure を送る。確保失敗は NOSPC・19発行0、応答19失敗は候補だけ返す。失敗の後に自発 resize を止める保留の状態は持たない。失敗は窓別に返し、他窓の提案と複製済みの通常イベントは配送する。WM の提案は非拘束で、上書きできるのは未配送の次案だけ。19成功時に配送済み案を消費する。19未成功で次の本人 POLL に入った時、記録した sub=1 のリング位置が未読区間 [head,tail) を抜けていれば取り下げる（u16 差分）。未読なら保持。破棄時は両案を消す。移動のみは同寸法 Configure で座標だけ更新する。
POLL の emit_configures は本人窓の確定 pending または配送可能な次案を選ぶ。emit_configure は sub=0 を先に append し、配送済み案が空なら次案を sub=1 と client rect で append。成功時だけ従前の tail と提案一式を配送済みに移す。満杯なら次案を保持。受領後19なしで次案が待つ窓も即時 POLL へ起こす。derived_ready と WAIT 即時判定も同じ配送可能条件を使い、消費後の POLL で取り下げ判定→次案配送。
交換成功時に新面と確定寸法を揃え、同窓の交換前の Configure/PAINT を配送対象から除く。新しい確定通知を新面の PAINT より先に配送し、異寸法 A/B と旧 PAINT の同一バッチで旧配送を残す変異を落とす。

out が小さく旧 PAINT が未読リングに残る場合も、19 成功時の未読区間について同窓の旧 Configure/PAINT を配送から外す。交換後の確定 Configure を append できるまで新面の PAINT は pending に残す。

窓別の応答失敗は C/Rust 共通の既存16B GuiEvent で返す。複製済みの sub=1 一件を client 内で RESIZE_FAILED（kind=17、sub=0、同じ window・serial、payload 先頭に native endian i32 の負 rc、残り0）に置換する。成功提案は配送から除く。残った通常イベントと失敗通知を元の位置順に同じ out へ詰め、C の戻り件数と Rust Poll.count は詰めた件数。op2 自体の失敗には従来の負 rc を返す。失敗窓の旧面・旧寸法のイベントは有効である。
公開のイベント取得は C の os32gui_poll と Rust の client::poll が同じ提案処理を通る。公開 raw_call の op2 は INVAL を返し、内部の op2 は共通 POLL が発行する。PPC guiprob.c の wm_event は直接 gui_call と手動の ring_head 更新を共通 POLL に移す。待機後に一件ずつ取得すれば、探しているイベントで戻った後も後続が残る。
fixture は移動時の free=0、WM 発3経路の確保失敗後に外形/maximized/restore が旧値であること、同じ操作の再要求と成功応答後の旧面返却1回を検査する。26は kernel の bind_window が S を保持した後に PAINT を解禁。初回失敗は新面と新窓を返す。19は chrome/min/画面制約を含め実現できる寸法と desc を検証し、WM の必要領域を先に予約→kernel 交換→寸法/issued 更新→全面 PAINT。成功後に client が旧 S を返す。kernel の BIND 台帳は参照を数えないので、kernel が返す物は無い。失敗時は旧登録・寸法・issued を保ち新面だけを返す。照合は 2 か所で、各 1 回。WM の op 26・19 の handler は、要求の窓の持ち主が、gui_call の渡す呼び手の owner である事を既存の owned_index（userland/gshell/src/handler.rs）で照合する。他人の窓は owned_index の今の戻り（INVAL。窓が無ければ STALE）で、bind_window を呼ばない。WM はほかに寸法の実現性だけを見る。kernel の bind_window（欄28）は 7 引数のままで、現在 a/ag、sid/desc.gen、pool=S、形式/寸法を確かめる。画面の grant は見ない（窓の行の登録では画面に書かないため。欄29 は DRAW への COPY と dirty の更新までで、front への物理の確定と owner/grant の検査は欄22（present_draw）が行う。S-C-2）。失効は STALE、寸法/形式と pool が S でない生きた面、所属の adapter が a と違う生きた面（既存の submit.c・modeset.c の装置と面の組合せの確かめと同じ）は INVAL（どれも旧行を変えない）。bind_window は S の持ち主を誰とも比べない。sid から面を直接引き、thunk の固定の WM の呼び手とも、窓の持ち主とも照合しない。窓の持ち主を kernel に渡す引数も、kernel が gui_call の依頼元を控える状態も足さない。アプリが 26・19 に渡す sid は自分で作った S で、他人の sid を渡す相手は想定しない（[POLICY_DEV](../../POLICY_DEV.md) §10）。渡した時は、その S が自分の窓に写るだけ。BIND 台帳の「保持」は、kernel が行に sid・面世代・a/ag・寸法・形式を控える事で、参照は数えない（詳細1 §2.4）。S の寿命は本人の物のままで、bind 中の S の free はそのまま通る。copy_window が呼ばれる度に行の sid から面を引き直し、行が無いか面が生きていなければ STALE。bind_window は検証が通れば行を上書きし、失敗時は行を変えない。26 と 19 の区別は WM が窓ごとの bound で見る。26 は bound=0 の窓だけで、bound=1 は BUSY。19 は bound=1 の窓だけで、bound=0 は STALE。17 と、持ち主の終了の reclaim_owner（userland/gshell/src/wm.rs）は、bound=1 の窓を破棄する時に unbind_window（欄30）を呼ぶ。kernel の終了の経路は台帳に触らない。

COMMIT は client flush/unlock 後、issued ∩ client bounds ∩ 現 visible（chrome/遮蔽を除く）を client 原点から画面へ換算する。持ち主は WM の op_commit（userland/gshell/src/handler.rs）で、順は次のとおり。(0) 要求の窓の持ち主が呼び手の owner である事を、既存の owned_index（同ファイル）で 1 回照合する。違えば owned_index の今の戻り（持ち主が違えば INVAL、窓が無ければ STALE）をそのまま返し、copy_window を呼ばない（転送0）。82 の SCROLL も同じ照合を通る。kernel の欄29 は窓 ID で BIND 台帳を引くだけで、呼び手を照合しない。(1) 色の pending を処理する（§2.5）。(2) 交差を矩形の列にする。分割領域は確定前に用意し、不足なら NOSPC で何もしない。(3) WM の描画の queue を flush する（WM が先に積んだ描画が DRAW に入ってから窓を写すため）。その後、矩形ごとに copy_window（欄29）で窓の S から DRAW へ写す。(4) 同じ画面の矩形を present_draw（欄22）で確定する。(5) 両方成功した矩形だけ issued から除く。負 rc が出たらそこで止め、その rc を返す。WM は残りの矩形に何もしない。写さず、確定せず、失敗のための記録も足さない（ユーザー決定 2026-12-06「WMは関与しない」）。issued は成功した矩形を除いただけの今の値のままで、アプリは rc を受けて自分で COMMIT を呼び直す。WM からの再試行と PAINT の再発行は無い。COPY や確定の IO は装置の故障で、adapter は LOST になり以後の口が IO か STALE を返す。WM は故障のための状態を持たず、DRAW の隔離・新しい grant での再 COMMIT は行わない（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2）。copy_window は矩形ごとに、全部写すか何も写さないかのどちらか（4面は先読みの検証、packed の CPU 転送は失敗しない）。途中で止まるのは装置の故障だけで、その時は LOST で DRAW ごと使えない。copy_window が STALE を返した窓は、WM が unbind_window（欄30）で登録を外して bound=0 にし、PAINT/COMMIT を止めて本人を起こし、COMMIT は STALE を返す（§2.4 末尾と同じ扱い）。同じ a/ag のまま S だけが失効した時（本人が S を free した時など）は、27 は bound=1 を返し続け、その後で最初に欄29 を呼ぶ COMMIT のこの STALE で初めて bound=0 になる。可視の issued との交差が 0 件の COMMIT は欄29 を呼ばないので、検出せず bound=1 のまま。本人は 27→新 S→26→全面 PAINT で続ける。窓ごとの状態を kernel に問い合わせる口は持たない。4面への INDEX8 転送は全行を先読みし0..15を検証する。最終行に16なら INVAL、rows/dirty/確定は0件。kernel は形式を変換しない。窓の S の形式は bind の時に DRAW の transfer_fmt と同じ事を確かめ（違えば INVAL）、bind の後に形式がずれた窓の copy_window は STALE（詳細1 §2.4）。

WM 自身の描画（chrome・背景・カーソルなど）は、resident 表の submit で借用 DRAW へ書く。書いた範囲は WM の既存の damage の列が持つ（userland/gshell/src/wm.rs（queue_present・flush_present））。HAL の側に、WM の書込みを窓のコピーと分けて覚える記録は置かない。

WM の描画の確定は、damage の矩形ごとに present_draw（欄22）を呼ぶ。DRAW の dirty は実際に書いた画素なので、矩形の中の書いていない画素（透明な穴）は変わらない。present_draw が負 rc を返した時、WM はその damage を消さずに残す。WM は、窓の COPY が途中で止まった残りのための確定も記録も持たない（上のユーザー決定）。

親復帰の gfx_resume_parent が1を返し内部80の実復元 bit が立った場合だけ、WM が screen を取り直す（session_info→screen_surface）。取り直した a/ag を、各存続窓が BIND の時に控えた a/ag と比べる。同じなら bound=1 のままで、同 sid の issued を消し全面 PAINT を出す。この時 S の生存は確かめない。S だけが失効していた窓は、最初に欄29 を呼ぶ COMMIT の STALE で bound=0 になる（上の COMMIT の段）。違えば unbind_window（欄30）でその窓の登録を外して bound=0 にし、ID/owner/寸法/全面 damage を残して PAINT/COMMIT を止める。WM は bound を窓ごとに持ち、27で本人へ返す。kernel に窓ごとの状態を問い合わせる口は置かない。親や内部80の caller を client として lookup しない。「当人に未 bind の復帰待ち窓あり」を WAIT の即時復帰と derived_ready の両方に用いる。イベント0件でも client は27→現 a/ag に attach→bound=0 なら新 S→26→全面 PAINT。26失敗時は新 S を返してその rc をアプリへ返し、成功時だけ生きている旧 S を返す。fixture は入力/期限なしの park を両世代条件で往復し、同世代では26が0回、失効時は27→26の順で同じ ID/寸法に描けることを検査する。

### 2.5　色の貸出

session が N 色を所有する（色の表は adapter に 1 つ。詳細2 §2.6）。4面は16色・mask=0xFF7E、INDEX8 は256色・first=16/count=240、TrueColor は物理 N=0。範囲は first<=N かつ count<=N-first を先に検査。palette_get(a,0,0,NULL) は N、越境は出力不変 INVAL。非空の物理更新ができない mode は NOSYS。4面/可変 DAC は詳細1・2の実効 RGB、of_fb は要求 RGB、固定 CLUT への表示写像は提供者が管理する。旧 RGB444 は×17、読戻しは最寄り4bit。TrueColor の GX 番号色は既定論理256色（先頭16色は既定 RGB444×17、残り黒）。

7 の wire 三つ組は旧 GUI の RGB444 (sdk/include/os32/os32_gui_shared.h（GuiRgb・GUI_SYSTEM_PALETTE）) を継承し、各成分0..15を検証して×17で XRGB にする。7 は一要求16色まで、絶対 index の窓別要求記録（256 bit と色値、必要時確保）へ追記/上書きし、count=0 は全返却。貸出対象外・他人の focus 窓は要求を変えない。COMMIT/WAIT は要求・focus・有効窓・色値の差分がある時だけ pending を処理する。同じ要求で replace/再表示/通知は0。変更時は flush→現 N 色を複製→有効 A の保存元色を全て復元→この中間表から次の B の元色を別記録に控える→B の要求色を上書き→表の palette_replace(a,N,rgb) を一度呼ぶ。成功後だけ有効記録を B に交換し通知と PAINT。通知は既存の GUI_EV_PALETTE（kind 13、sub=active）で、旧有効窓へ 0、新有効窓へ 1 を送る（userland/gshell/src/lease.rs（reconcile））。B の返却でも同じ順序。失焦/破棄/mode/leave の前に旧 lease を解く。全画面への一時譲渡は親の lease を解かず、kernel が親の実効表を保存・復元し、WM が元色・有効窓・pending を resident に保持する。復帰後に返却し実効表が貸出前の元色へ戻ることを検査する。更新失敗は旧有効記録と pending をそのまま残す（次の WAIT/COMMIT が同じ処理を通る。再試行のための別の状態は持たない）。COMMIT は色更新の負 rc を先に返し COPY/present/issued 消費・通知は0。

可変 DAC の成分変換は q=(c*M+127)/255、実効=(q*255+M/2)/M の整数除算。M は4面15、PEGC/GF 255、Cirrus/Trident 63。fixture は実効丸めと of_fb の要求値を別々に検査する。全 enabled head の書込み、of_fb の確定画像の再表示、詳細5 の層の再表示まで完了した後に論理表を公開する。完了点はこの 1 つ。その前の失敗は、成功通知0・論理表と旧 lease を保持して IO を返し、adapter は LOST になる。先に書いた head の DAC は戻さない（詳細2 §2.6）。fixture は A/B が重なる場合、離れる場合、B 返却、後半 head の故障（IO・LOST・通知0）、of_fb の OSRI 表示中に部分確定→解除、末尾1色と末尾越え/W 周回をそれぞれ照合する。

## 3　旧入口の棚卸しと大きさ

以下の番号は sdk/kapi.json の api 配列の添字。各行の出所は schema の項目と基点で SDK/userland が当該欄を直接参照する各ファイルの先頭箇所。生成物は schema から更新する。上位ラッパと最終リンクの確認は §5 の R1 に含む。

|slot / 旧名（gfx_ 接頭辞）|直接参照（同一ファイルは最初の行）|後継|
|---|---|---|
|0 init (sdk/kapi.json（gfx_init）)|userland/diag/gfx200_test.c（main）、userland/diag/gfx2_i1.c（main）、userland/diag/gfx2_i2.c（main）、userland/diag/gfx2_i3.c（main）、userland/diag/gfx2_rh.c（main）、userland/diag/hal_test.c（main）、userland/diag/hwscroll_probe.c（probe_mode）、userland/diag/pegcchk.c（main）、userland/lib/gfx/libos32gfx_core.c（libos32gfx_init）、userland/ppc/dispprb.c（lifecycle）、userland/ppc/gfx2prob.c（drawing）、userland/ppc/surfprob.c（main）、userland/ppc/v89probe.c（main）|enter(0) で所有 GX|
|1 init_200 (sdk/kapi.json（gfx_init_200）)|userland/diag/gfx200_test.c（main）、userland/diag/gfx2_i2.c（GFX2_POOL_SYSMEM）、userland/diag/gfx_demo200.c（main）、userland/diag/hwscroll_probe.c（probe_mode）、userland/ppc/dispprb.c（present_probe）|200行の列挙→該当 mode を enter、後述の論理200行を代替|
|2 shutdown (sdk/kapi.json（gfx_shutdown）)|userland/diag/gfx200_test.c（main）、userland/diag/gfx2_i1.c（main）、userland/diag/gfx2_i2.c（main）、userland/diag/gfx2_i3.c（main）、userland/diag/gfx2_rh.c（main）、userland/diag/hal_test.c（main）、userland/diag/hwscroll_probe.c（main）、userland/diag/pegcchk.c（main）、userland/diag/shutdown_probe.c（main）、userland/gshell/src/lib.rs（switch_cui）、userland/lib/gfx/libos32gfx_core.c（libos32gfx_shutdown）、userland/ppc/dispprb.c（lifecycle）、userland/ppc/gfx2prob.c（GFX2_USE_SCANOUT）、userland/rust/hello_gfx/src/lib.rs（main）、userland/shell/shell.h（sh_pipe_free）|所有 GX の close→leave|
|3 present (sdk/kapi.json（gfx_present）)|userland/diag/pegcchk.c（main）、userland/ppc/dispprb.c（present_six）|present(NULL) で同期確定|
|82 hardware_scroll (sdk/kapi.json（gfx_hardware_scroll）)|userland/diag/hwscroll_probe.c（probe_mode）、userland/lib/tilemap/tilemap_bg.c（tilemap_scroll_hw）、userland/ppc/dispprb.c（present_probe）|本人面の重複対応 copy と露出行再描画、原点の循環は呼び手で保持|
|83 present_rect (sdk/kapi.json（gfx_present_rect）)|userland/diag/bench_scale2x/main.c（test_present_rect）、userland/diag/gfx2_i2.c（GFX2_POOL_SYSMEM）、userland/diag/gfx_demo200.c（main）、userland/ppc/dispprb.c（present_six）、userland/ppc/gfx2prob.c（drawing）|present(&r) で交差だけ確定|
|88 set_palette (sdk/kapi.json（gfx_set_palette）)|userland/diag/gfx200_test.c（main）、userland/diag/hwscroll_probe.c（probe_mode）、userland/gshell/src/wm.rs（install_system_palette）、userland/lib/gfx/draw/gfx_dump.c（gfx_load_vdp）、userland/lib/tilemap/tilemap_core.c（tilemap_set_palette）、userland/rust/gdi_test/src/lib.rs（main）|draw_palette、旧 RGB444 は×17|
|89 get_palette (sdk/kapi.json（gfx_get_palette）)|userland/gshell/src/wm.rs（save_palette）、userland/lib/gfx/draw/gfx_dump.c（gfx_screenshot）|palette_get で論理表取得|
|90 get_framebuffer (sdk/kapi.json（gfx_get_framebuffer）)|userland/diag/bench_scale2x/main.c（test_scale2x_to_bb）、userland/diag/pegcchk.c（main）、userland/lib/gfx/libos32gfx_core.c（gfx_refresh）、userland/ppc/dispprb.c（present_probe）、userland/ppc/gfx2prob.c（drawing）|画面は screen、CPU 操作は通常 S の lock または put/get|
|91 add_dirty_rect (sdk/kapi.json（gfx_add_dirty_rect）)|userland/diag/bench_scale2x/main.c（test_dirty_rect）、userland/diag/blit_test2.c（draw_fps）、userland/diag/gfx200_test.c（test_fps_benchmark）、userland/diag/hwscroll_probe.c（probe_mode）、userland/diag/rotate_test.c（draw_fps）、userland/gshell/src/wm.rs（queue_present）、userland/lib/gfx/draw/gfx_copy.c（gfx_copy_rect）、userland/lib/gfx/draw/gfx_draw.c（gfx_clear）、userland/lib/gfx/draw/gfx_dump.c（gfx_load_vdp）、userland/lib/gfx/draw/gfx_raster.c（gfx_present_with_raster）、userland/lib/gfx/draw/gfx_rotate.c（gfx_blit_affine）、userland/lib/gfx/draw/gfx_sprite.c（gfx_draw_sprite）、userland/lib/gfx/draw/gfx_surface.c（gfx_blit）、userland/lib/gfx/geom/gfx_circle.c（gfx_circle）、userland/lib/gfx/geom/gfx_fill.c（gfx_scanline_fill）、userland/lib/gfx/libos32gfx_core.c（gfx_present）、userland/lib/gfx/text/gfx_font.c（gfx_putchar）、userland/lib/gfx/text/gfx_kcg.c（direct_one）、userland/lib/tilemap/tilemap_compose.c（flush_drawn_dirty）、userland/ppc/dispprb.c（present_six）、userland/rust/gdi_test/src/fontbench.rs（run）、userland/rust/gdi_test/src/lib.rs（main）、userland/rust/hello_gfx/src/lib.rs（main）|実書込みの run_native/rows 通知へ統合、呼び手の手動 dirty 指定を削除|
|92 present_dirty (sdk/kapi.json（gfx_present_dirty）)|sdk/example/hello/main.c（main）、sdk/rust/os32api/src/lib.rs（present）、userland/diag/bench_scale2x/main.c（test_dirty_rect）、userland/diag/blit_test2.c（main）、userland/diag/gfx200_test.c（main）、userland/diag/gfx_demo200.c（main）、userland/diag/hwscroll_probe.c（probe_mode）、userland/diag/rotate_test.c（main）、userland/gshell/src/wm.rs（flush_present）、userland/lib/filer/filer_core.c（filer_open）、userland/lib/tilemap/tilemap_compose.c（tilemap_present）、userland/ppc/dispprb.c（present_six）、userland/rust/gdi_test/src/fontbench.rs（run）、userland/rust/gdi_test/src/lib.rs（main）、userland/rust/hello_gfx/src/lib.rs（main）|present(NULL)|
|93 present_nosync (sdk/kapi.json（gfx_present_nosync）)|userland/diag/gfx200_test.c（test_fps_benchmark）、userland/ppc/dispprb.c（present_six）|同期 present に統合|
|94 present_raster (sdk/kapi.json（gfx_present_raster）)|userland/lib/gfx/draw/gfx_raster.c（gfx_present_raster_only）、userland/ppc/dispprb.c（present_six）|下記の行別色画像合成へ|
|168 screen_info (sdk/kapi.json（gfx_screen_info）)|userland/diag/hal_test.c（main）、userland/diag/kapi_cost.c（main）、userland/diag/pegcchk.c（main）、userland/gshell/src/gserial.rs（execute）、userland/gshell/src/wm.rs（ScreenInfo）、userland/lib/gfx/libos32gfx_core.c（gfx_refresh）、userland/ppc/dispprb.c（present_probe）、userland/ppc/guiprob_exclusive.h（exclusive_trial）、userland/rust/libos32gui/src/gstate.rs（refresh_screen_info）|session_info＋screen の desc＋mode_get|
|169 hw_fill_rect (sdk/kapi.json（gfx_hw_fill_rect）)|userland/diag/hal_test.c（main）|fill（HW 適合は詳細3の実面判定）|
|170 hw_blit (sdk/kapi.json（gfx_hw_blit）)|userland/diag/hal_test.c（main）|copy（同一面重複も検査）|
|173 stats (sdk/kapi.json（gfx_stats）)|userland/diag/hal_test.c（main）、userland/gshell/src/gserial.rs（execute）、userland/gshell/src/handler.rs（op_stats）、userland/gshell/src/typical_ops.rs（stats）、userland/ppc/display_probe_stats.h（probe_stats_begin）、userland/rust/gdi_test/src/lib.rs（draw_stats）、userland/rust/libos32gui/src/draw.rs（try_stats）|製品の診断は gfxdiag の結果照合、既存観測専用項目は kdebug に移す|
|174 lease_palette (sdk/kapi.json（gfx_lease_palette）)|userland/gshell/src/lease.rs（apply）|WM op7→palette_replace の一括更新|
|192 screen_owner (sdk/kapi.json（gfx_screen_owner）)|userland/diag/shutdown_probe.c（main）、userland/gshell/src/fullscreen.rs（observe）、userland/gshell/src/input.rs（capture_keyboard_observed）、userland/gshell/src/multiapp.rs（fullscreen_restore_pending）、userland/ppc/dispprb.c（present_probe）|session_info.owner_app、WM の一回譲渡状態|
|242 surface_lease (sdk/kapi.json（gfx_surface_lease）)|userland/ppc/surfprob.c（main）|窓は本人 S/26、同 AS 全画面共有は borrow_display、raw の画面は screen_surface の role/権限照合|
|257 osri_show (sdk/kapi.json（gfx_osri_show）)|userland/ppc/dispprb.c（main）|slot358 osri_show、同じ path/duration|
|261 hw_submit (sdk/kapi.json（gfx_hw_submit）)|userland/lib/gfx/draw/gfx_cmd.c（gfx_flush）|GX queue→submit の done/fence、残部を明示処理|
|262 hw_get (sdk/kapi.json（gfx_hw_get）)|userland/lib/gfx/draw/gfx_cmd.c（gfx_cmd_get）|同期 get（READBACK）|

### ライブラリ固有の後継

|旧入口と根拠|新設 SDK/呼び手の動作|host の判定|
|---|---|---|
|gfx_blit_affine（userland/lib/gfx/draw/gfx_rotate.c（gfx_blit_affine））|新設 int gfx2_draw_affine(GXSurface *d,int cx,int cy,GXSurface *s,int angle,int scale,GXColor key)。angle は512分割、scale は8.8、0は INVAL。元の中心と宛先中心で逆写像し最近傍サンプル。元の範囲外と raw key は書かず、連続する不透明区間だけ put。重なる面は元を先に snapshot。|座標増分・色鍵・透明穴を旧 INDEX8 の既知配列と比較。|
|gfx_blit_rotated（userland/lib/gfx/draw/gfx_rotate.c（gfx_blit_rotated））|新設 int gfx2_draw_rotated(GXSurface *d,int cx,int cy,GXSurface *s,int angle)。affine の scale=256、旧番号色0透過を渡す。上記2口は SDK 関数で slot を消費しない。|非対称3×2入力を0/128/256方向・2倍・端 clip・透明穴・同面で照合。穴の既存 dirty も比べる。|
|gfx_init_200（sdk/kapi.json（gfx_init_200）、userland/diag/gfx200_test.c（main））|新設 int gfx2_draw_enter_200(GX **out,GXSurface **canvas)。640×200 の物理 mode が列挙されればそれを取得。非搭載時は preferred を取得し640×200の本人 S を返す。共通 helper が可視域へ整数最近傍で拡縮・present。論理入力座標は逆変換し、canvas の所有/解放方法は両経路とも同じ（本人 S、呼び手が free）。途中失敗は作成分を巻き戻す。|実 mode と固定 mode で先頭・199行目・左右端を照合。物理200行を要求する raw mode 選択は未列挙なら NOSYS。|
|gfx_raster_clear / gfx_raster_add（userland/lib/gfx/draw/gfx_raster.c（gfx_raster_clear・gfx_raster_add））|新設 SDK の行色リスト初期化/追記。入力は sdk/include/os32/os32_kapi_shared.h（GFX_Sprite・GFX_RasterPalTable） の開始行/番号/RGB444。開始行順・色範囲・個数を全件検証。対象は論理 INDEX8 元面、表は呼び手所有。|行0、境界の直前/直後、末尾、逆順/越境で出力不変。|
|gfx_present_raster_only（userland/lib/gfx/draw/gfx_raster.c（gfx_present_raster_only））、gfx_present_with_raster（userland/lib/gfx/draw/gfx_raster.c（gfx_present_with_raster））|新設 SDK の行別色合成は元の index 面を保持し、行ごとに色表を更新して画素を解決する。前者は前回確定した元画像＋新リスト、後者は flush 済みの新元画像＋リストを使う。TrueColor は各画素を pack、番号面は有効色表の最寄り番号（距離二乗、同距離は小番号）。描画先への書込み完了後だけ present、元画像の確定記録を交換。物理走査線での DAC 切替は PC-98 の既存機種専用経路に残る（sys/platform/pc98/video/gfx_vram.c（gfx_planar_present_raster）、起動時 sys/platform/pc98/boot_splash.c（boot_splash））。公開 SDK の結果は指定先形式の画像。同じ index の行別 RGB が物理色数を超える場合は、上の最寄り番号への丸めになる。これを SDK ヘッダの注釈に書く。|同番号2行の変色、旧元画像の保持、番号面の同距離、変換失敗時の未確定を照合。複数色の物理同時再現を番号面で保証しない。|

SDK の補助口は次の型を新設する。呼び手は旧 lib の暗黙の画面状態を渡さずに所有 GX と本人面を指定する。
```c
typedef struct GXRaster GXRaster; /* 呼び手ごとにリストと最後に確定した元画像を所有 */
int gfx2_draw_raster_open(GX *g,GXRaster **out);
int gfx2_draw_raster_clear(GXRaster *t);  /* リストだけ空にする */
int gfx2_draw_raster_add(GXRaster *t,int line,int index,GXColor rgb);
int gfx2_draw_raster_present(GXRaster *t,GXSurface *src); /* NULL=前回の元 */
int gfx2_draw_raster_close(GXRaster *t);
int gfx2_draw_present_200(GX *g,GXSurface *canvas);
```
raster は所有 GX の現 DRAW 用。src=NULL の初回は INVAL。add は ARGB 色を取り込み、旧リストの各成分は×17。open 時点の mode/世代を照合し、mode 変更後の旧リストは STALE。画像の行別適用前に全リストを検証する。200行の present は論理面全体を表示可能域いっぱいに写し、dest の座標から source を x*640/dw、y*200/dh の切捨てで選ぶ。

affine の実装は旧角度 LUT と整数の増分（userland/lib/gfx/draw/gfx_rotate.c（gfx_blit_affine））を使い、出力を左上(cx−w/2,cy−h/2)の元寸法 w×h に固定して宛先で clip する。増分 (2cos,2sin,−2sin,2cos)/scale は符号付きゼロ方向除算、元中心基準の8.8座標から画素番号へは算術右シフト8。回転・2倍・端 clip の golden は crop 周囲一周の番兵と dirty 不変も照合する。図形・文字・sprite・保存復元は userland/lib/gfx/libos32gfx.h（gfx_copy_rect・gfx_circle_thick・gfx_bezier2・gfx_scanline_fill） の高位演算を本人面の fill/line/mono/copy/get/put に組み直す。geometry/LUT の整数部は共用。font と tilemap の利用者にも明示的な宛先を渡す。同一 AS の全画面アプリが shlib の描画を併用するときは所有 GX を初期化呼出しで渡して borrow_display。別 AS の窓 client は INIT 応答の a に attach して窓→本人 S を保持する。borrow や GX のポインタを GUI wire に載せない。C/Rust と shlib で別の frame buffer グローバルに再 attach しない。

|像・所有者|概算と上限|
|---|---|
|共通 kernel 両像|session/WM/色を合わせ +3〜6 KiB（提供者分は詳細1・2）。復帰画像は必要時の pitch×高さ/head、旧参照保持で済むものは共有。MINIMAL は選択された提供者だけ。vmkernel.lz4 ≤508 KiB、FD 空き≥64 KiB、kdebug.bin image/mem 各≤256 KiB を最終像で確認。|
|両 SDK・resident・shlib|共通 archive +8〜16 KiB 目安、queue=64×80+8192=13,312 B/実体、色表最大1,024 B、借用は queue 増分0。窓 S は pitch×高さ、lease bitmap 32 B＋色最大1,024 B/要求窓。rollback 用色は一時表、同時有効 lease は1件。|
|gfxdiag|共通アプリ text 約3〜6 KiB、両通常像の /bin に GFX 宣言付きで収録。fixture と物理観測は host/kdebug/外部採取に置く。製品に測定器を加えない。|

## 4　ファイルごとの変更と段分け

下の新設 .c/.rs は作る半日〜1日の小段でビルド/モジュール一覧にも登録する。既存集約ファイルの変更は接続だけ。新規 kernel ソースは build/sources/ownership.mk と common.mk の実行集合、SDK は build/libs.mk と PPC の対応 archive、Rust は親 mod に同時追加する。

|段（依存）|ファイル・規模（行数概算）|
|---|---|
|順序 fixture（最初）|§5 冒頭の host fixture とその変異だけを登録し、正常例が通り変異が落ちることを確認する。製品の変更は K0a から始める。|
|K0a（順序 fixture 後）|実装済み（main）。sdk/kapi.json 354〜363 の追加10欄と版98、slot 274 (gfx2_submit) の入力の Rust *const 生成と型付き SDK 宣言、sdk/include/os32/os32_gfx2_draw.h と Rust 対応宣言。sys/kern/exec/shell_service.h/c と userland/gshell/src/ffi.rs に表の取得口・版・32欄。§2.1 の静的探針を両機種、shlib 探針を PC-98 の試験像に置いた。|
|K0b（K0a）|実装済み（main）。sys/hal/gfx/v2/session.c・session.h（譲渡・停止・親の復帰）、sys/hal/gfx/gfx_core.c（capture_parent・restore_parent・gfx_exit_stop・gfx_enter_for・gfx_leave_for）、sys/kern/exec/appslot.c（appslot_gfx_arm・appslot_gfx_commit）、exec_finish.inc と exec_schedule.inc（通常終了/park の kill）、lease.c（退出の取消）、shell_service.c（欄32 handoff_arm・欄33 head_info）。色表の全更新は詳細1が K1c-確定で実装する。設計より多い実装は末尾「シングルタスクの棚卸し」の候補に並べ、この段では直さない。|
|L0（K0a 後、結合は1〜3後）|実装済み（main）。userland/lib/gfx/v2/{context,surface,transfer,affine,raster,canvas200,queue,color}.c。queue.c は詳細3と共有し、詳細8の context と借用 GX はその実体を使う。両 SDK の高位 wrapper、build/libs.mk、programs.mk、ppc-user.mk の機種別（共有は PC-98 のみ） の最終リンクは結合の段で行う。|
|M2a（L0、詳細1〜3の受入後）|os32_gui_shared.h、gui/proto.rs 各約30行（版3、op 19/26/27、kind 17）。詳細1が K1c で供給する window_copy.c の BIND/COPY（欄28〜30）に WM handler を接続。userland/gshell/src/window_bind.rs 約100行新設（BIND の記録、27 の応答、復帰後の a/ag の比較、17 と reclaim_owner からの unbind_window）。wm.rs の描画と確定を resident 表の submit・present_draw へ移す。input.rs は提案/確定の配送、handler.rs、slot.rs、kbdnav.rs、multiapp.rs、scroll_op.rs を接続する。WM 表に欄は足さない。kernel の gui.c は 81 を今のまま保つ。|
|M2b（M2a）|同 gshell/src/lease.rs 約90行、fullscreen.rs/lib.rs 各約30行。持越しの GFX2-K0B-WM-MUTATIONS（reserve の BUSY の守り、child_exited の予約落とし、launch_returned の owner、fullscreen_restore_pending の awaiting の 4 変異）は、fullscreen.rs に手を入れるこの段が試験の差分で足す（K1c は gshell を変えない）。取得済みの子の 2 回目の gfx_init の文言と戻りは今のまま。userland/rust/libos32gui/src/app.rs（確定 Configure の配送）・window.rs/client.rs（C/Rust 共通 POLL の提案処理） 各約65行、gstate.rs/draw.rs/surface.rs/scroll.rs/shlib.rs と sdk/rust/os32api/src/gui/stub.rs は本人面・同じ表への接続各10〜40行。|
|M2c（利用操作の受入順）|§3の各 C/Rust 呼び手と lib/ui、tilemap、filer、md、gfx text/geom を利用機能単位で移す（各10〜80行）。diag/gfxdiag.c 新設約140行。既存の両機種の通常像組立と SDK 配布に共通 ELF を登録、各リンク map と像内実体を照合。|
|R1（最後、並列不可）|schema の23位置を gfx_reserved_番号 に改称、同型の i32(void) NOSYS target へ。予約口は引数/ポインタを読まず出力不変。旧 void のバイナリは世代検査で入口前に拒否。旧 C/Rust wrappers・旧 archive/ASM・import/export を外し、共用する算術/機種内描画は各持ち主へ残す。|

K0a/M2/6a/R1 の製品表・包装と import の照合は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1〜S-P-2。実行時の版の照合は既存の各 1 回を使い、足さない。exec の読み込み（sys/kern/exec/os32x_hdr.c（os32x_layout_check）の KAPI ABI 世代と shlib protocol）、shlib の登録（sys/kern/mm/shlib.c）、client の bind の export 版、GUI の INIT の arg。件数と順序は包装の時に mkshlib が確かめる。R1 は全移行後に schema→生成→両 CPU の OS32X 更新、PC-98 の shlib 再包装・loader 同期を行い、機能版も直前+1。R1 で KAPI ABI 世代を 3→4、shlib protocol を 2→3 に上げる。これで旧世代のバイナリは exec の読み込みで拒否される。移行中の gfx_osri_show と新358は同じ実 target。apps/game は H-7 の再開承認に従う。

## 5　受入項目 → 試験と変異

|受入（新設 fixture は該当段で登録）|合格条件 → 落とす変異|
|---|---|
|順序 + host の fixture の試験（最初の段）|同窓の確定 Configure A、異寸法の提案 B、A の旧 PAINT、別窓の通常イベントを同じ POLL に置く。B の応答19成功時に面・寸法が B に一致し、A の Configure/PAINT の配送数は各0、別窓は1。次に B の確定 Configure→B の全面 PAINT を各1回、新面と B の layout で受ける。短い out で B の直後に取得を区切る走行では、次回取得でも未読の旧 PAINT の配送は0。変異は同窓の旧 Configure または旧 PAINT を配送に残すもの、新 PAINT を新確定通知に先行させるものを個別に落とす。|
|K0a ABI|§2.1 の全境界で実呼出、354〜363の target、363 の有効 out は NOSYS で番兵不変、slot 274 (gfx2_submit) の const 入力を C/Rust で照合、非重複 out、80B Op 不変 → 値渡し欄順交換/戻り符号変更。 PowerMac の map で描画の静的リンクを確認。PC-98 の link map に実 loader が1本。PC-98 の ext2 root で同じ絶対パスを VFS open し、原本ありでは open 成功・GUI 単独依存子の入口/init/探針各1回、原本なしでは open が未検出・依存拒否・入口0回 → WITH_GUI 単独刻印／原本 CPU 不一致／PC-98 の起動時 shlib_init 除去。|
|K0b 譲渡|親 flush/unlock の各失敗で起動0、起動失敗・未取得終了後の次の子は拒否、対象子だけ旧 init/新 enter の一方一回 → exec_gen 照合または arm 消費を除去。取得前 park では予約と描画停止を保ち、再開後の旧 init が取得する → park で予約を取消／描画を再開。|
|K0b 切替|停止・bind・grant の故障を各 head に注入し §2.2 の grant/sid と実 scan/色を突合 → 物理復元を owner ビット更新だけに置換。 binding を持たない親は（標準4面の case 34。packed の模型の case 2・22 は明示の矩形の観測のまま、§2.2）、確定画像と異なる CLIENT の 2 画素（別の 32 画素の語。x=320 の未登録の変更と x=480 の登録済みの dirty、§2.2）を読む→次の旧 present で登録済みの側だけ表示、未登録の側は旧確定値 → CLIENT を確定画像に置換／dirty 引継ぎだけ除去。 標準4面の親復帰は原点0と非0で SAD/SL・DP/WP・物理行順と両ページの確定像、未確定 CLIENT と dirty の保持を照合 → 原点を戻さない／片ページだけ戻す／SAD のページを戻さない。 binding を持つ親は、全部確定してから譲り、head ごとの mode・色・DRAW の像が戻って画素番号は譲る前と同じ、標準4面の色は影の 16 色、dirty は空（head 0 の 4面の親は K1c・K1a、head ごとの復帰は K1b-核から）。親の復帰の途中の失敗は、その時までに作った binding の解放（bind の失敗は0回、bind の後の確定の失敗は1回。どちらも装置の故障でない負 rc を入れた時の数で、装置の故障は LOST・LOST_HELD の既定の規則のまま）・IO・grant なし・console の枝（詳細1 §5 R、詳細2 §5） → bind より先に grant を開く／head 0 だけ戻す。 WM の全部の確定を失敗させると arm 0回・子の起動0件 → 確定の前に arm する／確定の失敗の後に起動する。 Ra266 の route で cell の確かめだけ失敗させると、route の戻りは負で console は閉じる（詳細1 §5 R。2026-12-08 の決定で、CUI の leave の戻りは今のまま変えず、route の口を直に呼んで照合する） → console_safe を落とさない。<br>実 provider の 2 画素の照合は K1c と機種 provider の結合後に行う（PM 決定 2026-12-05、段の順と詳細1 §4・詳細2 §4 の割り当てに合わせる）。|
|K0b 終了|明示 leave、正常、STOP、fault、INIT なし、窓のみの各出口で AS の解放1回、親復元1回、子資源回収を照合。親再始動不能では gui_display_failed が slot 不要の登録済み内部 WM callback で CUI へ切替え、USER op66 は通常の本人検査を通す。fixture は slot なしの故障→CUI と同条件の USER 拒否を別々に検査 → drain 前に AS 解放/WM から再 init。 通常終了・park STOP とも旧 shutdown 相当の面取消を通し、最後の RW DISPLAY token の成功取消1・旧 hook 0・親復元1。全取消に残した RW token でも同じ回数を照合。旧 head 転送0・dirty 増加0 → 面単位だけ通常 release／退出時の旧 bridge_end 残置。[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2 に対し、別 AS の PD からの park STOP→master 入口で解除・AS 解放各1回 → 旧 PD で解除。停止の IO（装置の故障）では adapter が LOST、当人の GART 面と AS の解放は0 → 故障の後に解放する。シェルの close→正常終了と未 close→fault/abort は各 CUI 復元1 → 最終 lease の旧 hook 残置／gui_owner_exit の gfx_shutdown 残置。|
|L0 文脈|resident の create/lock/PUT/GET/check_actual/fence が service 表、USER G は本人 AS。mode 切替後の旧 screen は STALE。所有 close 成功で画面ポインタの使用を終了し、生きている借用 GX の操作は STALE、借り手は close できる（PM 決定 2026-12-05）。leave が IO の close は IO を返して 1 回で終わり、借用は STALE、leave は通算1回。2枚目の候補の設定後に session_info を IO とし、借用・旧 screen は STALE。head_info が成功した後の session_info の失敗では旧候補を先に返し、head_info 自体の失敗では旧・新候補を leave の後に各1回返す。両方の枝で owner は STALE、追加の create は 0 回（§2.3、詳細2 §2.5。今の gfx2_draw_l0 の case 8 と変異 gfx2_draw_l0_drop_pending は L0 の結合の段でこれに合わせる）。借用 close 後に所有者が続行 → USER wrapper 混入/借用 close に leave。 通常2 mode の異寸法往復・専有400/200往復、PC-98 の標準4面で初回の enter→screen(DRAW)→SDK の mode で 400→200。head_info の scanout_sid は非零で DISPLAY の alias の sid と同じ、mode_set は成功、200 行の新 DRAW を取得。確保失敗（bind の確保を含む。物理の設定の前）の旧 mode/画素/色と候補参照、負 rc の後の screen_surface(DRAW) の呼出し0、flush が STALE で続く unlock・free も STALE を返す close が leave まで進んで leave は1回、leave が IO の close は候補の free を1回呼び、面は CLOSING・戻りは 0・backing の解放0（scan の参照が残る間）、mode_set の後に世代が変わっていれば head_info の呼出し0・free 0 を照合 → 非零 pool の mode に旧 sid を渡す／scan 中の候補を先に解放／固定 scan の head_info が 0 を返す。 of_fb で文字コンソールを開かない初回の enter の直後は、DISPLAY の alias があっても head_info の scanout_sid は今の 0（§2.3 の③。確かめる段は詳細1 §5 の M 列挙の行で、host の模型が K1c-登録、実機が K1b の of_fb の段） → 印の無い head に DISPLAY の sid を返す。 of_fb の要求 id=1 を INDEX8 の列挙位置0で解決し、固定 mode を USER/WM から各々設定し、SYSMEM INDEX8 の参照・firmware FB の確定画素・切離し後の返却を照合 → 候補を VRAM 固定／mode_get の第4引数に要求 ID を渡す。 [境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1 は Trident の INDEX8 起動から RGB565 ID を USER/WM ともに現表示 sid で設定し、固定 scan の確保・返却は0回（PM 決定 2026-12-05） → 固定 packed で候補を作る／ shim を現 mode の1 bit に戻す。|
|L0 queue|64/65命令と8192/8193Bの先行 flush、get 同期、部分発行/失敗 fence の再送0 → done を0に戻す/失敗対象を queue に残して次回 flush に再送/fence=0 を失敗扱い/入力のポインタを保存。 等価 SW なし→空 flush→新命令 → 後続を残す。16色表外の番号16に最短 RGB を置く host pack_n → 色数を256固定。|
|M2 wire|INIT 0/2→VERSION、op ごとに slot の持ち主、未知 op、内部80拒否、6/32/33 NOSYS を両 endian で照合 → 割当後に版検査/32再利用。 81 は既存の epoch の検査のまま、正 epoch で一度成功し誤 epoch は拒否 → epoch の消費を外す。|
|M2 BIND|本人の S で 26 が成功（正常系）。両世代、fmt/寸法を各一つ崩す。他人の窓への 26・19 は今の INVAL で、欄28 の呼出し0。resize 失敗は旧 issued/面、成功は client が旧 S を一度返す → 交換前に旧面を落とす。 最大化/復帰の NOSPC→同じ操作を再試行、期限なし WAIT とリング満杯後に sub=1 一度→19成功後 sub=0 一度 → maximized 先行更新／append 失敗で配送済みにする。 park 中に A をリングへ配送し、同寸法・別外形の B を次案へ置く。A の19は A の3項目だけを確定。別走行で A を未読のまま POLL→保持、消費して19なし→次 POLL で取り下げ→B の19が B を確定。C/Rust とも overflow＋raw＋提案 A の同一バッチで各 callback に同寸法の自発 resize を要求させ、最初の19が A の内部応答であることを照合。別走行で候補 NOSPC の後、旧外形/maximized/restore 不変と RESIZE_FAILED 1件、次の本人 POLL で A 取下げ → on_raw/on_overflow を先に配送／NOSPC で外形を先に変える。確定 pending が一度も立たない次案も満杯解除後一度届く → 配送済み案を上書き／POLL の候補を確定 pending だけに戻す。 直接取得も共通 POLL を通し、片窓 NOSPC の負 rc と ID、別窓の通常イベントを C/Rust とも各1件 → 単一の負 rc で POLL を終了／手動 head 更新に戻す。|
|M2 復帰|子の間に adapter の世代を進めて a/ag が変わる復帰。窓が再 BIND する前の画面が、譲る直前の画面と窓の client の画素まで全画素で一致 → 復帰の後に全面を下地で塗る。 WM が起動で DRAW を取った直後に窓を 1 つ開き、その窓が client の一部だけを COMMIT した状態で全画面の子を起動→復帰。譲る直前の画面の採取と復帰の後の画面が全画素で一致 → 最初の描画で全面を塗らない（窓の外形を抜く）／全部の確定を dirty の合成だけにして最初の全面の合成を外す。 同世代では同じ S に全面 PAINT、失効では無入力・期限なしの park から27→26へ → derived_ready と WAIT 即時の各条件を個別除去。 保存 ag の不一致→27 の bound=0 → 保存 ag の比較を外す。 別 AS の2窓で片方だけ面が失効→その窓の COMMIT が STALE、次の27が bound=0、他方の窓は存続。 窓だけの子の内部80で他窓の bound/issued 不変 → 戻り0にも実復元 bit を立てる。|
|M2 COMMIT/SCROLL|重なる2窓、native COPY と rows で front・backing・issued を別々に照合、SCROLL は露出分 PAINT → 遮蔽除外を削る/issued 全消去/別人を通常 submit で許す。 4面転送の最終行に16で書込み0 → 最終行の事前検査を省く。2番目の矩形の copy_window を装置の故障でない負 rc にし、COMMIT がその rc を返す。1番目だけが確定済みで issued から除かれ、残りは転送0・確定0、WM の damage と PAINT の発行は増えない。アプリが COMMIT を呼び直すと残りが確定 → 失敗分の issued を消す／WM が残りを自分で確定する。 WM の damage に透明穴付き MONO を置き、確定後も穴の画素と dirty が変わらない → 矩形の全面を dirty にする。 82 を負 rc にし、client の 5→PAINT→4 で移動域が描き直る → client の 5 を除く。owner 回収では窓破棄が slot 返却に先行 → 順を逆にする。|
|M2 色|重複/離れた lease、末尾1色/越境/周回、of_fb の OSRI 解除後の保存画素 → A復元前に B 元色を採取/失敗前に通知。 2 つ目の head の更新の故障は IO・adapter は LOST・通知0・論理表と lease は旧のまま（詳細2 §5） → 1 つ目の成功で通知する。|
|M2 SDK 固有操作|§3 の回転/affine/論理200行/ラスタを共通入力で確定画素と照合 → LUT の符号反転/最終行除外/開始行の反映を一行遅らせる。|
|両像 GUI|通常像で窓作成→PAINT→部分 COMMIT→resize→STOP と単独全画面→CUI。PC-9821/PPC で同じ操作・通知・終了結果 → 一方の包装から GFX 宣言を除去。|
|両像 gfxdiag owner|親 enter→中央2×2 R と周囲を物理色 A で確定→R と隣接1画素に異色 B を描き flush のみ→exec_run（sdk/kapi.json（exec_run））で別 ID の owner-child に a/head/R を数値で渡す。子は enter せず raw present と present_draw に同じ R を渡す。present_draw は別 owner で BUSY。raw present は今の grant の判定のまま（owner は照合しない。PC-98 の CUI で grant が通れば 0・表示不変、通らなければ BUSY。詳細1 §5 P）。どちらでも実 scan の R は A のまま。親は exec_last_result（sdk/kapi.json（exec_last_result）、既存の子検査 userland/diag/gfx2_i1.c（child））の正常/0 と実 scan R=A を照合→同 R を親 present_draw→fence 完了→R=B/周囲=A→leave/CUI。host は plane/VRAM/firmware FB、guest は検査用 kdebug または二時点の外部画面採取。→ 子の present_draw の owner 検査除去、親の転送除去、部分を全面にする変異を別々に実行。|
|両像 gfxdiag display/surface/mode/rotate|無引数=display、表示は部分確定、surface は作成→put/get→free、mode は列挙/有効 mode 往復、rotate は非対称入力の確定画素。OK は「gfxdiag 項目 OK」/0、FAIL と rc/1、未知引数 usage/2。PPC は保護行外を使用。→ 一像だけ収録除外/rotate のキーを上書き。|
|R1 引退|23名のソース参照・生成表・Rust FFI・shlib import/export・両像 map を照合し現役呼出0。両 CPU clean→all、旧世代 OS32X と PC-98 の旧 shlib はロード時拒否、現世代から全予約番号で NOSYS。→ 旧 target 1件残置/旧世代を許可。|

## 6　既存検査と固定

|段|触る検査と基準|
|---|---|
|K0a/R1|kapi_sync、kapi_abi、gfx2_abi、gfx2_kapi_guard。tests/registry.toml（kapi_sync・gfx2_abi・gfx2_kapi_guard） の生成表、extent、予約フィールドを確認。23番号は schema 配列位置を固定し、旧関数名を期待する箇所だけ R1 で置換。|
|K0b|appslot_policy、gfx2_alias_owner、gfx2_owner_release、gfx2_quiesce、gfx2_quarantine_owner、gfx2_rebind、gfx2_scan_release、gfx2_modeset_failure。tests/gfx/gfx2_owner_release.py（verify） は teardown 関数抽出、tests/registry.toml（gfx2_owner_release） は旧解放行を変異の目印にする。退出経路の結合後も実 AS と参照の順序を壊す変異に付け替える。|
|L0|gfx2_gart_visible、gfx2_backing_submit、gfx2_staging_failure、gfx2_lost、gfx2_pattern、gfx2_user_color。tests/registry.toml（gfx2_user_color） の距離二乗と同距離最小番号を維持。SDK の新実面 queue/転送も入力に追加。|
|M2|gshell_excl、gfx2_final_i1/i2/i3、gfx2_module_abi/text、kdebug_display。tests/registry.toml（gfx2_final_i1・gfx2_final_i3・gfx2_module_abi・gfx2_module_text・gshell_excl・kdebug_display） の roster/strong target、module 版と text 所属、製品像の観測分離を維持。tests/support/gfx2_final.py（input_sections・validate・verify） の map と provider 表は対象リンクと一緒に更新。|
|K0b 起動|input_exec_entry（tests/registry.toml（input_exec_entry））の entry_commit/schedule/finish を入力に残す。premature_retire・premature_av と park/親文脈の変異を結合後も同じ失敗点で検出。|
|K0a/K0b/M2 文脈|wm_ime_guard（tests/registry.toml（wm_ime_guard））は ShellService 宣言と gui.c を入力とし、ime_ignore_owner・ime_ignore_syscall・ime_allow_any_reset を保持。内部通知の分岐変更後も USER 経由の拒否を確認。|
|全段|最終変更の入力と tests/registry.toml の sources/変異 target を突合し該当全件、変更/新設検査は --mutate、src_owner/build_sources/include_layers/link_layers、共通変更は ppc_common_compile、両機種 make all。ABI 変更は clean から。検査の basis は確定設計へ結ぶ。|

## 既存の直し (台帳の候補)

- Trident の v1 shim が現 mode の形式しか列挙対象にしない欠けを [境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1 に合わせる（sys/hal/gfx/v2/enum.c、v1_shim.c）。L0 文脈の fixture で独立に確認できる。

## 段 0 への問い

0 件。

## SHARED への問い

0 件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- S-O-3 の detach の戻り値・移管回数は、2026-12-06 の棚卸しで本文から外した（末尾の節）。
- P2・§2.4「GUI protocol 3 と窓」／§5・fixture の行の追加。短い out で窓1の交換後、未読の旧 PAINT の直後に窓2の配送済み提案が残るケースを置き、次の POLL で窓2の提案が取り下げられず応答19が一度通ることを照合する → 旧 PAINT の削除でリングを詰め、窓2の記録位置を更新しない変異を落とす。

**ユーザーの選択の反映 (2026-12-05)**　PowerMac は静的リンクで値渡しを確かめる。PowerMac の shlib 立ち上げは arch 拡張として HAL 中心期の後に送る。

## シングルタスクの棚卸し (2026-12-06)
ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。本文は書き換え済み。

| 節 | 削った物 | 代わりに足りる物 |
|---|---|---|
| §2.1 | WM 表の利用者が欄ごとに size を確かめ直す事 (T1)。thunk ごとの shell text・service 世代・handler/pump 文脈の確かめ (T3)。 | 取得口 gfx_table_get(version, required) の 1 回。WM は取得口を通れた事。 |
| §2.2 | arm 中に親の受付を閉じる kernel の状態 (T7)。gfx_exit_detach の keep_as と gfx_quarantine_take_as (退出記録への held AS の移管) (T6・T7)。unmap の失敗の後の隔離の記録・再解除・再結線0の照合 (T6・T8)。停止未確認の時の「退出記録」。 | WM が自分から描かない事。実装済みの gfx_exit_stop と gfx_resume_parent の 2 口。unmap の失敗と stop の IO は IO を返して面・PFN・AS を解放せずに残す（実装済みの held_as・GFX2_SF_KEEP が再利用と AS の解放を止める）。装置の故障は adapter の LOST。 |
| §2.2 | 取得前 park の待ちへの期限・取消・再開の状態 (足されていないことを明記)。 | ユーザー決定どおり WM は止まったまま。 |
| §2.3 | SDK が呼出しのたび・待ちの前後に登録と世代を照合し直す事 (T3・T4)。mode の再取得失敗の後、次の mode で候補を返し直す経路 (T6)。停止不能の候補の「隔離」。 | kernel の各口の入口の STALE の 1 回。候補は close の leave の後に返す。LOST の時は free しない。leave が IO の時の free は CLOSING で保留される。 |
| §2.4 | op ごとのヘッダ版の再検査と、版拒否・版回復の経路 (T8)。27 の「復帰途中 BUSY」(T7)。81 の slot・版・身元の照合と WM の callback、欄36 register_slot_check (T3)。82 の再描画待ちの記録・5 の再試行・82 を再送しない状態 (T7)。 | 版は INIT の 1 回。slot は kernel が渡す呼び手の ID で引く。81 は今の exec_trim_done の epoch 検査。82 の失敗は client の 5 を 1 回。 |
| §2.4 | resize の失敗の後に自発 19 を BUSY で止める保留と、受領前の 19 の BUSY (T7)。 | 提案と寸法が合う 19 だけを応答として扱い、ほかは通常の自発 resize。 |
| §2.4 | COPY の IO の後の DRAW の隔離と新しい grant での再 COMMIT (T6)。HAL の「通常 WM の未確定区間」の記録、欄34 present_wm_writes、範囲不明 IO の DRAW の隔離 (T6・T7)。欄35 bind_status と kernel での app_id/exec_gen/AS・slot・面世代の再照合、「grant 未復帰は BUSY」(T3・T4・T7)。 | adapter の LOST で口が IO か STALE を返す。WM の既存の damage の列と present_draw。窓の存続は WM が a/ag を比べ、面の失効は copy_window の STALE で分かる。 |
| §2.5 | 破棄の途中失敗の記録の保持、更新失敗の再試行の状態 (T7)。 | pending が残るので次の WAIT/COMMIT が同じ処理を通る。 |
| §4・§5 | 上の削除に対応する段の作業と受入 (wm_caller.c、81 の照合、版拒否後の回復、NOSPC の保留、停止故障後の held の移管と再結線0、旧 WM への版3)。実行時の版・件数の多重の照合 (T8)。 | exec の読み込み・shlib の登録・client の bind・INIT の各 1 回。件数と順序は包装の時の mkshlib。 |

### 埋めた欠け

- §2.3・§5（2026-12-06、K1c の再開 26 の停止）: head_info が DISPLAY の alias の sid を返す条件が「head の scan_sid が 0」だけで、候補面方式の GF・of_fb にも掛かる書き方だった（PowerMac で文字コンソールを開かない初回の enter の scanout_sid が、今の 0 から DISPLAY の sid に変わる）→ 固定 scan の head（標準4面・PEGC・Cirrus・Trident）だけに限り、GF・of_fb は今の 0 のまま（PM 決定、今のコードの動きを変えない方）。見分けは struct gfx_provider の fixed_scan の 1 欄で、今ある欄では PEGC と of_fb が分かれない。scan_pool の担当は K1b-核のまま。受入は詳細1 §5 の M 列挙の行。
- §2.2・§2.3・§4・§5（2026-12-06、K1c の洗い出し 35 件。詳細1 の同じ日の項目と同じ基準）: 欄31 の入口の本体は display.c で、thunk は count を N と比べない。thunk に差し替えた欄は呼出しの位置で戻りが変わらないので、gfx2_draw_abi は欄2 で登録の状態と出力を、欄 25 で予約の文脈ごとの rc を照合する（K1c-登録）。raw 親の 2 画素は別の 32 画素の語（x=320 と x=480）で、隣り合う画素の確定は DRAW の受入。親の復帰の失敗の解放の回数は装置の故障でない注入の値。DRAW の sid の mode_set の INVAL は OK の間。持越しの WM の 4 変異は M2b。M2 COMMIT の呼び直しの受入は装置の故障でない負 rc。
- §2.3・§2.4（2026-12-06 の総点検、詳細1 と同じ基準）: 他人の窓の戻りは owned_index の今の INVAL（BUSY と書いていた）、submit の範囲の検査と unlock は今のコードのままで変える所が無い、gfx2_caller_get の呼び元の数（13 と書いていた。実物は 11）を外した、fault kill で thunk から戻らない時の欄の戻しは ring3_context_clear の 1 行（sol の照合で、syscall の入口から移した）、4面の WM の alias の lock は今の INVAL。
- §2.3・§5（K1c の範囲を絞った 2026-12-06）: packed の bind と head ごとの親の復帰は K1b-核（詳細2 §4）。この文書の K1c の行（WM の表の thunk、357、window_copy.c）は共通の核で、範囲は変わらない。WM が packed の機種で DRAW を取れるのは K1b の後。
- §2.3（sol の照合の直し 2026-12-06）: WM の欄19・22 が既存の context を通れる理由が無かった → 呼び手の分け目は gfx2_caller_get の 1 か所で、context は出所を見ない。欄19 の thunk は生成 wrapper を通らない。
- §2.2・§5（K1c の停止 2026-12-06（4 回目）の直し）: binding を持つ親の復帰の順の書き方が詳細1・2 と違っていた（bind の後に色）→ 全 head の mode → 色 → bind・書戻し・確定に揃えた。4面の復帰の直後は DP=1/WP=0。受入の「bind の失敗は作った binding の解放」を、失敗の所ごとの回数に分けた。
- §2.2・§2.3・§2.4（K1c の総点検 2026-12-06）: WM の G 作成の戻りを既存の INVAL に、AS の無い呼び手の alias の lock と DRAW の lock は NOSYS、WM の面の片付けの段（M2a）、窓 COPY の形式の変換を外した。
- §2.3・§2.4（K1c の停止 2026-12-06 の直し）: 初回の op 26 で窓の持ち主を欄28 に渡す方法が無かった → 渡さない。窓の持ち主の照合は WM の owned_index の 1 回で足り、kernel の bind_window は S の持ち主を誰とも比べない。
- §2.4（同上）: BIND 台帳の「保持」「参照」の実体が無かった → 参照は数えない。行に sid を控え、copy_window が毎回引き直す。26 と 19 の区別は WM の bound、持ち主の終了の行の片付けは WM の reclaim_owner。
- §2.2: 親の復帰の退避と復元の持ち主・手順が無かった → 持ち主は gfx_core.c の capture_parent・restore_parent、退避する物と復元の 6 手順 (旧原点・表示ページ・SAD のページを含む) を書き、式は詳細1 §2.3 に結んだ。§5 K0b 切替に原点0・非0の受入を足した。
- §2.2: 解放前の C 境界が実装に無い口 (gfx_exit_detach・gfx_quarantine_take_as) だった → 実装済みの gfx_exit_stop・gfx_resume_parent と exec の退出の順 (4 手順)、park の kill を master PD の入口へ回す手順に書き換えた。
- §2.4: COMMIT の手順と持ち主が S-C-2 への参照だけだった → WM の op_commit の 5 手順、負 rc の時に止めて返す事、issued の残し方を書いた。
- §2.4: WM 自身の描画の確定の持ち主が HAL か WM か分かれていた → WM の damage の列と present_draw に決めた。
- §2.2・§2.3（sol のレビュー r4 の直し）: 全面を塗るのは空の DRAW を得た時だけで、親の復帰では戻された DRAW を引き継ぐ。新しい thunk は取得口の 1 回の照合と固定の WM の呼び手で揃え、文脈ごとの確かめを足さない。欄 25〜27 は 5d。固定 scan の head_info の接続は K1c-登録。leave が IO の後の free は CLOSING。
- §2.3: WM の表の予約の欄を、どの段が何に差し替えるかが無かった（K1c の実装者が欄 8・22 などで止まる所）→ 欄ごとの担当・それまでの戻り・実体の表と、thunk の 1 つの形（HAL の 1 欄に固定の WM の呼び手を置く）を書いた。
- §2.2・§2.3（sol のレビュー r3 の直し）: 譲る時に DRAW が WM の全面を持つ順（空の DRAW を得た時に全面を塗って composite_full）。所有 close は flush が STALE・IO の後、unlock・free の負 rc でも leave まで進む。所有 mode は世代（gfx2_adapter_gen）を見てから head_info。scan_pool=0 に渡す sid は表示 sid の 1 つの規則。session_info と WM の表の欄2・4 の担当は K1c-登録。
- §2.2〜§2.4（sol のレビュー r2 の直しとユーザー決定 3 件、2026-12-06）: 全画面起動の前に WM が全部確定する順と持ち主（fullscreen.rs の reserve、M2）。COMMIT が途中で止まった残りに WM は関与しない。所有 mode の負 rc の扱い（screen_surface(DRAW) を呼ばず、adapter_gen で拒否と LOST を分ける）。close は flush が STALE・IO でも leave まで進み、leave が IO なら scan 中の候補を free しない（r2 の時点の記録。現行は §2.3 の close の行: 公開の free を 1 回呼び、scan 中なら CLOSING・0）。
- §2.4: 全画面からの復帰の後、窓の BIND が生きているかを誰が決めるか → WM が a/ag を比べて bound を持つ。面だけの失効は copy_window の STALE で bound=0 にする。窓の持ち主の照合は WM の owned_index の 1 回。
- §2.2・§2.3: binding を持つ親の退避と復帰（詳細1・2 §2.1）、mode_set の結果ごとの候補の返し方（規則 1 つ、表は詳細2 §2.5）、空の queue の flush と LOST の後の口の戻り。
- §2.5: 複数 head の色の更新の完了点（1 つ）と、後半の故障の戻り（IO・LOST・通知0、復元なし）。詳細2 §2.6 と揃えた。
- §2.4: 82 と S の移動が失敗した後の扱い → client が op5 を 1 回出して元の rc を返す。
- §2.5: 色の「通知」の中身が無かった → 既存の GUI_EV_PALETTE (kind 13、sub=active) を旧有効窓へ 0、新有効窓へ 1。
- §3: 行別色の量子化を「明示する」とだけあった → 最寄り番号への丸めと決め、SDK ヘッダの注釈に書く。
- §4: R1 で上げる番号が S-P-1 への参照だけだった → KAPI ABI 世代 3→4、shlib protocol 2→3、機能版 +1 を本文に書いた。M2a は WM 表に欄を足さない。

### 実装済みで設計より多い所 (後で削る候補)
コードと試験はこの棚卸しでは直していない。
- sys/kern/exec/shell_service.c の wm_context: 各 thunk (wm_display_enter・wm_display_leave・wm_handoff_arm・wm_head_info・wm_extended・wm_ext_caps・wm_reserved) の呼び手の確かめ。取得口 shell_gfx_table_get の 1 回で足りる。check gfx2_draw_abi の変異 gfx2_wm_handler_text_pc98・gfx2_wm_handler_text_powermac・gfx2_wm_no_generation・gfx2_wm_retired・gfx2_wm_normal_no_text・gfx2_wm_normal_no_context。
- sys/kern/exec/exec_finish.inc の held_exits・exec_drain_held と struct addrspace の exit_next、sys/hal/gfx/v2/lock.c の gfx2_unlock の「非公開 alias を旧 sid で解除し直す」枝: 失敗した解除を master の入口でやり直す経路だけ。残すだけで足りる。check gfx2_session_exit の変異 gfx2_exit_never_drains。sys/hal/gfx/v2/owner_release.c の held_as・GFX2_SF_KEEP・retain_surface は候補にしない。unmap が失敗した面の再利用と AS の解放を止める物で、期待「unmap 故障では AS と staging 保持」と一緒に残す。
- userland/lib/gfx/v2/queue.c の gx_wait_prior・gx_flush_prior: 待ち・照会の前後の registration の繰り返し (持ち主は S-Q-2、詳細3)。check gfx2_draw_l0 の変異 gfx2_draw_l0_query_gen。
- userland/lib/gfx/v2/context.c の gx_enter_wm: 取得口の後の version・size の再確認。同 retire_candidates は §2.3 の規則（scan に載っていない候補を返す）と合うので残す。pending_candidate を次の mode の入口で返し直す枝だけが候補（変異 gfx2_draw_l0_drop_pending は、scan 中の候補を close の leave の後に返す期待に付け替えてから外す）。
- userland/lib/gfx/v2/context.c の所有 close: leave が IO の後に記録を残して再 close を受ける枝と、変異 gfx2_draw_l0_repeat_leave。
- sys/kern/exec/shell_service.c の wm_head_info・shell_gfx_table_get の copy_to_caller: TRUSTED のコピーの番地の検査。
