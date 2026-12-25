# 詳細8 確定稿（全体レビュー反映）　WM・描画ライブラリの移行と旧 KAPI の引退

> 出所: gfx-lib2 の d8/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-16)** — 2026-12-05 の版が確定 (fixture 先行) (境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。 2026-12-06 にユーザー指示でシングルタスクの棚卸しをして本文を書き換えた（末尾の節）。2026-12-11 に、K1c・K1a・K1b・L0・詳細3 の段 A と B-1 が入った後の main（713df4ef5）に合わせて、段 M2・R1 を埋め直した（§2.6 と末尾の「今の main への埋め直し」）。承認と確定は 2026-12-05 の版に対する物。2026-12-06 の版は sol のレビュー r1〜r4（要修正）の直しと同じ日のユーザー決定 3 件を反映した物。M2・R1 の埋め直しは確定 (2026-12-11、sol 照合 4 回、ユーザー決定で 4 回目と op 19)。 2026-12-16 に PC-98 の旧描画機能の後継を §3 に追記し、§4 の R1-1 の前に L1・L2 を追加した。 R1 は 2026-12-16 に確定 (sol r3 Approve)。
基点 main 3e9748338。

## r5→r6 の変更

- 退出・表示の予約、呼出文脈、mode ID、GX の待ち、窓 COPY、製品包装の契約を [境目の表 v4](GFX_LIB2_SHARED.md) の行に集約した。
- 同一 POLL の面交換を最初の host fixture と変異にした。C/Rust の窓別失敗通知と手動 POLL の移行先を定めた。
- K0a の両機種の試験媒体と原本の比較条件を定め、Trident shim の欠けを台帳候補にした。

[段0](GFX_LIB2_DESIGN.md) A/B/C を採用する。完了条件は両像の同一利用者手順、旧描画23口の現役呼出ゼロ、現世代の全再構築、§5 の正常系・失敗系・変異の完走。R1 は詳細1〜7と全呼び手の受入後に行う。本稿に記す試験は実装段の合格条件である。

## 1　実物の確認

|境目|基点の根拠と実装で変える点|
|---|---|
|所有・貸出|sys/kern/exec/appslot.c（appslot_trim_epoch・appslot_gfx_claim_check・appslot_gfx_claim・appslot_gfx_resource_snapshot・appslot_gfx_owner_exit_if） の claim 判定・owner 更新・資源世代。判定引数は GUI 状態、caller、CPL、宣言。親の譲渡と子の exec 世代は引数にない。sys/kern/exec/exec_entry_commit.inc（exec_enter_prepared） は準備済み子と launcher と両世代を扱う。|
|WM 往復|userland/gshell/src/fullscreen.rs（palette・arm・observe） は48Bの色と arm を resident に保持。userland/gshell/src/lib.rs（main・run_program・restore_screen・after_exec・switch_cui） の初期化・起動・復帰経路を区別する。旧復帰には再 init がある。分類は userland/gshell/src/os32x.rs（classify・classify_path） の CUI 優先を保つ。|
|終了|sys/kern/exec/exec_finish.inc（exec_teardown_app・exec_notify_owned・exec_finish） の AS 解放・通知・正常/異常の枝、sys/kern/exec/exec_schedule.inc（exec_kill_one） の park 済み STOP。sys/kern/gui.c（gui_call・gui_owner_exit） は USER 呼出・内部終了・trim の分岐。|
|resident|sys/kern/exec/shell_service.c（shell_plain_context・shell_read_context・shell_service_publish・shell_service_retire・shell_service_wm_mark） と userland/gshell/src/ffi.rs（ShellService・__os32_aux・shell_service_state） の世代付き service。sys/hal/gfx/v2/backend_reg.c（gfx2_caller_get） の caller 解決を USER/WM の入口に分ける。|
|実面と発行|sys/hal/gfx/v2/surface.c（gfx2_surf_new・gfx2_surf_alias・gfx2_surf_alias_update・gfx2_surf_destroy・gfx2_surface_create・gfx2_surface_free・gfx2_surface_desc・gfx2_screen_surface） が実面/alias の寿命を扱う。sys/hal/gfx/v2/submit.c（surface・check_one・run_one・gfx2_submit） が owner lookup・検査・発行。別 owner の窓コピーのために通常 lookup を緩めると本人制限が消える。|
|描画 SDK|sdk/include/os32/os32_gfx2.h（GFX2_Op・GFX2_SurfaceDesc・GFX2_ModeInfo・gfx2_adapter_count・gfx2_present） に Op、SurfaceDesc、ModeInfo、raw 群。userland/lib/gfx/v2/color.c（gfx2_color_pack） の色 packing を共用。段0 A の GX/GXSurface/GXRect/GXColor・draw 群・段0 A の10口、B の WM 表は新設。以下の draw 名は A の gfx2_draw_ 接頭辞を省く。|
|窓|sdk/include/os32/os32_gui_shared.h（GUI_PROTO_VERSION・GUI_OP_NONE・GUI_OP_TRIM_DONE・GuiRgb・GuiSlotHeader・GuiWinSpec・GuiReqLease・GUI_OP_SCROLL） と sdk/rust/os32api/src/gui/proto.rs（GUI_OP_NONE・GUI_OP_OWNER_EXIT）。userland/gshell/src/handler.rs（gshell_gui_handler・TABLE・op_init・emit_configures・op_wait・wake_ready・op_commit・op_lease_palette）、同 userland/gshell/src/multiapp.rs（derived_ready・ready） が版・待ち・issued を扱う。現 INIT は arg=0 を許す。現 COMMIT の arg=0 は本人全窓。|
|色・描画先|userland/gshell/src/lease.rs（request・range_ok・reconcile・reapply・apply・release_window） は絶対 index を16要素に制限し連続区間ごとに更新する。userland/rust/libos32gui/src/gstate.rs（refresh_screen_info）、userland/rust/libos32gui/src/client.rs（commit・lease_palette）、userland/rust/libos32gui/src/shlib.rs（os32gui_shlib_init・os32gui_commit・os32gui_lease_palette） が旧画面情報・COMMIT・lease を公開する。|
|実表示|sys/hal/gfx/gfx_core_init.inc（gfx_init_mode）、sys/hal/gfx/gfx_core_shutdown.inc（gfx_shutdown） は旧モード経路。sys/hal/gfx/gfx_present.c（gfx_present_raster） は機種の raster 経路に渡す。sys/dev/video/of_fb/backend_of_fb.c（saved・of_fb_bind・transfer・of_fb_copy・of_fb_present） は保存画像と物理 FB を扱う。詳細1・2の提供者が scan/色/rows の物理実装を所有する。詳細8で操作する HW レジスタは0個。[HW3] の根拠は詳細1「[HW3] の適用範囲」（詳細1 §1）、詳細2「ハードの出所」（詳細2 §1）を各票の確定稿の同節へ引き継ぐ。|
|両 CPU|build/libs.mk（GFX_SRC・$(LIBDIR)/libos32gfx.a・ALL_LIB_ARCHIVES）、build/programs.mk（$(RESIDENT_OUT)/gshell.elf・programs・userland/libos32gui.elf・userland/libos32gui.shlib） は x86 の静的・resident・shlib。build/ppc-user.mk（PPC_USER_APPS・PPC_GUI_LIB・$(PPC_USER_OUT)/gshell.elf・$(PPC_USER_OUT)/gshell.bin） は PPC のアプリ一覧、resident の最終リンクと GFX 包装。x86/PPC とも共通 GX/GUI をリンクし、装置差は詳細1・2の提供者で吸収する。別 CPU 用の WM を作る理由はない。|

## 2　境目と順序

### 2.1　K0 の最初の ABI 試験

SDK C は GNU89、Rust は repr(C)/extern "C"、両 CPU は ILP32・native endian。段0 A の10口は容量384、機能版98。引数・コピー長・rc ごとの out・実 target は A を生成元へ転記する。gfx2_surface_free_ref は4aまで NOSYS・out 不変。gfx2_check_actual/gfx2_present_draw の予約 stub は初段のみ NOSYS、K1c で同じ型の実装を結ぶ。gfx2_extended/gfx2_ext_caps の thunk は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-5、番号・長さは S-L-0〜S-L-8、S-L-32〜S-L-42、登録と実面照会は S-R-1〜S-R-4 を試験の基準にする。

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

親 GX の flush は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1〜S-Q-2 に従う。全画面起動は親で、WM の描画の全部の確定→flush→開いた CPU access を unlock→arm→起動の順。「全部の確定」は、溜まっている damage を全部合成して DRAW に描き、DRAW の全面を present_draw で確定する事で、終わった時 dirty は空（ユーザー決定 2026-12-06「譲る前に全部確定」）。持ち主は WM の全画面の予約（userland/gshell/src/fullscreen.rs の reserve）で、M2 が足す（順と関数は §2.6「全画面の譲渡」）。present_draw が確定するのは dirty の画素だけなので、譲る時に DRAW が WM の全面を持っている事を次の順で作る。WM は空の DRAW を得た時（起動の時の最初の取得と、WM 自身の mode_set の成功の後）の最初の描画で、まず画面の全面を下地で塗り（窓の外形も抜かない）、続けて既存の全面の合成（userland/gshell/src/wm.rs の composite_full）を通して全面を present_draw で確定する。これで DRAW の全画素が 1 回は書かれ、front と一致する。以後 DRAW の画素は WM の描画と窓の COPY で上書きされるだけなので、「全部の確定」の後は front と DRAW が全画素で一致し、復帰で出す DRAW の像は譲る直前の画面と同じになる。親の復帰（内部80の実復元 bit）では全面を塗らない。kernel が戻した DRAW の像をそのまま引き継ぎ、a/ag が変わっていても同じ。再 BIND を待つ窓の client の画素は戻された像のまま残る（既存の composite_full は窓の client の画素を描かない）。一つでも失敗なら起動0件で、確定に失敗した時も子を起動しない。arm してから子の終了の通知を受けるまで、WM は自分から描画しない。kernel の側に親の受付を閉じる状態は持たない。親の色・表示の退避は、子が画面を取得する時に kernel が行う。子の未送信 queue は親から読まない。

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

enter→session_info→screen(DRAW)、途中失敗は取得済み session を同じ表で leave。session_info（gfx2_session_info）の実体と、WM の表の予約の欄は、下の「WM の表の欄の担当」のとおり K1c が入れる。それまで GX の通常の enter は製品では通らない。attach は本人の通常面だけ。screen/free、別 AS の borrow、借用の mode/leave を拒否。借用 close は flush と返却。所有 mode/leave は借用を無効化し、物理成功の後に新 sid を取り直す。初期 out は全手順成功時にだけ書く。面の帰属は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1。SDK は呼出しのたびに呼び手を照合し直さない。WM の G 作成は、AS が無いので既存の INVAL（sys/hal/gfx/v2/surface.c（gfx2_surf_new））。GART 操作は NOSYS。

**WM の表の欄の担当。** 今の表（sys/kern/exec/shell_service.c）は、欄 0・1・23・24・32・33 だけが実体で、残りは予約。予約の欄は下の表の段が thunk に差し替える。呼び手の確かめは、取得口 gfx_table_get の 1 回だけ（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1）。新しい thunk は、戻り番地や文脈を確かめ直さず、固定の WM の呼び手（TRUSTED、APP_ID_SHELL、owner は LEDGER_OWNER_GSHELL、kernel の PD、AS なし）を HAL の static の 1 欄に置いて、同名の公開の関数を呼び、戻る前に欄を空に戻す。handler の中の fault kill で thunk から戻らなかった時のために、既存の ring3_context_clear（sys/kern/exec/exec.c。直接の終了と例外からの移譲が、資源の回収・親の表示の復元・WM への終了の通知より前に通る）に、thunk が使う同じ設定の口でこの欄を空に戻す 1 行を足す。syscall の入口には足さない（fault から次の syscall までの間に欄が残るので、入口だけでは足りない。clear に入れれば入口の分は要らない）。設定の口は HAL（sys/hal/gfx/v2/backend_reg.c）に置き、代替の定義（sys/hal/gfx/v2/a0_weak.c）にも空の物を足す。gfx2_caller_get（sys/hal/gfx/v2/backend_reg.c）は、この欄が空でなければその呼び手を返す。USER の保存 frame を読むか固定の呼び手を返すかの分け目はこの 1 か所で、gfx2_caller_get を呼ぶ共通の判定（sys/hal/gfx/v2/display.c の context など）は呼び手の出所を見ない。呼び元は変えない。gfx2_submit の入力の範囲の検査は今のコードのまま（USER からの呼出しの時だけ行う形で、WM の文脈では今も通らない。K1c が変える所は無い）。走るのは 1 本なので欄は 1 つで足りる。関数ごとに呼び手を引数に取る版（_for）は足さない。実装済みの実体の欄（0・1・23・24・32・33）が持つ文脈の確かめは今のままで、この段では触らない（末尾の「後で削る候補」）。実体の関数がまだ予約の stub の間は、thunk はその NOSYS をそのまま返す。thunk に差し替えた欄は、thunk 自身の文脈の照合では呼出しの位置で戻りが変わらない（予約の欄の「表の中の文脈は NOSYS、外の文脈は INVAL」は thunk には無い）。呼ぶ先の実体が今持つ USER の入力の範囲の検査（ring3_call_from_user が真の時、submit.c の done/fence、extended.c と check_one の柄）はそのまま残る。通常の shell・handler・pump の呼出しは TRUSTED で通り、syscall の中で WM の外（wm_depth=0）から WM の帯を渡した欄15・16 は今のとおり INVAL・出力不変。この予約の文脈の期待を欄2 で見ている既存の gfx2_draw_abi は、K1c-登録が 2 つに分ける。欄2 は装置の登録の状態と出力（呼出しの位置に依らない）、5d まで予約のままの欄 25 は文脈ごとの rc だけ（欄 25 は出力の引数を持たないので、番兵の照合は無い。詳細1 §6）。欄 12 の lock は、呼び手が AS を持たない時（WM）は gfx2_map を呼ばず、面の kva を返す。既存の lock の状態（LOCKED）・pitch・CPU の同期（gfx2_cpu_begin）はそのまま通す。WM の作業帯の S は kva を持つ（sys/hal/gfx/v2/sysmem.c）。kva の無い面（GF の通常 V など）は NOSYS。unlock は今のコードのまま（通常面の unlock は map を解かない）。AS を持たない呼び手の alias の lock は、staging を確保する前に NOSYS。この NOSYS は既存の alias の確かめ（DIRECT でなければ INVAL、sys/hal/gfx/v2/lock.c（gfx2_lock））の後ろに置くので、DIRECT の ctx を出さない標準4面では、WM の alias の lock も今の INVAL のまま（詳細1 §2.3）。DRAW の lock は呼び手に依らず NOSYS（詳細2 §2.4）。WM が lock するのは作業帯の S だけ。WM が欄 9 で作った面（owner は LEDGER_OWNER_GSHELL、AS なし）は、WM が自分で free する。shell の交代で残った分を片付ける 1 関数（その owner の面を既存の gfx2_surf_destroy で返す）は、gshell が欄 9 を使い始める M2a が shell_service_retire（sys/kern/exec/shell_service.c）に入れる。K1c は入れない（gshell が今使う欄は handoff_arm だけ）。

|欄|名前|thunk に差し替える段|それまでの戻り|実体の関数|
|---|---|---|---|---|
|0・1|display_enter・display_leave|K0b（実装済み）|—|sys/hal/gfx/gfx_core.c（gfx_enter_for・gfx_leave_for）|
|2|adapter_gen|K1c-登録|NOSYS|sys/hal/gfx/v2/backend_reg.c（gfx2_adapter_gen）|
|3|caps|K1c-登録|NOSYS|sys/hal/gfx/v2/caps.c（gfx2_caps）|
|4|session_info|K1c-登録|NOSYS|gfx2_session_info の実体は、K1c-登録が v2/session.c に置く（今は v2/extended.c の予約の stub）。中身は段0 A。|
|5・6|mode_count・mode_get|K1c-登録|NOSYS|sys/hal/gfx/v2/enum.c（gfx2_mode_count・gfx2_mode_get）|
|7|mode_set|K1c-登録|NOSYS|sys/hal/gfx/v2/modeset.c（gfx2_mode_set）。binding を持つ head の再 bind は、fmt=0 の mode の分を K1c-bind が、packed の分を K1b-核が同じ関数に入れる（詳細2 §4）。|
|8|screen_surface|K1c-登録|NOSYS|sys/hal/gfx/v2/surface.c（gfx2_screen_surface）。DRAW の role の bind は K1c-bind が同じ関数に入れる。|
|9・10・11|surface_create・surface_desc・surface_free|K1c-登録|NOSYS|sys/hal/gfx/v2/surface.c（gfx2_surface_create・gfx2_surface_desc・gfx2_surface_free）|
|12・13|lock・unlock|K1c-登録|NOSYS|sys/hal/gfx/v2/lock.c（gfx2_lock・gfx2_unlock）。WM は kva（上の段）。|
|14|check_op|K1c-登録|NOSYS|sys/hal/gfx/v2/check_op.c（gfx2_check_op）|
|15|check_actual|K1c-登録|NOSYS|gfx2_check_actual。今は予約の stub で、実体は K1c-発行（詳細1 §4）。|
|16|submit|K1c-登録|NOSYS|sys/hal/gfx/v2/submit.c（gfx2_submit）|
|17・18|fence_wait・fence_query|K1c-登録|NOSYS|sys/hal/gfx/v2/fence.c（gfx2_fence_wait・gfx2_fence_query）|
|19|palette_get|K1c-登録|NOSYS|gfx2_palette_get。今は予約の stub で、実体は K1c-確定（session の色、詳細1 §2.4）。thunk は生成 wrapper を通らず本体を呼ぶ。本体の context は gfx2_caller_get が返す固定の WM の呼び手で通る（USER の frame は要らない）。|
|20|palette|K1c-登録|NOSYS|sys/hal/gfx/v2/display.c（gfx2_palette）|
|21|present|K1c-登録|NOSYS|sys/hal/gfx/v2/display.c（gfx2_present）|
|22|present_draw|K1c-登録|NOSYS|gfx2_present_draw。今は予約の stub で、実体は K1c-確定。入口の context（owner の照合つき）は、欄19 と同じく固定の WM の呼び手で通る（詳細1 §2.3 の手順 1）。|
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
|1 INIT|arg=3 のみ。割当前に異版を VERSION。version@0:u16、adapter/ag/fmt@528/532/536、戻り slot 0..3。client は次の call 前に複製。応答の型と fmt の出所は §2.6。|
|2 POLL、3 WAIT|各々保持。復帰後は描画前に全存続窓の27を確認。WAIT は timeout に加え再結線待ちでも即時復帰。|
|4 COMMIT|保持。arg は本人の単一 ID、0 は INVAL。アプリの一括入口は本人の生存窓を列挙し各 ID で op4、成功分だけ進め、最初の負 rc で停止し失敗窓の残部と後続窓を次回へ残す。新しい req 矩形は設けず、要求対象の issued と現在 visible を交差。|
|5 INVALIDATE、6 STATS|5 は client 座標の damage。6 は廃止・永久予約、v3 からは NOSYS、応答不変。C 定数を予約名にし Rust client::stats と C/Rust import を外す。診断は gfxdiag/kdebug へ。shlib 表の旧統計位置16/47は型に合う予約 stub とし番号は再利用しない。|
|7 LEASE_PALETTE|保持。arg=0、req@16 に first/count:u16 と RGB 三つ組×16。本人の focus 窓へ保存。詳細は §2.5。|
|16 WIN_CREATE|arg=0、GuiWinSpec@16 (54B)、result@528、window@532。窓 ID を返し、未 bind。client rect を取得し INIT の fmt で本人 S を作る。4面の窓も INDEX8。|
|17 WIN_DESTROY|arg と req@16 は同じ窓 ID。本人確認→unbind→破棄。成功応答後 client free。未 bind の作成失敗でも破棄可能。|
|18 MOVE、20 SHOW、21 SET_TITLE、22 CLIENT_RECT、23 RAISE、24 SET_FOCUS、25 SET_TEXT_CURSOR|各々保持。18/20/23 は現在 visible を更新、21 は chrome、22 は client 寸法、24 は次の lease 候補、25 は窓内の text cursor。|
|19 WIN_RESIZE|arg=0、req@16 は window,a,ag,sid,sg,w,h の7×u32、result@528:i32。現在有効な本人窓の新 client 寸法と新 S を一括交換。w・h は client の寸法で、WM は補正しない（§2.6）。w・h が今の client の寸法と同じ 19（同じ面・同じ寸法）は「出し直し」で、窓の外形・最大化・復元の矩形・提案を保ったまま、issued を空にして全面を dirty にする（ユーザー決定 2026-12-11。最大化を解かず、読了済みの提案への応答にもならない）。|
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
公開のイベント取得は C の os32gui_poll と Rust の client::poll が同じ提案処理を通る。公開 raw_call の op2 は INVAL を返し、内部の op2 は共通 POLL が発行する。PPC guiprob.c の wm_event は直接 gui_call と手動の ring_head 更新を共通 POLL に移す。入力待ちでもリング容量分を取得し、KEY・FOCUS は前景入力の照合後まで配送順に保持する。
fixture は移動時の free=0、WM 発3経路の確保失敗後に外形/maximized/restore が旧値であること、同じ操作の再要求と成功応答後の旧面返却1回を検査する。26は kernel の bind_window が S を保持した後に PAINT を解禁。初回失敗は新面と新窓を返す。19は chrome/min/画面制約を含め実現できる寸法と desc を検証し、WM の必要領域を先に予約→kernel 交換→寸法/issued 更新→全面 PAINT。成功後に client が旧 S を返す。kernel の BIND 台帳は参照を数えないので、kernel が返す物は無い。失敗時は旧登録・寸法・issued を保ち新面だけを返す。照合は 2 か所で、各 1 回。WM の op 26・19 の handler は、要求の窓の持ち主が、gui_call の渡す呼び手の owner である事を既存の owned_index（userland/gshell/src/handler.rs）で照合する。他人の窓は owned_index の今の戻り（INVAL。窓が無ければ STALE）で、bind_window を呼ばない。WM はほかに寸法の実現性だけを見る。kernel の bind_window（欄28）は 7 引数のままで、現在 a/ag、sid/desc.gen、pool=S、形式/寸法を確かめる。画面の grant は見ない（窓の行の登録では画面に書かないため。欄29 は DRAW への COPY と dirty の更新までで、front への物理の確定と owner/grant の検査は欄22（present_draw）が行う。S-C-2）。失効は STALE、寸法/形式と pool が S でない生きた面、所属の adapter が a と違う生きた面（既存の submit.c・modeset.c の装置と面の組合せの確かめと同じ）は INVAL（どれも旧行を変えない）。bind_window は S の持ち主を誰とも比べない。sid から面を直接引き、thunk の固定の WM の呼び手とも、窓の持ち主とも照合しない。窓の持ち主を kernel に渡す引数も、kernel が gui_call の依頼元を控える状態も足さない。アプリが 26・19 に渡す sid は自分で作った S で、他人の sid を渡す相手は想定しない（[POLICY_DEV](../../POLICY_DEV.md) §10）。渡した時は、その S が自分の窓に写るだけ。BIND 台帳の「保持」は、kernel が行に sid・面世代・a/ag・寸法・形式を控える事で、参照は数えない（詳細1 §2.4）。S の寿命は本人の物のままで、bind 中の S の free はそのまま通る。copy_window が呼ばれる度に行の sid から面を引き直し、行が無いか面が生きていなければ STALE。bind_window は検証が通れば行を上書きし、失敗時は行を変えない。26 と 19 の区別は WM が窓ごとの bound で見る。26 は bound=0 の窓だけで、bound=1 は BUSY。19 は bound=1 の窓だけで、bound=0 は STALE。17 と、持ち主の終了の reclaim_owner（userland/gshell/src/wm.rs）は、bound=1 の窓を破棄する時に unbind_window（欄30）を呼ぶ。kernel の終了の経路は台帳に触らない。

COMMIT は client flush/unlock 後、issued ∩ client bounds ∩ 現 visible（chrome/遮蔽を除く）を client 原点から画面へ換算する。持ち主は WM の op_commit（userland/gshell/src/handler.rs）で、順は次のとおり。(0) 要求の窓の持ち主が呼び手の owner である事を、既存の owned_index（同ファイル）で 1 回照合する。違えば owned_index の今の戻り（持ち主が違えば INVAL、窓が無ければ STALE）をそのまま返し、copy_window を呼ばない（転送0）。82 の SCROLL も同じ照合を通る。kernel の欄29 は窓 ID で BIND 台帳を引くだけで、呼び手を照合しない。(1) 色の pending を処理する（§2.5）。(2) 交差を矩形の列にする。途中で止まった時の残りを issued の上限に収められない組合せは、転送の前に NOSPC で何もしない（欄29・欄22 は 0 回、issued は不変。(1) の色の処理は済んだままで取り消さない。条件の式と、その後の再開の道は §2.6）。(3) WM の描画の queue を flush する（WM が先に積んだ描画が DRAW に入ってから窓を写すため）。その後、矩形ごとに copy_window（欄29）で窓の S から DRAW へ写す。(4) 同じ画面の矩形を present_draw（欄22）で確定する。(5) 両方成功した矩形だけ issued から除く。負 rc が出たらそこで止め、その rc を返す。WM は残りの矩形に何もしない。写さず、確定せず、失敗のための記録も足さない（ユーザー決定 2026-12-06「WMは関与しない」）。issued は成功した矩形を除いただけの今の値のままで、アプリは rc を受けて自分で COMMIT を呼び直す。WM からの再試行と PAINT の再発行は無い。COPY や確定の IO は装置の故障で、adapter は LOST になり以後の口が IO か STALE を返す。WM は故障のための状態を持たず、DRAW の隔離・新しい grant での再 COMMIT は行わない（[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2）。copy_window は矩形ごとに、全部写すか何も写さないかのどちらか（4面は先読みの検証、packed の CPU 転送は失敗しない）。途中で止まるのは装置の故障だけで、その時は LOST で DRAW ごと使えない。copy_window が STALE を返した窓は、WM が unbind_window（欄30）で登録を外して bound=0 にし、PAINT/COMMIT を止めて本人を起こし、COMMIT は STALE を返す（§2.4 末尾と同じ扱い）。同じ a/ag のまま S だけが失効した時（本人が S を free した時など）は、27 は bound=1 を返し続け、その後で最初に欄29 を呼ぶ COMMIT のこの STALE で初めて bound=0 になる。可視の issued との交差が 0 件の COMMIT は欄29 を呼ばないので、検出せず bound=1 のまま。本人は 27→新 S→26→全面 PAINT で続ける。窓ごとの状態を kernel に問い合わせる口は持たない。4面への INDEX8 転送は全行を先読みし0..15を検証する。最終行に16なら INVAL、rows/dirty/確定は0件。kernel は形式を変換しない。窓の S の形式は bind の時に DRAW の transfer_fmt と同じ事を確かめ（違えば INVAL）、bind の後に形式がずれた窓の copy_window は STALE（詳細1 §2.4）。

WM 自身の描画（chrome・背景・カーソルなど）は、resident 表の submit で借用 DRAW へ書く。書いた範囲は WM の既存の damage の列が持つ（userland/gshell/src/wm.rs（queue_present・flush_present））。HAL の側に、WM の書込みを窓のコピーと分けて覚える記録は置かない。

WM の描画の確定は、damage の矩形ごとに present_draw（欄22）を呼ぶ。DRAW の dirty は実際に書いた画素なので、矩形の中の書いていない画素（透明な穴）は変わらない。present_draw が負 rc を返した時、WM はその damage を消さずに残す。WM は、窓の COPY が途中で止まった残りのための確定も記録も持たない（上のユーザー決定）。

親復帰の gfx_resume_parent が1を返し内部80の実復元 bit が立った場合だけ、WM が screen を取り直す（session_info→screen_surface）。取り直した a/ag を、各存続窓が BIND の時に控えた a/ag と比べる。同じなら bound=1 のままで、同 sid の issued を消し全面 PAINT を出す。この時 S の生存は確かめない。S だけが失効していた窓は、最初に欄29 を呼ぶ COMMIT の STALE で bound=0 になる（上の COMMIT の段）。違えば unbind_window（欄30）でその窓の登録を外して bound=0 にし、ID/owner/寸法/全面 damage を残して PAINT/COMMIT を止める。WM は bound を窓ごとに持ち、27で本人へ返す。kernel に窓ごとの状態を問い合わせる口は置かない。親や内部80の caller を client として lookup しない。「当人に未 bind の復帰待ち窓あり」を WAIT の即時復帰と derived_ready の両方に用いる。イベント0件でも client は27→現 a/ag に attach→bound=0 なら新 S→26→全面 PAINT。26失敗時は新 S を返してその rc をアプリへ返し、成功時だけ生きている旧 S を返す。fixture は入力/期限なしの park を両世代条件で往復し、同世代では26が0回、失効時は27→26の順で同じ ID/寸法に描けることを検査する。

### 2.5　色の貸出

session が N 色を所有する（色の表は adapter に 1 つ。詳細2 §2.6）。4面は16色・mask=0xFF7E、INDEX8 は256色・first=16/count=240、TrueColor は物理 N=0。範囲は first<=N かつ count<=N-first を先に検査。palette_get(a,0,0,NULL) は N、越境は出力不変 INVAL。非空の物理更新ができない mode は NOSYS。4面/可変 DAC は詳細1・2の実効 RGB、of_fb は要求 RGB、固定 CLUT への表示写像は提供者が管理する。旧 RGB444 は×17、読戻しは最寄り4bit。TrueColor の GX 番号色は既定論理256色（先頭16色は既定 RGB444×17、残り黒）。

7 の wire 三つ組は旧 GUI の RGB444 (sdk/include/os32/os32_gui_shared.h（GuiRgb・GUI_SYSTEM_PALETTE）) を継承し、各成分0..15を検証して×17で XRGB にする。7 は一要求16色まで、絶対 index の窓別要求記録（256 bit と色値、必要時確保。格納と確保できない時の戻りは §2.6「色の貸出」）へ追記/上書きし、count=0 は全返却。貸出対象外・他人の focus 窓は要求を変えない。COMMIT/WAIT は要求・focus・有効窓・色値の差分がある時だけ pending を処理する。同じ要求で replace/再表示/通知は0。変更時は flush→現 N 色を複製→有効 A の保存元色を全て復元→この中間表から次の B の元色を別記録に控える→B の要求色を上書き→表の palette_replace(a,N,rgb) を一度呼ぶ。成功後だけ有効記録を B に交換し通知と PAINT。通知は既存の GUI_EV_PALETTE（kind 13、sub=active）で、旧有効窓へ 0、新有効窓へ 1 を送る（userland/gshell/src/lease.rs（reconcile））。B の返却でも同じ順序。失焦/破棄/mode/leave の前に旧 lease を解く。全画面への一時譲渡は親の lease を解かず、kernel が親の実効表を保存・復元し、WM が元色・有効窓・pending を resident に保持する。復帰後に返却し実効表が貸出前の元色へ戻ることを検査する。更新失敗は旧有効記録と pending をそのまま残す（次の WAIT/COMMIT が同じ処理を通る。再試行のための別の状態は持たない）。COMMIT は色更新の負 rc を先に返し COPY/present/issued 消費・通知は0。

可変 DAC の成分変換は q=(c*M+127)/255、実効=(q*255+M/2)/M の整数除算。M は4面15、PEGC/GF 255、Cirrus/Trident 63。fixture は実効丸めと of_fb の要求値を別々に検査する。全 enabled head の書込み、of_fb の確定画像の再表示、詳細5 の層の再表示まで完了した後に論理表を公開する。完了点はこの 1 つ。その前の失敗は、成功通知0・論理表と旧 lease を保持して IO を返し、adapter は LOST になる。先に書いた head の DAC は戻さない（詳細2 §2.6）。fixture は A/B が重なる場合、離れる場合、B 返却、後半 head の故障（IO・LOST・通知0）、of_fb の OSRI 表示中に部分確定→解除、末尾1色と末尾越え/W 周回をそれぞれ照合する。

### 2.6　M2・R1 の境目（今の main に合わせた形）

§2.2〜§2.5 の M2・R1 の部分を、今の main のコードに結ぶ。方針は変えず、持ち主・関数・順・戻りを足す。枝番は §4、受入は §5、既存の検査は §6。

**同時に切り替える物。** GUI wire の版 3、WM の描画先（DRAW）、client の描画先（本人 S）は、製品では別々に入れられない。WM が DRAW を取ると標準4面の v1 の DISPLAY の取得口が閉じ（詳細1 §2.1）、旧 lib の client は画面に書けない。client だけ版 3 にすると INIT が VERSION になる。M2a-1〜M2b-6 は 1 本の統合の枝に積み、main へは M2-統合の 1 回で入れる（枝の名前と CI の回し方は PM）。枝の途中の像は GUI が全部は動かない。枝番ごとの合格は、その枝番の host fixture・変異と両機種の make all。ゲストで見る点は 3 つ（M2a-1 の後に窓なしのデスクトップ、M2b-5 の後に PC-98 の GUI 一式、M2b-6 の後に PowerMac）。M2-準（SDK だけ）と M2c・R1 は main に直に入れる。

**基点。** M2-準は詳細3 の段 F-2（queue.c の同期の規則）の後。M2a-1 から先は、詳細3 の B-2・C-1〜C-4・D-a〜D-d・F-1a・F-1b・F-2・F-3a〜F-3d が main に入った SHA を基点にする（E は持越しで要らない）。WM は DRAW に全命令を cpp 1・2・4 で書く（F-1b）。GeForce の DRAW は V（D-c・D-d）。見えない面の落とし先は T（F-3b・F-3c）。client の XOR は MASKED_ROP（C-3・F-3a・F-3d）。その SHA は依頼文に PM が書く。

#### SDK の口（M2-準）

今の userland/lib/gfx/v2/context.c を §2.3 の表の「所有 mode」「attach / borrow / close」の行に合わせ、WM が使う内部の口を 3 つ足す（userland/lib/gfx/v2/gx_internal.h に宣言）。queue.c は触らない（詳細3 の F-2 が先に直している）。

```c
/* 新設。gx_quiesce と gx_screen_rebind は所有 GX だけ（ほかは INVAL）。 */
int gx_quiesce(GX *g);        /* gx_sync → 自分と借用の作業帯の unlock。mode と WM の譲渡が使う */
int gx_screen_rebind(GX *g);  /* 欄2/KAPI の adapter_gen(g->a) を読む。g->ag と違えば、借用を失効・
                                 screen を外す・自分の通常面は free を 1 回ずつ呼んで記録を捨てる（戻りは見ない）・
                                 queue と保存 f を空に・候補の記録を捨てて g->ag を新しい値にする。
                                 その後 gx_screen_refresh。負ならその rc（以後に受けるのは close だけ） */
int gx_head_now(GX *g, GFX2_HeadInfo *out); /* WM は head 0、USER は attached の最小番号。attach の GX も可 */
```

- gfx2_draw_mode は、今の「flush → 作業帯を閉じる」を gx_quiesce の呼出しに替える。mode_set が返った後は、adapter_gen → head_info → 候補の返却 → 成功の時だけ gx_screen_refresh の順（§2.3 の表）。負 rc で世代が同じ時は gx_screen_refresh を呼ばない。pending_candidate を次の mode の入口で返し直す枝を外す。
- gfx2_draw_close は、flush が STALE か IO の時に未送信を捨て、unlock・free の負 rc で止まらずに leave まで進む。最初の負 rc を返す。leave が IO の時は候補の free を 1 回呼んで終わる（closed の印で 2 回目の leave を受ける枝を外す）。attach と借用の close も同じ順（leave は無い）。
- gx_screen_refresh は、WM の GX（g->wm が非 NULL）では head 0 だけを見る。head 0 が attached でなければ今の「一致なし」と同じ INVAL。窓の COPY（欄29）・欄28 の形式の照合・session_info の transfer_fmt は head 0 で決まるので、WM の描画と確定も head 0 に揃える。gx_enter_wm は今のとおり取得を leave で戻してその rc を返す。
- gx_enter_wm の版と大きさの再確認は触らない（後で削る候補のまま）。

#### WM の GX（M2a-1）

新設 userland/gshell/src/gx.rs が WM の所有 GX を 1 つ持つ。旧 lib の暗黙の面は使わない。WM は面を自分では作らない（SDK の作業帯だけ）。

```rust
pub struct Gx {
    g: *mut GX, screen: *mut GXSurface, table: &'static WmGfx,
    pub a: u32, pub ag: u32, pub w: i32, pub h: i32,
    pub fmt: u32,                                   /* session の transfer_fmt。INIT の応答に載せる */
    pub colors: u32, pub lease_mask: u32, pub lease_first: u32, pub lease_count: u32,
    pending: RectSet,                               /* 確定待ち（画面座標） */
    empty: bool,                                    /* 空の DRAW を得た直後 */
}
pub fn enter() -> i32;        /* gfx_table_get(1,144) → gx_enter_wm(table,0) → refresh_info。empty=true */
pub fn close() -> i32;        /* gfx2_draw_close */
pub fn refresh_info() -> i32; /* gfx2_draw_screen → gx_bound_identity → 欄4 session_info → 欄10 surface_desc */
pub fn rebind() -> i32;       /* gx_screen_rebind → refresh_info（M2b-1 が使う） */
pub fn quiesce() -> i32;      /* gx_quiesce（M2b-1 が使う） */
pub fn fill(r: Rect, c: u8);  pub fn hline(x: i32, y: i32, w: i32, c: u8);  pub fn vline(x: i32, y: i32, h: i32, c: u8);
pub fn rect(r: Rect, c: u8);  pub fn pixel(x: i32, y: i32, c: u8);  pub fn line(x0: i32, y0: i32, x1: i32, y1: i32, c: u8);
pub fn mono(r: Rect, bits: *const u8, pitch: u32, fg: u8, bg: Option<u8>);
pub fn put(r: Rect, px: *const u8, pitch: u32);  pub fn get(r: Rect, px: *mut u8, pitch: u32);
pub fn copy(dst: Rect, src: Rect);                /* DRAW の中の重なる COPY（movecopy.rs） */
pub fn palette16(rgb444: &[GuiRgb; 16]) -> i32;   /* gfx2_draw_palette(g,0,16,×17)。システム色 */
```

- 描画の口は gfx2_draw_fill・line・mono・put・get・copy を screen に出すだけで、色は番号（GX_COLOR_INDEX）。負 rc は捨てる（次に kernel を呼ぶ口が同じ故障を返す）。
- 呼び手の置換えは機械的。chrome.rs・desktop.rs・taskbar.rs・startmenu.rs・modal.rs・fep.rs の os32api の gfx の 6 関数（gfx_fill_rect・gfx_hline・gfx_vline・gfx_rect・gfx_pixel・gfx_line）、text.rs と ffi.rs の gfx_draw_font（mono）、cursor.rs と gserial.rs の gfx_get_pixel・gfx_cmd_enqueue_put・gfx_cmd_enqueue_mono・gfx_cmd_get（get・put・mono）、movecopy.rs の gfx_copy_rect・gfx_flush（copy）。
- カーソルは今と同じソフトの形（下地を get で控え、mono で描き、put で戻す）を DRAW に対して行う。欄25〜27 は 5d まで使わない。下地は DRAW の転送の形式のまま持つ。cursor.rs の Cursor の saved を画素数×4 B にし、控える矩形はカーソルの矩形を画面で切った物（空なら何もしない）。get と put は同じ切った矩形で、pitch は切った幅×cpp（cpp は gx の fmt から 1・2・4。標準4面は INDEX8 の 1）。カーソルの位置は画面の中なので切れるのは右と下だけで、形の mono は切った幅・高さの矩形に今の bits と pitch のまま出す（前景と縁の 2 回、背景なし）。
- 起動は lib.rs の main が gx::enter を呼ぶ（今の gfx の init の位置）。負なら rc を serial に出して gui_register の前に -1 で戻る。wm.rs の read_screen_info は gx の w・h・lease の欄を写す。install_system_palette は palette16。REGEN の枝（libos32gfx_check・libos32gfx_take_regen）を外す。save_palette・restore_palette と lib.rs の run_program の色の退避は M2b-1 が外す（それまで今の形のまま残す）。
- CUI への切替（lib.rs の switch_cui）と main の終了は、今の gfx_shutdown の位置で、色の貸出を解いてから（M2b-2）gx::close。設定の書込みに失敗して GUI に戻る枝は gx::enter をやり直す。
- リンクは変えない。x86 は今も GFX2_OBJ を、PowerMac は PPC_GFX2 を gshell にリンクしている。R1-2 で旧 archive を外しても、unicode_to_ank（lib/utf8_prog.o）は libos32gfx2.a に残す。

**確定の列。** 合成待ちは今の screen_dirty、確定待ちは gx の pending（上限 16。溢れたら先頭と外接を取る。present_draw は dirty の画素しか出さないので、広げても害は無い）。

```rust
pub fn queue_present(st: &GuiState, r: Rect);  /* fullscreen 中は何もしない。画面で切って pending に積む */
pub fn flush_present() -> i32 {                /* fullscreen 中は 0 */
    /* pending の末尾から 1 つずつ gfx2_draw_present(g,&r)（flush → 保存 f の待ち → 欄22）。
       0 ならその矩形を列から除く。負ならそこで止めて rc を返す（残りは列に残る）。 */
}
```

|呼び手|flush_present の負 rc|
|---|---|
|wm.rs の wm_cycle・present_rect・flush_screen_dirty・composite_full、handler.rs の op_commit の末尾の描き直し|捨てる。列に残り、次の周が同じ矩形を出す。|
|fullscreen.rs の reserve（全部の確定、M2b-1）|その rc で起動 0 件。|

composite_full は、empty の時にまず画面の全面を下地の色で fill し（窓の外形も抜かない）、今の合成の後に全面を pending に積んで flush_present を呼ぶ。empty を落とすのは、その flush が 0 を返した時。screen_dirty は今のとおり合成の後に消す（描画は済んでいて、残すのは確定待ちの側）。

#### GUI wire の型（M2a-2）

sdk/include/os32/os32_gui_shared.h と sdk/rust/os32api/src/gui/proto.rs に同じ並びで足す。GUI_PROTO_VERSION は 3。同じ変更で userland/rust/libos32gui/src/shlib.rs の表の版の語も 3 にする（件数は M2b-5 まで 124 のまま。tools/mkshlib.py の版の照合が通る形を保つ）。docs/tasks/gui/PROTO_LAYOUT.md の数表に行を足す。

```c
#define GUI_PROTO_VERSION      3
#define GUI_OP_RESERVED_6      6    /* 旧 STATS。NOSYS */
#define GUI_OP_WIN_BIND        26
#define GUI_OP_WIN_BIND_INFO   27
#define GUI_OP_RESERVED_32     32   /* 旧 SURF_CREATE。NOSYS */
#define GUI_OP_RESERVED_33     33   /* 旧 SURF_DESTROY。NOSYS */
#define GUI_EV_RESIZE_FAILED   17
#define GUI_CONFIGURE_FINAL    0    /* Configure の sub */
#define GUI_CONFIGURE_PROPOSED 1
typedef struct { u32 adapter, adapter_gen, fmt; } GuiRespInit;          /* 12B。resp@528 */
typedef struct { u32 window, a, ag, sid, sg, w, h; } GuiReqWinBind;     /* 28B。op 19 と 26 */
typedef struct { i32 result; } GuiRespResult;                           /* 4B */
typedef struct { u32 a, ag, fmt, w, h, bound; } GuiRespBindInfo;        /* 24B。op 27。要求は GuiReqWindow */
```

- 旧 GuiReqWinResize（8B）、GuiReqSurfCreate、GuiRespSurface、GUI_OP_STATS、GUI_OP_SURF_CREATE、GUI_OP_SURF_DESTROY の名前は外す。同じ枝番（M2a-2）で、木の中の全部の参照を切り替える（make all が通る形を保つ）: handler.rs の import・表の行・op_stats、userland/rust/libos32gui/src/client.rs の import と stats、shlib.rs の os32gui_client_stats の本体（NOSYS を直に返す。名前の予約化は M2b-5）、userland/rust/gui_bench の数えの読み（下の kdebug_call へ）、reqs.rs の旧の型。旧の 8 B の resize の要求は M2a-2 で送るのをやめる。client.rs の win_resize は、この枝番では要求を出さずに NOSYS を返す本体にし（GuiReqWinResize の import を外す。shlib.rs の os32gui_win_resize と libos32gui_stub の包みの署名は変えない）、M2b-3 が「新しい S を作る → 28 B の 19 → 0 なら古い S を free」に替える。公開の resize の w・h は版 3 から client の寸法。
- 数えの採取元も同じ枝番で入れる（§3「診断の採取元」）。番号は sys/include/gfx_measure_wire.h に `#define GFX_STATS_QUERY 0x47585354U`、Rust は sdk/rust/os32api/src/gui/types.rs の Stats の隣に同じ値の定数を 1 つ置き、読み手はそれを使う。buf は今の GFX_Stats（present_bytes・hw_ops・io_accesses・commits の u32×4、16 B。Rust の Stats と同じ並び）。2 つの定数の一致は、kdebug_display の runner が両方のファイルの値を読み比べて見る。受けるのは共通の sys/kern/module/kdebug_call.c の 1 行。buf が NULL か size が 16 でなければ INVAL。計測の像で計測が動いていなければ今の gfx_stats と同じ NOSYS で出力不変、動いていれば 0 と 16 B。製品の像は今の kdebug_call の戻りのまま。
- DRAW の確定の数え（計測の像だけ。KDEBUG_ACCOUNT）。回数の単位は「sys/hal/gfx/v2/draw_dirty.c の gfx2_commit_bound の 1 回の呼出しのうち、提供者の present が 1 回以上 0 を返した物」で、その時に commits を 1 足す。画面の外・dirty が 0 の空振りは数えない。穴で run に割れても 1 回、途中の run が負でも、それまでに 1 つ出ていれば 1 回。バイトは実の転送の点で数える。各提供者の native の present の実体（sys/platform/pc98/video/planar_mode.c の pc98_native_present、pegc_draw.c・sys/dev/video/cirrus/cirrus_draw.c・sys/dev/video/trident/trident_draw.c・sys/dev/video/geforce/gf_draw_bind.c・sys/dev/video/of_fb/of_fb_draw.c の present）が、CPU で表示面へ運んだバイトを present_bytes に足す。標準4面は実際に VRAM へ書くバイトで、全面は 1 行のバイト数×行×面の数、部分は矩形をバイトの境界に広げた（右端のバイト−左端のバイト＋1）×行×面の数（sys/platform/pc98/video/planar_present.c の pc98_native_present の書き方のまま）、packed の CPU の転送は幅×cpp×行、装置の COPY は 0。present の実体が、今すでに数えている転送の関数を呼んでいる所は足さない（二重に数えない）。
- op 19・26 の w・h は client の寸法（S の寸法と同じ）。
- INIT の応答の fmt は、WM の gx の fmt（session_info の transfer_fmt。標準4面は INDEX8）。物理の display_fmt は載せない。
- client は INIT の戻りが 0 以上なら版 3 とみなす。スロットのヘッダの proto_version は WM が今のとおり書くが、client は照合しない（版の確かめは INIT の 1 回）。
- 直接 gui_call を使う C の探針（下の表）は GUI_PROTO_VERSION の定数を渡しているので、ヘッダの値が変わるだけで INIT が通る。

#### 窓の BIND（M2a-2）

新設 userland/gshell/src/window_bind.rs。窓ごとの記録は wm.rs の Win に 1 欄足す。

```rust
#[derive(Clone, Copy)]
pub struct Bind { pub bound: bool, pub wake: bool, pub a: u32, pub ag: u32 }   /* Win::bind。既定は全部 0 */
pub fn op_init_resp(st: &GuiState, slot_no: usize);                 /* GuiRespInit を書く */
pub fn op_bind(st: &mut GuiState, owner: i32, slot_no: usize, _arg: u32) -> i32;       /* 26 */
pub fn op_bind_info(st: &mut GuiState, owner: i32, slot_no: usize, _arg: u32) -> i32;  /* 27 */
pub fn op_resize(st: &mut GuiState, owner: i32, slot_no: usize, _arg: u32) -> i32;     /* 19 */
pub fn drop_bind(st: &mut GuiState, index: usize, wake: bool);      /* bound なら欄30 → bound=0、wake を置く */
pub fn after_restore(st: &mut GuiState);                             /* M2a-5 */
pub fn wake_pending(st: &GuiState, owner: i32) -> bool;              /* M2a-5 */
```

|状態|bound|wake|なる時|
|---|---|---|---|
|初回の未 BIND|0|0|16 の成功。26 が失敗した後もこのまま。|
|BIND 済み|1|0|26 の成功。|
|復帰待ち|0|1|欄29 の STALE（COMMIT・SCROLL）と、復帰で a/ag が違った時（drop_bind の wake=true）。|
|復帰待ち（本人が読んだ）|0|0|その窓の 27 に応答した時に wake を落とす。|

- op_init は arg が 3 の時だけ slot を割り当て、GuiRespInit を書く。ほかは割当の前に VERSION。
- op 26 の順: owned_index → bound なら BUSY → w・h が今の client の寸法と違えば INVAL → 欄28（window・a・ag・sid・sg・w・h）→ 0 なら bound=1・wake=0・a/ag を控えて全面を dirty にする。result は rc。WM は a/ag と面を自分では比べない（欄28 が STALE・INVAL を返す）。
- op 27: owned_index → 応答に gx の a・ag・fmt、今の client の w・h、bound を書き、wake を落とす。
- op 19 の出し直し: owned_index → bound=0 なら STALE → w・h が今の client の寸法と同じなら出し直し。欄28（行を渡された面で上書きする。同じ面なら同じ値）→ 0 の時だけ issued を空にして全面を dirty にする。外形・maximized・restore・next・sent には触らず、確定の Configure も立てず、リングも詰めない（配送済みの提案の位置を保つ）。負なら何も変えずに result に rc。判定は寸法だけで行う（WM は面の番号を控えていないので、状態を足さない。同じ寸法で別の面を渡した時も同じ扱いで、行がその面に替わる）。
- op 19（自発。寸法が今と違う時）: w・h を外形に換算し（Win の client_size の逆。枠 2 つとタイトルバー）、wm.rs の min_size を下回れば INVAL（無変更。WM は寸法を補正しない。client は 22 と自分の下限から決める）→ 欄28 → 0 の時だけ、外形と寸法の更新・maximized を落とす・旧と新の外形を screen_dirty へ・issued を空に・全面 dirty・確定の Configure を立てる・可視域の計算。負なら旧の行・寸法・issued のまま result に rc。予約する WM の領域は無い（RectSet は固定長）。
- PAINT の門: bound=0 の窓は、handler.rs の emit_paints_win と damage.rs の has_deliverable_paint が 0 件にする（dirty は保つ）。op 5 は bound に依らず今のとおり受けて dirty に積む（戻り 0）。op 4・82 は bound=0 なら欄29 を呼ばずに STALE。
- 17 と wm.rs の reclaim_owner は、窓を消す前に drop_bind(wake=false)。S は常に本人の物で、WM は free しない（本人が 17 の成功の後に返す。終了の時は kernel の owner の回収）。
- 6・32・33 は表から外し、lookup の「無い op」の NOSYS で返る（応答は書かない）。
- shell の交代で残った WM の面を片付ける 1 関数（owner が LEDGER_OWNER_GSHELL の面を gfx2_surf_destroy で返す）を sys/hal/gfx/v2/surface.c に置き、sys/kern/exec/shell_service.c の shell_service_retire から呼ぶ（§2.3 の「WM の表の欄の担当」の段落）。代替の定義（sys/hal/gfx/v2/a0_weak.c）にも空の物を足す。

#### COMMIT と SCROLL（M2a-3）

- handler.rs の op_commit は arg=0 を INVAL にし、§2.4 の (0)〜(5) の順にする。(1) は lease の reconcile で、負ならその rc（M2b-2 までは今の戻りなしの形のまま）。
- (2) 分割領域は足さない。途中で止まった時の残りは、その窓の今の issued（16 件）に戻す。交差（issued の要素×可視域の矩形）は並べて持たず、その場で回す。
- (3) は gfx2_draw_flush（負ならその rc、COPY 0 回）。続けて issued の要素ごとに、その可視の断片を欄29（src は client 座標の断片、dx・dy は画面座標）→ gx の 1 矩形の確定（gfx2_draw_present）の順で出す。
- 収容の確かめは、COMMIT の転送の前に 1 回。issued の要素を添字の順に i＝0…n−1、要素 i の可視の断片の数を m_i とする。m_i が 2 以上の要素のどれかで (n−1−i)＋(m_i−1) が 16 を超えれば、NOSPC を返して何もしない（欄29・確定は 0 回、issued は不変。§2.4 の (2)）。式の左辺は、要素 i の途中で止まった時に issued に残る数（後ろの要素と、要素 i のまだ確定していない断片）の最大。issued の要素は PAINT の時に可視域で切ってあるので、その後に可視域が変わっていなければ m_i は 1 で、この条件は立たない。NOSPC が保証するのは、欄29・欄22 の呼出し 0 回と、issued・dirty の不変。(1) の色の pending の処理は先に済んでいて、取り消さない（色の更新は WAIT の周でも同じに走る WM の状態の同期で、窓の転送の成否に結ばれていない）。
- NOSPC の後に本人が描画を再開する道。issued が満杯で配置が同じ間は、呼び直しも NOSPC になり、新しい PAINT も積めない。client は op 4 の NOSPC を受けたら、その窓に「同じ面・同じ寸法の 19」（今の a・ag・sid・sg・w・h）を 1 回出す。WM は出し直しとして受け（§2.4 の 19 の行、上の「窓の BIND」）、issued を空にして全面を dirty にする。外形・最大化・復元の矩形・提案は変わらない。次の POLL で全面の PAINT が今の可視域で切って届くので、その COMMIT は m_i が 1 で通る。WM に足す状態は無い。
- (5) 消費は断片の単位で、既存の issued から引く。要素の断片が全部成功したら要素を除く。断片が 0 の要素も除く。要素のうち今の可視域の外にある部分の扱いは、窓の可視域の計算が打ち切られているか（Win の vis_capped）で分ける。打ち切られていなければ、その部分は本当に隠れているので落とす（露出の時に visible.rs の recompute_and_expose が dirty に足す）。打ち切られている窓では、見えているのに可視の矩形の列から外れただけの事がある（visible.rs の page_vis は遮蔽が変わらなくても列を入れ替え、露出の dirty を足さない）ので、落とさずに窓の既存の dirty に戻す（damage.rs の add_dirty。要素から可視域を visible.rs の region_subtract_region で引いた残り。引き算が容量を超えた時は要素の全体を戻す）。戻した分は、次の POLL の page_vis の入替えで PAINT として届き、本人が描いて COMMIT で確定する。k 番目（k≥1）の断片が負を返したら、要素 i を、まだ確定していない断片（k 番目から後）に置き換えて、その rc で止める。成功した断片は issued に残らず、呼び直しで写し直さない（可視域の外の部分の扱いは上と同じ）。最初の断片が負なら要素はそのまま。後ろの要素には触らない。issued が上限で外接に広がっている分は、S が本人の持つ像なので写しても害は無い。
- 欄29 が STALE を返したら drop_bind(wake=true) して STALE を返す。
- 末尾の重ね物の描き直し（ドラッグ枠・最前面の物・カーソル）は今の順のまま gx に描き、flush_present の戻りは捨てる。
- scroll_op.rs の request は、今の先頭の op_commit の呼出しを外す（client が先に op 4 を済ませている）。有効な元の計算は今の region_subtract_region の形のまま。画面の中の複写（gfx_copy_rect）を、宛先の断片ごとの欄29（S は client が動かした後なので、src は宛先の断片と同じ client 座標）→ 1 矩形の確定に替える。有効な元から dirty と issued を引く今の計算のまま、まだ確定していない issued は元に使わない。計算が容量を超えた時は、今のとおり複写 0 回で rect の可視の全域を dirty に戻し、戻りは 0（次の POLL で PAINT が届く）。欄29・確定が負の時も全域を dirty に戻す。欄29 の STALE は COMMIT と同じ（drop_bind(wake=true)、戻りは STALE）。それ以外の負はその rc を返す。
- 複写の経路は rows の 1 つ。欄28 が窓の面を SYSMEM に限るので、装置の COPY に乗る窓の面は無い（境目の表 S-C-2 の「native 不適合なら rows」は常に rows になる）。GeForce の V の DRAW の前の待ちは詳細3 の D-c が sys/hal/gfx/v2/window_copy.c に入れる。M2 は window_copy.c を触らない。

#### 提案と確定の Configure（M2a-4）

```rust
#[derive(Clone, Copy)]
pub struct Proposal { pub outer: Rect, pub maximized: bool, pub restore: Rect }
/* Win に 2 欄。next = 未配送の次案、sent = 配送済みの 1 案と、sub=1 を置いたリングの位置（置く前の tail） */
pub next: Option<Proposal>,  pub sent: Option<(Proposal, u16)>,
```

- 提案を作る入力は wm.rs の set_outer の 1 か所。引数に maximized と restore を足し、maximize・restore_size・kbdnav.rs の確定がそれを渡す（maximized・restore を先に書かない）。寸法が今と同じ（移動だけ）か bound=0 の窓は、今のとおりその場で外形と 2 項目を変えて確定の Configure。寸法が変わる bound=1 の窓は next に置くだけで、外形・可視域・BIND・issued は変えない。
- input.rs の emit_configure: 確定が立っていれば sub=0 を append（満杯なら戻る）。次に sent が空で next があれば、sub=1 と、next の外形から client_size の式で出した client の矩形を append し、成功した時だけ sent に移す。
- 配送できる条件（handler.rs の emit_configures・wake_ready、multiapp.rs の derived_ready が同じ式を使う）: 確定が立っている、または next があって、sent が空か、sent の位置が未読区間の外（本人が読んだのに 19 が来ていない）。後ろの場合は、起こされた本人の POLL の先頭が sent を取り下げ、同じ POLL で next を配る。
- op_poll の先頭で、本人の各窓の sent の位置 p が未読区間の外（p−head が tail−head 以上。u16 の差）なら sent を空にする（受領後に 19 が無かった提案の取り下げ）。
- op 19 が応答になる条件: sent があり、その位置が未読区間の外（本人が読んだ）で、w・h が sent の client の寸法と同じ。欄28 が 0 の時に sent の 3 項目を適用して sent を空にする。負なら sent は残す（次の POLL が取り下げる）。条件に合わない 19 は上の自発の順で、sent に触らない。今の client の寸法と同じ 19 は、この判定より先に出し直しとして扱う（提案の寸法は今の寸法と必ず違うので、応答と重ならない）。
- 19 が成功した時（自発も応答も）、新設 ring.rs の remove_window(st, slot, window) が、本人のスロットの未読区間から同じ窓の Configure と PAINT を除いて前へ詰め、除いた件数だけ tail を戻す。同じスロットのほかの窓の sent の位置は、それより前で除いた件数だけ引く。
- 確定の Configure を append できるまで、その窓の PAINT は出さない（emit_paints_win は確定が立っている窓を飛ばす）。

#### 復帰（M2a-5・M2b-1）

- 内部80 の handler は印を付けるだけ（今の parent_restored・child_exited の位置。描かない）。
- 実行点は top-level。lib.rs の run_program・after_exec が fullscreen.rs の observe で active を落として窓の描画保留を解き、Restored なら続けて restore_screen を呼ぶ。窓の要求を途中に挟まず、現行の順を保つ。gx::rebind → 負なら CUI へ（下）→ window_bind の after_restore → cursor::show → 可視域の計算。全面の合成・下地の塗り・色の入れ直しはしない（§2.2。kernel が戻した DRAW と色をそのまま使う）。溜まった screen_dirty は次の周が出す。
- after_restore は bound=1 の各窓で issued を空にして全面を dirty にし、同世代・異世代とも未読 PAINT を除いて Configure の位置を補正する（下記）。窓が控えた a/ag が gx の a/ag と違う時だけ、続いて drop_bind(wake=true)（全面 dirty は残る）。
- wake_pending は「その owner に wake=1 の窓がある」。handler.rs の op_wait の即時復帰と multiapp.rs の derived_ready の両方に足す。
- 取り直しが負の時は、kernel の表示の故障と同じ枝（handler.rs の入口の SWITCH_CUI の処理と同じ 3 行: quit を立てる、session を消す、session の set_wm）で CUI へ渡す。以後 WM は描かない。

**確定設計の追記 (2026-12-17、PM 決定、出所 req331・req332・req333)**

共通の WM は、§2.2 の譲渡前の全部の確定を済ませて全画面の予約が成立した時から、次のように窓の描画を保留する。

- 全画面の子が active の間（取得前の park を含む）、POLL は窓の dirty を issued に移さず、新しい PAINT を発行しない。ほかのイベントは通常どおり配り、リングの件数を返す。WAIT の即時復帰と derived_ready の起床判定からも PAINT だけを外す。損傷だけなら待ち続け、ほかの起床条件や期限で WAIT が戻る時は従来どおりリングの保留件数（空なら 0）を返す。
- COMMIT（op 4）と SCROLL（op 82）は既存の arg・窓の持ち主・bound の照合を通った後、GX の flush・窓から DRAW への COPY・確定の前で譲渡中の処理に分ける。譲渡中の COMMIT は issued を dirty に戻して消し、0 を返す。issued が空でも 0 を返し、損傷は足さない。通常時は欄29 による STALE と登録解除の扱いを変えない。
- 譲渡中の SCROLL は、先行する COMMIT で issued が空になっていても本人面 S が動くので、要求矩形を client の bounds で切った全域（移動先と露出分）を dirty に積んで 0 を返す。子が未取得で park した後の終了でもこの損傷を残し、再開後の PAINT で描き直す。
- 譲渡中の COMMIT で issued を消す時と、同世代・異世代の実復元で issued を消して全面を dirty にする時は、短い POLL でリングに残った同じ窓の未読 PAINT も除く。ほかのイベントの順を保って詰め、各窓の sent の位置を、対応する Configure より前で除いた件数だけ戻す。
- 内部80 の通知後も observe が active を落とすまで同じ保留と戻り値を維持する。実復元では解除直後に上記の restore_screen を実行し、可視域の計算を終えてから窓の要求を処理する。同世代は全面 dirty、異世代は再 BIND 後に全面 dirty から PAINT を配る。未取得のままの終了・起動取消では after_restore を通らないので、それぞれ park 中の損傷を含む dirty、予約前からの dirty を残す。いずれも再開後の POLL で可視の損傷を PAINT として渡し、描き直した窓の COMMIT で確定する。
- 全画面の子から戻り observe が active を落としたら、WM は各 scan の新しい押下（反復でない make）まで、その scan の反復を戻り先へ配らない。新しい押下と離しは従来どおり通す（PM 決定 2026-12-17、sol P2）。
- gshell は既存の policy の反復印を退避時にも保持する。新しい口は設けず、KAPI・WM 表（S-P-3）・policy の予約 bit は変えない。BUSY/NOSYS で印のない raw は従来どおり扱う。
- 子の間の最初の make が未読で残れば戻り先に届き得る。通常は子が Esc を消費して終了するので、この場合は扱わない。

全画面の子が 15 秒残る件は未解決・別に追う。

#### 全画面の譲渡（M2b-1）

fullscreen.rs の Fs から palette を外し、restored・released の 2 つの印を足す。所有者の KAPI（旧 gfx_screen_owner）は読まない。

```rust
pub fn reserve(st: &mut GuiState) -> Result<(), i32> {
    /* 予約が残っていれば BUSY。
       (1) 全部の確定: flush_screen_dirty で溜まった損傷を合成 → 全面を pending に積む → flush_present。
       (2) gx::quiesce（flush → 保存 f の待ち → 作業帯の unlock）。
       (3) gx の table の handoff_arm(a,1)。
       どれかが負ならその rc（arm は 0 回か、(3) の失敗）。成功で active・reservation を立てる。 */
}
pub fn observe(quit: bool) -> Change;  /* active でなければ None。active で quit なら Fullscreen。restored なら印と active を落として Restored。
                                 released なら、quit でない時だけ印と active を落として None（描画を再開するだけ）。
                                 ほかは Fullscreen */
pub fn restore_pending() -> bool;  /* active で予約が無く、restored か released（multiapp.rs が使う） */
```

- 表は gx が起動で取った 1 つ（required は 144）を使い、reserve は取得口を呼び直さない。
- 起動の取消（launch_returned の負、準備の失敗）は handoff_arm(a,0) の後に active を落とす。exec_start < 0 は子が走る前の失敗で、予約から取消まで別の窓は動けない。面は付け直さず、予約前の dirty を保って負の rc を返す。
- input.rs の全画面の打鍵の宛先は fullscreen.rs の owner。multiapp.rs の fullscreen_restore_pending は restore_pending。

|経路|印を付ける所|予約|描画|色の貸出|CUI|
|---|---|---|---|---|---|
|実復元（内部80 の bit31）|parent_restored が restored|落とす|observe で active を落として保留解除 → restore_screen（rebind 成功 → after_restore → カーソル表示 → 可視域の計算）→ 窓の要求を再開|記録を保つ（kernel が実効の表を戻す）|—|
|未取得の終了（内部80 の bit31 なしで fs の owner、起動の戻りが 0）|child_exited・launch_returned が released|落とす（kernel が取消済み）|次の observe で再開。画面は譲る前のまま|保つ|—|
|復元の失敗（kernel の gui_display_failed）|handler.rs の入口が quit|落とす|再開しない（quit の間、observe は active を落とさない）|捨てる|既存の SWITCH_CUI → switch_cui → gx::close|

#### 色の貸出（M2b-2）

```rust
const LEASE_RECS: usize = GUI_SLOT_MAX;                      /* 4 件。同時に走る GUI アプリの数 */
struct LeaseRec { used: bool, win: u32, mask: [u32; 8], rgb: [u32; 256] }   /* 窓の要求。XRGB（×17 済み） */
struct Eff { win: u32, mask: [u32; 8], saved: [u32; 256] }  /* 有効な 1 件と、貸す前の元色 */
pub fn request(st: &mut GuiState, owner: i32, first: u16, count: u16, rgb: &[GuiRgb; 16]) -> i32;
pub fn reconcile(st: &mut GuiState) -> i32;
```

- 要求の記録は static の表 4 件（1 件 1,060 B）。Win の lease_mask・lease_rgb を、表の番号の 1 欄に替える。窓は最初の count>0 の 7 で空きを取り、count=0・窓の破棄・owner の回収で返す。空きが無い時の 7 は NOSPC で、その窓の要求は前のまま。
- request の確かめは今の順に足す: focus の窓が本人の物でなければ INVAL、count が 16 を超えれば INVAL、各成分が 0〜15 でなければ INVAL、範囲は gx の colors（N）・lease_mask・lease_first・lease_count で見る（N が 0 なら NOSYS）。
- reconcile の順は §2.5 のとおり（gfx2_draw_flush → 欄19 で N 色 → Eff の元色を戻す → 次の窓の元色を控える → 要求色を重ねる → 欄31 を 1 回）。0 の時だけ Eff を入れ替え、通知と全面の dirty。負なら Eff と pending を変えずに rc を返す。fullscreen が active の間は入口で 0 を返す（pending は保つ）。
- rc の行先: op_commit は COMMIT の rc として返す（COPY・確定・issued・通知は 0）。wm_cycle（WAIT）と、失焦・破棄の後の周は rc を捨てる。pending が残るので次の周が同じ処理を通る。
- 有効だった窓が先に消えても、Eff（元色）は欄31 が 0 を返すまで残す。消えた窓への通知は今の notify のとおり送らない。
- leave の前（switch_cui と main の終了）は、要求を全部返して reconcile を 1 回呼び、戻りに依らず gx::close に進む（次の enter が色を既定に戻す）。WM は M2 では mode_set を呼ばない。
- 詳細5 の層の再表示は、層が入る 5b の受入に足す。M2 の完了点は、全 head の書込みと of_fb の確定画像の再表示まで（詳細2 §2.6 の今の実装）。

#### client（M2b-3・M2b-4）

- 管理元は 1 つ。userland/rust/libos32gui/src/gstate.rs の GState に本人の GX（gfx2_draw_attach で取る）・a・ag・fmt を足し、surfaces の種別を「窓の本人 S」「オフスクリーン」の 2 つ（どちらも GXSurface）にする。窓の一覧は今の uistate.rs の windows。C の入口（shlib.rs の os32gui_*）と Rust の入口は同じ表を使う。
- client.rs の init: op 1（arg は 3）→ GuiRespInit を複製 → gfx2_draw_attach(adapter)。
- window.rs の窓の作成: op 16 → op 22 で client の寸法 → gfx2_draw_create（INIT の fmt、GX_USAGE_CPU）→ op 26。26 か面の作成が負なら、作った面を free して op 17 を出し、その rc を返す。
- draw.rs の Painter は本人 S を宛先にする（原点 0、クリップは今の基底クリップとスタック）。塗り・点・行は gfx2_draw_fill・put、読みは get、文字は mono、ビットマップは copy（鍵つき）、XOR は gfx2_draw_extended の MASKED_ROP の FILL（詳細3 §2.2）。旧 lib の直書き（gfx_fb・gfx_direct・gfx_cmd_enqueue_*）を外す。
- client.rs の commit: gfx2_draw_flush の後、window が 0 なら uistate の windows を添字の昇順に並べ、生きている窓ごとに op 4。最初の負 rc で止めてそれを返す。0 でなければその窓だけ。op 4 が NOSPC を返した窓には、同じ面・同じ寸法の 19（出し直し）を 1 回出してから NOSPC を返す（面は作らず、返しもしない。19 も負ならその rc）。この再開の処理は 1 つの関数にし、scroll.rs の先頭の op 4 が NOSPC を返した時も同じ関数を通す（S の中の移動と op 82 は 0 回で、NOSPC を返す）。app.rs の run_vt は、commit の NOSPC を終了にせず、その周を終えて次の POLL へ進む。
- scroll.rs: op 4 → S の中の重なる copy → flush → op 82。S の移動か 82 が負なら op 5 を 1 回出して元の rc を返す。その op 5 も負なら op 5 の rc を返す（§2.4 の 82 の行）。
- 画面の情報（gstate.rs の refresh_screen_info）: 幅と高さは gx_head_now の w・h、format は KAPI の gfx2_session_info の display_fmt（値は旧 GFX_FMT_* の 0・1 と同じ）、bpp は 4・8・16・32、flags は 0、貸出の範囲は session_info の 3 欄。ScreenInfo の型は変えない。

共通 POLL（client.rs の poll。C の os32gui_poll も同じ関数に入る）の順。

1. 全部の生きている窓に、添字の昇順で op 27。応答の a/ag が GState の値と違えば、古い GX を close（戻りは見ない）して attach し直す（オフスクリーンの中身は失われ、その行は無効になる。装置の故障と登録のやり直しの時だけ）。bound=0 の窓は、新しい S を作る → op 26 → 0 なら古い S を free して差し替え、全面を invalidate。負なら新しい S を返し、最初の負 rc を覚えて次の窓へ進む。
2. 1 で負があれば、op 2 を出さずにその rc を返す（読んだイベントは無い。次の POLL が同じ手順をやり直す）。
3. gfx2_draw_flush → 内部の op 2（client.rs の非公開の関数。公開の call と shlib.rs の os32gui_raw_call は op 2 に INVAL を返す）→ 未読を out に複製し、複製した件数だけ head を進める。
4. out の中の sub=1 の Configure を前から順に処理する。新しい S を作る → 内部の op 19 → 0 なら古い S を free して差し替え、out から同じ窓の Configure と PAINT を全部除く。面の作成が負（19 は 0 回）か 19 が負（新しい S を返す）なら、その 1 件を RESIZE_FAILED に置き換える。
5. 残りを元の順で詰めて件数を返す。on_overflow・on_raw・個別の callback は、app.rs がこの戻りの後に呼ぶ。

#### shlib の表（M2b-5）

- 版 3・125 欄。欄124 を末尾に足す。

```c
/* 欄124。同じ AS の全画面のアプリが、自分の所有 GX の画面に shlib の描画を出す時に 1 回呼ぶ。 */
int os32gui_shlib_borrow(GX *owner);   /* gfx2_draw_borrow_display(owner) を GState の GX にする */
```

- 欄0（os32gui_shlib_init）は KAPI を受け取るだけにし、面は掴まない。その後に欄1（os32gui_client_init。窓の client）か欄124（全画面）のどちらか一方を呼ぶ。もう一方を後から呼ぶと BUSY。借用の返却は既存の欄（os32gui_gfx_detach）が gfx2_draw_close を呼ぶ。sdk/rust/os32api/src/gui/stub.rs に E_SHLIB_BORROW＝124、SHLIB_NFUNC＝125。stub.rs の check_gfx は欄0 の呼び直しをやめ、画面の情報の照会だけにする。欄124 を使う今の木のプログラムは userland/rust/x86/gdi_test の 1 本で、同じ枝番（M2b-5）で全部を移す: gfx2_draw_enter で所有 GX を取る → 欄124 → 自分の描画は GX、文字と部品は shlib → gfx2_draw_present → 借用の返却 → gfx2_draw_close。数えの読みは kdebug_call。旧の init・確定・shutdown は残さない。
- 欄16・47 は名前を os32gui_reserved_16（戻り i32 の NOSYS、出力は書かない）・os32gui_reserved_47（戻りなし、出力は書かない）にする。stub.rs は定数 E_RESERVED_16・E_RESERVED_47 だけを残し（tools/mkshlib.py の番号と名前の照合が通る）、呼ぶ関数と draw.rs の stats・try_stats を外す（client.rs の stats は M2a-2 で外してある）。mkshlib.py の sym_to_const の special の 2 行を外す。同じ枝番で、userland/rust/libos32gui_stub の client.rs の stats（E_CLIENT_STATS を呼ぶ包み）と draw.rs の stats（E_GFX_STATS を呼ぶ包み）、lib.rs の stats の再公開を外す（定数の名前を替えるとコンパイルできないため）。包みの呼び手は、今の木では M2a-2 で替えた gui_bench だけ。
- M2 の製品 export 版 3・125 欄と wire 3 を 6a でも維持し、R1 は同じ表で再包装する。export 版 4・126 欄は独立探針だけで使う。

#### PowerMac の静的な client（M2b-6）

PowerMac は shlib を持たない（2026-12-05 のユーザーの選択）。同じ libos32gui を静的にリンクし、C からは shlib.rs の os32gui_* を同じ名前・同じ署名で直に呼ぶ。

- 新設 sdk/include/os32/os32_gui_client.h（GNU89）に、guiprob が使う分の宣言（os32gui_shlib_init・os32gui_client_init・os32gui_poll・os32gui_wait・os32gui_commit・os32gui_win_create・os32gui_win_destroy・os32gui_win_client_rect・os32gui_create_window_surface・os32gui_fill_rect）を置く。
- os32gui_window_surface（欄 81）も宣言し、PAINT 時に win_create で BIND 済みの面を取得する。
- KAPI の記号（os32_kapi_v89）は、USER の CRT と userland/rust/libos32gui/src/cfgro.rs の両方が定義している。libos32gui に cargo の feature を 1 つ（shlib）足し、cfgro.rs のその定義と、shlib.rs の表（.shlib_hdr の global_asm）は feature が有効な時だけ組む。無効の時、cfgro.rs は同じ記号を extern で引く（CRT の定義を使う）。build/programs.mk の libos32gui.shlib 用の cargo だけが --features shlib を付ける。静的な client は付けない。
- build/ppc-user.mk に、libos32gui を powerpc-os32-none で組む規則（今の PPC_GUI_LIB と同じ cargo の形、-p libos32gui、feature なし、出力は別の target-dir）と、guiprob の .elf のリンクへの追加（その archive、PPC_GFX2、userland/lib/cfg と userland/lib/host と lib/utf8.c を PPC_USER_FLAGS で組んだオブジェクト）。
- userland/ppc/guiprob.c は、INIT・窓の作成・イベントの取得を上の口に替える。同じ POLL の PAINT をすべて os32gui_fill_rect で塗ってから os32gui_commit(0) を 1 回呼ぶ。位置の照会は os32gui_win_client_rect。
- リンクで未定義の記号が出た時は、実装者は埋めずに最後まで流し、全部を 1 枚の一覧で返す（詳細1 §5 の冒頭と同じ止まり方）。設計者が 1 回で埋める。

直接 gui_call を使う物の割り振り。

|プログラム|今の使い方|M2 での扱い|
|---|---|---|
|userland/diag の gui_busy.c・trim_front.c・trim_back.c・h2_stack.c・gui_call_test.c・stop_loop.c・av_test.c、h3 の fixture.inc|INIT・窓の作成・POLL・WAIT だけで、描かない|低水準のまま。窓は BIND しない（PAINT は来ない。ほかのイベントは来る）。変更は無い（定数が 3 になる）。gui_busy.c は PAINT を数えて報告するだけで待たない。未 BIND なので数えは 0 になり、ゲストの受入が PAINT の数を見ていれば、その期待を 0 に直す（M2-統合）。|
|userland/rust/v12_api_test|libos32gui の上に、直接の op 2 が 2 か所|client の poll に替える（M2b-4）。|
|userland/ppc の guiprob.c・guiprob_exclusive.h|INIT・作成・POLL を手で行う|共通の client へ（M2b-6）。guiprob_exclusive.h の全画面の試行は M2c-7。|

#### R1 の境目

**決定の出所（2026-12-16、ユーザー決定）**　R1-2 で KAPI を分野ごとに並べ替える。後方互換の確認は不要。公開 gfx2_flip は残す。

- 旧描画23口を削除し、旧位置を予約しない。対象名と順序は §4、現世代の両機種の再構築と受入は §5 に従う。
- 公開 gfx2_flip（並べ替え前の283）と gfx2_palette（同285）は削除対象の23口に含めず、レガシーとして名前・形・動作を保つ。
- kernel 内部の旧実体は R1-2 後に参照を調べ、未参照の物だけを R1-3 で外す。
- raw の親の退避と復元（sys/hal/gfx/gfx_core.c の capture_parent・restore_parent の、binding を持たない親の枝と session_read_scan）と、その試験（gfx2_session_switch の原点・未確定 2 画素の場合）は R1-4 が外す（詳細1 の末尾の「後で削る候補」）。

## 3　旧入口の棚卸しと大きさ

以下の番号は sdk/kapi.json の api 配列の添字。各行の出所は schema の項目と基点で SDK/userland が当該欄を直接参照する各ファイルの先頭箇所。生成物は schema から更新する。上位ラッパと最終リンクの確認は §5 の R1 に含む。

|旧 KAPI 名|直接参照（同一ファイルは最初の行）|後継|
|---|---|---|
|gfx_init|userland/diag/gfx200_test.c（main）、userland/diag/gfx2_i1.c（main）、userland/diag/gfx2_i2.c（main）、userland/diag/gfx2_i3.c（main）、userland/diag/gfx2_rh.c（main）、userland/diag/hal_test.c（main）、userland/diag/pc98/hwscroll_probe.c（probe_mode）、userland/diag/pc98/pegcchk.c（main）、userland/lib/gfx/libos32gfx_core.c（libos32gfx_init）、userland/ppc/dispprb.c（lifecycle）、userland/ppc/gfx2prob.c（drawing）、userland/ppc/surfprob.c（main）、userland/ppc/v89probe.c（main）|enter(0) で所有 GX|
|gfx_init_200|userland/diag/gfx200_test.c（main）、userland/diag/gfx2_i2.c（GFX2_POOL_SYSMEM）、userland/diag/gfx_demo200.c（main）、userland/diag/pc98/hwscroll_probe.c（probe_mode）、userland/ppc/dispprb.c（present_probe）|200行の列挙→該当 mode を enter、後述の論理200行を代替|
|gfx_shutdown|userland/diag/gfx200_test.c（main）、userland/diag/gfx2_i1.c（main）、userland/diag/gfx2_i2.c（main）、userland/diag/gfx2_i3.c（main）、userland/diag/gfx2_rh.c（main）、userland/diag/hal_test.c（main）、userland/diag/pc98/hwscroll_probe.c（main）、userland/diag/pc98/pegcchk.c（main）、userland/diag/shutdown_probe.c（main）、userland/gshell/src/lib.rs（switch_cui）、userland/lib/gfx/libos32gfx_core.c（libos32gfx_shutdown）、userland/ppc/dispprb.c（lifecycle）、userland/ppc/gfx2prob.c（GFX2_USE_SCANOUT）、userland/rust/hello_gfx/src/lib.rs（main）、userland/shell/shell.h（sh_pipe_free）|所有 GX の close→leave|
|gfx_present|userland/diag/pc98/pegcchk.c（main）、userland/ppc/dispprb.c（present_six）|present(NULL) で同期確定|
|gfx_hardware_scroll|userland/diag/pc98/hwscroll_probe.c（probe_mode）、userland/lib/tilemap/tilemap_bg.c（tilemap_scroll_hw）、userland/ppc/dispprb.c（present_probe）|本人面の重複対応 copy と露出行再描画、原点の循環は呼び手で保持。PC-98 固有機能の後継は [PC98_LEGACY_DESIGN](PC98_LEGACY_DESIGN.md) の専用ライブラリ。|
|gfx_present_rect|userland/diag/bench_scale2x/main.c（test_present_rect）、userland/diag/gfx2_i2.c（GFX2_POOL_SYSMEM）、userland/diag/gfx_demo200.c（main）、userland/ppc/dispprb.c（present_six）、userland/ppc/gfx2prob.c（drawing）|present(&r) で交差だけ確定|
|gfx_set_palette|userland/diag/gfx200_test.c（main）、userland/diag/pc98/hwscroll_probe.c（probe_mode）、userland/gshell/src/wm.rs（install_system_palette）、userland/lib/gfx/draw/gfx_dump.c（gfx_load_vdp）、userland/lib/tilemap/tilemap_core.c（tilemap_set_palette）、userland/rust/x86/gdi_test/src/lib.rs（main）|draw_palette、旧 RGB444 は×17|
|gfx_get_palette|userland/gshell/src/wm.rs（save_palette）、userland/lib/gfx/draw/gfx_dump.c（gfx_screenshot）|palette_get で論理表取得|
|gfx_get_framebuffer|userland/diag/bench_scale2x/main.c（test_scale2x_to_bb）、userland/diag/pc98/pegcchk.c（main）、userland/lib/gfx/libos32gfx_core.c（gfx_refresh）、userland/ppc/dispprb.c（present_probe）、userland/ppc/gfx2prob.c（drawing）|画面は screen、CPU 操作は通常 S の lock または put/get|
|gfx_add_dirty_rect|userland/diag/bench_scale2x/main.c（test_dirty_rect）、userland/diag/blit_test2.c（draw_fps）、userland/diag/gfx200_test.c（test_fps_benchmark）、userland/diag/pc98/hwscroll_probe.c（probe_mode）、userland/diag/rotate_test.c（draw_fps）、userland/gshell/src/wm.rs（queue_present）、userland/lib/gfx/draw/gfx_copy.c（gfx_copy_rect）、userland/lib/gfx/draw/gfx_draw.c（gfx_clear）、userland/lib/gfx/draw/gfx_dump.c（gfx_load_vdp）、userland/lib/gfx/draw/gfx_raster.c（gfx_present_with_raster）、userland/lib/gfx/draw/gfx_rotate.c（gfx_blit_affine）、userland/lib/gfx/draw/gfx_sprite.c（gfx_draw_sprite）、userland/lib/gfx/draw/gfx_surface.c（gfx_blit）、userland/lib/gfx/geom/gfx_circle.c（gfx_circle）、userland/lib/gfx/geom/gfx_fill.c（gfx_scanline_fill）、userland/lib/gfx/libos32gfx_core.c（gfx_present）、userland/lib/gfx/text/gfx_font.c（gfx_putchar）、userland/lib/gfx/text/gfx_kcg.c（direct_one）、userland/lib/tilemap/tilemap_compose.c（flush_drawn_dirty）、userland/ppc/dispprb.c（present_six）、userland/rust/x86/gdi_test/src/fontbench.rs（run）、userland/rust/x86/gdi_test/src/lib.rs（main）、userland/rust/hello_gfx/src/lib.rs（main）|実書込みの run_native/rows 通知へ統合、呼び手の手動 dirty 指定を削除|
|gfx_present_dirty|sdk/example/hello/main.c（main）、sdk/rust/os32api/src/lib.rs（present）、userland/diag/bench_scale2x/main.c（test_dirty_rect）、userland/diag/blit_test2.c（main）、userland/diag/gfx200_test.c（main）、userland/diag/gfx_demo200.c（main）、userland/diag/pc98/hwscroll_probe.c（probe_mode）、userland/diag/rotate_test.c（main）、userland/gshell/src/wm.rs（flush_present）、userland/lib/filer/filer_core.c（filer_open）、userland/lib/tilemap/tilemap_compose.c（tilemap_present）、userland/ppc/dispprb.c（present_six）、userland/rust/x86/gdi_test/src/fontbench.rs（run）、userland/rust/x86/gdi_test/src/lib.rs（main）、userland/rust/hello_gfx/src/lib.rs（main）|present(NULL)。PC-98 固有機能の後継は [PC98_LEGACY_DESIGN](PC98_LEGACY_DESIGN.md) の専用ライブラリ。|
|gfx_present_nosync|userland/diag/gfx200_test.c（test_fps_benchmark）、userland/ppc/dispprb.c（present_six）|同期 present に統合。PC-98 固有機能の後継は [PC98_LEGACY_DESIGN](PC98_LEGACY_DESIGN.md) の専用ライブラリ。|
|gfx_present_raster|userland/lib/gfx/draw/gfx_raster.c（gfx_present_raster_only）、userland/ppc/dispprb.c（present_six）|下記の行別色画像合成へ。PC-98 固有機能の後継は [PC98_LEGACY_DESIGN](PC98_LEGACY_DESIGN.md) の専用ライブラリ。|
|gfx_screen_info|userland/diag/hal_test.c（main）、userland/diag/kapi_cost.c（main）、userland/diag/pc98/pegcchk.c（main）、userland/gshell/src/gserial.rs（execute）、userland/gshell/src/wm.rs（ScreenInfo）、userland/lib/gfx/libos32gfx_core.c（gfx_refresh）、userland/ppc/dispprb.c（present_probe）、userland/ppc/guiprob_exclusive.h（exclusive_trial）、userland/rust/libos32gui/src/gstate.rs（refresh_screen_info）|session_info＋screen の desc＋mode_get|
|gfx_hw_fill_rect|userland/diag/hal_test.c（main）|fill（HW 適合は詳細3の実面判定）|
|gfx_hw_blit|userland/diag/hal_test.c（main）|copy（同一面重複も検査）|
|gfx_stats|userland/diag/hal_test.c（main）、userland/gshell/src/gserial.rs（execute）、userland/gshell/src/handler.rs（op_stats）、userland/gshell/src/typical_ops.rs（stats）、userland/ppc/display_probe_stats.h（probe_stats_begin）、userland/rust/x86/gdi_test/src/lib.rs（draw_stats）、userland/rust/libos32gui/src/draw.rs（try_stats）|製品の診断は gfxdiag の結果照合、既存観測専用項目は kdebug に移す|
|gfx_lease_palette|userland/gshell/src/lease.rs（apply）|WM op7→palette_replace の一括更新|
|gfx_screen_owner|userland/diag/shutdown_probe.c（main）、userland/gshell/src/fullscreen.rs（observe）、userland/gshell/src/input.rs（capture_keyboard_observed）、userland/gshell/src/multiapp.rs（fullscreen_restore_pending）、userland/ppc/dispprb.c（present_probe）|session_info.owner_app、WM の一回譲渡状態|
|gfx_surface_lease|userland/ppc/surfprob.c（main）|窓は本人 S/26、同 AS 全画面共有は borrow_display、raw の画面は screen_surface の role/権限照合|
|gfx_osri_show|userland/ppc/dispprb.c（main）|osri_show、同じ path/duration|
|gfx_hw_submit|userland/lib/gfx/draw/gfx_cmd.c（gfx_flush）|GX queue→submit の done/fence、残部を明示処理|
|gfx_hw_get|userland/lib/gfx/draw/gfx_cmd.c（gfx_cmd_get）|同期 get（READBACK）|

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

### 利用機能別の移行（M2c）

§3 の最初の表は KAPI の関数名ごとの直接参照。移す単位は利用機能で、旧 KAPI の直呼びと、同じ機能の旧 lib（userland/lib/gfx の libos32gfx.h・gfx_font.h・lconsole.h）の入口を分けて並べる。GX と面の持ち主は「画面を取るプログラムの main」の 1 つで、lib は面を自分で開かず、呼び手から宛先を受け取る。接続は両 CPU とも静的な libos32gfx2.a。PC-98 の窓のアプリだけ libos32gui.shlib（§2.6 の client）。

|利用機能|旧 KAPI 名|旧 lib の入口|今の木の呼び手|新しい形と持ち主|枝番|
|---|---|---|---|---|---|
|全画面の取得と終了|gfx_init・gfx_init_200・gfx_shutdown|libos32gfx_init・libos32gfx_attach・libos32gfx_attach_checked・libos32gfx_check・libos32gfx_shutdown|userland/diag の C の探針、userland/rust の hello_gfx・font_test・t5a_display・gdi_test、userland/ppc の dispprb・gfx2prob・surfprob・v89probe、sdk/example/hello、userland/shell の cmd_filer.c|main が gfx2_draw_enter（200 行は gfx2_draw_enter_200）で所有 GX を取り、gfx2_draw_close で返す。userland/shell/shell.h の sh_gfx_restore は外す（close が leave する）。|gdi_test は M2b-5。ほかは M2c-6・M2c-7|
|確定|gfx_present・gfx_present_rect・gfx_add_dirty_rect・gfx_present_dirty・gfx_present_nosync|gfx_present・gfx_flush・gfx_copy_rect の通知|同上と userland/lib/tilemap・userland/lib/filer|gfx2_draw_present（全面は NULL、部分は矩形）。手で積む dirty は外す（書いた画素が dirty になる）。|gdi_test は M2b-5。ほかは M2c-5・M2c-6・M2c-7|
|基本の図形|gfx_hw_fill_rect・gfx_hw_blit・gfx_hw_submit・gfx_hw_get|gfx_clear・gfx_pixel・gfx_get_pixel・gfx_hline・gfx_vline・gfx_line・gfx_rect・gfx_fill_rect・gfx_copy_rect と gfx_cmd の一群|同上と userland/lib/filer|呼び手が gfx2_draw_fill・line・put・get・copy を宛先の面に直に呼ぶ。|M2c-5・M2c-6・M2c-7|
|高位の図形|—|gfx_fill_tri・gfx_circle・gfx_fill_circle・gfx_ellipse・gfx_fill_ellipse・gfx_arc・gfx_circle_thick・gfx_bezier2・gfx_bezier3・gfx_bezier3_thick・gfx_scanline_fill と辺の表の一群、lconsole の一群|今の木に呼び手は無い|移さない（PM 決定 2026-12-11。呼び手の無い機能を足さない、[POLICY_DEV](../../POLICY_DEV.md) §10）。R1-2 で旧 archive と一緒に無くなる。外部の apps・game が要る時は H-7 の再開の時に決める。|—|
|面・sprite・保存と復元|gfx_get_framebuffer・gfx_surface_lease|gfx_create_surface ほか面の一群、gfx_blit・gfx_blit_colorkey・gfx_blit_transparent、gfx_save_rect・gfx_restore_rect、gfx_create_sprite ほか sprite の一群|userland/diag の blit_test・blit_test2・bench_scale2x、userland/lib/tilemap|面は gfx2_draw_create（本人の S）、blit は gfx2_draw_copy（鍵は raw_key）、保存と復元は get・put（バッファは呼び手）。sprite は下の形。画面の直の番地（gfx_get_framebuffer）と面の貸出（gfx_surface_lease）は使わない。|M2c-3・M2c-5・M2c-6|
|文字|—|gfx_draw_font・kcg_set_scale・kcg_draw_ank・kcg_draw_kanji・kcg_draw_utf8・gfx_putchar|userland/diag、userland/lib/filer|下の形（宛先と倍率を引数で渡す）。|M2c-4|
|色|gfx_set_palette・gfx_get_palette・gfx_lease_palette|—|userland/diag の gfx200_test・hwscroll_probe、userland/lib/tilemap、userland/lib/gfx の gfx_dump.c、userland/rust の gdi_test|gfx2_draw_palette（旧 RGB444 は ×17）、読みは KAPI の gfx2_palette_get。gfx_lease_palette は WM だけが使っていた口で、§2.6 の色の貸出が置き換える。|gdi_test は M2b-5。ほかは M2c-5・M2c-6・M2c-7|
|回転・200 行・行ごとの色|gfx_init_200・gfx_present_raster|gfx_blit_rotated・gfx_blit_affine・gfx_raster_clear・gfx_raster_add・gfx_present_raster_only・gfx_present_with_raster|userland/diag の rotate_test・gfx200_test・gfx_demo200|上の「ライブラリ固有の後継」（L0 で実装済み）。|M2c-2・M2c-6|
|画面の移動|gfx_hardware_scroll|—|userland/diag の hwscroll_probe、userland/lib/tilemap の tilemap_bg.c、userland/ppc の dispprb|本人の面の重なる copy と露出行の描き直し。原点の循環は呼び手が持つ。|M2c-5・M2c-6・M2c-7|
|画面の情報と所有者|gfx_screen_info・gfx_screen_owner|—|下の「診断の採取元」|同左|M2c-7|
|OSRI の表示|gfx_osri_show|—|userland/ppc の dispprb|osri_show（同じ path と duration）|M2c-7|

**高位の関数の形。** 移すのは、今の木の呼び手が使っている sprite と文字、その中で要る共通の部だけ。宣言は新設 userland/lib/gfx/libos32gfx2.h（GNU89。build/sdk.mk の今の規則で SDK に入る）、実体は userland/lib/gfx/v2 の新設 text.c・sprite.c（両 CPU の libos32gfx2.a に wildcard で入る）。規則は 1 つ: 旧名の gfx_ を gfx2_draw_ に替え、第 1 引数に宛先の GXSurface を足し、色は GXColor にする。中の画素の書込みを gfx2_draw_fill・line・put・get・mono・copy に替えるだけで、算法は今のソースのまま移す。暗黙の状態（現在の画面、倍率、dirty の抑止）は持たない。

|旧|新|
|---|---|
|gfx_draw_font(x,y,pat,w_bytes,h_lines,fg)|呼び手が gfx2_draw_mono を直に呼ぶ。|
|kcg_set_scale・kcg_draw_ank・kcg_draw_kanji・kcg_draw_utf8|gfx2_draw_kcg_utf8(GXSurface *d,int x,int y,const char *utf8,int scale,GXColor fg,const GXColor *bg) と、同じ引数の並びの gfx2_draw_kcg_ank・gfx2_draw_kcg_kanji。倍率は引数。|
|gfx_putchar|gfx2_draw_putchar(GXSurface *d,int x,int y,int ch,GXColor c)。gfx_puts・gfx_printf は今の木に呼び手が無いので移さない。|
|gfx_create_sprite・gfx_free_sprite・gfx_draw_sprite・gfx_sprite_save_bg・gfx_sprite_restore_bg|gfx2_draw_sprite_create(GX *g,…)・gfx2_draw_sprite_free・gfx2_draw_sprite_put(GXSurface *d,…)・gfx2_draw_sprite_save・gfx2_draw_sprite_restore。下地は本人の S に get で控える。|

userland/lib/filer・tilemap は、初期化の口に宛先の面の引数を 1 つ足し、中の描画を上の形に替える（M2c-5）。宛先は、tilemap が呼び手の main が取った画面か本人の S、filer は画面だけ（gfx2_draw_present は画面だけを確定し、filer は入力を待つ間画面を占めるので、呼び手が S を画面へ写す機会が無い。PM 決定 2026-12-16、確定のコールバックは呼び手が無いので足さない）。shell の filer（cmd_filer）は filer_draw の文字の画面（TVRAM）で GX の対象外。GX にした filer_open の呼び手は外部の apps（H-7 で保留）で、受入はその再開の時。背景や画面の状態を lib が自分で開く事はしない。userland/lib/ui と userland/lib/md は今の木に呼び手が無いので移さない（PM 決定 2026-12-11）。旧 lib に依っていて R1-2 の後は組めなくなるので、M2c-5 で build と配布から外す（§4）。

**診断の採取元。** 旧の診断の口を読んでいる物は、次の採取元に替える。製品の像に測定の口は足さない。

|旧の項目|今の読み手|新しい採取元|枝番|
|---|---|---|---|
|gfx_stats の 4 つの数え（present_bytes・hw_ops・io_accesses・commits）|userland/gshell の gserial.rs（px）・typical_ops.rs（GOP1）、userland/rust の gui_bench・gdi_test、userland/diag の hal_test.c、userland/ppc の display_probe_stats.h（dispprb・gfx2prob）|既存の KAPI の kdebug_call に op を 1 つ足す（sys/include/gfx_measure_wire.h に GFX_STATS_QUERY、buf は GFX_Stats の 16 B）。受けるのは共通の sys/kern/module/kdebug_call.c の 1 行で、計測の像（KDEBUG_MEASURE）の時だけ今の gfx_stats の中身を返す。製品の像は今の kdebug_call の戻りのまま。読み手は呼出しを 1 つ替える。DRAW の確定の数えは §2.6「GUI wire の型」。|口と数えは M2a-2。読み手は、gui_bench が M2a-2、gdi_test が M2b-5、残り（KAPI の gfx_stats を直に読んでいる物）が M2c-7。|
|op 6 と shlib の欄16・47|userland/rust の gui_bench（client の stats）|gui_bench が kdebug_call を直に呼ぶ。|op 6 の予約と同じ M2a-2（欄16・47 の予約は M2b-5）|
|gfx_screen_owner（画面の所有者）|userland/gshell の fullscreen.rs・input.rs・multiapp.rs|WM の中の全画面の状態（§2.6）。|M2b-1|
|gfx_screen_owner|userland/diag の shutdown_probe.c、userland/ppc の dispprb.c|KAPI の gfx2_session_info の owner_app。|M2c-6・M2c-7|
|gfx_screen_info（画面の情報）|userland/gshell の wm.rs・gserial.rs|gx の w・h・fmt と貸出の欄（§2.6）。|M2a-1|
|gfx_screen_info|userland/rust/libos32gui の gstate.rs|§2.6 の client の「画面の情報」。|M2b-3|
|gfx_screen_info|userland/diag の hal_test.c・kapi_cost.c・pegcchk.c、userland/ppc の dispprb.c・guiprob_exclusive.h|KAPI の gfx2_head_info（w・h・mode_id）と gfx2_session_info（形式・色数）。|M2c-6・M2c-7|

gfxdiag のソースは userland/system/gfxdiag.c に置く（userland/diag の物は userland/deploy.yaml で試験の札に限る規則なので、通常の像に入らない）。

像ごとの配置と実行時のメモリ。

|像・所有者|概算と上限|
|---|---|
|共通 kernel 両像|復帰画像は必要時の pitch×高さ/head、旧参照保持で済むものは共有。MINIMAL は選択された提供者だけ。vmkernel.lz4 ≤508 KiB、FD 空き≥64 KiB、kdebug.bin image/mem 各≤256 KiB を最終像で確認。|
|両 SDK・resident・shlib|queue=64×80+8192=13,312 B/実体、色表最大1,024 B、借用は queue 増分0。窓 S は pitch×高さ、lease bitmap 32 B＋色最大1,024 B/要求窓。rollback 用色は一時表、同時有効 lease は1件。|
|gfxdiag|両機種の /bin に GFX 宣言付きで収録。PowerMac では HDD に導入した /bin に在り、CD だけで起こす時は PPC_ROOT_DIAG=1 で組む。fixture と物理観測は host/kdebug/外部採取に置く。製品に測定器を加えない。|

## 4　ファイルごとの変更と段分け

下の新設 .c/.rs は作る半日〜1日の小段でビルド/モジュール一覧にも登録する。既存集約ファイルの変更は接続だけ。新規 kernel ソースは build/sources/ownership.mk と common.mk の実行集合、SDK は build/libs.mk と PPC の対応 archive、Rust は親 mod に同時追加する。

|段（依存）|ファイル・規模（行数概算）|
|---|---|
|順序 fixture（最初）|§5 冒頭の host fixture とその変異だけを登録し、正常例が通り変異が落ちることを確認する。製品の変更は K0a から始める。|
|K0a（順序 fixture 後）|実装済み（main）。sdk/kapi.json の K0a 追加10欄と版98、gfx2_submit の入力の Rust *const 生成と型付き SDK 宣言、sdk/include/os32/os32_gfx2_draw.h と Rust 対応宣言。sys/kern/exec/shell_service.h/c と userland/gshell/src/ffi.rs に表の取得口・版・32欄。§2.1 の静的探針を両機種、shlib 探針を PC-98 の試験像に置いた。|
|K0b（K0a）|実装済み（main）。sys/hal/gfx/v2/session.c・session.h（譲渡・停止・親の復帰）、sys/hal/gfx/gfx_core.c（capture_parent・restore_parent・gfx_exit_stop・gfx_enter_for・gfx_leave_for）、sys/kern/exec/appslot.c（appslot_gfx_arm・appslot_gfx_commit）、exec_finish.inc と exec_schedule.inc（通常終了/park の kill）、lease.c（退出の取消）、shell_service.c（欄32 handoff_arm・欄33 head_info）。色表の全更新は詳細1が K1c-確定で実装する。設計より多い実装は末尾「シングルタスクの棚卸し」の候補に並べ、この段では直さない。|
|L0（K0a 後、結合は1〜3後）|実装済み（main）。userland/lib/gfx/v2/{context,surface,transfer,affine,raster,canvas200,queue,color}.c。queue.c は詳細3と共有し、詳細8の context と借用 GX はその実体を使う。両 SDK の高位 wrapper、build/libs.mk、programs.mk、ppc-user.mk の機種別（共有は PC-98 のみ） の最終リンクは結合の段で行う。|
|M2a（L0、詳細1〜3の受入後）|os32_gui_shared.h、gui/proto.rs 各約30行（版3、op 19/26/27、kind 17）。詳細1が K1c で供給する window_copy.c の BIND/COPY（欄28〜30）に WM handler を接続。userland/gshell/src/window_bind.rs 約100行新設（BIND の記録、27 の応答、復帰後の a/ag の比較、17 と reclaim_owner からの unbind_window）。wm.rs の描画と確定を resident 表の submit・present_draw へ移す。input.rs は提案/確定の配送、handler.rs、slot.rs、kbdnav.rs、multiapp.rs、scroll_op.rs を接続する。WM 表に欄は足さない。kernel の gui.c は 81 を今のまま保つ。枝番は下の「M2・R1 の枝番」（M2a-1〜M2a-5）。|
|M2b（M2a）|同 gshell/src/lease.rs 約90行、fullscreen.rs/lib.rs 各約30行。持越しの GFX2-K0B-WM-MUTATIONS（reserve の BUSY の守り、child_exited の予約落とし、launch_returned の owner、fullscreen_restore_pending の awaiting の 4 変異）は、fullscreen.rs に手を入れるこの段が試験の差分で足す（K1c は gshell を変えない）。取得済みの子の 2 回目の gfx_init の文言と戻りは今のまま。userland/rust/libos32gui/src/app.rs（確定 Configure の配送）・window.rs/client.rs（C/Rust 共通 POLL の提案処理） 各約65行、gstate.rs/draw.rs/surface.rs/scroll.rs/shlib.rs と sdk/rust/os32api/src/gui/stub.rs は本人面・同じ表への接続各10〜40行。枝番は下の表（M2b-1〜M2b-6 と M2-統合）。行数は下の表の見積もりが今の main に合わせた値。|
|M2c（利用操作の受入順）|§3の各 C/Rust 呼び手と lib の tilemap・filer、gfx の文字と sprite のうち呼び手が使う分を利用機能単位で移す（各10〜80行）。呼び手の無い lib/ui・lib/md と gfx の図形（geom）は移さずに外す（PM 決定 2026-12-11。§3、下の M2c-3〜M2c-5）。userland/system/gfxdiag.c 新設約170行。既存の両機種の通常像組立に共通のソースの ELF を登録し、各リンク map と像内実体を照合する。SDK の配布は build/sdk.mk の今の規則のまま（libos32gfx2.a とヘッダが入る。sdk/example/hello は M2c-6 で GX に移す）。枝番は下の表（M2c-1〜M2c-7）。|
|R1（最後、直列）|番号依存を外し、全利用者の移行後に旧描画23口を削除し、残る関数を分野順に詰める。旧ライブラリを外して両機種の全成果物を作り直し、不要になった内部処理を整理する。|

K0a/M2/6a/R1 の製品表・包装と import の照合は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1〜S-P-2。実行時の版の照合は既存の各 1 回を使い、足さない。exec の読み込み（sys/kern/exec/os32x_hdr.c（os32x_layout_check）の KAPI ABI 世代と shlib protocol）、shlib の登録（sys/kern/mm/shlib.c）、client の bind の export 版、GUI の INIT の arg。件数と順序は包装の時に mkshlib が確かめる。K0a の ABI 3・protocol 2 から M2 で ABI 4・protocol 3 に上げ、6a でも維持する。R1 は ABI 5、shlib protocol 3、静的子の protocol 0。PC-98 の GUI 製品表は版3・125欄のまま再包装し loader と揃える。版4・126欄は独立探針用。exec、shlib、bind、GUI INIT の既存の照合は変えない。外部 apps/game は H-7 再開承認時に再構築する。

### M2 の枝番（今の main に合わせた割り付け）

上の表の M2a・M2b・M2c の行を、半日〜1 日の枝番に割る。境目の形は §2.6、受入は §5 の「M2・R1 の枝番ごとの受入」、既存の検査は §6。行数は目安。

登録の規則（今の main）。
- userland/gshell/src と userland/rust/libos32gui/src の新しい .rs は、親（lib.rs）に mod の 1 行を足す。build/sources/ownership.mk は置き場の規則に入るので行を足さない。
- userland/lib/gfx/v2 の新しい .c は、build/libs.mk の GFX2_SRC と build/ppc-user.mk の PPC_GFX2_SRC の wildcard で両 CPU の libos32gfx2.a に入る。ownership.mk に `OWN_COMPILE += userland/lib/gfx/v2/<名前>.c|pc98|powermac` を足す。
- sys/hal/gfx/v2 の変更は両機種で組まれるので ppc_common_compile も回す。新しい .c は足さない。
- sdk/include/os32 と userland/lib/gfx の新しいヘッダは置き場の規則と build/sdk.mk の今の複製の規則に入る。行を足さない。
- 両 CPU の新しいプログラム（gfxdiag・gfx2_r1）は、x86 が build/programs.mk の DEFINE_TEST（第 4 引数に置き場、リンクは GFX2_OBJ）と、C_SYSTEM か C_TESTS の除外の並び・programs の依存の並び・build/app.conf の行。PowerMac が build/ppc-user.mk に userland/diag/snd2_test.c と同じ形の compile の規則・PPC_USER_APPS への追加・.elf のリンクに PPC_GFX2。ownership.mk に OWN_COMPILE の 1 行（pc98・powermac）、tests/registry.toml の c_dialect と ring3_instructions のプログラムの一覧に 1 行ずつ。
- host の fixture は tests/support/fixtures/gfx2 に .rs か .c、tests/gfx に runner、tests/registry.toml に検査（spec はこの文書の §5 の見出し、basis は §2.6）。gshell の実物を組む fixture は、今の gfx2_session_handoff と同じ形（実ソースの関数や module を取り込み、ほかの module は fixture の中の代わりの定義、host の rustc）。両 endian で見る物は、gfx2_draw_abi と同じ形（i686-os32-none と powerpc-os32-none で組み、qemu-i386・qemu-ppc で走らせる）。
- 触る検査は、枝番の差分に .claude/skills/os32-touched-checks/touched_checks.py を回して引く。新設・変更した検査は --mutate も完走する。

|枝番（依存）|触るファイルと見積もり|
|---|---|
|M2-準　GX の契約（詳細3 の F-2 の後。main に直に入れる）|userland/lib/gfx/v2/context.c 約 70 行の入替え（gx_quiesce・gx_screen_rebind・gx_head_now の新設、gfx2_draw_mode と gfx2_draw_close の順、WM の head 0）。userland/lib/gfx/v2/gx_internal.h に宣言 3 行。tests/support/fixtures/gfx2/gx_mpeg.inc の sdk_mode_set・sdk_screen の模型に、成功で sid と面世代を進める枝。|
|M2a-1　WM の GX と描画（M2-準と §2.6 の基点。ここから M2b-6 までは統合の枝）|新設 userland/gshell/src/gx.rs 約 170 行。lib.rs 約 25 行（起動・CUI への切替・終了）。wm.rs 約 60 行（queue_present・flush_present・composite_full・read_screen_info・install_system_palette、REGEN の枝を外す）。chrome.rs・desktop.rs・taskbar.rs・startmenu.rs・modal.rs・fep.rs・text.rs・cursor.rs・movecopy.rs・gserial.rs・ffi.rs の描画の呼出しの置換え 約 70 行。新設 fixture gfx2_wm_gx。|
|M2a-2　wire 3 と窓の BIND（M2a-1）|sdk/include/os32/os32_gui_shared.h・sdk/rust/os32api/src/gui/proto.rs 各約 30 行、docs/tasks/gui/PROTO_LAYOUT.md、userland/rust/libos32gui/src/shlib.rs の版の 1 語、userland/gshell/src/reqs.rs 約 25 行。新設 userland/gshell/src/window_bind.rs 約 130 行。handler.rs 約 40 行（op_init・表・emit_paints_win の門）、damage.rs 3 行、wm.rs 約 15 行（Win の bind、destroy_window・reclaim_owner の drop_bind）。sys/hal/gfx/v2/surface.c 約 12 行と a0_weak.c・sys/kern/exec/shell_service.c の 1 行（shell の交代の片付け）。外す名前の全部の参照（handler.rs の op_stats と表、userland/rust/libos32gui/src/client.rs の import と stats、shlib.rs の os32gui_client_stats の本体）。旧の resize の要求を止める（client.rs の win_resize を NOSYS の本体に）。数えの採取元（sys/include/gfx_measure_wire.h と sdk/rust/os32api/src/gui/types.rs の番号、sys/kern/module/kdebug_call.c の 1 行、sys/hal/gfx/v2/draw_dirty.c の gfx2_commit_bound の回数の数え 約 4 行、6 つの提供者の native の present のバイトの数え 各 1〜2 行）と userland/rust/gui_bench 約 10 行。新設 fixture gfx2_wm_bind。|
|M2a-3　COMMIT と SCROLL（M2a-2）|handler.rs の op_commit 約 70 行の入替え、scroll_op.rs 約 30 行。新設 fixture gfx2_wm_commit。|
|M2a-4　提案と確定（M2a-3）|wm.rs 約 50 行（Proposal、set_outer・maximize・restore_size）、input.rs の emit_configure 約 25 行、kbdnav.rs 約 6 行、handler.rs 約 25 行（op_poll・emit_configures・wake_ready）、multiapp.rs 約 6 行、ring.rs の remove_window 約 35 行、window_bind.rs の応答の枝 約 25 行。新設 fixture gfx2_wm_propose（tests/support/fixtures/gfx2/poll_order.py の代理と検査 gfx2_poll_order はこれに替えて外す）。|
|M2a-5　復帰と再 BIND の待ち（M2a-4）|window_bind.rs の after_restore・wake_pending 約 30 行、handler.rs の op_wait 3 行、multiapp.rs 3 行。新設 fixture gfx2_wm_resume。|
|M2b-1　全画面の譲渡（M2a-5）|fullscreen.rs 約 60 行の入替え、lib.rs 約 40 行（run_program・restore_screen・after_exec・switch_cui、色の退避と repaint_full を外す）、wm.rs の save_palette・restore_palette を外す、input.rs 1 行、multiapp.rs 3 行。tests/support/fixtures/gfx2/gfx2_wm_handoff.rs と gfx2_wm_suspend.c の付け替え、持越し GFX2-K0B-WM-MUTATIONS の 4 変異。|
|M2b-2　色の貸出（M2b-1）|lease.rs 約 150 行（要求の表・Eff・request・reconcile）、wm.rs 約 15 行（Win の欄、GuiState の貸出の範囲を gx の欄へ）、handler.rs 約 6 行。新設 fixture gfx2_wm_lease。|
|M2b-3　client の面と BIND（M2a-3。M2b-1・M2b-2 と並行可）|userland/rust/libos32gui/src の gstate.rs 約 50 行、client.rs 約 40 行（init・commit）、window.rs 約 60 行、surface.rs 約 40 行、draw.rs 約 150 行（Painter）、scroll.rs 約 25 行、ffi.rs（旧 lib の宣言を外す）。client.rs の win_resize を GX での交換に（新しい S → 28 B の 19）。新設 fixture gfx2_gui_client の前半。|
|M2b-4　client の共通 POLL（M2b-3・M2a-4）|client.rs の poll 約 90 行、window.rs 約 60 行（提案の応答・再 BIND）、app.rs 約 15 行、shlib.rs 3 行（os32gui_raw_call の op 2）、userland/rust/v12_api_test 約 10 行。fixture gfx2_gui_client の後半。|
|M2b-5　shlib の表と包装（M2b-4）|shlib.rs 約 25 行（版 3・125、欄124、欄16・47 の予約、欄0）、sdk/rust/os32api/src/gui/stub.rs 約 25 行、client.rs・draw.rs の stats を外す、tools/mkshlib.py 2 行。userland/rust/libos32gui_stub の client.rs・draw.rs の stats の包みと lib.rs の再公開を外す。userland/rust/x86/gdi_test 約 60 行（取得・描画・確定・close を GX に、shlib は欄124、数えは kdebug_call。旧の init・確定は残さない）と build/programs.mk の gdi_test のリンク（GFX2_OBJ）。|
|M2b-6　PowerMac の静的な client と guiprob（M2b-5）|新設 sdk/include/os32/os32_gui_client.h 約 40 行、build/ppc-user.mk 約 25 行、userland/ppc/guiprob.c 約 80 行。userland/rust/libos32gui の Cargo.toml に feature の shlib、cfgro.rs と shlib.rs の該当の定義に cfg の 2 か所、build/programs.mk の libos32gui.shlib 用の cargo に --features shlib。PC-98 の入力試験用 guiprob は sdk/gui/stub.c をリンクし、通常のアプリと同じ libos32gui.shlib の既存の表を呼ぶ。|
|M2-統合　切替と両像の受入（M2b-6）|統合の枝を main に入れる。直す物は、直接 gui_call の探針の PAINT の数えの期待（§2.6 の表）だけ。§5 の「両像 GUI」をゲストで受け入れる。|
|M2c-1　gfxdiag（M2-統合）|新設 userland/system/gfxdiag.c 約 170 行（display・owner・surface・mode・rotate と、同じ ELF を引数 child で起動する子）。build/programs.mk（DEFINE_TEST、C_SYSTEM の除外、programs の依存）、build/app.conf に `userland/system/gfxdiag 98 0 gfx`、userland/deploy.yaml に /bin/ と programs の札の行。build/ppc-user.mk に compile と PPC_USER_APPS、.bin の包装に --gfx を付ける専用の規則（今の gshell.bin の形）。build/targets/ppc-powermac.mk の KB_INSTALL_DIAG_BINS から MINIMAL.PKG へ gfxdiag.bin。新設検査 gfx2_gfxdiag_image。|
|M2c-2　SDK 固有操作の golden（M2c-1）|新設 fixture gfx2_sdk_golden（affine・rotated・200 行・行ごとの色）。gfxdiag の rotate に同じ入力。|
|M2c-3　sprite（M2-統合）|新設 userland/lib/gfx/libos32gfx2.h、userland/lib/gfx/v2/sprite.c（今の gfx_sprite.c の、呼び手が使う作成・解放・描画・下地の保存と復元）。書込みの置換えで 10〜80 行。呼び手の無い図形（円・楕円・弧・ベジェ・走査線の塗り・辺の表）は移さない。|
|M2c-4　文字（M2c-3）|新設 userland/lib/gfx/v2/text.c（今の userland/lib/gfx/text の gfx_kcg.c と、gfx_font.c の gfx_putchar）。lconsole.c と gfx_puts・gfx_printf は呼び手が無いので移さない。|
|M2c-5　lib と shell（M2c-4）|userland/lib/filer・tilemap の初期化の口に宛先の面を足し、描画を新しい形へ（各 10〜80 行）。userland/shell/cmd_filer.c と shell.h の sh_gfx_restore。build/libs.mk の filer・tilemap の include とリンク。呼び手の無い userland/lib/ui と userland/lib/md は移さずに外す: build/libs.mk の 2 つの archive の規則・INC の行・ALL_LIB_ARCHIVES の 2 行、build/sdk.mk の SDK_LIB_HEADER_DIRS の ui・md、build/sources/ownership.mk の OWN_COMPILE の 4 行と OWN_PLACEMENT の 2 行、tests/registry.toml の sources の該当の行、ソースの 2 つのディレクトリ（履歴に残る。外部の apps・game が要る時は H-7 の再開の時に GX の上で戻す）。|
|M2c-6　PC-98 の C の診断（M2c-5）|userland/diag の bench・bench_scale2x・gfx200_test・gfx_demo200・blit_test・blit_test2・rotate_test・hwscroll_probe・pegcchk・hal_test・shutdown_probe・gfx2_i1・gfx2_i2・gfx2_i3・gfx2_rh・kapi_cost・demo_tile・tile_bench と sdk/example/hello（各 10〜80 行）。hal_test の数えの読みは kdebug_call へ。sdk/example/hello/Makefile の LIBS を -los32gfx から -los32gfx2 に替える。build/programs.mk のリンクを GFX2_OBJ に。1 日に収まらなければ、取得と確定だけの物と、面・回転・200 行を使う物の 2 回に分ける。|
|M2c-7　Rust と PowerMac の診断、残りの数えの読み手（M2c-6）|userland/gshell の gserial.rs・typical_ops.rs の数えの読みを kdebug_call へ（口は M2a-2 で入っている）。userland/rust の hello_gfx・font_test・t5a_display・lease_test、userland/ppc の dispprb.c・gfx2prob.c・surfprob.c・v89probe.c・display_probe_stats.h・guiprob_exclusive.h（各 10〜80 行）。|
|L1　PC-98 専用ライブラリ（M2c-7 と詳細4〜6 のゲスト受入の後）|[PC98_LEGACY_DESIGN](PC98_LEGACY_DESIGN.md) §4 に従い、表示 HAL と停止処理、末尾の専用 KAPI、libos32pc98.a の順に実装し、両機種を再ビルドする。|
|L2　両機種の診断（L1）|[PC98_LEGACY_DESIGN](PC98_LEGACY_DESIGN.md) §4〜5 の gfxdiag legacy で PC-98 の専用描画と通常 GX への復帰、PowerMac の NOSYS と出力不変を確かめる。|

### R1-2 の並べ替え規則と破断の境目

対象は直前の sdk/kapi.json の api。次の23名だけを除く。

- gfx_init、gfx_init_200、gfx_shutdown、gfx_present、gfx_hardware_scroll、gfx_present_rect
- gfx_set_palette、gfx_get_palette、gfx_get_framebuffer、gfx_add_dirty_rect、gfx_present_dirty、gfx_present_nosync、gfx_present_raster
- gfx_screen_info、gfx_hw_fill_rect、gfx_hw_blit、gfx_stats、gfx_lease_palette、gfx_screen_owner
- gfx_surface_lease、gfx_osri_show、gfx_hw_submit、gfx_hw_get

残りを下表の上から最初に一致した分野に入れ、分野内は直前の api の相対順を保つ。末尾の * は前方一致。各要素は丸ごと移し、署名・引数の検査・target・body を維持する。直前に未分類の追加があれば所属をこの表に明記してから並べる。生成器は配列順で採番し、今後の通常追加は再整列せず末尾に限る。

|分野（順）|関数名|
|---|---|
|システム・時刻・診断|sys_reboot、sys_halt、`sys_time*`、sys_get_build_info、sys_ver_info、sys_yield、get_tick、rtc_read、kprintf、kdebug_call、caller_identity、boot_token_get、`io_*`|
|記憶|`mem_*`、`kmalloc_*`、`paging_*`、`sys_shm_*`、sys_get_mem_kb、sys_ram_kb|
|実行・起動|`exec_*`、`launch_*`、sys_exit、sys_switch_shell|
|ファイル・パス・標準入出力|残りの `sys_*`、`path_*`、`vfs_*`|
|装置・媒体・導入|`dev_*`、`pci_*`、`ide_*`、`hd0_*`、`hdd_*`、`boot_image_*`、`loop_*`、`ext2_*`、`sfs_*`、`install_*`|
|データベース|`db_*`|
|ホスト・通信|`host_*`、`np2_*`、`serial_*`、`rshell_*`|
|端末・文字|`tvram_*`、`shell_*`、`console_*`、`con_sink_*`、`kcg_*`、`font_*`、unicode_to_jis|
|入力|`kbd_*`、`mouse_*`、`ime_*`、`in2_*`|
|音・AV|`fm_*`、`ssg_*`、`buz_*`、`pcm_*`、`snd_*`、`snd2_*`、`av_*`|
|表示・GUI|`surface_*`、`gui_*`、`gfx2_*`、osri_show、pc98_display|
|V86|`v86_*`、`v86s_*`|

gfx2_flip と gfx2_palette はレガシーとして名前・形・動作を保つ。osri_show は kapi_osri_show へ渡す。L1 の pc98_display も両機種に残す。v86s_reserved_329 は既存名のまま V86 内で移動し NOSYS を維持する。名の数字は旧位置の由来に限る。

旧23口の予約名・代替 wrapper は作らない。関数数は直前の件数−23。調査時の366口に L1 の1口だけ加われば344口、空き40口。末尾の [KAPI_FUNC_COUNT, KAPI_FUNC_CAPACITY) は kapi_reserved[]、実表はゼロ、ユーザー経由は既存の範囲判定。§4-0 の容量384、sbrk_heap_limit の 0x608、shm_base の 0x60C、CRT 実名 os32_kapi_v89 を保つ。

### R1 の枝番

合流順は L1（v102 で pc98_display を末尾追加）→ L2 合格 → R1-1 → R1-2。間に別の版上げがなければ R1-2 は v103。

|段（前提）|変更|
|---|---|
|R1-0　番号依存の解消|公開定義を保ったまま §6 の検査・変異・fixture・診断・現行文書を名前に直す。KAPI_SPEC の公開表を定義から出せる形にする。|
|R1-1　利用者の移行完了（R1-0、L2 合格、M2c の旧口移行完了（M2c-7 を含む）、詳細7 D7a・D7b 受入後）|§6 の旧名依存を解消し gfx2_r1_retired を登録。R1-2 で撤去する実装内の参照だけを §5 の一覧で一時除外し、存続側からの旧欄・旧実装への参照ゼロを判定する。両機種のゲストは既存の利用者を使う。旧番号用の gfx2_r1.c、配備行、専用像は作らない。|
|R1-2　削除・並べ替え・再生成（R1-1）|§5 の一時除外を廃止し、上記の順に api を更新し version を直前＋1、os32_kapi_shared.h の KAPI_VERSION を同値、generations.kapi_abi を4→5とする。os32x_format 5、memory_layout 4、shlib_protocol 3 は維持。既存の公開構造体の定義は残す。下記の記録・生成・文書・変異変更を同一コミットにまとめる。build/libs.mk の GFX_SRC、ASM_GFX_SRC、libos32gfx.a を外し、libos32gfx2.a の既存の lib/utf8_prog.o 依存を維持。build/programs.mk の gshell・libos32gui から GFX_OBJ（必要な LIBMATH_OBJ は残す）、build/ppc-user.mk の PPC_GUI_SRC から旧ソースを外す。userland/lib/gfx の旧 core、libos32gfx.h、gfx_font.h、lconsole.h、旧内部ヘッダ、draw・geom・text・asm と sdk/rust/os32api/src/lib.rs の mod gfx 全体を除く。旧 C・ASM をビルドと配布から外し、所有・配布・登録を同期。§5 の手順で両機種を再構築する。kernel 内部の実体はこの段では残す。|
|R1-3　未参照の内部実体の整理（R1-2）|L1・L2 込みで参照を取り直し未参照の旧実体だけを削除。起動・OSRI・共用算術・提供者内部・v2・専用 lib は残す。|
|R1-4　親の復帰（R1-3）|sys/hal/gfx/gfx_core.c の capture_parent・restore_parent から binding のない raw 親用分岐と専用の session_read_scan の結線を除く。binding 付き WM と専用表示からの復帰を残す。|

**破断の記録**　[ABI]・KAPI_SPEC §3-4 に従い、直前の api を走査し、同じ添字の新要素がないか公開署名（名前を含む）が異なる旧名と、両 CPU の配置で消失・移動する旧欄名の和集合を採る。削除23名だけでは足りない。各名について次の形式で1行ずつ出し、破断コミットと PM が畳んだ候補の本文に同じ全行を置く。例は一部。

```
KAPI-Break: KernelAPI.gfx_init 旧描画口の削除と分野別再配置（ユーザー決定 2026-12-16）
KAPI-Break: KernelAPI.kbd_trygetchar 旧描画口の削除と分野別再配置（ユーザー決定 2026-12-16）
```

**生成**　sdk/gen_kapi.py と sdk/kapi_rust_gen.py の生成経路で sys/kapi/kapi_generated.c、exec_kapi_init.inc、kapi_call_generated.h、PPC adapter、C の公開表・slot・世代・unit stamp、Rust の表・世代、Python・CRT・link の世代定義、両 CPU のリンカ台本の印を更新する。生成物は手で直さない。KAPI_SPEC の現在版・§3-2 の実装行・§4-0 の予約説明と公開表を同期し、旧23口の現行仕様を取り下げる。

## 5　受入項目 → 試験と変異

|受入（新設 fixture は該当段で登録）|合格条件 → 落とす変異|
|---|---|
|順序 + host の fixture の試験（最初の段）|同窓の確定 Configure A、異寸法の提案 B、A の旧 PAINT、別窓の通常イベントを同じ POLL に置く。B の応答19成功時に面・寸法が B に一致し、A の Configure/PAINT の配送数は各0、別窓は1。次に B の確定 Configure→B の全面 PAINT を各1回、新面と B の layout で受ける。短い out で B の直後に取得を区切る走行では、次回取得でも未読の旧 PAINT の配送は0。変異は同窓の旧 Configure または旧 PAINT を配送に残すもの、新 PAINT を新確定通知に先行させるものを個別に落とす。|
|K0a ABI|§2.1 の全境界で実呼出、段0 A の10口の target、gfx2_surface_free_ref の有効 out は NOSYS で番兵不変、gfx2_submit の const 入力を C/Rust で照合、非重複 out、80B Op 不変 → 値渡し欄順交換/戻り符号変更。 PowerMac の map で描画の静的リンクを確認。PC-98 の link map に実 loader が1本。PC-98 の ext2 root で同じ絶対パスを VFS open し、原本ありでは open 成功・GUI 単独依存子の入口/init/探針各1回、原本なしでは open が未検出・依存拒否・入口0回 → WITH_GUI 単独刻印／原本 CPU 不一致／PC-98 の起動時 shlib_init 除去。|
|K0b 譲渡|親 flush/unlock の各失敗で起動0、起動失敗・未取得終了後の次の子は拒否、対象子だけ旧 init/新 enter の一方一回 → exec_gen 照合または arm 消費を除去。取得前 park では予約と描画停止を保ち、再開後の旧 init が取得する → park で予約を取消／描画を再開。|
|K0b 切替|停止・bind・grant の故障を各 head に注入し §2.2 の grant/sid と実 scan/色を突合 → 物理復元を owner ビット更新だけに置換。 binding を持たない親は（標準4面の case 34。packed の模型の case 2・22 は明示の矩形の観測のまま、§2.2）、確定画像と異なる CLIENT の 2 画素（別の 32 画素の語。x=320 の未登録の変更と x=480 の登録済みの dirty、§2.2）を読む→次の旧 present で登録済みの側だけ表示、未登録の側は旧確定値 → CLIENT を確定画像に置換／dirty 引継ぎだけ除去。 標準4面の親復帰は原点0と非0で SAD/SL・DP/WP・物理行順と両ページの確定像、未確定 CLIENT と dirty の保持を照合 → 原点を戻さない／片ページだけ戻す／SAD のページを戻さない。 binding を持つ親は、全部確定してから譲り、head ごとの mode・色・DRAW の像が戻って画素番号は譲る前と同じ、標準4面の色は影の 16 色、dirty は空（head 0 の 4面の親は K1c・K1a、head ごとの復帰は K1b-核から）。親の復帰の途中の失敗は、その時までに作った binding の解放（bind の失敗は0回、bind の後の確定の失敗は1回。どちらも装置の故障でない負 rc を入れた時の数で、装置の故障は LOST・LOST_HELD の既定の規則のまま）・IO・grant なし・console の枝（詳細1 §5 R、詳細2 §5） → bind より先に grant を開く／head 0 だけ戻す。 WM の全部の確定を失敗させると arm 0回・子の起動0件 → 確定の前に arm する／確定の失敗の後に起動する。 Ra266 の route で cell の確かめだけ失敗させると、route の戻りは負で console は閉じる（詳細1 §5 R。2026-12-08 の決定で、CUI の leave の戻りは今のまま変えず、route の口を直に呼んで照合する） → console_safe を落とさない。<br>実 provider の 2 画素の照合は K1c と機種 provider の結合後に行う（PM 決定 2026-12-05、段の順と詳細1 §4・詳細2 §4 の割り当てに合わせる）。|
|K0b 終了|明示 leave、正常、STOP、fault、INIT なし、窓のみの各出口で AS の解放1回、親復元1回、子資源回収を照合。親再始動不能では gui_display_failed が slot 不要の登録済み内部 WM callback で CUI へ切替え、USER op66 は通常の本人検査を通す。fixture は slot なしの故障→CUI と同条件の USER 拒否を別々に検査 → drain 前に AS 解放/WM から再 init。 通常終了・park STOP とも旧 shutdown 相当の面取消を通し、最後の RW DISPLAY token の成功取消1・旧 hook 0・親復元1。全取消に残した RW token でも同じ回数を照合。旧 head 転送0・dirty 増加0 → 面単位だけ通常 release／退出時の旧 bridge_end 残置。[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2 に対し、別 AS の PD からの park STOP→master 入口で解除・AS 解放各1回 → 旧 PD で解除。停止の IO（装置の故障）では adapter が LOST、当人の GART 面と AS の解放は0 → 故障の後に解放する。シェルの close→正常終了と未 close→fault/abort は各 CUI 復元1 → 最終 lease の旧 hook 残置／gui_owner_exit の gfx_shutdown 残置。|
|L0 文脈|resident の create/lock/PUT/GET/check_actual/fence が service 表、USER G は本人 AS。mode 切替後の旧 screen は STALE。所有 close 成功で画面ポインタの使用を終了し、生きている借用 GX の操作は STALE、借り手は close できる（PM 決定 2026-12-05）。leave が IO の close は IO を返して 1 回で終わり、借用は STALE、leave は通算1回。2枚目の候補の設定後に session_info を IO とし、借用・旧 screen は STALE。head_info が成功した後の session_info の失敗では旧候補を先に返し、head_info 自体の失敗では旧・新候補を leave の後に各1回返す。両方の枝で owner は STALE、追加の create は 0 回（§2.3、詳細2 §2.5。今の gfx2_draw_l0 の case 8 と変異 gfx2_draw_l0_drop_pending は L0 の結合の段でこれに合わせる）。借用 close 後に所有者が続行 → USER wrapper 混入/借用 close に leave。 通常2 mode の異寸法往復・専有400/200往復、PC-98 の標準4面で初回の enter→screen(DRAW)→SDK の mode で 400→200。head_info の scanout_sid は非零で DISPLAY の alias の sid と同じ、mode_set は成功、200 行の新 DRAW を取得。確保失敗（bind の確保を含む。物理の設定の前）の旧 mode/画素/色と候補参照、負 rc の後の screen_surface(DRAW) の呼出し0、flush が STALE で続く unlock・free も STALE を返す close が leave まで進んで leave は1回、leave が IO の close は候補の free を1回呼び、面は CLOSING・戻りは 0・backing の解放0（scan の参照が残る間）、mode_set の後に世代が変わっていれば head_info の呼出し0・free 0 を照合 → 非零 pool の mode に旧 sid を渡す／scan 中の候補を先に解放／固定 scan の head_info が 0 を返す。 of_fb で文字コンソールを開かない初回の enter の直後は、DISPLAY の alias があっても head_info の scanout_sid は今の 0（§2.3 の③。確かめる段は詳細1 §5 の M 列挙の行で、host の模型が K1c-登録、実機が K1b の of_fb の段） → 印の無い head に DISPLAY の sid を返す。 of_fb の要求 id=1 を INDEX8 の列挙位置0で解決し、固定 mode を USER/WM から各々設定し、SYSMEM INDEX8 の参照・firmware FB の確定画素・切離し後の返却を照合 → 候補を VRAM 固定／mode_get の第4引数に要求 ID を渡す。 [境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1 は Trident の INDEX8 起動から RGB565 ID を USER/WM ともに現表示 sid で設定し、固定 scan の確保・返却は0回（PM 決定 2026-12-05） → 固定 packed で候補を作る／ shim を現 mode の1 bit に戻す。|
|L0 queue|64/65命令と8192/8193Bの先行 flush、get 同期、部分発行/失敗 fence の再送0 → done を0に戻す/失敗対象を queue に残して次回 flush に再送/fence=0 を失敗扱い/入力のポインタを保存。 等価 SW なし→空 flush→新命令 → 後続を残す。16色表外の番号16に最短 RGB を置く host pack_n → 色数を256固定。|
|M2 wire|INIT 0/2→VERSION、op ごとに slot の持ち主、未知 op、内部80拒否、6/32/33 NOSYS を両 endian で照合 → 割当後に版検査/32再利用。 81 は既存の epoch の検査のまま、正 epoch で一度成功し誤 epoch は拒否 → epoch の消費を外す。|
|M2 BIND|本人の S で 26 が成功（正常系）。両世代、fmt/寸法を各一つ崩す。他人の窓への 26・19 は今の INVAL で、欄28 の呼出し0。resize 失敗は旧 issued/面、成功は client が旧 S を一度返す → 交換前に旧面を落とす。 最大化/復帰の NOSPC→同じ操作を再試行、期限なし WAIT とリング満杯後に sub=1 一度→19成功後 sub=0 一度 → maximized 先行更新／append 失敗で配送済みにする。 park 中に A をリングへ配送し、同寸法・別外形の B を次案へ置く。A の19は A の3項目だけを確定。別走行で A を未読のまま POLL→保持、消費して19なし→次 POLL で取り下げ→B の19が B を確定。C/Rust とも overflow＋raw＋提案 A の同一バッチで各 callback に同寸法の自発 resize を要求させ、最初の19が A の内部応答であることを照合。別走行で候補 NOSPC の後、旧外形/maximized/restore 不変と RESIZE_FAILED 1件、次の本人 POLL で A 取下げ → on_raw/on_overflow を先に配送／NOSPC で外形を先に変える。確定 pending が一度も立たない次案も満杯解除後一度届く → 配送済み案を上書き／POLL の候補を確定 pending だけに戻す。 直接取得も共通 POLL を通し、片窓 NOSPC の負 rc と ID、別窓の通常イベントを C/Rust とも各1件 → 単一の負 rc で POLL を終了／手動 head 更新に戻す。|
|M2 復帰|子の間に adapter の世代を進めて a/ag が変わる復帰。窓が再 BIND する前の画面が、譲る直前の画面と窓の client の画素まで全画素で一致 → 復帰の後に全面を下地で塗る。 WM が起動で DRAW を取った直後に窓を 1 つ開き、その窓が client の一部だけを COMMIT した状態で全画面の子を起動→復帰。譲る直前の画面の採取と復帰の後の画面が全画素で一致 → 最初の描画で全面を塗らない（窓の外形を抜く）／全部の確定を dirty の合成だけにして最初の全面の合成を外す。 同世代では同じ S に全面 PAINT、失効では無入力・期限なしの park から27→26へ → derived_ready と WAIT 即時の各条件を個別除去。 保存 ag の不一致→27 の bound=0 → 保存 ag の比較を外す。 別 AS の2窓で片方だけ面が失効→その窓の COMMIT が STALE、次の27が bound=0、他方の窓は存続。 窓だけの子の内部80で他窓の bound/issued 不変 → 戻り0にも実復元 bit を立てる。|
|M2 全画面中の窓（§2.6 の追記）|製品の POLL で PAINT を発行してから譲る。別の可視損傷だけでは WAIT は戻らず derived_ready は偽。入力で起こすと POLL は入力を返し、新規 PAINT は 0 件。既発行分の COMMIT と有効な SCROLL は各 0、譲渡中（戻りの途中を含む）の窓からの COPY（欄29）と確定（欄22）は各 0 回。復帰後は WAIT が戻り、POLL で PAINT を受けて COMMIT が 0、COPY と確定が成功し、描き直した画素が見える。fixture で内部80 直後は保留中（新規 PAINT・窓の COPY・確定が各 0）、observe が Restored を返した時点と復元完了時は解除済みと照合する。after_restore → カーソル表示 → 可視域の計算の順も見る。短い POLL で同じ窓の PAINT を一部だけ読み、譲渡中の COMMIT、同世代の実復元、異世代の実復元を別々に試す。再発行前に旧 PAINT の残りが 0 件で、ほかのイベントの順と sent が指す Configure が不変。異世代では再 BIND 後の POLL にも旧 PAINT が届かず、全面 dirty から新しく発行される。未取得で park した子が取得せず終了する走行では、park 中に離れた可視域で既発行分の COMMIT、空の COMMIT（0、dirty 不変）、SCROLL の順に呼び、追加の INVALIDATE なしで再開後の PAINT と確定画素を COMMIT の領域と SCROLL の移動先・露出分の各々で照合する。起動取消は別の走行で予約前に可視の dirty を置き、exec_start の負の rc がそのまま返り、arm と active が解除され、追加の INVALIDATE なしで次の POLL がその領域の PAINT を返すことを照合する。→ PAINT の発行・WAIT・derived_ready・COMMIT・SCROLL の保留を一つずつ外す／短い POLL の旧 PAINT を残す／COMMIT の dirty への戻しを消す／SCROLL の dirty への追加を消す／内部80 で保留を解除する／取消時に arm を残す。各変異を個別に落とす。|
|M2 全画面からの復帰操作|PC-98・PowerMac G4 の各機で gxcur を 2 枚開き、窓をドラッグしてから gxfull を起動する。Esc 短打・Esc 長押し・CTRL+STOP を別々の回で試し、各手順を反復する。毎回、復帰後に両窓とタスクバーの両項目が残り、各窓にフォーカスを移して Space で描き直せることを確かめる。長押しは復帰後も反復が続くまで保持し、両窓が残ることと、離してから新たに Esc を押すと前面の窓だけが閉じることを確かめる。|
|M2 COMMIT/SCROLL|重なる2窓、rows の経路で front・backing・issued を別々に照合（標準4面と packed の 2 つの提供者。窓の面は SYSMEM に限るので装置の COPY の経路は無い、§2.6）、SCROLL は露出分 PAINT → 遮蔽除外を削る/issued 全消去/別人を通常 submit で許す。 4面転送の最終行に16で書込み0 → 最終行の事前検査を省く。2番目の矩形の copy_window を装置の故障でない負 rc にし、COMMIT がその rc を返す。1番目だけが確定済みで issued から除かれ、残りは転送0・確定0、WM の damage と PAINT の発行は増えない。アプリが COMMIT を呼び直すと残りが確定 → 失敗分の issued を消す／WM が残りを自分で確定する。 WM の damage に透明穴付き MONO を置き、確定後も穴の画素と dirty が変わらない → 矩形の全面を dirty にする。 82 を負 rc にし、client の 5→PAINT→4 で移動域が描き直る → client の 5 を除く。owner 回収では窓破棄が slot 返却に先行 → 順を逆にする。|
|M2 色|重複/離れた lease、末尾1色/越境/周回、of_fb の OSRI 解除後の保存画素 → A復元前に B 元色を採取/失敗前に通知。 2 つ目の head の更新の故障は IO・adapter は LOST・通知0・論理表と lease は旧のまま（詳細2 §5） → 1 つ目の成功で通知する。|
|M2 SDK 固有操作|§3 の回転/affine/論理200行/ラスタを共通入力で確定画素と照合 → LUT の符号反転/最終行除外/開始行の反映を一行遅らせる。|
|両像 GUI|通常像で窓作成→PAINT→部分 COMMIT→resize→STOP と単独全画面→CUI。PC-9821/PPC で同じ操作・通知・終了結果 → 一方の包装から GFX 宣言を除去。|
|両像 gfxdiag owner|親 enter→中央2×2 R と周囲を物理色 A で確定→R と隣接1画素に異色 B を描き flush のみ→exec_run（sdk/kapi.json（exec_run））で別 ID の owner-child に a/head/R を数値で渡す。子は enter せず raw present と present_draw に同じ R を渡す。present_draw は別 owner で BUSY。raw present は今の grant の判定のまま（owner は照合しない。PC-98 の CUI で grant が通れば 0・表示不変、通らなければ BUSY。詳細1 §5 P）。どちらでも実 scan の R は A のまま。親は exec_last_result（sdk/kapi.json（exec_last_result）、既存の子検査 userland/diag/gfx2_i1.c（child））の正常/0 と実 scan R=A を照合→同 R を親 present_draw→fence 完了→R=B/周囲=A→leave/CUI。host は plane/VRAM/firmware FB、guest は検査用 kdebug または二時点の外部画面採取。→ 子の present_draw の owner 検査除去、親の転送除去、部分を全面にする変異を別々に実行。|
|両像 gfxdiag display/surface/mode/rotate|無引数=display、表示は部分確定、surface は作成→put/get→free、mode は列挙/有効 mode 往復、rotate は非対称入力の確定画素。OK は「gfxdiag 項目 OK」/0、FAIL と rc/1、未知引数 usage/2。PPC は保護行外を使用。→ 一像だけ収録除外/rotate のキーを上書き。|
|R1 引退|現役の旧呼出し・旧公開欄・旧 lib 依存がゼロ。現世代の全再構築、両像の起動と共通操作を下記で確認。旧世代の受入・拒否試験は置かない。|

### M2・R1 の枝番ごとの受入

上の表の M2・R1 の行を、枝番の host fixture に割る。画素（front・backing）と提供者の戻りは、詳細1・2 の既存の検査（gfx2_pc98_window・gfx2_pc98_pixels・gfx2_packed_core・gfx2_gf_display・gfx2_of_session）が持つ。M2 の fixture は、WM と client の実ソースを、WM の表（欄ごとに呼出しを記録し、指定の rc を返す模型）と GX の service 表の模型（今の gfx2_draw_l0 と同じ）に結んで、順・回数・戻り・状態を見る。注入点は模型の欄の戻り（欄22・28・29・30・31、gx_quiesce、gfx2_draw_present）と、fixture が持つスロットのリング（head・tail）。両 endian で走らせるのは gfx2_wm_bind と gfx2_gui_client。

|枝番・検査|合格条件 → 落とす変異|
|---|---|
|M2-準（既存の gfx2_draw_l0 に足す）|mode の成功で sid と面世代が進む模型で、旧 screen と借用 GX の操作が STALE、新 screen に描ける（持越し GFX2-L0-MODE-STALE を閉じる）。負 rc で世代が同じ時は screen_surface(DRAW) の呼出し 0・旧 screen は有効。§5 の L0 文脈の行の、head_info の成功と失敗の 2 つの枝・flush が STALE の close・leave が IO の close。gx_screen_rebind は、世代が同じなら screen と借用を保ち、違えば借用が STALE・自分の面の記録 0・queue 空・新しい screen、adapter_gen が負ならその rc。head 1 だけが attached の模型で gx_enter_wm は INVAL・leave 1 回。 → 既存の変異のうち gfx2_keep_rejected_candidate・gfx2_read_lost_head・gfx2_draw_l0_fixed_candidate・gfx2_draw_l0_current_screen・gfx2_draw_l0_input_alias は置換先を新しい順の行に付け替えて残す。gfx2_draw_l0_drop_pending は「head_info が失敗した時に候補を leave の前に返す」に、gfx2_draw_l0_repeat_leave は「flush が STALE の close を unlock の負で止める」に替える。足す変異は、rebind で借用を失効させない／WM の head を attached の最小番号にする。|
|M2a-1　gfx2_wm_gx|実 gx.rs と wm.rs の queue_present・flush_present・composite_full。描画の口が screen 宛の命令になり色は番号。2 矩形を積み、先に出る方の確定が 0・次が負なら、その rc が返り列に 1 つ残って、次の flush で 1 回だけ出る。全画面の間は積まず出さない。empty の最初の composite_full は全面の fill が合成より先に 1 回、2 回目は 0 回、最初の全面の確定が負なら次も fill する。 → flush_present が負の時に列を空にする／empty で全面を塗らない／確定の成否を見ずに empty を落とす。 ゲスト（PM）: 両機種で窓なしのデスクトップ・タスクバー・Start・カーソルの移動が出る。|
|M2a-2　gfx2_wm_bind（両 endian）|実 handler.rs・window_bind.rs・slot.rs・ring.rs。§5 の M2 wire の行（INIT 0・2 は割当 0 回で VERSION、3 は slot と応答 12 B。slot の無い呼び手は INVAL で応答を書かない。未知の op と 6・32・33 は NOSYS で応答不変）。26 の正常（欄28 が 1 回、全面 dirty）、二重は BUSY、他人の窓は INVAL、無い窓は STALE、寸法違いは INVAL（どれも欄28 は 0 回）、欄28 の STALE・INVAL は result に同じ値で bound=0。27 の応答 6 語と、他人の窓で出力不変。未 BIND の窓は PAINT 0 件で Configure は届く。自発の 19 は、bound=0 で STALE、下限未満で INVAL（欄28 は 0 回・外形不変）、欄28 が負なら旧寸法・旧 issued、成功で寸法・issued 空・全面 PAINT。今の寸法と同じ 19（出し直し）は、欄28 が 1 回で issued 空・全面 dirty、外形・Configure の発行・リングは不変。17 は bound=1 の時だけ欄30 が 1 回。owner の回収は、窓ごとの欄30 → 窓の破棄 → slot の返却の順。 → 割当の後に版を見る／32 を表に戻す／26 の BUSY を外す／owned_index を外す／欄28 の前に寸法を書く／PAINT の門を外す／17 の欄30 を外す／回収の順を逆にする。 shell の交代の片付けは既存の gfx2_owner_release に 1 つの場合（GSHELL の面 2 枚 → retire の後 0 枚） → 片付けを呼ばない。 数えは既存の kdebug_display に足す。計測の像で、標準4面の模型に対し: dirty が 0 の矩形と画面の外の確定は commits・present_bytes とも増えない。全面が dirty の矩形の確定 1 回で commits が 1、present_bytes が実際に VRAM へ書いたバイト（1 行のバイト数×行×面の数）。透明の穴で 2 つの run に割れる確定 1 回は commits が 1 で、バイトは 2 つの run の実の転送の和。dirty の半分だけを覆う矩形の部分確定は、矩形をバイトの境界に広げた（右端−左端＋1）バイト×行×面の数（x=3・幅 10 なら 1 行 2 バイト）。2 つ目の run で提供者の present を負にすると commits は 1、バイトは 1 つ目の分だけ。kdebug_call の GFX_STATS_QUERY は 0 と 16 B を返し、size が 16 でなければ INVAL、計測が止まっていれば NOSYS で出力不変、製品の像は出力不変。C と Rust の番号が同じ。 → 空振りを数える／run ごとに commits を足す／バイトを画素数×cpp にする／計測が止まっていても値を返す／Rust の番号を変える。 client.rs の win_resize は NOSYS を返し、旧の 8 B の要求を出さない。 make all が通る（外した名前の参照が残らない）。|
|M2a-3　gfx2_wm_commit|重なる 2 窓で、欄29 が可視の断片だけに、src は client 座標・dx と dy は画面座標で呼ばれ、断片ごとに確定が 1 回続く。arg=0 は INVAL、他人の窓は INVAL で欄29 は 0 回。(3) の flush が負なら欄29 は 0 回。issued の 2 つ目の要素の欄29 を装置の故障でない負にすると、その rc が返り、1 つ目は issued から除かれ、2 つ目から先は欄29 と確定が 0 回、screen_dirty と PAINT の発行は増えない。呼び直すと残りが確定する。同じ issued の要素の 2 つ目の断片を負にすると、issued はその要素の残りの断片と後ろの要素になり、呼び直しでは欄29 が残りにだけ呼ばれて 1 つ目の断片への再転送は 0 回。issued が 16 件で先頭の要素が 3 つの断片に割れる配置は、転送の前に NOSPC で、欄29・確定は 0 回・issued は不変（前の要素を確定した後に NOSPC にならない）。可視域の外に出た要素は、打ち切りの無い窓では転送なしで issued から消える。打ち切りのある窓（可視の矩形が 16 件を超える配置）では、列から外れていた部分が dirty に戻り、遮蔽を変えないまま、次の POLL の入替えで PAINT が届いて COMMIT で確定する（画面にその部分の新しい画素が出る）。NOSPC の COMMIT では、pending の色の更新（欄31）は 1 回済み、欄29・欄22 は 0 回、issued・dirty は不変。その後に同じ面・同じ寸法の 19（出し直し）を受けると issued が空・全面が dirty になり（外形・最大化・提案は不変）、次の POLL の PAINT → COMMIT が 0 で通る。欄29 の STALE は欄30 が 1 回・bound=0・wake=1 で戻りは STALE、その後の op 4・82 は欄29 が 0 回で STALE、op 5 は 0。SCROLL は横と縦の重なる移動で、宛先の断片ごとに欄29 → 確定、露出は dirty、先頭で COMMIT を呼ばない。82 の欄29 を負にすると全域が dirty でその rc。まだ確定していない issued と重なる元は複写に使われない。元の計算が容量を超える配置は、欄29 が 0 回・戻りは 0・rect の可視の全域が dirty で、次の POLL に PAINT が届く。 → 遮蔽の除外を削る／issued を全部消す／失敗の後も続けて写す／STALE で bound を落とさない／SCROLL の失敗の後に dirty へ戻さない／arg=0 を全窓にする／途中で止まった要素を丸ごと issued に残す／収容の確かめを要素ごとの転送の直前にする／SCROLL の元から issued を引かない／打ち切りのある窓で列の外の部分を落とす／同じ面の 19 を拒む。|
|M2a-4　gfx2_wm_propose（gfx2_poll_order の後継）|§5 の「順序 + host の fixture の試験」の行と、M2 BIND の行の最大化・復帰・A と B・取り下げ・満杯の後の配送を、実 handler.rs・input.rs・ring.rs・wm.rs の set_outer で通す。寸法が同じ移動は sub=0 だけで外形が即時に変わる。短い out で窓 1 の交換の後、未読の旧 PAINT の直後に窓 2 の配送済み提案が残る場合に、次の POLL で窓 2 の提案が取り下げられず応答の 19 が 1 回通る。本人が提案 A を読んで 19 を出さず、次案 B が待つ時、期限なしの WAIT が即時に戻り derived_ready も真で、次の POLL が A を取り下げて B を 1 回配る。 最大化した窓への出し直しの 19 は最大化と復元の矩形を保つ。読了済みの提案 A がある窓への出し直しの 19 は応答にならず、sent は残り、A の寸法の 19 が後から応答として通る。未読の提案がリングにある時の出し直しは、その位置を動かさない。 → 今の gfx2_poll_order の 4 変異（旧 Configure を残す・旧 PAINT を残す・PAINT を確定通知より先に出す・交換の前の寸法を確定にする）を実ソースの置換えに付け替える。足す変異は、maximized を先に書く／append の失敗で sent にする／sent を上書きする／配送の候補を確定だけに戻す／リングを詰めてほかの窓の位置を直さない／受領後の提案を取り下げない／読まれた sent と next の組を配送できる条件から外す／出し直しで最大化を解く／出し直しを提案の応答にする／出し直しでリングを詰める。|
|M2a-5　gfx2_wm_resume|§5 の M2 復帰の行の WM の側。a/ag が同じなら bound=1 のまま・issued 空・全面 PAINT・欄30 は 0 回。違えば欄30 が 1 回・bound=0・wake=1・PAINT 0 件で、入力も期限も無い park の owner が ready になり、WAIT は即時に戻る。27 の後は wake=0 で WAIT は眠る。窓だけの子の内部80（実復元 bit なし）ではほかの窓の bound・issued が変わらない。 → derived_ready の条件を外す／WAIT の即時の条件を外す／ag の比較を外す／27 で wake を落とさない／実復元 bit が無くても比べる。|
|M2b-1　gfx2_session_handoff（付け替え）|全部の確定が負なら arm 0 回・起動 0 件。gx_quiesce が負でも同じ。arm が負なら描画は続く。起動が負なら handoff_arm(a,0) が 1 回で描画が戻る。取得前の park は予約と描画の停止を保つ。park の前に終わった子（起動の戻り 0）と未取得の終了は、描画だけが戻り、取り直しも合成も 0 回。実復元は取り直しが 1 回・全面の fill と合成が 0 回・after_restore が 1 回。取り直しが負なら quit と SWITCH_CUI の要求が 1 回で、以後描かない。復元の失敗（quit）の後の observe は描画を戻さない。USER の op66 の拒否は今のまま。 → gfx2_wm_park_cancels_arm・gfx2_wm_park_resumes_drawing は置換先を新しい observe に、gfx2_wm_flush_failure・gfx2_wm_unlock_failure は「全部の確定の負を無視する」「gx_quiesce の負を無視する」に付け替える（失敗の注入は fixture の gx の口の代わりの定義）。gfx2_wm_user_cui と kernel の 5 変異はそのまま。持越しの 4 変異: reserve の BUSY の守りを外す／child_exited で予約を落とさない／launch_returned で owner を入れない／restore_pending が予約の残る間も真を返す。足す変異は、確定の前に arm する／復帰の後に全面を塗る。|
|M2b-2　gfx2_wm_lease|実 lease.rs。A と B が重なる・離れる、B の返却、末尾 1 色、越境、first＋count の周回、成分 16 は INVAL、5 件目の窓は NOSPC で要求不変。同じ要求の繰返しは欄31 が 0 回。欄31 が負なら Eff と pending が残り通知 0 件で、COMMIT はその rc を返して欄29 は 0 回、次の周がもう 1 回だけ通す。有効な窓の破棄の後の返却。全画面の間は欄31 が 0 回で、復帰の後に返却すると表が貸す前の元色に戻る。 → A を戻す前に B の元色を採る／失敗の前に通知する／失敗で Eff を入れ替える／全画面の門を外す／表が埋まっても受ける。 提供者の側は、既存の gfx2_of_session に、WM と同じ作りの入替えの表を欄31 と同じ入口（gfx2_palette_apply の first=0）に通す 1 つの場合を足し、OSRI の表示中の部分確定 → 解除の後の保存画素を今の採取点（of_fb の保存画像と模型の FB）で見る。2 つ目の head の故障は既存の gfx2_gf_display。|
|M2b-3・M2b-4　gfx2_gui_client（両 endian）|実 libos32gui を静的に組み、gui_call の代わりに fixture がスロットとリングを持つ。前半: init は版 3・応答の複製・attach 1 回。窓の作成は 16 → 22 → 面の作成 → 26 の順で、26 が負なら面の free が 1 回と 17 が 1 回。resize は面の作成 → 28 B の 19 → 0 で古い面の free が 1 回、19 が負なら新しい面の free が 1 回。commit(0) は添字の順に op 4、最初の負で止まり後続は 0 回。op 4 の NOSPC では、同じ面・同じ寸法の 19 が 1 回（面の作成と free は 0 回）で戻りは NOSPC、app の周は終わらずに次の POLL へ進む。scroll の先頭の op 4 が NOSPC の時も同じ出し直しが 1 回で、S の中の移動と op 82 は 0 回、戻りは NOSPC。scroll は 4 → copy → 82、S の移動か 82 が負なら op 5 が 1 回で元の rc、その op 5 も負なら op 5 の rc。後半: §5 の M2 BIND の行の C と Rust の部（overflow と raw と提案 A の同じバッチで最初の 19 が内部の応答、候補の NOSPC で RESIZE_FAILED が 1 件・19 は 0 回、片方の窓の NOSPC と別の窓の通常イベントが各 1 件、短い out）。公開の op 2 は INVAL。再 BIND は 27 → 26 の順、同じ世代は 26 が 0 回、26 が負なら新しい面の free が 1 回・op 2 は 0 回・その rc、次の POLL でやり直す。a/ag が違えば close → attach が 1 回ずつ。C の呼び手は fixture の C のソースが os32gui_poll を呼ぶ。 → on_raw・on_overflow を先に配る／単一の負 rc で POLL を終える／複製より多く head を進める／旧 Configure を残す／旧 PAINT を残す／26 の失敗で旧い面を返す／commit(0) を arg 0 のまま送る／op 5 を除く。|
|M2b-5（既存の gfx2_mpeg_export）|製品の表は版 3・125 欄、欄124 は os32gui_shlib_borrow、欄16・47 は予約の名前で、stub.rs の定数と番号が合う。gdi_test に旧の init・確定・shutdown の呼出しが残らない。libos32gui_stub に E_CLIENT_STATS・E_GFX_STATS の参照が残らず、両機種の make all が通る。 → 今の 3 変異はそのまま。足す変異は、欄16 に別の関数を置く（packer の名前の照合で落ちる）。|
|M2b-6|PowerMac の make all で guiprob がリンクでき、map に os32gui_poll と gfx2_draw_fill の実体が 1 本ずつ、os32_kapi_v89 の定義は CRT の 1 つだけで、.shlib_hdr の節は無い。PC-98 の libos32gui.shlib は今のとおり表と KAPI の記号を持つ（gfx2_mpeg_export が通る）。走行は M2-統合。|
|M2-統合（ゲスト）|§5 の「両像 GUI」。PC-98 は gui_demo と lease_test と全画面の gdi_test（M2b-5 で GX に移してある）、計測の像では gui_bench が数えを読めて走る。PowerMac は guiprob で、窓の作成 → PAINT → 部分 COMMIT → resize → STOP と、単独の全画面 → CUI。|
|M2c-1　gfx2_gfxdiag_image と §5 の gfxdiag の 2 行|両像の配備の集合に gfxdiag.bin があり、OS32X のヘッダに GFX の印がある（PC-98 は build/out/deploy-set.json と .bin、PowerMac は MINIMAL.PKG と .bin。診断 4 本は通常の RAM root から外す）。 → 一像だけ収録から外す／包装から GFX の宣言を外す。 owner の host の部は、gfx2_pc98_pixels と gfx2_of_session に「別 owner の present_draw は BUSY で front 不変 → 親の present_draw で R だけ B」の場合を 1 つずつ（既にあれば足さない）。ゲストは NP21/W と qemu の画面の採取 2 時点（子の後、親の確定の後）。|
|M2c-2　gfx2_sdk_golden|実 SDK と実 HAL を、標準4面の host の I/O 模型（gfx2_pc98_pixels の土台）と of_fb の模型（gfx2_of_session の土台）に結ぶ（fixture の KernelAPI の gfx2 の欄に実 HAL の同名の関数）。§3 の表の入力（非対称 3×2 の 0・128・256 方向と 2 倍と端の clip、200 行の先頭・199 行目・左右端、行ごとの色の境界）を front の画素と照合する。持越し GFX2-L0-PIXEL-GOLDEN を閉じる。 → §5 の M2 SDK 固有操作の 3 変異。 ゲストは gfxdiag の rotate の画面の採取。|
|M2c-3・M2c-4（gfx2_sdk_golden に足す）|KCG の半角と全角の 1 字ずつ（倍率 1 と 2）・sprite の描画と下地の保存と復元を、移す前の実装で作った既知の配列と照合する。 → 書込みの座標を 1 ずらす。|
|M2c-5〜M2c-7|両機種の make all。make sdk の出力だけで sdk/example/hello が組める（M2c-6。旧 archive をリンクしない）。lib/ui・lib/md を外した後も make all と make sdk が通り、配布に 2 つの archive とヘッダが入らない（M2c-5）。各プログラムのゲストの今の受入が同じ結果になる。kdebug_display は、数えの読み方を kdebug_call の経路に付け替えて今の期待のまま通る（製品の像は出力を保持、計測の像は全欄）。|
|R1-0|旧順のまま名前で対象を選べる。C・Rust の位置と実 dispatch、引数・戻りの照合を維持。変更した検査の変異が狙った理由で落ちる。|
|R1-1　gfx2_r1_retired|C・Rust・診断・fixture の欄参照、slot マクロ、旧 wrapper のリンク要求、shlib import/export を調べる。M2c-7 の userland/ppc/surfprob.c も対象とし、gfx_surface_lease の4呼出しがすべて移行済みであることを確認。内部同名関数、生成定義、撤去対象一覧の記載は呼出しに数えない。下の一覧を参照元にだけ適用し、存続側から旧 wrapper・Rust の gfx への参照も検出する。→ fixture に旧欄参照を1件戻す。lib.rs の mod gfx 外から旧口を呼ぶ変異も拒否する。|
|R1-2|一時除外を空にし、同検査を schema、生成した C・Rust 表、wrapper、初期化・PPC 表まで広げる。旧名・代替予約ゼロ。直前との差は指定の削除と安定した分野順への移動だけと照合。→ 旧項目を1件再挿入。両機種のビルド入力に撤去予定の旧 C・ASM がなく、両像の map に旧 lib 記号がなく、配布物に旧 archive・ヘッダがなく、Rust の mod gfx・旧 extern がないことと専用 lib のリンク先を確認。→ 旧 lib 記号を map の入力に戻す。§6 の既存検査と下記の再構築・配布照合を行う。|
|R1-3|同検査で未参照の旧内部実体の残置ゼロを確認。|
|R1-4|gfx2_session_switch の残る場合、gfx2_pc98_bind・gfx2_packed_core の binding 付き親の復帰、PC-98 専用表示終了後の WM 再描画を確認。|

**R1-1 限りの参照元の除外一覧**　C・ASM は userland/lib/gfx/ からの相対パスで、波括弧内は各ファイル名に展開して完全一致で判定する。

- `libos32gfx.c`、`libos32gfx_core.c`
- `draw/gfx_{blt,cmd,copy,draw,dump,raster,rotate,sprite,surface}.c`
- `geom/gfx_{bezier,circle,fill,math}.c`
- `text/gfx_font.c`、`text/gfx_kcg.c`、`text/lconsole.c`
- `asm/asm_{blit,draw,sprite}.asm`
- Rust は `sdk/rust/os32api/src/lib.rs` の `mod gfx` 本体だけ。ファイルの残りと、旧ライブラリにも入る v2/color.c・sys/hal/gfx/v2/format.c は検査に残す。

**R1-2 の再構築・配布照合**

- PC-98 は make clean → make all。build/out/generations-manifest.json の ABI 5 を確認し、配布一覧と実際の配布物・像の収録内容を突き合わせる。
- PowerMac は KB_OUT と KB_SH_OUT に別々の空ディレクトリを用意し、IMAGE=powermac の製品 all の呼出しにも `PPC_USER_OUT=$(KB_SH_OUT)`（make 変数表記）を明示する。SDK archive・音源 shlib を ISO 用と同じ空の出力先で再構築し、 kernel・利用者側・製品 ISO を作り直す。
- 両機種とも実際の配布物・像から収録した全 OS32X・shlib を取り出し、各ヘッダの世代欄を同じ候補の生成定義と照合する（KAPI ABI 5、shlib protocol 3、静的子は 0）。世代表だけで合格にしない。
- gfx2_mpeg_export で現世代の GUI 製品を再包装し、配布した shlib とバイト一致を確認。版4の独立探針も維持する。負例は現世代の ELF の unit stamp だけを変えて包装時の不一致を確認する。旧 OS32X・shlib の loader での受入・拒否は対象外。

**ゲスト受入（PM）**　R1-2 で kernel・常駐部・SDK・診断を含む全 OS32X、GUI・音源を含む全 shlib を作り直し、同じ候補の loader と像を使う。撤去完了後も最終成果物で次を確認する。

- PC-98 と PowerMac で起動し、シェルの入力と ls、GUI の窓作成・入力・部分描画・resize・終了、全画面子から親の再描画、CUI への復帰を同じ操作順で見る。両者でコマンド名、操作、案内、終了後の入力先を揃える。OSRI 表示と音源再生・停止も見る。
- 両者で gfxdiag owner・rotate・legacy を実行。親の復帰と画面更新を採取する。legacy は L2 の対応 PC-98 で部分提示・原点・行色・GX 復帰、非対応表示と PowerMac で「gfxdiag legacy NOSYS」を確認する。機種固有の実装差を利用者の別コマンドにしない。
- 実機 Ra266 の更新は docs/REALHW_FORMAT_UPDATE.md に従う。

### 実装の依頼に添える送り項目

sol の照合 r4（2026-12-11）が枝番の依頼に添える物とした 3 件。本文の方針は変えず、依頼文にこの行を書く。

|枝番|添える事|
|---|---|
|M2a-3|可視域の計算（userland/gshell/src/visible.rs の compute_vis）は、モーダル・タスクバー・メニューを差し引く所でも、容量を超えた断片を捨てている（その時は vis_capped が立たない）。この打ち切りも vis_capped に記録して page_vis の入替えの対象にし、§2.6 の「可視域の外の部分を dirty に戻す」の判定に入れる。受入に、重なりを変えずに（モーダルやメニューが出たままで）列から外れた部分が再配送されて確定する場合を足す。|
|M2a-3・M2b-2|NOSPC の COMMIT の受入の基準は、色の処理の直後に置く。色の更新が成功すると全面が dirty になるので、COMMIT の入口と比べない。見るのは、色の処理の後から戻るまでに、容量の拒否による issued・dirty の追加の変更が無い事と、欄29・欄22 が 0 回である事。|
|M2b-3|scroll.rs の先頭の op 4 が NOSPC を返した時も、client.rs の commit と同じ再開の処理（出し直しの 19）を共用する。受入は、S の中の移動と op 82 がともに 0 回で、戻りが NOSPC。|

## 6　既存検査と固定

|段|触る検査と基準|
|---|---|
|K0a/R1|kapi_sync、kapi_abi、gfx2_abi、gfx2_kapi_guard。公開名・署名・extent・予約フィールドを守る。KAPI の番号は生成した定義から取る。WM 欄、GUI op、shlib export、構造体内部の位置は各契約のまま。|
|K0b|appslot_policy、gfx2_alias_owner、gfx2_owner_release、gfx2_quiesce、gfx2_quarantine_owner、gfx2_rebind、gfx2_scan_release、gfx2_modeset_failure。tests/gfx/gfx2_owner_release.py（verify） は teardown 関数抽出、tests/registry.toml（gfx2_owner_release） は旧解放行を変異の目印にする。退出経路の結合後も実 AS と参照の順序を壊す変異に付け替える。|
|L0|gfx2_gart_visible、gfx2_backing_submit、gfx2_staging_failure、gfx2_lost、gfx2_pattern、gfx2_user_color。tests/registry.toml（gfx2_user_color） の距離二乗と同距離最小番号を維持。SDK の新実面 queue/転送も入力に追加。|
|M2|gshell_excl、gfx2_final_i1/i2/i3、gfx2_module_abi/text、kdebug_display。tests/registry.toml（gfx2_final_i1・gfx2_final_i3・gfx2_module_abi・gfx2_module_text・gshell_excl・kdebug_display） の roster/strong target、module 版と text 所属、製品像の観測分離を維持。tests/support/gfx2_final.py（input_sections・validate・verify） の map と provider 表は対象リンクと一緒に更新。|
|K0b 起動|input_exec_entry（tests/registry.toml（input_exec_entry））の entry_commit/schedule/finish を入力に残す。premature_retire・premature_av と park/親文脈の変異を結合後も同じ失敗点で検出。|
|K0a/K0b/M2 文脈|wm_ime_guard（tests/registry.toml（wm_ime_guard））は ShellService 宣言と gui.c を入力とし、ime_ignore_owner・ime_ignore_syscall・ime_allow_any_reset を保持。内部通知の分岐変更後も USER 経由の拒否を確認。|
|全段|最終変更の入力と tests/registry.toml の sources/変異 target を突合し該当全件、変更/新設検査は --mutate、src_owner/build_sources/include_layers/link_layers、共通変更は ppc_common_compile、両機種 make all。ABI 変更は clean から。検査の basis は確定設計へ結ぶ。|

M2・R1 の枝番ごとに触る既存の検査と、その固定。差分から引いた一覧（os32-touched-checks）が正で、下は今の main で分かっている物。

|枝番|触る検査と、合わせる固定|
|---|---|
|M2-準|gfx2_draw_l0（場合 8 の期待と変異 2 件の書き直し、§5）。userland/lib/gfx/v2 と tests/support/fixtures/gfx2/gx_mpeg.inc を入力に持つ検査（gfx2_mpeg_prefix・gfx2_mpeg_wait ほか）を回す。|
|M2a-1|gshell_excl・input_focus・input_policy_abi・input_work_context（gshell の cursor.rs・input.rs・kbdnav.rs・multiapp.rs を取り込む fixture tests/support/fixtures/input_policy/gshell.rs の、旧 lib の代わりの定義を gx の物に替える。変異 skip_hidden_stationary_cursor の目印の行は動かさない）、gfx2_session_handoff（lib.rs の run_program はこの枝番では変えない）。wm.rs の計測の枝（gf_accept）は今の位置のまま残す。|
|M2a-2|os32_gui_shared.h を入力に持つ gfx2_draw_abi・gfx2_pc98_window・pc98_present_measure、gfx2_mpeg_export（製品の表の版の期待を 3 に）、gfx2_owner_release（shell の交代の片付けの場合を足す）、kdebug_display（DRAW の確定の数えと GFX_STATS_QUERY の場合を足す。今の変異はそのまま）。|
|M2a-4|gfx2_poll_order を外し、変異 4 件を gfx2_wm_propose に移す。input.rs・kbdnav.rs・multiapp.rs を入力に持つ input_focus・input_policy_abi・input_work_context を回す。|
|M2b-1|gfx2_session_handoff（runner が取り込む lib.rs の run_program・after_exec、multiapp.rs の関数名、fixture の gfx2_wm_suspend.c を gx の口の代わりの定義に替える。§5）。GFX2-K0B-WM-MUTATIONS は閉鎖済み。|
|M2b-5|gfx2_mpeg_export（版 3・125 欄）、kdebug_display（userland/rust/x86/gdi_test を入力に持つ。変異 product_gdi_stats の置換先を kdebug_call の読みに）。|
|M2-統合|GFX2-L0-MODE-STALE（M2-準で閉じた）。|
|M2c-1|c_dialect・ring3_instructions のプログラムの一覧、配備の定義の検査（make check-manifests・make check-packages-host）。|
|M2c-2|GFX2-L0-PIXEL-GOLDEN は閉鎖済み。|
|M2c-6・M2c-7|kdebug_display（変異 product_hal_test_stats・product_gfx2prob_stats・product_dispprb_stats・read_unpublished_gfx_stats の置換先を kdebug_call の経路に）、gfx_measure（typical_ops.rs）、c_dialect・ring3_instructions。|
|R1-0|下記の名前への移行。変更した検査は登録の sources・basis・失敗文・変異を一緒に更新。|
|R1-1|ring3_guard.c の旧 framebuffer 専用 l/f と ring3_marker.h・受入側の対応行を外し、他の保護試験を残す。gfx_accel_hal.c の旧2口の位置検査を除く。gfx2_draw_abi.py の旧 OSRI の symbols.remove と -u、slots.c の旧口比較を外し osri_show 単独の引数・回数・戻りを照合。display_readers.c、gfx2_exit_guest.c、gfx2_mpeg_child.c の旧欄を除き、必要な観測を kdebug・GX・session 情報に移す。|
|R1-2|kapi_abi の changed_slot は gfx_init から get_tick の名前変更へ付け替え、失敗文は番号を含めず「incompatible slot」に一致させる。gfx2_mpeg_export.py の仮世代用 r1_tools・probe-r1 と対応する XFAIL を外し、§5 の現世代の製品再包装・版4探針・刻印不一致を検査する。tests/registry.toml の gfx2_mpeg_export（8816–8817行）も同期し、expect の仮の R1 再包装を現世代の製品再包装・配布物とのバイト一致・刻印不一致の拒否に替え、独立探針の4/126を残す。limits の未実装一覧から R1 stamp 付き製品原本だけを外す。gfx2_r1_generations は設けない。gfx2_final_i1・i2・i3 の tests/support/gfx2_final.py 名簿を実体に合わせ、src_owner・build_sources・include_layers・link_layers を確認。|
|R1-3|内部実体の整理後も同じ名簿と層の検査を確認。|
|R1-4|gfx2_session_switch の場合34、gfx2_session_late_scroll ほか raw 親専用の変異を外す。GFX2-K0B-ORIGIN-FOLLOWUP は対象消滅を PM に報告。|

### R1-0 の名前への移行

- tests/gfx/gfx2_draw_abi.py は期待する10名を独立に保持し、api を列挙して名前ごとに一意の位置を得る。連続範囲の切出しをやめ、リンク先・slot_addresses.inc・OSRI の特例・診断に同じ名前を使う。slots.c の PPC 呼出しと C の位置は KAPI_SLOT_*、probe.rs の位置は schema から試験用に得た名前付き定数と offset_of! で比べる。
- input_policy/wrapper.c の9口の位置は offsetof と生成マクロで照合し、記録・期待も生成マクロにする。wire.c:668–669 の両端の固定値比較は削除し、位置照合を wrapper.c に集約する。wire.c の実 provider 検査は維持する。userland/ppc/v89probe.c の sys_ls 分岐を生成マクロにする。sys/kapi/kapi_db_selftest.inc は DB・host 各対象の offsetof と生成マクロを比べ、各対象が slot_count 未満であることを確認。末尾追記を許す。gfx_accel_hal.c の番号比較は R1-0 で名前参照にし R1-1 で外す。
- tests/registry.toml の gfx2_ext_caps_short・gfx2_osri_forwarding は KAPI_HIT の数値に依存せず対象 wrapper 内で一意な引数式を変える。必要なら名前で関数を限定して置換する。gfx2_video_free_target・gfx2_ppc_caps_code を含む fail、expect、limits、fixture の表示も名前に揃える。changed_slot の失敗文はこの段で番号を外す。
- 番号検索とは別に GFX_LIB2_D8_DESIGN.md §3 の表の裸の KAPI 番号を棚卸しし、関数名に直す。sdk/README.md:71–81 の旧 lib と gfx_present_dirty の説明・使用例も一覧に含め、現行の描画手順に更新する。
- sdk/rust/os32api/src/ls.rs、userland/lib/rt/ls.c、exec_syscall.inc のコメント、現行の設計・試験台帳・KAPI_SPEC 本文は関数名で参照。履歴は当時の版と分かるよう区別する。KAPI_SPEC の散在する関数行を一表へ集め、解説は名前で参照する。sdk/kapi.json の順・型・引数から §3-5 の Offset・フィールド・プロトタイプ行を機械出力し、データ2行は固定配置を保つ。kapi_sync の順・署名・両 CPU の実測位置との照合を残す。

**既存検査の実施者**　週次専用の kapi_abi・kapi_sync・gfx2_kapi_guard は PM が候補で --check を名指しし、対象構成と変更した変異を回す。OS32_KAPI_BASE は §3-4 の比較元の完全 SHA。基点表の差し替えはない。未コミット差分の本文は空なので破断承認の照合は候補コミットで行う。§3-5 の独立した清浄再生成比較は main 取り込み候補で行う。

## 既存の直し (台帳の候補)

- Trident の v1 shim が現 mode の形式しか列挙対象にしない欠けを [境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1 に合わせる（sys/hal/gfx/v2/enum.c、v1_shim.c）。L0 文脈の fixture で独立に確認できる。

## 段 0 への問い

0 件。

## SHARED への問い

0 件。

## 確定時の PM の反映 (sol の CHECK.r6 より)
- S-O-3 の detach の戻り値・移管回数は、2026-12-06 の棚卸しで本文から外した（末尾の節）。
- P2・§2.4「GUI protocol 3 と窓」／§5・fixture の行の追加。短い out で窓1の交換後、未読の旧 PAINT の直後に窓2の配送済み提案が残るケースを置き、次の POLL で窓2の提案が取り下げられず応答19が一度通ることを照合する → 旧 PAINT の削除でリングを詰め、窓2の記録位置を更新しない変異を落とす。

**ユーザーの選択の反映 (2026-12-05)**　PowerMac は静的リンクで値渡しを確かめる。PowerMac の shlib 立ち上げについては、HAL 中心期による保留は 2026-12-17 に解除。着手の順は PM が決める。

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
- §2.3・§5（K1c の範囲を絞った 2026-12-06）: packed の bind と head ごとの親の復帰は K1b-核（詳細2 §4）。この文書の K1c の行（WM の表の thunk、gfx2_session_info、window_copy.c）は共通の核で、範囲は変わらない。WM が packed の機種で DRAW を取れるのは K1b の後。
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
- §4: R1 で上げる番号が S-P-1 への参照だけだった → KAPI ABI 世代 4→5、shlib protocol 3 を維持、機能版 +1 を本文に書いた。M2a は WM 表に欄を足さない。

### 実装済みで設計より多い所 (後で削る候補)
コードと試験はこの棚卸しでは直していない。
- sys/kern/exec/shell_service.c の wm_context: 各 thunk (wm_display_enter・wm_display_leave・wm_handoff_arm・wm_head_info・wm_extended・wm_ext_caps・wm_reserved) の呼び手の確かめ。取得口 shell_gfx_table_get の 1 回で足りる。check gfx2_draw_abi の変異 gfx2_wm_handler_text_pc98・gfx2_wm_handler_text_powermac・gfx2_wm_no_generation・gfx2_wm_retired・gfx2_wm_normal_no_text・gfx2_wm_normal_no_context。
- sys/kern/exec/exec_finish.inc の held_exits・exec_drain_held と struct addrspace の exit_next、sys/hal/gfx/v2/lock.c の gfx2_unlock の「非公開 alias を旧 sid で解除し直す」枝: 失敗した解除を master の入口でやり直す経路だけ。残すだけで足りる。check gfx2_session_exit の変異 gfx2_exit_never_drains。sys/hal/gfx/v2/owner_release.c の held_as・GFX2_SF_KEEP・retain_surface は候補にしない。unmap が失敗した面の再利用と AS の解放を止める物で、期待「unmap 故障では AS と staging 保持」と一緒に残す。
- userland/lib/gfx/v2/queue.c の gx_wait_prior・gx_flush_prior: 待ち・照会の前後の registration の繰り返し (持ち主は S-Q-2、詳細3)。check gfx2_draw_l0 の変異 gfx2_draw_l0_query_gen。
- userland/lib/gfx/v2/context.c の gx_enter_wm: 取得口の後の version・size の再確認。同 retire_candidates は §2.3 の規則（scan に載っていない候補を返す）と合うので残す。pending_candidate を次の mode の入口で返し直す枝だけが候補（変異 gfx2_draw_l0_drop_pending は、scan 中の候補を close の leave の後に返す期待に付け替えてから外す）。この枝は M2-準が外す（§2.6）。
- userland/lib/gfx/v2/context.c の所有 close: leave が IO の後に記録を残して再 close を受ける枝と、変異 gfx2_draw_l0_repeat_leave。M2-準が外す（§2.6、§5 の M2-準の行）。
- sys/kern/exec/shell_service.c の wm_head_info・shell_gfx_table_get の copy_to_caller: TRUSTED のコピーの番地の検査。

## 今の main への埋め直し (2026-12-11)

この文書は 2026-12-05 の main 3e9748338 に合わせて書いた。その後 K1c・K1a・K1b（全提供者）・L0・詳細3 の段 A と B-1 が main に入り、HAL・WM の表・SDK の GX の形が変わった。M2・R1 を実装に出す前に、sol が読み取りだけで照合した「実装に出したら止まる所」41 件（~/os32-tmp/run/gfx2-d8-gaps/GAPS.md。リポジトリの外）を、設計者が今の main（713df4ef5）のコードで確かめて 1 回で埋めた。ユーザー決定 2026-12-06（実装者に設計を埋めさせない）による。確定本文の方針・ユーザー決定（2026-12-06 の WM の 3 件、2026-12-08 の旧 API の扱いを含む）・境目の表の公開の形は変えていない。足したのは、枝番の割り付け、WM と client の中の型と関数、SDK の内部の口 3 つ、検査の割り付け。ユーザーへの問いは 0 件、境目の表と段0 への問いも 0 件のまま。

本文に書いてあった形を、今の規則と実物に合わせて直した所は 4 つ。
- gfxdiag のソースの置き場を userland/system にした（userland/diag の物は配備の定義で試験の札に限られ、通常の像に入らない）。
- §5 の M2 COMMIT/SCROLL の「native COPY と rows」を rows の 1 経路にした（窓の面は SYSMEM に限られ、装置の COPY に乗る面が無い）。
- COMMIT は分割領域を足さず、既存の issued から成功した断片だけを引く。途中で止まった時の残りが issued の 16 件に入らない組合せは、転送の前に NOSPC（§2.4 の (2)、§2.6）。
- M2・6a・R1 の製品は export 3・wire 3。export 4 は独立探針のみ。

詳細1〜3 から M2 に送られた物の受け皿は次の所。
- 詳細1 §4・§5 の W と C の行のうち gui_call と WM の handler を通す部分（op 26・27・4・82、他人の窓の拒否、交換の前に旧 S を落とさない事）→ M2a-2・M2a-3 の gfx2_wm_bind・gfx2_wm_commit。「rows の成功だけで issued を消す」の変異 → M2a-3。
- 詳細1 §5・詳細2 §5 の WM の lease の交換と通知（成功の前の公開・通知の変異）→ M2b-2 の gfx2_wm_lease。通知は kernel が送らず、欄31 が 0 を返した後の WM。
- 詳細2 が送った、WM の COMMIT・SCROLL の全体を WM の入口から通す受入→ M2a-3 と M2-統合のゲスト。
- 詳細1 §5 の持越し GFX2-L0-MODE-STALE（SDK の旧 screen と借用 GX）→ M2-準。GFX2-L0-PIXEL-GOLDEN → M2c-2。GFX2-K0B-WM-MUTATIONS → M2b-1。
- 詳細1 §2.3 のラスタ色の後継 → §3 の「ライブラリ固有の後継」と M2c-2。
- 詳細1 の末尾の「後で削る候補」の raw の親の退避と復元 → R1-4。
- 詳細3 §7 の「STALE と IO の後の取り直しは詳細8」→ §2.6 の gx_screen_rebind（WM）と共通 POLL の手順 1（client）。GX は自動で取り直さない。

|GAPS|直した箇所|決めた事|
|---|---|---|
|01|§2.6「基点」、§4 の枝番の表|M2-準は詳細3 の F-2 の後。M2a-1 から先は詳細3 の B-2・C-1〜C-4・D-a〜D-d・F-1a・F-1b・F-2・F-3a〜F-3d が入った SHA が基点（E は要らない）。|
|02|§2.6「同時に切り替える物」、§4|WM の DRAW・wire 3・client の本人 S は製品では 1 回で切り替える。M2a-1〜M2b-6 は統合の枝、main へは M2-統合の 1 回。枝番の合格は host fixture と make all、ゲストは 3 点。|
|03|§2.6「WM の GX」「全画面の譲渡」、§4 M2a-1・M2b-1|GX と DRAW の持ち主は gshell の gx.rs の 1 つ。起動は gx_enter_wm（mode 0）、失敗は gui_register の前に戻る。CUI への切替と終了は gx の close。譲渡と復帰での更新は M2b-1。|
|04|§2.6「WM の GX」|chrome・背景・文字・カーソル・移動の複写を M2a-1 が gx の口に替える。カーソルは 5d までソフトの形（get・mono・put）を DRAW に対して行い、欄25〜27 は使わない。|
|05|§2.6「確定の列」|合成待ちは screen_dirty、確定待ちは gx の pending。flush_present は rc を返し、確定した矩形だけ列から除く。rc を使うのは全画面の予約だけで、ほかの呼び手は捨てて次の周に出す。|
|06|§2.6「SDK の口」「復帰」|取り直しの入口は SDK の gx_screen_rebind（世代を読み直し、違えば借用・面・queue を捨てて refresh）。実行点は top-level の restore_screen。負なら kernel の表示の故障と同じ枝で CUI。|
|07|§2.6「SDK の口」|WM の GX は head 0 だけを見る。head 0 が attached でなければ INVAL で、取得は leave で戻す。|
|08|§2.6「GUI wire の型」|INIT の応答は GuiRespInit（adapter・adapter_gen・fmt の 12 B）。fmt は WM の session の transfer_fmt。client はヘッダの版を照合しない。|
|09|§2.6「GUI wire の型」「窓の BIND」「提案と確定の Configure」|19・26 の w・h は client の寸法。自発の 19 で下限を下回る寸法は INVAL（WM は補正しない）。提案の寸法は、WM が決めた外形から client_size の式で出す。|
|10|§2.6「窓の BIND」の状態の表|Win の Bind（bound・wake・a・ag）。復帰待ちだけ wake=1 で、27 に応答した時に落とす。26 が失敗した後は WM からは起こさず、client の次の POLL の 27 がやり直しの入口。面は常に本人が返し、WM は欄30 だけ。|
|11|§2.6「提案と確定の Configure」|提案の入口は set_outer の 1 か所。寸法が変わる時だけ next に置く。19 の成功でリングから同じ窓の Configure と PAINT を詰め、ほかの窓の sent の位置を除いた件数だけ引く（ring.rs の remove_window）。|
|12|§2.4 の (2)、§2.6「COMMIT と SCROLL」、境目の表 S-C-2|分割領域は足さない。消費は断片の単位で既存の issued から引き、途中で止まった要素は未確定の断片に置き換える。残りが 16 件に入らない組合せは転送の前に NOSPC（式は §2.6）。その後は client が同じ面の 19 を 1 回出して描画を再開する。可視域の列から外れた部分は、打ち切りのある窓では dirty に戻す。|
|13|§2.6「COMMIT と SCROLL」、§5 の M2 COMMIT/SCROLL の行|複写は rows の 1 経路。GeForce の V の DRAW の前の待ちは詳細3 の D-c が window_copy.c に入れる。|
|14|§2.6「窓の BIND」「COMMIT と SCROLL」|82 の欄29 の STALE は COMMIT と同じ扱い。bound=0 の op 5 は 0 で受けて dirty に積み、op 4・82 は欄29 を呼ばずに STALE。82 の handler は先頭で COMMIT を呼ばない。|
|15|§2.6「client」|窓と本人 S の管理元は gstate.rs の表と uistate.rs の windows の 1 組。commit(0) は client.rs が添字の昇順に op 4。内部の op 2 は非公開の関数だけが出し、公開の call は INVAL。|
|16|§2.6「client」の共通 POLL の手順 1・2|27 と 26 は共通 POLL の入口（op 2 の前）。失敗した窓は旧のまま、残りの窓は続け、最初の負 rc を返す。イベントは読んでいないので失われない。|
|17|§2.6「PowerMac の静的な client」、§4 M2b-6|PowerMac は libos32gui を静的にリンクし、os32gui_* を同じ名前で呼ぶ。宣言は os32_gui_client.h。KAPI の記号は CRT の定義を使い、shlib 用の定義と表は feature の shlib の時だけ組む。guiprob の INIT・作成・BIND・POLL を M2b-6 で移す。|
|18|§2.6 の直接 gui_call の表|描かない C の探針 8 本は低水準のままで BIND しない。v12_api_test の直接の op 2 は client の poll へ。guiprob は共通の client へ。|
|19|§5 の「M2・R1 の枝番ごとの受入」|実 handler と実 client を表の模型に結ぶ fixture 6 本と注入点、両 endian の 2 本、gfx2_poll_order の 4 変異の引継ぎ、ほかの窓のリングの位置を直さない変異。|
|20|§2.6「全画面の譲渡」|reserve は、全部の確定（flush_screen_dirty → 全面 → flush_present）→ gx_quiesce → handoff_arm。表は起動で取った 1 つ（144）。arm の失敗と起動の取消は handoff_arm(a,0) と active を落とすだけ。|
|21|§2.6「全画面の譲渡」の経路の表|実復元・未取得の終了・復元の失敗の 3 経路ごとに、印・予約・描画・貸出・CUI を表にした。所有者の KAPI は読まない。|
|22|§2.6「SDK の口」、§5 M2-準|SDK の契約は §2.3 の表のまま。M2-準が context.c の mode と close を合わせ、変異 2 件を付け替える。|
|23|§2.6「基点」「SDK の口」|queue.c の差は詳細3 の F-2 が先に閉じる。M2 が失効を受けて取り直す入口は gx_screen_rebind（WM）と close → attach（client）。|
|24|§5 M2-準|gx_mpeg.inc の模型に sid と面世代を進める枝を足し、旧 screen と借用 GX の STALE を gfx2_draw_l0 で見る。|
|25|§5 M2b-1、§6 M2b-1|park の 2 変異は置換先を新しい observe に、flush・unlock の 2 変異は全部の確定と gx_quiesce の負の無視に付け替える。持越しの 4 変異の置換先を列挙。失敗の注入は fixture の gx の口。|
|26|§2.6「色の貸出」|要求の記録は static の表 4 件（256 bit と 256 色）。空きが無い時の 7 は NOSPC で要求は前のまま。|
|27|§2.6「色の貸出」|reconcile は rc を返す。COMMIT は rc を返し、WAIT と失焦・破棄の後の周は捨てて次の周がやり直す。元色の記録は欄31 が 0 を返すまで残す。詳細5 の層の再表示は 5b の受入。|
|28|§5 M2b-2|WM の入口は gfx2_wm_lease。提供者の側は gfx2_of_session に WM と同じ表を通す 1 つの場合を足し、今の採取点で OSRI の解除の後の画素を見る。|
|29|§2.6「shlib の表」|欄124 は os32gui_shlib_borrow(GX *owner)。欄0 は KAPI を受け取るだけ、その後に欄1 か欄124 の一方。PowerMac は同じ名前を静的に呼ぶ。使い手の gdi_test は M2b-5 で取得から close まで GX に移す。|
|30|§2.6「shlib の表」|欄16・47 は os32gui_reserved_16・os32gui_reserved_47。stub.rs は定数 E_RESERVED_16・E_RESERVED_47 だけを残す。|
|31|§2.6「shlib の表」|M2 の製品版 3・125 欄を 6a でも維持し、R1 で再包装する。|
|32|§3「利用機能別の移行」「高位の関数の形」|旧 KAPI と旧 lib の入口を分けた利用機能の表。GX と面の持ち主は画面を取るプログラムの main。移すのは呼び手が使う sprite と文字だけで、第 1 引数に宛先を足して libos32gfx2.a に置く。呼び手の無い図形・lconsole と lib/ui・lib/md は移さない（PM 決定 2026-12-11）。|
|33|§3「診断の採取元」、§2.6「GUI wire の型」|数えは kdebug_call の GFX_STATS_QUERY（口と DRAW の確定の数えは op 6 の予約と同じ M2a-2）、所有者は session_info の owner_app、画面の情報は head_info と session_info。読み手ごとに枝番を割った。|
|34|§5 M2c-2|golden は gfx2_sdk_golden（実 SDK と実 HAL を標準4面と of_fb の模型に結ぶ）。ゲストは gfxdiag の rotate の画面の採取。|
|35|§4 M2c-1 と登録の規則|gfxdiag は userland/system。x86 は DEFINE_TEST・app.conf の gfx・deploy.yaml の /bin。PowerMac は compile の規則・--gfx の包装・MINIMAL.PKG。|
|36|§4 M2c-1、§5 M2c-1|owner の子は同じ ELF を引数 child で起動する。両像の収録と GFX の印は新設の gfx2_gfxdiag_image が見る。|
|37|§2.6・§4|R1-2 で旧23口を削除し、未参照の kernel 内部実体は R1-3、raw 親の枝は R1-4 で外す。|
|38|§4 R1-2|分野順に詰め、消失・移動・署名変更を破断として記録する。|
|39|§4 R1-2|旧 archive・ASM・ヘッダと Rust の旧 gfx を除き、libos32gfx2.a の lib/utf8_prog.o 依存を保つ。|
|40|§5 R1-2|全 OS32X と全 shlib を再構築し、両像と配布物の世代欄を照合する。|
|41|§5 R1-1〜R1-3|gfx2_r1_retired の参照元の除外は R1-1 限り。両機種の既存の利用者で受け入れる。|

確かめ（設計者。2026-12-11、作業木 wt/docs-gfx2-d8-fill、main 713df4ef5）: コードは grep と該当の関数の読みで照合した。ビルドと host の検査は回していない（設計稿。試験の結果は実装の段に帰属する）。

### 照合 r1→r2 の変更 (2026-12-11)
sol の照合 r1（~/os32-tmp/run/gfx2-d8-fill-rv1/REVIEW.r1.log。リポジトリの外。要修正、P1 4・P2 6）の直し。sol が可とした 3 点（統合の枝、基点、gfxdiag の置き場）は変えていない。

- (a) P1: GUI_OP_STATS ほか外す名前の全部の参照（handler.rs・client.rs・shlib.rs・gui_bench）を、定数を外すのと同じ M2a-2 に置いた（§2.6「GUI wire の型」、§4）。
- (b) P1: gdi_test は取得・描画・確定・close・数えの読みを M2b-5 でまとめて GX に移す。M2c-7 の一覧から外した（§2.6「shlib の表」、§4、§5）。
- (c) P1: カーソルの下地は DRAW の転送の形式のまま持つ（画素数×4 B、pitch は切った幅×cpp）。控えと復元は画面で切った矩形、切れるのは右と下だけ（§2.6「WM の GX」）。
- (d) P1: libos32gui に feature の shlib を足し、KAPI の記号の定義と .shlib_hdr の表は shlib の包装の時だけ組む。静的な client は CRT の定義を使う（§2.6「PowerMac の静的な client」、§4・§5 M2b-6）。
- (e) P2: COMMIT の消費を断片の単位にした。途中で止まった要素は未確定の断片だけを static の残りの列に移し、呼び直しは残りだけを写す。空きが足りない時は §2.4 のとおり NOSPC。同じ要素の 2 つ目の断片が負の場合を M2a-3 に足した。
- (f) P2: 配送できる条件に「読まれた sent に 19 が無く next が待つ」を足した（WAIT・derived_ready が起き、次の POLL が取り下げて next を配る）。場合と変異を M2a-4 に足した。
- (g) P2: SCROLL の失敗の後の op 5 も負なら op 5 の rc を返す（§2.4 のまま）。場合を gfx2_gui_client に足した。
- (h) P2: 数えの口（GFX_STATS_QUERY、16 B、計測が止まっていれば NOSYS）と DRAW の確定の数えを、op 6 の予約と同じ M2a-2 に移し、gui_bench の読みも同じ枝番にした。受入は kdebug_display に足す。
- (i) P2: R1-1 の着手の条件に、Trident の選択失敗の確認を加えたが、2026-12-15 の取り下げ（U72）で条件から外した（§4）。
- (j) P2: 2026-12-16 の確定で旧番号用のゲスト配備を取り下げた（§4）。
- 決め (4): rows の 1 経路はそのまま。NOSPC は残りの列の空きが足りない時だけ残した（(e)）。残りの列は r3 でやめ、今の形は下の (m)(n)。
- 決め (7): PM 決定で、移すのは呼び手が使う sprite と文字だけにした。図形（円・楕円・弧・ベジェ・走査線の塗り・辺の表）と lconsole・gfx_puts・gfx_printf は移さず、R1-2 で旧 archive と一緒に無くなる（§3、§4 M2c-3・M2c-4、§5）。

反論は 0 件。

### 照合 r2→r3 の変更 (2026-12-11)
sol の照合 r2（~/os32-tmp/run/gfx2-d8-fill-rv1/REVIEW.r2.log。リポジトリの外。要修正、P1 2・P2 7・P3 1）の直し。r1 の (c)(d)(f)(g)(i)(j) は反映済みの判定で、変えていない。

- (k) P1: 旧の 8 B の resize の要求は M2a-2 で送るのをやめる（client.rs の win_resize は NOSYS を返す本体）。GX での交換（新しい S → 28 B の 19）は M2b-3。公開の resize の w・h は client の寸法（§2.6「GUI wire の型」、§5）。
- (l) P1: libos32gui_stub の client.rs と draw.rs の stats の包みと lib.rs の再公開を、欄16・47 の定数を替えるのと同じ M2b-5 で外す（§2.6「shlib の表」、§5）。
- (m) P2: 「残りの列」をやめた（PM 決定: 要らない構造を足さない）。消費は既存の issued から成功した断片だけを引く形で、途中で止まった要素は未確定の断片に置き換える。可視域の外に出た部分は要素と一緒に落とす（§2.6、§2.4 の (2)、境目の表 S-C-2 に同じ文）。
- (n) P2: 収容の確かめは COMMIT の転送の前に 1 回。(n−1−i)＋(m_i−1) が 16 を超える要素があれば NOSPC で転送 0・issued 不変（§2.6、§5 M2a-3）。
- (o) P2: SCROLL は既存の issued を元から引く今の計算のまま。容量を超えた時は複写 0 回・全域を dirty・戻り 0 で、次の POLL に PAINT が届く（§2.6、§5 M2a-3）。
- (p) P2: 確定の回数の単位を「gfx2_commit_bound の 1 回のうち提供者の present が 1 回以上成功した物」と決め、バイトは各提供者の native の present の実の転送の点で数える。空振り・穴・部分確定・途中の失敗を受入に入れた（§2.6「GUI wire の型」、§5 M2a-2）。
- (q) P2: GFX_STATS_QUERY の番号（0x47585354）、16 B の並び、Rust の定数の置き場、2 つの値の一致の見方を M2a-2 に書いた。
- (r) P2: lib/ui と lib/md は移さず、M2c-5 で build・SDK の配布・所有の登録・ソースから外す（§3、§4、§5）。
- (s) P2: sdk/example/hello/Makefile のリンクを M2c-6 で -los32gfx2 に替え、make sdk の出力だけで組める事を受入に入れた（§4、§5）。
- (t) P3: §3 の取得・確定・色の行の枝番に、gdi_test は M2b-5 と書いた。

反論は 0 件。

### 照合 r3→r4 の変更 (ユーザー決定で 4 回目、2026-12-11)
sol の照合 r3（~/os32-tmp/run/gfx2-d8-fill-rv1/REVIEW.r3.log。リポジトリの外。要修正、P1 1・P2 4・P3 1）の直し。往復の上限 3 回の後、ユーザー決定「4 回目で直して確定 (推奨)」で 1 回だけ足した。r2 の (k)(l)(o)(q)(s)(t) は反映済みの判定で、変えていない。

- P1 (m): 可視域の計算が打ち切られている窓では、可視の矩形の列から外れた issued の部分を落とさず、窓の既存の dirty に戻す。打ち切りの無い窓は今までどおり落とす。遮蔽を変えずに再配送・確定できる場合を M2a-3 に足した（§2.6、§5）。
- P2 S-C-2: 境目の表に足した文を op 4 に限ると明記した。op 82 の容量超過は、公開の戻りを変えない方（複写 0・戻り 0・次の PAINT）に揃えた（PM 決定。NOSPC は返さない）。
- P2 (n): NOSPC の後の再開の道を書いた。client が同じ面・同じ寸法の 19 を 1 回出し、WM は 19 の成功の今の手順で issued を空にして全面を dirty にする。app の周は NOSPC で終わらない。WM に状態は足さない（§2.6、§5 M2a-3 と gfx2_gui_client）。
- P2 色の順: NOSPC が保証する範囲を、欄29・欄22 の 0 回と issued・dirty の不変と書いた。先に済む色の pending の処理は取り消さない（§2.4 の (2)、§2.6、§5）。
- P2 (p): 標準4面のバイトを、実際に VRAM へ書くバイト（部分はバイトの境界）に直し、受入の期待も合わせた（§2.6、§5 M2a-2）。
- P3 (r): §4 の M2c の行の概要を、lib/ui・lib/md と図形を移さずに外す形に揃えた。

反論は 0 件。

### 照合 r4 の後の直し (ユーザー決定、2026-12-11)
sol の照合 r4（~/os32-tmp/run/gfx2-d8-fill-rv1/impl.log。リポジトリの外）は、r3 の残りを反映済みと判定し、P1 を 1 件（NOSPC の後の再開に使う op 19 の公開の意味）残した。ユーザー決定「op 19 に『同じ面の出し直し』を足す (推奨)」で決め、これで確定とした。照合はこれ以上回していない。

- op 19 の出し直し: §2.4 の 19 の行と境目の表 S-C-2 に、今の client の寸法と同じ 19 は出し直しで、窓の外形・最大化・復元の矩形・提案を保ったまま issued を空にして全面を dirty にする、と書いた。§2.6 の「窓の BIND」に手順（欄28 → issued 空・全面 dirty。Configure を立てず、リングを詰めない）、「提案と確定の Configure」に応答と重ならない事を書いた。判定は寸法だけで、WM に状態も op も足していない。
- 受入: 出し直しが最大化を解かない・提案の応答にならない・リングの位置を動かさない場合と変異を M2a-2・M2a-4 に足した（§5）。
- sol の P2 3 件（可視域のほかの打ち切り、色の処理の後を基準にする受入、SCROLL からの再開の共用）は、§5 の「実装の依頼に添える送り項目」の表に書いた。SCROLL の共用は §2.6 の client の commit の行と gfx2_gui_client の受入にも入れた。
- 状態行を、M2・R1 の埋め直しの確定に直した。

**M2-準 の直しの送り項目 (Opus reviewer の P3、2026-12-12、2ae153afe)。** 拒否の後の put・get が旧 DRAW の sid を使う事の照合 (gfx2_draw_l0 の lifetime) を守る登録の変異が無い。手で RED を確かめた置換 (`g->screen->desc.sid++`、~/os32-tmp/run/gfx2-m2pre-fix/manual.log の 4) を、次に gfx2_draw_l0 に触る段 (M2a-1 か詳細3 の F-3b) で mutations に足す。失効した借用 GX の close は、自分の面の free の負 rc を返して記録を捨て、HAL の面は持ち主の leave まで残る。これは §2.3 の close の行 (やり直す状態を持たない、借用 GX は STALE) のとおり (PM 確認)。

**M2a-1 の実装で見つかった食い違いの埋め (2026-12-13)。**

- **gshell の常駐の帯 (ユーザー決定「A.の後旧いものを削除してからもどしてみて」)。** M2a-1 では新旧の描画のライブラリが両方リンクされ、gshell が両機種で常駐の帯 (sbrk の上限 0x4B5000 から要る 64 KB を引いた所まで) を越える (PC-98 で 32,920 B、PowerMac で 11,872 B の不足、~/os32-tmp/run/gfx2-m2a1/LINK_LIST.md)。gshell だけ userland/gshell/Cargo.toml の release の opt-level を "s" にして収める。送り項目: 旧の描画の参照を外す段 (M2a-3 の scroll_op.rs、M2b-1 の fullscreen.rs) が済んだ後に opt-level を 2 に戻し、両機種で収まるかを測る。収まれば戻し、収まらなければ "s" のまま。
- **再 enter の失敗 (PM 決定)。** 設定の保存の失敗の後の再 enter も失敗した時は、今の bool の戻りのまま serial に rc を出して GUI のループを終える。CUI への切替の処理は足さない (シングルタスク)。
- **gserial の px の装置の見分け (PM 決定)。** 旧 screen_info の装置の印は GX に無いが、caps.backend_kind で PEGC に限り、そのうえで初期化済み・全画面の外・640×480・INDEX8 で見分ける (sol のレビュー: 寸法と深さだけでは Cirrus の既定の 640×480 INDEX8 でも当たる)。
- **M2a-2 に添える送り項目 (2026-12-13、Opus の M2a-1 の直しのレビューの P3)。** gfx2_wm_gx の試験 (tests/gfx/gfx2_wm_gx.py) は、自分の登録の構成を読んで照合する。そのため sources に tests/registry.toml が入り、どの登録の変更でもこの Rust の試験が選ばれる。照合と変異 wm_duplicate_host を外し、sources から registry.toml を抜く (登録の重複は registry_fields の lint の側で見る)。
- **GUI wire の型の破断と KAPI の世代 (2026-12-13、ユーザー決定「M2-統合で世代を上げる」)。** M2a-2 で旧 GuiReqWinResize・GuiReqSurfCreate・GuiRespSurface を外し新しい型を足すと、os32_gui_shared.h は公開の配置として測られるので kapi_abi が両 CPU で拒む (~/os32-tmp/run/gfx2-m2a2/LINK_LIST.md)。docs/KAPI_SPEC.md §3-4 のとおり、ユーザーが承認した破断として、型を変える M2a-2 のコミットで KAPI の版を 98→99 に、generations の kapi_abi を 3→4 に上げ、同じコミットの本文に `KAPI-Break:` の行 (対象の型と、GUI wire 3 への切替という理由) を書く。shlib_protocol は 2→3。上げた版は M2-統合で main に入る。R1-2 の版上げ (§4 の R1-2・本文の since と世代の項) は、この後の版から数え直す (機能版は直前＋1、kapi_abi 4→5)。全部の OS32X と shlib を作り直す (make clean → make all)。apps/game の再ビルドは H-7 で止めているので、今は要らない。
- **M2a-4 の実装レビュー (sol、2026-12-13) で決めた 2 点** (PM が設計者として決定、sol の推奨のとおり、状態の欄は足さない):
  - 自発の 19 が成功して remove_window が本人の未読区間から未読の提案 A (sub=1) を除いた時は、その窓の sent も空にする (A を取り下げる)。next はそのまま残し、次の配送で届ける。除いた A の位置を指したままの sent に、後の 19 が応答として当たらないようにするため。
  - A の確定の後に配る next (B) は、配る時に今の寸法と比べ直す。寸法が今と同じ (外形だけ違う) なら、提案にせず、その場で B の外形・最大化・復元の矩形を適用して確定の Configure (sub=0) を出す (set_outer の「寸法が今と同じ」の扱いと同じ)。B を取り下げると、後から受けた操作が失われるため。
- **M2b-1 の実装レビュー (sol、2026-12-13) で決めた 1 点** (PM が設計者として決定、sol の推奨のとおり): 子の表示の開始に失敗して、カーネルがその場で親を戻した時も、カーネルは実の復元として内部 80 に bit31 を付けて通知する (親の画面を保つ。CUI には落とさない)。gshell は通常の実の復元と同じく rebind と after_restore を通る。子の表示の開始の失敗を注入する試験で照合する。
  - 補足 (Opus のレビュー、2026-12-13): 表示の開始に失敗した後、同じ子がもう一度 gfx_init すると、子が終わるまでは BUSY を返す (控えの ops が残るため)。木の中にそうする呼び手は無い。
- **M2b-3 の実装で決めた 2 点 (ユーザー決定 2026-12-13)**:
  - shlib の GX の動的確保: GX の描画ライブラリ (userland/lib/gfx/v2) の確保と解放を、差し替えられる 2 つの関数 (確保・解放) にまとめる。普通のアプリでは今どおり calloc/free、shlib (libos32gui) では同じ shlib の font.rs と同じく KAPI の mem_alloc/mem_free を使う。ゼロ初期化と失敗の時の戻り (NULL) は calloc と同じ。公開の KAPI は変えない (ユーザー決定「KAPI の mem_alloc に結ぶ」)。
  - 4 面の鍵色: INDEX8 の面の鍵 (鍵つき COPY の raw key) は、色数でなく格納の幅 (8 bit、0〜255) で受け付けて照合する。鍵は「この値の画素を写さない」照合にだけ使い、色の変換を通さない。描画の色そのものの範囲の制約は変えない。変えるのは GX の鍵の照合の 1 か所 (詳細3 の GX の鍵の扱い。ユーザー決定「鍵は格納の幅で照合」)。
- **M2-統合の PowerMac のゲストの受入 (2026-12-14、PM が設計者として決定)**: 689 行目の「PowerMac は guiprob で、窓の作成 → PAINT → 部分 COMMIT → resize → STOP と、単独の全画面 → CUI」を走らせるため、受入の版 (C_GUI_ACCEPT、build/ppc-user.mk の PPC_CROSS の PPC_C_GUI=1) の guiprob に、部分 COMMIT・resize・STOP・単独の全画面の試行と、それぞれを識別する serial の行を足す。製品の既定の像・既定の guiprob (C_GUI_ACCEPT なし) は変えない。受入の台本は tools/ops/ppc_gui_accept.py (旧 tools/accept/ppc_gui.py の後継、作り直し P7-2 で消えていた)。
- **M2c-1 の画面の採取の待ち方 (2026-12-14、PM が設計者として決定、astra の推奨のとおり)**: §5 の `gfxdiag owner` の子の終了の後と、親の確定の後の採取点では、今ある gfx2ext と同じく両機種とも `kbd_getkey()` でキーを待つ。採取は受入の側がその間に撮り、キーで次へ進める。外から実行を止めて撮る形は採らない (両機種で同じ操作にするため)。
