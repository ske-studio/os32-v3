# 詳細8 確定稿（全体レビュー反映）　WM・描画ライブラリの移行と旧 KAPI の引退

> 出所: gfx-lib2 の d8/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-05)** — 確定 (fixture 先行) (2026-12-05、境目の表 SHARED v4 に合わせた r6、sol の確かめ CHECK.r6、PM が末尾の行を反映)。実装の最初の段は host の fixture と変異だけ。
基点 main 3e9748338。

## r5→r6 の変更

- 退出・表示の予約、呼出文脈、mode ID、GX の待ち、窓 COPY、製品包装の契約を [境目の表 v4](GFX_LIB2_SHARED.md) の行に集約した。各参照には同表末尾「確定」の補いを適用する。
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

外側の ShellService は sys/kern/exec/shell_service.h（SHELL_SERVICE_MAGIC・SHELL_SERVICE_SIZE） の版2/32Bから版3/36Bとし、C/Rust とも共通先頭の magic@0 と version@4 を読み、3 なら固定36Bの契約で offset 32 の取得口を読む。異版は VERSION。配布側が版に対応する全長を保証する。内側の WM 表は独立した版である。取得口と thunk の呼び手は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1、WM 表の追加欄は S-P-3 に従う。

fixture は C/Rust 間の PC-98 静的/shlib・PowerMac 静的 の各実行境界で A の全型と B の全32 offset を照合する。呼ぶ側と受ける側を別 TU/crate にし、負 x、正 y、異なる w/h、kind/value、矩形直後の dx/dy と負 rc をビット照合。C→Rust と Rust→C の copy_window、fill を通す。PC-98 の shlib は実 stub→export 表→本体を通す。offset 合格だけでは先へ進めない。K0a の tests/support/fixtures/gfx2_draw_abi/ に各言語の受信本体（引数を記録し負 rc を返す）と呼出側を置き、両機種の静的像と PC-98 の探針 shlib・依存付き子 OS32X を生成する。製品の SDK 宣言、WM 欄29、表の呼出規約、stub の検証と間接分岐を共用し、探針専用 export は試験像だけに収録する。

新設 mkshlib --gui-probe <表定義> は --entries（音源）と排他。GUI base のまま探針の版・順序付き symbol/署名から export/stub を生成し、包装は同じ names/version/nfunc を製品と共通の ELF 番地・text 範囲・件数検算へ渡す（tools/mkshlib.py（main・fix））。探針の初期化と包装値は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1、製品包装との接続は S-P-2。値渡しの後続欄は負 rc を返す。依存子は対象 CPU の通常の子 flags で GUI 単独依存を刻む（sys/kern/exec/os32x_hdr.c（os32x_layout_check））。製品 WM 表の未実装欄は各欄と同型の NOSYS thunk（out 不変）を指し、試験表だけ受信本体を使う。

PC-98 は既存 loader を使い、登録・子への map・stub の検証・終了時解除を確かめる。値渡しが成立しない境界は段0レビューへ戻す。
PC-98 は試験 ext2 root の /sys/lib/libos32gui.shlib の有無だけを変え、同じ依存子の起動と入口前の拒否を照合する。
PC-98 は試験 NHD、PowerMac は mac99 の APM/IDE HDD の ext2 に /bin の探針を収録する。PowerMac は静的リンクした探針で値渡しの両方向を照合する。

### 2.2　表示の取得・切替・復帰

親 GX の flush は [境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1〜S-Q-2 に従う。全画面起動は親で flush→開いた CPU access を unlock→旧 session の色・表示を保存→arm→起動。一つでも失敗なら起動0件。arm 中は親の新規画面操作を閉じる。子の未送信 queue は親から読まない。

既存 claim と exec commit に同じ親/子宣言・CPL・世代を与え、親の flush/unlock/arm 成否だけを変える fixture を先に置く。sys/kern/exec/appslot.c（appslot_gfx_claim_check・appslot_gfx_claim） と sys/kern/exec/exec_entry_commit.inc（exec_enter_prepared） の入力は両起動で一致するため、[境目の表 v4](GFX_LIB2_SHARED.md) の S-P-3 にある handoff_arm を用いる。親 WM が grant 照合→enable=1 で一件予約（成功0、重複/別 owner は BUSY）。直後の正規全画面起動の commit 成功点だけで親世代と子 ID/exec_gen に結ぶ。準備失敗・commit 未達・起動取消は親の launch 後始末が enable=0（本人の空予約も0）して元の起動 rc を返す。commit 後の未取得終了は exec の解放前 hook がその子の予約だけを取消し0、親に終了種別を通知し、親 WM は resident の arm を解除する。別 launch へ持ち越さない。新 enter と旧 init は同じ一件を消費し、二重・別人は BUSY。旧 init の宣言違反は既存 abort 通知を保つ。

表示の予約・rollback・親退避は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-4、全出口と面・動画の回収は S-O-1〜S-O-3 を参照する。明示 close は flush/unlock、正常終了・STOP・fault は未送信を破棄する。復元待ちの親には gfx_resume_parent の結果を内部80で渡す。窓だけの子は親の scan/grant を維持する。復元不能なら両 grant を閉じて emergency CUI と IO・表示故障通知。

取得前に子が park したら予約を保持し、WM は描画を止めたまま子の再開を待つ。再開した子は同じ予約で取得できる。取得しないまま終了した場合は、カーネルが予約を取り消し、WM は終了を受けて描画を再開する。旧 init で宣言済みの子に有効な予約が無い場合は、予約が無い旨を通知する。親の退避はカーネル所有のページ資源を使う。独立した確定画素を読める提供者では DRAW と確定画素を別々に保存し、内部の物理復元を済ませてから現装置世代の grant を公開する。停止が未確認でも CPU 専用の退避画像は譲渡終了時に返し、装置参照の PFN と依存 AS は退出記録に残す。

PM 決定 2026-12-05（S-O-2・S-O-3）。子の backing を走査・DMA しない provider では stop の 0 を停止の証拠とする。読む provider が出来た時に停止の確認の口を足す。GeForce は既存の gf_v2_stop を使う（PM 決定 2026-12-05）。ここでいう backing は子の AS に属する物理ページを指す。装置 VRAM を子の VA に公開しても、VRAM の所有は変わらない。

PM 決定 2026-12-05。全画面の子は既存の stop を使う。窓だけの子は当人の面の last_read/last_write を待ち、完了すれば親の scan/grant を保ったまま回収する。待ちの失敗では既存の stop の結果を使う。公開 fence が 0 または古くても、当人の GART 面に未完の内部予約番号・失敗区間の参照があり stop が IO なら、参照 PFN と依存する AS を保持する。

|現行 provider|走査・DMA が子の backing を読むか|製品経路の根拠|
|---|---|---|
|PC-98 標準4面（v1 shim）|読まない|CPU が各バックバッファから装置の4面へ書く（`sys/platform/pc98/video/gfx_vram.c` の `_flush_dirty_queue`）。shim の stop は 0 を返す（`sys/hal/gfx/v2/v1_shim.c` の `shim_stop`）。|
|PEGC|読まない|表示窓を転送先にし、CPU が行をコピーする（`sys/platform/pc98/video/backend_pegc_present.inc` の `pegc_present_rect`）。stop は 0 を返す（`sys/platform/pc98/video/pegc_v2.c` の `pegc2_stop`）。|
|Cirrus|読まない|BLT の入力と出力はカード VRAM の CLIENT と表示面のオフセット（`sys/dev/video/cirrus/backend_cirrus.c` の `cirrus_present_rect`）。|
|Trident|読まない|直接 VRAM の CLIENT は同期だけで帰る。RAM CLIENT は CPU が表示面の LFB に行転送する（`sys/dev/video/trident/present.c` の `trident_present・trident_sync_bind`）。|
|GeForce（製品 v2）|**読む（DMA）**|子の owner で GART 面を作り、その AS に map する（`sys/hal/gfx/v2/surface.c` の `gfx2_surface_create・gfx2_surf_new`）。owner の PFN を pin・bind し（`sys/hal/gfx/v2/gart.c` の `gfx2_gart_alloc`）、GPU のページ表に書く（`sys/dev/video/geforce/gf_v2_gart.c` の `gf_v2_gart_bind`）。COPY は GART を入力 DMA ハンドルとして M2MF に渡す（`sys/dev/video/geforce/gf_v2_ops.c` の `surface・emit`）。製品 backend がこの v2 表を登録する（`sys/dev/video/geforce/backend_geforce.c` の `gfx_backend_geforce`）。|
|PowerMac（OF framebuffer）|読まない|shadow の所有者は BOOT、表示面は装置 MMIO（`sys/platform/powermac/display_provider.c` の `display_provider_boot_reserve`）。CPU が表示先に書く（`sys/dev/video/of_fb/backend_of_fb.c` の `transfer`）。未対応時の none は描画口を持たない（`sys/platform/powermac/display_provider.c` の `gfx_backend_unsupported`）。|

GeForce は既に対象に該当する。既存の `gf_v2_stop` は停止未確認を IO とし、稼働中のチャネルでは fence を待つ（`sys/dev/video/geforce/gf_v2_life.c` の `gf_v2_stop`）。退出では停止成功後に回収し、IO なら参照 PFN と依存 AS を保持する。

解放前と親復元の C 境界（新設）。HAL session が保存画像・grant・復元待ち・隔離参照を所有し、exec が AS の解放と通知を担当する。
```c
int gfx_exit_detach(int id, u32 gen, struct addrspace *as, bool *keep_as);
void gfx_quarantine_take_as(int id, u32 gen, struct addrspace *held); /* 退出記録へ移管 */
int gfx_resume_parent(int parent, int child, u32 gen); /* 1=実復元、0=対象なし、IO=復元失敗 */
```
exec_finish と park 済み exec_kill_one は id/gen と AS をローカル held に控え、gfx_exit_detach で当人の受付・scan・provider を切離す。teardown の旧 exec_gfx_owner_release にある head_restore_v1 ループ（sys/hal/gfx/v2/owner_release.c（gfx2_owner_release））は親復帰に集約し、残る面・map の owner 回収は detach 内で一度行う。notify の旧 emergency/exec_gfx_owner_exit/appslot_gfx_owner_exit（sys/kern/exec/exec_finish.inc（exec_notify_owned））の装置回収・owner 更新もこの transaction に移す。input_display_restore_drain と IME・入力文脈の後始末は notify に残す。明示 leave/旧 shutdown 後も当人の残資源のみを回収する。

旧 shutdown 相当の面再初期化から呼ぶ lease_revoke_surface と、正常終了・park STOP の held に対する lease_revoke_all の双方に transaction の取消理由を渡し、lease_revoke_sid から token 単位の release まで伝える。最後の DISPLAY lease でも旧 restore_on_leave は0回。面単位で成功した token は後段の全取消から外れる。transaction 外の単独 release は従来どおり（sys/kern/exec/lease.c（lease_release・lease_revoke_all））。
受付停止時に旧 DISPLAY lease の CPU access が指す実面（adapter/sid/世代と backing）を保持する。明示 close の必要な書戻しは安全な旧面へ切離し前の flush/unlock で完了。退出取消は旧面の access を破棄する。停止失敗を含め、unmap 成功後に token・旧面のロック/参照だけを落とし、現 DISPLAY alias を引く bridge_end、DIRECT 転送、dirty 通知を呼ばない。停止成功後も初回 staging unmap 失敗を gfx_exit_detach の IO として伝え、keep_as=true を返す。exec は held を退出記録へ一度移管し、記録・PFN を保持する（S-O-3）。
exec_finish と park 済み STOP が held を扱う文脈・回収時点は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2〜S-O-3。FD/音源・診断等の子参照を終了し、a->cpl3=0、a->as=NULL とする。AS なしは detach(NULL)。親の復帰文脈で gfx_resume_parent を呼び、内部80の arg 下位は既存 kind、bit31 は戻り1の時だけ立てる。0 は子だけ回収、IO は別途故障通知。
APP_ID_SHELL の明示 close/旧 shutdown と終了時 detach（AS なしを含む）は同じ session の CUI 復帰待ちを一度消費する。fault/abort で残る分は安全な文脈で復元し、明示済みなら0回。gui_owner_exit のシェル分岐は登録・callback・入力/IME を解除し、旧 gfx_shutdown を外す（sys/kern/gui.c（gui_owner_exit））。shell_service_retire で閉じる。
fixture は親が隣接2画素を flush のみ→全画面子取得/描画/終了→新 DRAW の GET は両画素とも新色、実 scan は旧色→親が片方だけ present→そこだけ新色、隣は dirty のまま、と照合する。

### 2.3　L0 の GX と呼出文脈

```c
/* 新設の内部境界。queue の宣言は SHARED v4 の S-Q-1。 */
I gx_enter_wm(const WmGfx *ops,W mode,GX **out);
I gx_screen_refresh(GX *owner); /* session_info → screen_surface(DRAW) → desc */
I gx_bound_identity(GXSurface *s,W *a,W *ag,W *sid,W *sg); /* SDK/GUI 内部 */
```

enter→session_info→screen(DRAW)、途中失敗は取得済み session を同じ表で leave。attach は本人の通常面だけ。screen/free、別 AS の borrow、借用の mode/leave を拒否。借用 close は flush と返却。所有 mode/leave は借用を無効化し、物理成功または物理 rollback 後に新 sid を取り直す。初期 out は全手順成功時にだけ書く。面の帰属と呼出文脈は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1。WM の G 作成、GART 操作は NOSYS。

GX は種別（所有/attach/借用）、呼出表、AS、a/ag、queue の所有元、現 head/connector mask/scan sid/DRAW sid・面世代を持つ。USER は head_info の attached head（複数なら最小番号）、connector_mask、scanout_sid を読む。WM の head_info は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-3。両入口の形式と ID 解決は S-H-1。列挙の負 rc はそのまま、全列に一致なしは INVAL とし候補確保・mode_set は0件。
通常 mode の提供者は mode_get の GFX2_ModeInfo 末尾 reserved を scan_pool として返す（40B・既存 offset 維持、C/Rust 同時更新）。scan_pool=0 は現 head の表示 sid を使用する。fmt=0 は専有4面、packed fmt は PEGC・Cirrus・Trident の固定 scan。どちらも候補を確保・返却しない。GeForce は V、of_fb は固定 id=1・実寸・INDEX8・S（PM 決定 2026-12-05）。scan_pool が非零の時の候補取得は USER/WM 各表の mode_get→surface_create(a,w,h,fmt,scan_pool,GFX2_USE_SCANOUT,&candidate)、返却は同表の surface_free。提供者指定の pool と、同一 owner・装置・寸法・fmt・alignment を満たす候補を mode_set の sid とする（sys/hal/gfx/v2/modeset.c（gfx2_mode_set））。候補確保失敗なら旧表示を保つ。HAL は旧 scan を着地/rollback 完了まで保持。成功で候補を現 head が保持し、GX は候補の所有分を控え、切離された旧 GX 所有面だけ free。失敗時は新候補の切離し完了後に free、停止不能なら隔離に残す。leave も head 切離し後に GX 所有分を返す。専有 fmt=0 は現 head の専有 scan_sid を入力し、HAL が owner/grant/head/専有印を検証して変更先 mode に bind_screen、提供者が両 backing を切替完了まで保持する（詳細1）。通常 create で専有面を作らない。mode_set 後は負 rc でも §2.3 の refresh を行う。再取得失敗時は旧 screen と借用を失効させ、SDK が所有する旧・新候補の sid を保持する。次の mode で現表示を確認して切離し済みの候補を返すか、close の leave 後に返す。mode_set 自体も失敗した場合はその rc を返す（設計者の判断 2026-12-05）。

|GX の操作|USER / WM とハンドル遷移|
|---|---|
|attach / borrow / close|attach は adapter_gen を取得し本人の面操作のみ。close は flush→自己所有資源返却、leave なし。borrow は[境目の表 v4](GFX_LIB2_SHARED.md) の S-Q-1 に従い、close 成功で借用だけ失効。所有 close は受付停止→flush/unlock→leave、成功で画面ポインタの使用期限が終わる。借用 GX は借り手が close するまで操作に STALE を返す（PM 決定 2026-12-05）。flush 失敗は rc を返し取得状態を保つ。leave が表示を閉鎖して IO を返した時は、初回 close は IO。所有 GX と旧 screen の記録を保持し、描画・借用は STALE。再 close は leave を呼ばず SDK 記録を返却して成功する（PM 決定 2026-12-05）。|
|所有 mode|現 head を照合し flush/unlock→mode_set→head_info/session_info/DRAW/desc を再取得。負 rc の時も現 DRAW の sid/世代を読み、旧 screen と一致なら物理変更前で有効。成功と物理 rollback 成功は旧 screen・借用を失効させ、新 screen を所有 GX に公開し、各々0・元 rc。復元不能は IO、grant と全 screen が失効。旧 screen の照合用記録は所有 GX の生存中保持し、その間の旧 screen 操作に STALE を返す。|
GX の実面適合は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1・S-C-1、queue の連結と未回収分は S-Q-1〜S-Q-2、公開 fence と再送の判定は S-F-1〜S-F-4 に従う。resident の CPU 作業帯は表の S create/lock/unlock/free、PUT/GET は表の submit。等価 SW なし＋後続 PUT は NOSYS→空 flush（送信0、付随入力0）→新命令1件だけ成功を照合する。

queue は64命令・入力8192B。put/mono は入力を戻る前に所有バッファへ複製、満杯は先行分を flush。大入力は pitch と行境界を保ち帯に分割し、1行が帯を越せば画素/mono bit 境界で横分割。get は先行描画と読出しの完了後に戻る。内部 pack_n(fmt,color,pal,n,out) は INDEX 色なら有効範囲の番号をそのまま使い、範囲外は INVAL。ARGB→番号は n=16/256 件のみ RGB 距離二乗を調べ同点は小番号。TrueColor の番号は論理256表で RGB を引いて pack。既存 gfx2_color_pack は256件用 wrapper とする。fixture は同 RGB の番号維持、16色末尾と同距離、TrueColor 番号と ARGB を各々検査する。色依存描画は enqueue 前に session 表を取得して量子化する。色変更前は共有 queue を flush。enter/attach、mode、WAIT/POLL、lease 通知後に複製を失効させる。fixture は64/65件、8192/8193B、入力変更、途中失敗、resident 表全段の呼出者と戻りを照合する。

### 2.4　GUI protocol 3 と窓

wire は native endian、16KiB slot 内の byte offset。共通配置は req@16、resp@528、ring@1040。INIT 以外の公開 op は実 caller の slot owner とヘッダ版3を検査する。C/Rust 同時更新。新設26/27、19の置換を含む各 op の扱いは以下の通り。保持する既存 payload は基点の C/Rust 共有型を使用する。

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
|26 WIN_BIND|新設。arg=0、19 と同じ wire、result@528:i32=戻り値。空の登録へ一度、二重は BUSY。本人・a/ag・sid/sg・pool=S・正寸法・fmt 一致で参照を取る。|
|27 WIN_BIND_INFO|新設。arg=0、req window@16、resp a/ag/fmt/w/h/bound@528..548 の6×u32。本人世代付き ID、成功0、復帰途中 BUSY。|
|32 SURF_CREATE、33 SURF_DESTROY|各々廃止・永久予約。現 handler はともに NOSYS。client は GX の create/free に移す。v3 の直接呼出は NOSYS。|
|48 TIMER_SET、49 TIMER_KILL、64 MODAL_OPEN、65 MODAL_RESULT、66 SESSION_REQUEST|各々保持。タイマー登録/取消、モーダル起動/結果、shell 要求の引数と通知を維持。|
|80 OWNER_EXIT|kernel 内部のみ。USER は INVAL。WM は INIT/slot 検査前に処理し子 owner を回収し、実復元 bit に従って§2.4末尾の再検証を行う。|
|81 TRIM_DONE|USER→kernel の完了応答を保持。v3 client の slot owner/版を照合して既存 trim 世代を検証、kernel は caller の app_id/exec_gen/AS を捕捉し、resident に登録した読取専用 slot 照合関数へその身元を渡す。WM は本人 slot と共有ヘッダ版を確認して戻る。WM 文脈を抜けて同じ AS/exec_gen を再確認した後だけ exec_trim_done(arg) が epoch 消費→heap trim→pages を返す。正しい epoch で他人 slot は BUSY、異版は VERSION、いずれも epoch と pages 不変、修正後同じ epoch で一度だけ成功。公開 gui_register(handler,pump) は2引数のまま。登録直後・子起動前に [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-3 の register_slot_check を用いる。kernel は81の現 USER caller を実 AppSlot の AS/exec_gen・GUI/CPL3 と照合し、 WM 文脈で check を呼ぶ。check は id で resident の生存 slot を引き、本人と共有ヘッダ版3を読む。AS は識別用で逆参照しない。登録し直す時と gui_owner_exit の shell 解除時に callback をクリアし、未登録の81は NOSYS。|
|82 SCROLL|client は S を動かす前に既存 PAINT の描画を flush/unlock→本人窓 op4。負 rc なら移動せず返す。成功後、S 内の rect と bounds を元/先対で clip し、自己重複安全な copy→flush/unlock→82。窓コピーと失敗交差の扱いは [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2（末尾「確定」を含む）。移動前の有効元=rect∩visible∩bounds から dirty/issued・overlay を除き、delta を足して現 visible・rect・bounds で切り、対応する元も同量切る。露出・無効元を damage に戻す。client の移動失敗は INVALIDATE(rect) 後に元 rc、S 移動後の82失敗は dispatch 前の BUSY/VERSION も含め client が窓 ID と clip 済み rect を再描画待ちに保持し元 rc を返す。通常の描画/POLL/WAIT に先立ち5を再試行。owner 回収は窓破棄→slot 返却の順（userland/gshell/src/wm.rs（reclaim_owner））。存続 slot では INIT せず未読リングを保持し、有効版で5を再試行する。本人 slot を失った client は旧 req に書かず窓喪失として終了。存続 slot の5で世代付き ID の消滅が判明した時も同じ待ちを終了して呼び手に返す。存続窓では5成功まで待ちを消さず82を再送しない。WM は5で配送済みの部分失敗も同じ再描画領域にまとめる。恒久異版は VERSION を返して待ちを保持。fixture は未 COMMIT の PAINT と横/縦の重複 scroll、先行4失敗で S 不変、部分失敗後の通知と画素を照合する。|

```c
/* 新設・段0 B、全て i32 を返す。window は世代付き ID。 */
I (*bind_window)(W window,W a,W ag,W sid,W sg,W w,W h);
I (*copy_window)(W window,GXRect src,I dx,I dy);
I (*unbind_window)(W window);
```

19/26 の C req は {u32 window,a,ag,sid,sg,w,h;}（28B、相対0..24を4刻み）、resp は {i32 result;}（4B）。27 は {u32 window;}（4B）と {u32 a,ag,fmt,w,h,bound;}（24B、相対0..20）。Rust は同順 repr(C)、req 基点16・resp 基点528。fixture は本人 v3 slot の誤 arg→INVAL、他人窓→BUSY で19/26は result=rc、27の out は不変。別 owner の slot/異版は dispatch 前に BUSY/VERSION、検証できない slot には応答を書かない。
WM 発 resize（最大化・復帰・kbd を含む）は実現可能な外形・maximized・restore 矩形の組を旧確定状態から作り、窓ごとに未配送の次案と配送済みの一案を別に持ち、Configure の sub=1（提案、sub=0 は確定）と rect で client 寸法を本人へ伝える。旧外形・visible・BIND・issued は有効。C/Rust の低水準 POLL 共通処理は、実際に複製した件数だけ head を進め、そのバッチ内の全 sub=1 を先に処理する。候補 S を作り内部の応答用19で交換してから、交換前の同窓の Configure/PAINT を除き、残りを元の順で返す。on_overflow、on_raw、個別 callback と直接 POLL の利用者はいずれもこの処理後にだけイベントを受け取る。受領前の19は配送済み案を消費せず BUSY。受領後の19はその案の寸法を照合し交換成功時だけ3項目を一括適用して Configure を送る。確保失敗は NOSPC・19発行0、応答19失敗は候補だけ返す。失敗した窓は次の本人 op2 成功まで自発 resize を BUSY で保留し、同寸法でも自発19を発行しない。次の op2 で WM が消費済み案を取り下げた後、同バッチの新提案を処理してから保留を解除する（新提案も失敗なら継続）。失敗は窓別に返し、他窓の提案と複製済みの通常イベントは配送する。WM の提案は非拘束で、上書きできるのは未配送の次案だけ。19成功時に配送済み案を消費する。19未成功で次の本人 POLL に入った時、記録した sub=1 のリング位置が未読区間 [head,tail) を抜けていれば取り下げる（u16 差分）。未読なら保持。破棄時は両案を消す。保留中も通常描画は続けられる。移動のみは同寸法 Configure で座標だけ更新する。
POLL の emit_configures は本人窓の確定 pending または配送可能な次案を選ぶ。emit_configure は sub=0 を先に append し、配送済み案が空なら次案を sub=1 と client rect で append。成功時だけ従前の tail と提案一式を配送済みに移す。満杯なら次案を保持。受領後19なしで次案が待つ窓も即時 POLL へ起こす。derived_ready と WAIT 即時判定も同じ配送可能条件を使い、消費後の POLL で取り下げ判定→次案配送。
交換成功時に新面と確定寸法を揃え、同窓の交換前の Configure/PAINT を配送対象から除く。新しい確定通知を新面の PAINT より先に配送し、異寸法 A/B と旧 PAINT の同一バッチで旧配送を残す変異を落とす。

out が小さく旧 PAINT が未読リングに残る場合も、19 成功時の未読区間について同窓の旧 Configure/PAINT を配送から外す。交換後の確定 Configure を append できるまで新面の PAINT は pending に残す。

窓別の応答失敗は C/Rust 共通の既存16B GuiEvent で返す。複製済みの sub=1 一件を client 内で RESIZE_FAILED（kind=17、sub=0、同じ window・serial、payload 先頭に native endian i32 の負 rc、残り0）に置換する。成功提案は配送から除く。残った通常イベントと失敗通知を元の位置順に同じ out へ詰め、C の戻り件数と Rust Poll.count は詰めた件数。op2 自体の失敗には従来の負 rc を返す。失敗窓の旧面・旧寸法のイベントは有効である。
公開のイベント取得は C の os32gui_poll と Rust の client::poll が同じ提案処理を通る。公開 raw_call の op2 は INVAL を返し、内部の op2 は共通 POLL が発行する。PPC guiprob.c の wm_event は直接 gui_call と手動の ring_head 更新を共通 POLL に移す。待機後に一件ずつ取得すれば、探しているイベントで戻った後も後続が残る。
fixture は移動時の free=0、WM 発3経路の確保失敗後に外形/maximized/restore が旧値であること、同じ操作の再要求と成功応答後の旧面返却1回を検査する。26は kernel の本人照合済み S 保持後に PAINT を解禁。初回失敗は新面と新窓を返す。19は chrome/min/画面制約を含め実現できる寸法と desc を検証し、WM の必要領域を先に予約→kernel 交換→寸法/issued 更新→全面 PAINT。成功後に旧参照と client 所有分をそれぞれ返す。失敗時は旧登録・寸法・issued を保ち新面だけを返す。対応検証は grant、window/owner、現在 a/ag と sid/desc.gen、形式/寸法。失効は STALE、別 owner は BUSY、寸法/形式は INVAL。

COMMIT は client flush/unlock 後、issued ∩ client bounds ∩ 現 visible（chrome/遮蔽を除く）を client 原点から画面へ換算する。交差ごとの実行、失敗と再要求は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2（末尾「確定」を含む）。分割領域は確定前に用意し、不足なら未処理を残す。4面への INDEX8 転送は全行を先読みし0..15を検証する。最終行に16なら INVAL、rows/dirty/確定は0件。異形式の許可された転送は元 RGB を解決し pack_n で変換する。

通常 WM の DRAW 書込みは resident 表 submit→planner で発行元を識別し、HAL が session/DRAW 世代別の「通常 WM の未確定区間」を持つ。native_changes.rect は呼出し内で矩形を複製し run 成功時だけ採用、rows は成功した書込み帯、packed はクリップ済み実行区間を命令別に記録。透過/色鍵の実区間を HW 発行前に求められない場合は入力を同期読出し、整数 SW で不透明 run だけを書き記録する。記録領域は発行前に予約し不足は NOSPC。非同期分は成功 fence で採用し、失敗命令の仮記録を破棄、範囲不明 IO は DRAW を隔離する。copy_window はこの記録に入れない。

通常の WM 描画は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-3 の present_wm_writes で、当該 grant/世代の実書込み区間だけを確定する。部分 present 失敗は同世代の残部を次回へ保持、世代失効なら破棄して WM 再描画。失敗した窓交差に透明穴付き MONO を重ね、通常確定直後は不透明部分だけ新色/clean、穴は旧 front/新 DRAW/dirty、窓 issued は保持。再 COMMIT 成功後に穴も新色/clean となる。

親復帰の gfx_resume_parent が1を返し内部80の実復元 bit が立った場合だけ、 WM が screen を取り直し、各存続窓につき [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-3 の bind_status を呼ぶ。kernel は窓 ID に結んだ dispatch で登録した app_id/exec_gen/AS と保持 S 参照を生存 slot、実面世代、保存 a/ag と現 session の a/ag、fmt/寸法と照合する。一致は1、未登録/失効は旧保持参照を一度落として0、grant 未復帰は BUSY とし WM は結論を保留。WM は1/0を窓ごとの bound に写し27で本人へ返す。親や内部80の caller を client として lookup しない。別 AS の2窓で一方の世代だけ変え、他方の BIND 存続と相互 COPY の本人制限を照合する。保存 ag だけが異なる場合も失効とする。有効窓は同 sid の issued を消し全面 PAINT。失効窓は旧登録を外し、ID/owner/寸法/全面 damage を残して PAINT/COMMIT を止める。「当人に未 bind の復帰待ち窓あり」を WAIT の即時復帰と derived_ready の両方に用いる。イベント0件でも client は27→現 a/ag に attach→bound=0 なら新 S→26→全面 PAINT。26失敗時は新 S を返して待ちを保ち、成功時だけ生きている旧 S を返す。fixture は入力/期限なしの park を両世代条件で往復し、同世代では26が0回、失効時は27→26の順で同じ ID/寸法に描けることを検査する。

### 2.5　色の貸出

session/head が N 色を所有する。4面は16色・mask=0xFF7E、INDEX8 は256色・first=16/count=240、TrueColor は物理 N=0。範囲は first<=N かつ count<=N-first を先に検査。palette_get(a,0,0,NULL) は N、越境は出力不変 INVAL。非空の物理更新ができない mode は NOSYS。4面/可変 DAC は詳細1・2の実効 RGB、of_fb は要求 RGB、固定 CLUT への表示写像は提供者が管理する。旧 RGB444 は×17、読戻しは最寄り4bit。TrueColor の GX 番号色は既定論理256色（先頭16色は既定 RGB444×17、残り黒）。

7 の wire 三つ組は旧 GUI の RGB444 (sdk/include/os32/os32_gui_shared.h（GuiRgb・GUI_SYSTEM_PALETTE）) を継承し、各成分0..15を検証して×17で XRGB にする。7 は一要求16色まで、絶対 index の窓別要求記録（256 bit と色値、必要時確保）へ追記/上書きし、count=0 は全返却。貸出対象外・他人の focus 窓は要求を変えない。COMMIT/WAIT は要求・focus・有効窓・色値の差分がある時だけ pending を処理する。同じ要求で replace/再表示/通知は0。変更時は flush→現 N 色を複製→有効 A の保存元色を全て復元→この中間表から次の B の元色を別記録に控える→B の要求色を上書き→表の palette_replace(a,N,rgb) を一度呼ぶ。成功後だけ有効記録を B に交換し通知と PAINT。B の返却でも同じ順序。失焦/破棄/mode/leave の前に旧 lease を解く。破棄が途中失敗なら記録を保持。全画面への一時譲渡は親の lease を解かず、kernel が親の実効表を保存・復元し、WM が元色・有効窓・pending を resident に保持する。復帰後に返却し実効表が貸出前の元色へ戻ることを検査する。更新失敗は旧有効記録と pending を保持、次の WAIT/COMMIT で再試行。COMMIT は色更新の負 rc を先に返し COPY/present/issued 消費・通知は0。

可変 DAC の成分変換は q=(c*M+127)/255、実効=(q*255+M/2)/M の整数除算。M は4面15、PEGC/GF 255、Cirrus/Trident 63。fixture は実効丸めと of_fb の要求値を別々に検査する。全 enabled head と of_fb の確定画像の再表示まで完了後に論理表を公開。途中失敗は更新済み head の旧 DAC/写像・scan を戻し旧 lease を保持、成功通知0。戻せなければ grant 失効・IO。fixture は A/B が重なる場合、離れる場合、B 返却、後半 head の故障、of_fb の OSRI 表示中に部分確定→解除、末尾1色と末尾越え/W 周回をそれぞれ照合する。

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
|gfx_present_raster_only（userland/lib/gfx/draw/gfx_raster.c（gfx_present_raster_only））、gfx_present_with_raster（userland/lib/gfx/draw/gfx_raster.c（gfx_present_with_raster））|新設 SDK の行別色合成は元の index 面を保持し、行ごとに色表を更新して画素を解決する。前者は前回確定した元画像＋新リスト、後者は flush 済みの新元画像＋リストを使う。TrueColor は各画素を pack、番号面は有効色表の最寄り番号（距離二乗、同距離は小番号）。描画先への書込み完了後だけ present、元画像の確定記録を交換。物理走査線での DAC 切替は PC-98 の既存機種専用経路に残る（sys/platform/pc98/video/gfx_vram.c（gfx_planar_present_raster）、起動時 sys/platform/pc98/boot_splash.c（boot_splash））。公開 SDK の結果は指定先形式の画像。同じ index の行別 RGB が物理色数を超える場合の量子化を明示する。|同番号2行の変色、旧元画像の保持、番号面の同距離、変換失敗時の未確定を照合。複数色の物理同時再現を番号面で保証しない。|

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
|K0a（順序 fixture 後）|sdk/kapi.json 354〜363 の追加10欄、版98への更新1回、slot 274 (gfx2_submit) の入力の Rust *const 生成と型付き SDK 宣言（詳細7と同段） 約70行、生成した C/Rust/両 target の wrapper・表・定数。新設 sdk/include/os32/os32_gfx2_draw.h 約50行、Rust 対応宣言約55行。sys/kern/exec/shell_service.h/c と userland/gshell/src/ffi.rs は表取得・版・32欄を各約10/30/55行。§2.1 の静的探針を両機種、shlib 探針を PC-98 の試験像に用意する。|
|K0b（K0a）|新設 sys/hal/gfx/v2/session.c 約220行（所有 transaction）、wm_caller.c 約100行（文脈）。色表の全更新は詳細1が K1c-確定で session_palette.c に実装。appslot.c 約45行（譲渡）、exec_entry_commit.inc 約10行（子世代）、exec_finish.inc と exec_schedule.inc（通常終了/park 回収）、lease.c/exec_surface.h（退出取消）、gui.c（シェル登録解除と故障通知）に §2.2 の同じ順序を接続。gfx_core_init/shutdown/api.inc は旧入口から同じ transaction へ各5〜20行。詳細2の backend_reg.c/surface.c/owner_release.c と物理復帰/隔離の境界を同時リンク。|
|L0（K0a 後、結合は1〜3後）|userland/lib/gfx/v2/{context,surface,transfer,affine,raster,canvas200}.c 各新設、約100/80/100/80/90/60行。queue.c 約140行は詳細3が同じ L0 で新設し、詳細8の context と借用 GX はその実体を共有する。color.c は色数付き内部 pack を共用。両 SDK の高位 wrapper、build/libs.mk、programs.mk、ppc-user.mk の機種別（共有は PC-98 のみ） の最終リンク各10〜40行。K0b と独立部分を並行可能。|
|M2a（L0、詳細1〜3の受入後）|os32_gui_shared.h、gui/proto.rs 各約30行。詳細1が K1c で供給する window_copy.c の BIND/参照付き COPY に WM handler を接続。userland/gshell/src/window_bind.rs 約100行新設。wm_caller.c と submit/present は §2.4 の通常 WM 区間と [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-3、input.rs は提案/確定の配送、handler.rs、slot.rs、wm.rs、kbdnav.rs、multiapp.rs、scroll_op.rs と kernel gui.c/exec.c（81の照合）を接続する。|
|M2b（M2a）|同 gshell/src/lease.rs 約90行、fullscreen.rs/lib.rs 各約30行。userland/rust/libos32gui/src/app.rs（確定 Configure の配送）・window.rs/client.rs（C/Rust 共通 POLL の提案処理と自発19の保留） 各約65行、gstate.rs/draw.rs/surface.rs/scroll.rs/shlib.rs と sdk/rust/os32api/src/gui/stub.rs は本人面・同じ表への接続各10〜40行。|
|M2c（利用操作の受入順）|§3の各 C/Rust 呼び手と lib/ui、tilemap、filer、md、gfx text/geom を利用機能単位で移す（各10〜80行）。diag/gfxdiag.c 新設約140行。既存の両機種の通常像組立と SDK 配布に共通 ELF を登録、各リンク map と像内実体を照合。|
|R1（最後、並列不可）|schema の23位置を gfx_reserved_番号 に改称、同型の i32(void) NOSYS target へ。予約口は引数/ポインタを読まず出力不変。旧 void のバイナリは世代検査で入口前に拒否。旧 C/Rust wrappers・旧 archive/ASM・import/export を外し、共用する算術/機種内描画は各持ち主へ残す。|

K0a/M2/6a/R1 の製品表・包装と import の照合は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1〜S-P-2。R1 は全移行後に schema→生成→両 CPU の OS32X 更新、PC-98 の shlib 再包装・loader 同期を行い、機能版も直前+1。移行中の gfx_osri_show と新358は同じ実 target。apps/game は H-7 の再開承認に従う。

## 5　受入項目 → 試験と変異

|受入（新設 fixture は該当段で登録）|合格条件 → 落とす変異|
|---|---|
|順序 + host の fixture の試験（最初の段）|同窓の確定 Configure A、異寸法の提案 B、A の旧 PAINT、別窓の通常イベントを同じ POLL に置く。B の応答19成功時に面・寸法が B に一致し、A の Configure/PAINT の配送数は各0、別窓は1。次に B の確定 Configure→B の全面 PAINT を各1回、新面と B の layout で受ける。短い out で B の直後に取得を区切る走行では、次回取得でも未読の旧 PAINT の配送は0。変異は同窓の旧 Configure または旧 PAINT を配送に残すもの、新 PAINT を新確定通知に先行させるものを個別に落とす。|
|K0a ABI|§2.1 の全境界で実呼出、354〜363の target、363 の有効 out は NOSYS で番兵不変、slot 274 (gfx2_submit) の const 入力を C/Rust で照合、非重複 out、80B Op 不変 → 値渡し欄順交換/戻り符号変更。 PowerMac の map で描画の静的リンクを確認。PC-98 の link map に実 loader が1本。PC-98 の ext2 root で同じ絶対パスを VFS open し、原本ありでは open 成功・GUI 単独依存子の入口/init/探針各1回、原本なしでは open が未検出・依存拒否・入口0回 → WITH_GUI 単独刻印／原本 CPU 不一致／PC-98 の起動時 shlib_init 除去。|
|K0b 譲渡|親 flush/unlock の各失敗で起動0、起動失敗・未取得終了後の次の子は拒否、対象子だけ旧 init/新 enter の一方一回 → exec_gen 照合または arm 消費を除去。取得前 park では予約と描画停止を保ち、再開後の旧 init が取得する → park で予約を取消／描画を再開。|
|K0b 切替|停止・bind・grant・rollback 故障を各 head に注入し §2.2 の grant/sid と実 scan/色を突合 → 物理復元を owner ビット更新だけに置換。 確定画像と異なる親 DRAW の隣接2画素を GET→片側 present、隣の dirty 保持 → DRAW を確定画像に置換／dirty 引継ぎだけ除去。<br>実 provider の 2 画素の照合は K1c と機種 provider の結合後に行う（PM 決定 2026-12-05、段の順と詳細1 §4・詳細2 §4 の割り当てに合わせる）。|
|K0b 終了|明示 leave、正常、STOP、fault、INIT なし、窓のみの各出口で AS の寿命、親復元1回、子資源回収を照合。親再始動不能では gui_display_failed が slot 不要の登録済み内部 WM callback で CUI へ切替え、USER op66 は通常の本人/版検査を通す。fixture は slot なしの故障→CUI と同条件の USER 拒否を別々に検査 → drain 前に AS 解放/WM から再 init。 通常終了と park STOP の停止故障で外部 lease 取消、参照 AS/PFN 保持・再利用0、子 owner 参照終了を同時照合 → lease 取消を飛ばす／旧 scan 復帰または emergency 復帰を残す（物理復元回数が増える）。 通常終了・park STOP とも旧 shutdown 相当の面取消を通し、最後の RW DISPLAY token の成功取消1・旧 hook 0・親復元1。全取消に残した RW token でも同じ回数を照合。停止失敗と安全な scan への交換後の取消で旧 head 転送0・交換先 dirty 増加0 → 面単位だけ通常 release／退出時の旧 bridge_end 残置。[境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2〜S-O-3 に対し、別 AS の PD からの park STOP→master 入口で解除・AS 解放各1回、停止成功後、正しい文脈で初回 staging unmap 失敗→detach が IO、keep_as=true、held の退出記録への移管1回。次の bind と sweep 後も記録・PFN 保持、解放0・再結線0を照合 → 旧 PD で解除／失敗を捨てて再結線。シェルの close→正常終了と未 close→fault/abort は各 CUI 復元1 → 最終 lease の旧 hook 残置／gui_owner_exit の gfx_shutdown 残置。|
|L0 文脈|resident の create/lock/PUT/GET/check_actual/fence が service 表、USER G は本人 AS。mode 切替後の旧 screen は STALE。所有 close 成功で画面ポインタの使用を終了し、生きている借用 GX の操作は STALE、借り手は close できる（PM 決定 2026-12-05）。閉鎖を伴う leave 失敗は初回 close が IO、描画・借用が STALE、再 close が成功し leave は通算1回（PM 決定 2026-12-05）。2枚目の候補の設定後に session_info を IO とし、借用・旧 screen は STALE、close 時に旧・新候補を各1回返す（設計者の判断 2026-12-05）。借用 close 後に所有者が続行 → USER wrapper 混入/借用 close に leave。 通常2 mode の異寸法往復・専有400/200往復、確保失敗/物理 rollback の旧 mode/画素/色と候補参照を照合 → 非零 pool の mode に旧 sid を渡す／候補を切離し前に解放。 of_fb の要求 id=1 を INDEX8 の列挙位置0で解決し、固定 mode を USER/WM から各々設定し、SYSMEM INDEX8 の参照・firmware FB の確定画素・切離し後の返却を照合 → 候補を VRAM 固定／mode_get の第4引数に要求 ID を渡す。 [境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1 は Trident の INDEX8 起動から RGB565 ID を USER/WM ともに現表示 sid で設定し、固定 scan の確保・返却は0回（PM 決定 2026-12-05） → 固定 packed で候補を作る／ shim を現 mode の1 bit に戻す。|
|L0 queue|64/65命令と8192/8193Bの先行 flush、get 同期、部分発行/失敗 fence の再送0 → done を0に戻す/失敗対象を queue に残して次回 flush に再送/fence=0 を失敗扱い/入力のポインタを保存。 等価 SW なし→空 flush→新命令 → 後続を残す。16色表外の番号16に最短 RGB を置く host pack_n → 色数を256固定。|
|M2 wire|INIT 0/2→VERSION、旧 WM に3→VERSION、opごとに owner/版、未知 op、内部80拒否、6/32/33 NOSYS を両 endian で照合 → 割当後に版検査/32再利用。 81 は正 epoch＋別身元/異版を拒否し同 epoch 再試行で一度成功 → callback 照合を省く。|
|M2 BIND|本人 S、両世代、fmt/寸法を各一つ崩す。resize 失敗は旧 issued/面、成功は旧参照を一度解放 → 交換前に旧面を落とす。 最大化/復帰の NOSPC→同じ操作を再試行、期限なし WAIT とリング満杯後に sub=1 一度→19成功後 sub=0 一度 → maximized 先行更新／append 失敗で配送済みにする。 park 中に A をリングへ配送し、同寸法・別外形の B を次案へ置く。A の19は A の3項目だけを確定。別走行で A を未読のまま POLL→保持、消費して19なし→次 POLL で取り下げ→B の19が B を確定。C/Rust とも overflow＋raw＋提案 A の同一バッチで各 callback に同寸法の自発 resize を要求させ、最初の19が A の内部応答であることを照合。別走行で候補 NOSPC 直後（callback 内と POLL 返却後）に同寸法を要求し、BUSY・19発行0・旧外形/maximized/restore 不変、次の本人 POLL で A 取下げ後に自発要求を再試行 → on_raw/on_overflow を先に配送／NOSPC 時の保留を除去。確定 pending が一度も立たない次案も満杯解除後一度届く → 配送済み案を上書き／POLL の候補を確定 pending だけに戻す。 直接取得も共通 POLL を通し、片窓 NOSPC の負 rc と ID、別窓の通常イベントを C/Rust とも各1件、失敗窓の自発19は0件 → 単一の負 rc で POLL を終了／手動 head 更新に戻す。|
|M2 復帰|同世代では同じ S に全面 PAINT、失効では無入力・期限なしの park から27→26へ → derived_ready と WAIT 即時の各条件を個別除去。 別 AS の2窓で片方だけ面世代失効、別 fixture で保存 ag のみ不一致→27 の bound=0 → 保存 ag の比較を外す。 窓だけの子の内部80で他窓の bound/issued 不変、欄35呼出0 → 戻り0にも実復元 bit を立てる。|
|M2 COMMIT/SCROLL|重なる2窓、native COPY と rows、2番目 present 失敗で front・backing・issued を別々に照合、SCROLL は露出分 PAINT → 遮蔽除外を削る/issued 全消去/別人を通常 submit で許す。 4面転送の最終行に16で書込み0 → 最終行の事前検査を省く。失敗交差に重なる WM MONO の透明穴を §2.4 の画素/dirty と照合 → present_wm_writes を全面確定にする。82 の dispatch 前に版拒否→版回復→5/PAINT/4 で移動域を復元 → client の再描画待ちを除く。 通常 WM present を窓移動先と重なる区間で失敗させ、82の窓コピー0→WM 再確定の画素は WM 色→5/PAINT/4 を照合 → 82で先行失敗を無視。版拒否時に他窓の未読 PAINT を置き、版回復後は INIT 0回、通常 POLL より先に5、PAINT は元の順に1回。窓破棄後は旧 ID の待ち終了・82再送0、owner 回収では窓破棄が slot 返却に先行し待ちも owner とともに終了 → 存続 slot で INIT を再発行／消滅 ID の5を反復。|
|M2 色|重複/離れた lease、末尾1色/越境/周回、head 更新失敗、of_fb の OSRI 解除後の保存画素 → A復元前に B 元色を採取/失敗前に通知。|
|M2 SDK 固有操作|§3 の回転/affine/論理200行/ラスタを共通入力で確定画素と照合 → LUT の符号反転/最終行除外/開始行の反映を一行遅らせる。|
|両像 GUI|通常像で窓作成→PAINT→部分 COMMIT→resize→STOP と単独全画面→CUI。PC-9821/PPC で同じ操作・通知・終了結果 → 一方の包装から GFX 宣言を除去。|
|両像 gfxdiag owner|親 enter→中央2×2 R と周囲を物理色 A で確定→R と隣接1画素に異色 B を描き flush のみ→exec_run（sdk/kapi.json（exec_run））で別 ID の owner-child に a/head/R を数値で渡す。子は enter せず raw present と present_draw に同じ R を渡し両方 BUSY。親は exec_last_result（sdk/kapi.json（exec_last_result）、既存の子検査 userland/diag/gfx2_i1.c（child））の正常/0 と実 scan R=A を照合→同 R を親 present_draw→fence 完了→R=B/周囲=A→leave/CUI。host は plane/VRAM/firmware FB、guest は検査用 kdebug または二時点の外部画面採取。→ 子の owner 検査除去、親の転送除去、部分を全面にする変異を別々に実行。|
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
- S-O-3 の detach の戻り値・移管回数は §2.2 と §5 K0b 終了に反映済み。
- P2・§2.4「GUI protocol 3 と窓」／§5・fixture の行の追加。短い out で窓1の交換後、未読の旧 PAINT の直後に窓2の配送済み提案が残るケースを置き、次の POLL で窓2の提案が取り下げられず応答19が一度通ることを照合する → 旧 PAINT の削除でリングを詰め、窓2の記録位置を更新しない変異を落とす。

**ユーザーの選択の反映 (2026-12-05)**　PowerMac は静的リンクで値渡しを確かめる。PowerMac の shlib 立ち上げは arch 拡張として HAL 中心期の後に送る。
