# 描画ライブラリ詳細設計の境目の表 — v4 (確定)、2026-12-05、書き手 astra

> 出所: gfx-lib2 の SHARED.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-05)** — fable reviewer 全体承認版。段の状態は TASK_GFX_LIB2 に記録する。

段0は [公開 ABI・内部の表・不変条件](GFX_LIB2_DESIGN.md)。D1〜D8 の確定版は段0冒頭の対応表を参照。R は原稿のレビューを表す。D2 は r4（レビューは r3）、他は設計・レビューとも r5。参照先は確定版の節と境目の行 ID。方向は DIRECTION.d1478.md。実コードは main 3e9748338。V は sys/hal/gfx/v2、G は sys/dev/video/geforce、E は sys/kern/exec、MM は sys/kern/mm、SDK は sdk/include/os32/os32_gfx2.h。新設口に添えた実コードは接続先を示す。
「持主採用」は、段0だけでは二つの版を選べず、実体を持つ詳細の版で決めた行。方向で指定された訂正と一致する版がある場合も、二つの詳細の選択にこの基準を使った行は数える。各行の利用欄は持ち主以外を示す。

## v2→v3 の変更

- P1　S-I-1 で snapshot の読取りが終わった時点で本人の書込みを許し、元面の free 排他と LOST 通知を保持する。
- P2-1　S-I-6 で DIRECT の op の共用型、束ごとの台帳の予約者、D2/3 への渡し方を定めた。
- P2-2　S-F-4・S-Q-2 で発行済み f の STALE 条件と、GX が元登録を wait・query の前後で照合する手順を定めた。
- P2-3　S-R-5 で D2 の kernel 所有の packed_set に動画表・ID・ctx・layers を保持し、D4/5/6 の参照元を揃えた。
- P2-4　S-C-2 で書込み範囲不明の COPY IO 後は同じ DRAW を隔離し、WM の再要求を復旧後の新 DRAW に限った。

## v1→v2 の変更

- P1-1　S-C-2 で欄29の同期 COPY と slot 362 の確定・issued 消費を順序づけた。
- P1-2　S-C-2 で op 4 と82に同じ USER frame と BIND の本人照合を適用した。
- P1-3　S-C-1 で別 owner の生存 G の照会・実行をともに BUSY とした。
- P1-4　S-R-1 で世代一致・非 ACTIVE の戻り値を入口別に定めた。
- P1-5　S-F-3・S-Q-2 で単発 SW/T 再送の前にも未回収の保存 fence を待つ。
- P1-6　S-R-5 に packed_candidate の版、末尾欄の offset、loader の必要長をまとめた。
- P2-1　S-I-1 で同一 backing の R/R 共存と W の排他を定めた。
- P2-2　S-I-6・S-I-7 に発行台帳と動画 consumer の共用宣言を示した。
- P2-3　S-O-3 に本人 unlock と退出後の再解除・最終回収の条件を加えた。
- P2-4　S-F-4・S-Q-2 で記録済み失敗と登録失効による wait の STALE を区別した。
- P2-5　S-F-5 で fence 印までの kick と対象開始前の故障時の返却 f を定めた。
- P2-6　S-R-2〜4 に slot 360 の細分番号と各段の有効組を記した。
- P2-7　S-P-3 に WM 表の欄32〜36の提供段、署名、版、offset、必要長を記した。

## 内部の共有署名

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-I-1|6（4b の V/video.h）|4・5|W は ILP32。共通先頭引数 P は `W a,W ag,const struct caller_access *caller,const Frame *frame`。署名は `int video_resolve_ref(P,W plane,const Ref *ref,W access,const struct video_own_holds *own,struct video_view *out)`、`int video_resolve_frame(P,const W access[3],const struct video_own_holds *own,struct video_view out[3])`、`int video_hold_frame(P,const W access[3],const struct video_own_holds *own,struct video_hold *out)`。4b の最初の fixture で V/video.h の内部型を固定する。video_hold は caller の owner・AS と世代、a/ag、取得数 n、最大3 plane の元 Ref・保持 backing・実 access（R/W、寿命保持だけなら0）を持つ。video_own_holds は取得済み hold を借りる const struct video_hold * の配列 items と有効件数 n を持つ。全 plane の形・世代・本人を検査し、使用 plane に UPLOAD=W、BLIT 入力・layer=R、MPEG は実方向（共有は R と W の和）を指定。0 は形・生存・本人のみ。自身の取得済み hold だけを caller/AS 世代・a/ag・元 Ref・backing 一致で除外。本人の同一 backing の R hold は新旧組・別 head でも各組が独立に取得・返却する。除外後に残る同一 backing の hold と今回の access のどちらかが W を含み、双方に実アクセスがあれば BUSY。VIDEO_LAYER は writer 待ちから snapshot の最後の行を取り終えるまで元 plane に R を持つ。取得成功時、候補の hold は元 Ref・backing・AS の寿命だけを保持し、元 plane の実アクセスを終える。以後は本人の UPLOAD(W) を許し、現表示は取得済み画素、同じ sid の再 SET は新たに取得した画素を使う。寿命保持中の free は BUSY。S-I-3・S-O-1 の LOST 照合には元 a/ag・backing を残し、部分 UPLOAD の IO でも該当表示を停止する。scan・lock の排他は従来どおり。途中失敗は逆順返却。|持主採用。[詳細6](GFX_LIB2_D6_DESIGN.md) §4。[詳細4](GFX_LIB2_D4_DESIGN.md) §2 の単一 access・own なし・読取り専用取得を退ける。sys/hal/gfx/v2/lock.c（gfx2_cpu_visible）、sys/hal/gfx/v2/surface.c（gfx2_scan_ref_get・gfx2_scan_ref_swap）。|
|S-I-2|6（4b）|3・4・5|callback は `int (*video_resolve_fn)(void *fixed,Ref ref,struct video_view *fresh)`。共通引数 Q は `void *fixed,video_resolve_fn resolve,Ref ref,W access,W dl_us`。`int video_wait_ref(Q)` は待ち専用、`int video_cpu_begin_ref(Q,struct video_view *out)` は CPU access 開始。writer 待ち→停止理由・元 Ref の再照合→必要なら reader 待ち→再照合。待ち専用は面の fence 欄を整理しない。`enum gfx2_fence_record gfx2_fence_record(const struct gfx2_adapter *a,W f)` は記録のみで 0/確認済み完了=READY、F4 の区間=FAILED、他=PENDING。|持主採用。[詳細6](GFX_LIB2_D6_DESIGN.md) §4、[詳細4](GFX_LIB2_D4_DESIGN.md) §2 には待ち専用口がない。sys/hal/gfx/v2/fence.c（gfx2_fence_done・gfx2_cpu_begin）。|
|S-I-3|6（待ちと消費側停止）|3・4・5|writer の実 wait が故障したら、HAL の LOST 処理で元の a/ag と失敗 backing が一致する取得組に stop_lost を届ける。新世代で検索し直さない。待ちから戻った本体は reader fence を読む前に停止理由を返す。VIDEO_MPEG は取得 hold を逆順に一度解除し、標本化・格納0。部分書込みの video_frame_lost も同じ停止口を使う。|方向の決定（S-I-3）、[詳細6](GFX_LIB2_D6_DESIGN.md) §4・§5、[詳細4](GFX_LIB2_D4_DESIGN.md) §2。D4 の部分 IO だけを通知源とする読み方を退ける。sys/hal/gfx/v2/fence.c（gfx2_adapter_lost・gfx2_fence_wait_k）。|
|S-I-4|4（4b 動画 snapshot の実体）|5・6|V/video.h の `int video_snapshot(const struct video_hold *h,W layer_owner,struct video_read_view *out)` と `int video_drop_snapshot(struct video_read_view *v)`。表示側の割当 owner で pin し、全行取得後だけ公開。停止・drain 後の drop 失敗は IO、pin 付き記録を割当 owner の返却待ちへ移し view を切る。SET/OFF 確定後なら新状態を保ち旧 hold を解除。|持主採用。[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細5](GFX_LIB2_D5_DESIGN.md) §2.1・§2.2 の旧2引数・void drop を退ける。sys/kern/mm/pgalloc_owner.inc（pgalloc_pin・pgalloc_unpin・pgalloc_free_n_owner）。6 は同ヘッダの hold と停止契約を使用。|
|S-I-5|7（K0 dispatcher、8 が thunk を結線）|3・4・5・6・8|359 の担当型は int (const struct gfx2_ext_caller *,struct gfx2_adapter *,const GFX2_ExtHeader *snapshot,const void *original)。入口が header 8B を一度取得。担当は code・正長を照合し local.h = *snapshot、残部 [8,sizeof(local)) だけを gfx2_ext_copy で一度取得。以後 local を使う。誤長なら残部取得0、コピー失敗は INVAL、待ち・発行0。360 の担当型は int (const struct gfx2_ext_caller *,struct gfx2_adapter *,W code,GFX2_ExtCaps *tmp)、成功時だけ16Bを out へ。担当 fixture は USER/WM の両方で先頭再読0・末尾不足なら発行0を照合する。|持主採用。[詳細7](GFX_LIB2_D7_DESIGN.md) §4、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。[詳細4](GFX_LIB2_D4_DESIGN.md) §2・[詳細5](GFX_LIB2_D5_DESIGN.md) §2・[詳細6](GFX_LIB2_D6_DESIGN.md) §2 の全長再読を退ける。sys/kern/exec/redir_access.c（caller_range）、sdk/include/os32/os32_gfx2.h（GFX2_AdapterInfo・gfx2_vblank_wait）。|
|S-I-6|5（DIRECT 発行台帳）|2・3|5b の V/layer_private.h に D2/3/5 共用の完全型 `struct layer_issue_op { struct gfx2_surf *src,*dst; struct addrspace *src_as,*dst_as; struct gfx2_rect src_range,dst_range; const struct layer_direct_head *const *heads; W nheads; };` と不透明な `struct layer_issue_log;` を置く。D3 は保持済みの src/dst（backing を固定）、割当 AS、面座標の推定域、不明なら全面、交差する全 head を渡す。未使用面は NULL。slot と予約 f は start の別引数。D5 の layer_direct_begin が最初の発行前に束の log と全 op の slot を予約し、adapter の故障経路に接続する。D2/3 は同じ layer_direct.log を借りる。start は slot に op の内容を保存し、参照先の保持は D5 の finish が最後の待ち・回収を終えるまで、隔離分は close で移管する。予約失敗は発行0。予約→S-F-5 の開始点で発行済み→同期成功または fence 完了で実矩形を一度採用。故障時は S-F-4 の順で未完宛先を閉鎖し pin を一度移管。layer_issue_start/complete/close は台帳更新で、装置開始の判定元は S-F-5 に一元化。[詳細5](GFX_LIB2_D5_DESIGN.md) §2.1 の宣言を D2/3/5 が共用する。`void layer_issue_start(struct layer_issue_log *log,W slot,const struct layer_issue_op *op,W f)` `void layer_issue_complete(struct layer_issue_log *log,W slot,const struct gfx2_rect *actual,W count)` `void layer_issue_close(struct layer_issue_log *log)` `int layer_direct_begin(struct layer_direct *,const struct layer_limits *)` `int layer_direct_finish(struct layer_direct *,int rc,const struct layer_limits *)`。|[詳細5](GFX_LIB2_D5_DESIGN.md) §2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3、段0 B 節。sys/hal/gfx/v2/fence.c（gfx2_adapter_lost・gfx2_fence_commit_fail・gfx2_fence_commit）、sys/dev/video/geforce/gf_v2_ops.c（emit）。|
|S-I-7|4（4b の V/video.h）|5・6|固定の enum video_consumer は VIDEO_LAYER, VIDEO_MPEG の順。struct video_consumer_ops の欄は順に `int (*stop_lost)(const struct video_hold *lost)`、`int (*stop_owner)(W owner)`、`int (*has_holds)(void)`。has_holds は隔離組を含む残組ありで1。登録と解除の宣言は `int video_consumer_register(enum video_consumer which,const struct video_consumer_ops *ops)` と同引数の `int video_consumer_unregister`。owner 終了は `int video_release_owner(W owner)`。S-I-3・S-O-1 の停止と S-R-3〜4 の解除判定はいずれも登録した ops を使う。|[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細5](GFX_LIB2_D5_DESIGN.md) §2.2、[詳細6](GFX_LIB2_D6_DESIGN.md) §4。|

## 拡張番号と slot 359 の長さ

|行|持ち主|使う詳細|中身（header 込み、現役・有効世代）|根拠・採らなかった記述|
|---|---|---|---|---|
|S-L-0|7（K0）|3・4・5・6・8|1〜7 の payload が未定の段だけ8B→NOSYS。他の長さは INVAL。型を公開した段から各行の正長だけを受ける。実行未登録なら正長→NOSYS、誤長（8B を含む）→INVAL。359 の未知番号・360 専用細分は INVAL。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §2.1・§4。[詳細7](GFX_LIB2_D7_DESIGN.md) §4 の「K0 の仮枝」は未実行の意味に限る。sdk/include/os32/os32_gfx2.h（GFX2_SurfaceDesc・gfx2_fence_query）。|
|S-L-1|3|7・8|1 MASKED_ROP、92B。詳細3 C で同期実行。|[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。sdk/include/os32/os32_gfx2.h（GFX2_Op）。|
|S-L-2|3|7・8|2 COMPOSITE、68B。詳細3 C で同期実行。|[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。sdk/include/os32/os32_gfx2.h（GFX2_Op）。|
|S-L-3|4|6・7・8|3 VIDEO_UPLOAD、4a の Upload=96B、4c で実行。残部88B。|[詳細4](GFX_LIB2_D4_DESIGN.md) §2・§4、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。sdk/include/os32/os32_gfx2.h（gfx2_check_op・gfx2_submit）。|
|S-L-4|5|4・7・8|4 OVERLAY_SET、5a の SET=88B、残部80B。5a の実359は正長で check=0/1 とも NOSYS。5c で実行・実面 how。|段0 A 節、[詳細5](GFX_LIB2_D5_DESIGN.md) §4、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。[詳細5](GFX_LIB2_D5_DESIGN.md) §5 の8B→NOSYS・88B→INVAL を退ける。sdk/include/os32/os32_gfx2.h（gfx2_check_op・gfx2_submit）。|
|S-L-5|5|4・7・8|5 OVERLAY_OFF、5a の OFF=16B、残部8B。5a は正長で check=0/1 とも NOSYS。5c で実行・実面 how。|段0 A 節、[詳細5](GFX_LIB2_D5_DESIGN.md) §4、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。[詳細5](GFX_LIB2_D5_DESIGN.md) §5 の8B→NOSYS・16B→INVAL を退ける。sdk/include/os32/os32_gfx2.h（gfx2_check_op・gfx2_submit）。|
|S-L-6|6|4・7・8|6 MPEG_BLOCK、6a の Block=412B、残部404B。6a〜6d は予約実行、後段6eで SDK が同期復元。raw 口はソフト復元を実行しない。|[詳細6](GFX_LIB2_D6_DESIGN.md) §2・§4、[詳細7](GFX_LIB2_D7_DESIGN.md) §4、段0 A 節。sdk/include/os32/os32_gfx2.h（gfx2_check_op・gfx2_submit）。|
|S-L-7|4|5・6・7・8|7 VIDEO_BLIT、4a の Blit=148B、残部140B。4d で CONVERT/BLIT の実行。|[詳細4](GFX_LIB2_D4_DESIGN.md) §2・§4、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。sdk/include/os32/os32_gfx2.h（gfx2_check_op・gfx2_submit）。|
|S-L-8|7|3・8|8 TILED_SURFACE は照会専用。359 は長さによらず INVAL。360 は実行時の texture 能力（35）と独立。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.2・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-32|7|3・8|32 3D_DRAW。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-33|7|3・8|33 3D_RASTER。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-34|7|3・8|34 3D_VERTEX。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-35|7|3・8|35 3D_TEXTURE。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-36|7|3・8|36 3D_PROGRAM。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-37|7|3・8|37 3D_CONSTANT。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-38|7|3・8|38 3D_TARGET。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-39|7|3・8|39 3D_CLEAR。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-40|7|3・8|40 3D_DEPTH_STENCIL。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-41|7|3・8|41 3D_BLEND。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|
|S-L-42|7|3・8|42 3D_QUERY。K0 の予約実行は8Bだけ NOSYS、誤長 INVAL。実行枝の追加なし。|段0 A 節、[詳細7](GFX_LIB2_D7_DESIGN.md) §1.1・§2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.2。sys/platform/pc98/gfx_selector.c（g_backend_list・display_provider_for）。|

## 所有の組の走査と終了

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-O-1|5|4・6・8|VIDEO_LAYER は head ごとの現行、新 SET の候補、親 session の休止組、隔離済み組を列挙。owner 終了は面 owner または snapshot の alloc_owner、LOST は元 a/ag と backing の重なりで選ぶ。休止組は該当時に復帰対象から外す。組ごとに受付閉鎖→停止・drain→drop→hold 解除。停止不能なら当該組を隔離し、他組を続行。隔離済みは所有照合に残し再利用せず IO。VIDEO_MPEG は自身の実行組だけを同じ通知基準で走査する。|持主採用。[詳細5](GFX_LIB2_D5_DESIGN.md) §2・§2.2 の親保管組を含める。[詳細4](GFX_LIB2_D4_DESIGN.md) §2 の head 中心の列挙では休止組を落とす。[詳細6](GFX_LIB2_D6_DESIGN.md) §4、sys/hal/gfx/v2/owner_release.c（gfx2_owner_release）。|
|S-O-2|8|1・2・4・5・6|全出口で新受付を閉じ、発行済み・表示組を drain、scan/DMA を停止してから map・staging・AS を回収。park STOP が他 AS の PD 上なら退出記録に held を一度移し、保留 drain と最終 AS 解放は非 IRQ・非例外の既存 master PD 入口（通常 finish の master 切替後、CPL0 親への exec_restore_context の master 選択後）で行う。現 PD を検査してから解除し、最後の依存消滅後に AS 解放各1回。|方向の決定（S-O-2）、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.2、[詳細5](GFX_LIB2_D5_DESIGN.md) §2.1。[詳細8](GFX_LIB2_D8_DESIGN.md) §2.2 の park の現 PD 上での即時解除を退ける。sys/kern/exec/exec_finish.inc（exec_restore_context・exec_finish）、sys/kern/exec/exec_schedule.inc（exec_kill_one）、sys/kern/mm/paging_lease.inc（paging_lease_root_context・lease_context・paging_lease_unmap）。|
|S-O-3|8|1・2・4・5|正しい文脈でも unmap が失敗した面は旧 sid の役割を非公開にし、残存 map/PTE・staging PFN・backing・依存 AS を保持。alias の再結線・公開0、sweep 後も解放・再利用0。kdebug で数える。停止・drain が確認できない DMA は公開 f=0 でも同じ保護を受ける（同期 READBACK 内部待ち故障は失敗帯 copyout 0）。通常 lookup より先に unlock(旧 sid) は隔離記録の owner・AS 世代・旧 sid を本人と照合し、残ページだけ再解除する。内部 revoke/drain も同じ記録を使う。退出後は S-O-2 の master PD 入口で旧 owner/世代と移管済み held AS を照合する。再失敗は IO・保持継続。全 unmap 成功後、成立済み RW の本人 unlock だけが同じ grant/gen/scan を確認して一度転送できる。未成立・読取り・失効 RW・revoke/drain の転送は0。最後の PTE と scan/DMA/fence 参照の退役後に VA・stage・backing・排他・held AS を各一度回収。|段0 C 節、方向の決定（S-O-3）、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.2、[詳細5](GFX_LIB2_D5_DESIGN.md) §2.1、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3。失敗後の再 bind や staging_drop を退ける。sys/hal/gfx/v2/owner_release.c（gfx2_owner_release）、sys/hal/gfx/v2/lock.c（gfx2_unmap・gfx2_lock_revoke）、sys/hal/gfx/v2/v1_bridge.c（v1_bridge_rebind）、sys/dev/video/geforce/gf_v2_ops.c（readback）。 PM 決定 2026-12-05。全画面の子は既存の stop を使う。窓だけの子は当人の面の last_read/last_write を待ち、完了すれば親の scan/grant を保ったまま回収する。待ちの失敗では既存の stop の結果を使う。公開 fence が 0 または古くても、当人の GART 面に未完の内部予約番号・失敗区間の参照があり stop が IO なら、参照 PFN と依存する AS を保持する。|
|S-O-4|8（session）、1・2（提供者の予約）|5|旧役割の revoke 前に、新候補と旧表示・親退避の予約を済ませる。物理変更前の安全な失敗は旧 ready・旧 alias を再 bind せず戻す。専有親の ctx、独立 DRAW と dirty、確定画素・色・mode・DP/WP の退避は親 session に所有移管し、子の mode_set と一時 tx 解放を越えて leave の復元まで保持する。物理変更後は kernel が一度復元し新 sid/grant を公開。|方向の決定（S-O-4）、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.2、[詳細2](GFX_LIB2_D2_DESIGN.md) §2.5、[詳細1](GFX_LIB2_D1_DESIGN.md) §2.1・§2.4・§5。D1 の予約前 revoke・専有親の一時 tx のみの保持を退ける。sys/kern/mm/pgalloc_surface.inc（ledger_surface_regen）、sys/hal/gfx/v2/v1_bridge.c（v1_bridge_rebind）、sys/hal/gfx/v2/surface.c（gfx2_surf_alias_update）。|

## 段ごとの登録

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-R-1|7|3・4・5・6・8|K0 の359/360 は未登録 INVAL→gen 不一致 STALE→LOST/LOST_HELD IO→非 ACTIVE NOSYS の順。基本1〜7 の360は仮の全欄0、細分未登録は INVAL。8 と32〜42 は K0 仮照会から D7a で provider の物理根拠へ接続。確認済み GF は各 (1,0,0,0)、他は全0。D7b で359/360 の実 dispatcher を検査。予約実行は資源・queue・fence を変えない。361/check_actual と submit は同じ実面 planner を呼ぶ。登録解決→gen 不一致 STALE→同世代の既知故障 IO→非 ACTIVE STALE→S-C-1 の本人/AS 検査→適合判定の順。正当な不適合は361で成功/how=NOSUPPORT、submit で副作用前 NOSYS。|[詳細7](GFX_LIB2_D7_DESIGN.md) §1.2・§2.1・§4、段0 A 節。sys/hal/gfx/v2/backend_reg.c（gfx2_adapter_activate）、sys/hal/gfx/v2/submit.c（gfx2_submit）。|
|S-R-2|4|5・6・7・8|4b で360 の基本3/7 と op=1〜3 の有効細分（補正付き BLIT 込み）を公開し物理 hw を返す。未実装組は now_hw/now_sw/exact=0。4c は359 UPLOAD とその組の now/exact、4d は359 CONVERT/BLIT とその組の now/exact を各々一緒に結ぶ。基本値は段ごとの登録組から集計。D7 dispatcher の360専用基式は B(op,F,k)=0x10000+(op<<8)+(F<<4)+k。F=1..5 それぞれ (op,k)=(1,0),(2,0),(3,1),(3,2),(3,3)。補正ありは op=2,3 の有効組だけ B+0x1000。S-R-3〜4 と合わせ登録段の有効値に完全一致しない細分は INVAL。|方向の決定（S-R-2）、[詳細7](GFX_LIB2_D7_DESIGN.md) §4、[詳細4](GFX_LIB2_D4_DESIGN.md) §2・§4 の4c/d まで照会を待つ記述を退ける。sys/hal/gfx/v2/backend_reg.c（gfx2_adapter_register）。|
|S-R-3|5|4・7・8|5a は正長の予約実行と基本360全0、op=4 細分は INVAL・out 不変。5c で実 SET/OFF と基本・op=4 の15組を同時登録。最初の組を持つ前に VIDEO_LAYER を登録し、解除は全組停止・has_holds=0 後。5e の装置適合は実装・停止確認の揃った組だけに反映。番号は S-R-2 の B(4,F,k)、F=1..5、k=1..3 の15値だけ。補正加算なし。基本4は各欄の OR、5は停止の存在照会。停止・残組判定は S-I-7。|[詳細5](GFX_LIB2_D5_DESIGN.md) §4・§5、[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。sys/hal/gfx/v2/backend_reg.c（be_check・CHECK_HOOK）。|
|S-R-4|6|4・7・8|6a で宣言と SDK を公開、6e のソフト復元は SDK 内で実行する。以下の raw 登録条件は装置経路を提供する後段に限る。最初の hold 前に VIDEO_MPEG を登録、復帰済み・残組0で解除。4b は未登録 consumer を飛ばし、同一 ops の再登録成功、別 ops は BUSY。番号は B(5,F,0)、F=1..5 の5値と、各値に ((stage+1)<<16) を加える stage=0..2 の15値だけ。通常値は当該 F の全 stage の各欄の OR、基本6は全 F の各欄の OR。停止・残組判定は S-I-7。|[詳細6](GFX_LIB2_D6_DESIGN.md) §4、[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細7](GFX_LIB2_D7_DESIGN.md) §4。sys/hal/gfx/v2/owner_release.c（gfx2_owner_release）。|
|S-R-5|2（HAL/draw_bind.h の packed_candidate）|4・5・6|ILP32、候補 version=1。version@0、size@4、値埋込み GfxBackend v1@8（156B）、ops@164、provider@168、display@172。D2 の必要長176B。4b の末尾は const struct gfx2_video_hw_ops *video_hw@176、W video_pci_id@180、必要長184B。5b の末尾は const struct layer_io *layers@184、必要長188B。5b が先なら動画欄を NULL/0 で確保する。部品は自身の size を記入。各段で kernel と3部品が同じ宣言から module ABI を再生成する。loader は header の所在・版・必要長・候補全域を確かめてから欄を読み、非 NULL 表の版・size・全域と callback の text を検証する。動画表は v1/12B、PCI ID は kernel の同定値、ctx は検証済み v2 のもの。layers のない部品は NULL。D2 の kernel 所有 struct packed_set に video_hw（検証済み表の kernel コピーへの const ポインタ）、video_pci_id、video_ctx（検証済み v2->ctx）、layers（検証済み layer_io への const ポインタ）を保持する。gfx2_adapter_register_packed は device->packed と対象 adapter を同じ組に結び、activate 成功時だけ一括公開する。D4/6 の能力照会は解決した adapter の packed_set から video_hw->query(video_ctx,video_pci_id,code) を呼ぶ（表なしは hw=0）。D5 は同じ組の layers を bind 成功時に layer_head.io に渡し、callback にその head の bind_ctx を使う。解除時は動画照会を閉じ、layers は全 head の停止・drain・unbind まで module pin とともに保持する。|[詳細2](GFX_LIB2_D2_DESIGN.md) §2.1、[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細5](GFX_LIB2_D5_DESIGN.md) §2.1、[詳細6](GFX_LIB2_D6_DESIGN.md) §2。動画欄を候補末尾に置き、埋込み v1 と後続3欄の配置を保つ。|

## Fence の公開戻りと発行

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-F-1|3|1・2・4・5・6・8|F1。公開 wait(0) は成功。wait(f) の入口で既に F4 の失敗区間に入る f は refresh 前に STALE。回復後に別の故障が起き得る場合も同順。|段0 A 節、方向の決定（S-F-1）、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3、[詳細4](GFX_LIB2_D4_DESIGN.md) §2・§5。sys/hal/gfx/v2/fence.c（failed_fence・gfx2_fence_wait_k） の refresh 優先を退ける。|
|S-F-2|3|1・2・4・5・6・8|F2。有効世代の呼出しが新たな装置故障を検出した回は IO。fence_state の rc≠0 と rc=0＋新 failed_upto の双方を含む。以後の公開 wait は保持した区間内なら STALE、後日の query は completed と保持した failed_upto を返す。|段0 A 節、方向の決定（S-F-2）、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3、[詳細4](GFX_LIB2_D4_DESIGN.md) §2。sys/hal/gfx/v2/fence.c（refresh・gfx2_fence_query） の新 failed 通知→成功を退ける。|
|S-F-3|3|1・2・4・5・6・8|F3。公開 query は completed/failed_upto の2出力。GX は同世代・副作用前 NOSYS の未受理命令だけを SW 再送する。submit の kernel 側が読む面の last_write、書く面の last_write/last_read を待つ。T（GET→整数演算→PUT）の native rows 等で cpu_begin を通らない入口は、触る面を gfx2_surf_quiesce してから転送。失敗時は再送書込み0、全束事前拒否は done/fence=0/0。単発 SW/T の前にも S-Q-2 で同登録の保存 f を回収する。対象面 quiesce だけでは別 backing の先行束の完了を証明できない。|段0 A 節／C 節、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3、[詳細1](GFX_LIB2_D1_DESIGN.md) §2.2・§5 の公開 issued 読出しを退ける。sdk/include/os32/os32_gfx2.h（gfx2_fence_wait・gfx2_fence_query）、sys/hal/gfx/v2/submit.c（run_one）、sys/hal/gfx/v2/fence.c（gfx2_cpu_begin・gfx2_surf_quiesce）。|
|S-F-4|3|1・2・4・5・6・8|F4。HAL が故障時に確認済みの完了位置を下限として保存。失敗区間は (確認済み完了, failed_upto]。回復後も当時の下限で判定し、先に完了確認済みの f1 は成功。装置は既存 fence_state 署名のまま故障応答にも確認済み完了を出す。同じ refresh の f1 完了/f2 故障は f1 の実区間を通知→未完宛先の確定・再送を閉鎖→f2 を記録→LOST。公開 query の出力は F2。有効な元登録が発行した非零 f の公開 wait は、その登録の F4 区間内にある場合だけ STALE。確認済み完了は成功、新たな装置故障は F2 の IO。登録失効の STALE は S-Q-2 の登録照合で区別する。GX は回復後の query の2値から過去の下限を逆算しない（S-Q-2）。|方向の決定（S-F-4）、段0 B 節／C 節、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3、[詳細5](GFX_LIB2_D5_DESIGN.md) §2.1。上限だけの判定・故障時の完了出力省略を退ける。sys/hal/gfx/v2/fence.c（failed_fence・gfx2_fence_wait_k）、sys/hal/gfx/gfx_hal2.h（GfxBackendV2）、sys/dev/video/geforce/gf_v2_fence.c（gf_v2_fence_emit・gf_v2_fence_wait）。|
|S-F-5|3|2・5|F5。2D と表示の emit は同じ開始出力 `bool *started` を HAL から低層まで渡す。対象ごとに false、最初の対象 FIFO packet の先頭 word または設定書込み（CPU なら最初の store）と同じ発行点で true。先行 kick・GET 待ち・時計読出しは対象未発行。予約だけなら abandon。対象開始後の emit/commit 故障は IO、失敗命令を done に加えずその f を返す。先頭なら開始前 (0,0)、開始後 (0,失敗 f)。D2/3/5 の fence_emit(ctx,f,dl,bool *kicked) は成功時に f の印までの全 word を kick 済みなら true、印が未 kick なら false を commit 経由で返す。途中の ring 空けだけでは false。対象未開始で先行 kick/GET 待ちが故障したら予約を abandon、対象の done 加算・面への f 登録は0。IO と今回束の既受理件数・既発行 prefix の最後の f（なければ0）を返す。|段0 A 節、方向の決定（S-F-5）、[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3・§4、[詳細5](GFX_LIB2_D5_DESIGN.md) §2.1。emit の呼出時・復帰時や予約時だけで開始を記録する案を退ける。sys/dev/video/geforce/push.c（push_reserve・push_packet）、sys/dev/video/geforce/accel_ifc.c（gf3_ifc）、sys/dev/video/geforce/gf_v2_ops.c（emit）、sys/hal/gfx/v2/fence.c（gfx2_fence_commit_fail・gfx2_fence_commit）。|

## GX の queue

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-Q-1|3（L0）|4・5・6・8|userland/lib/gfx/v2/gx_internal.h に `I gx_flush_prior(GX *owner,W a,W ag,W *unreaped)` と `I gx_wait_prior(GX *owner,W a,W ag,W f)`、詳細3が L0 で queue.c を新設して実体を置き、F で拡張する。所有 GX が登録 a/ag と未回収 f（初期0）を持ち、借用 GX は同じ queue を引く。満杯・明示 flush 後も同登録の最新非零 f を保存、返却0と空 queue では消さない。同期は flush→残 f を一度 wait/消費→extended。check=1 は flush/wait 0。4e・6a の実リンクとも満杯→空→借用で検査。|方向の決定（S-Q-1）。[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3・§4、[詳細6](GFX_LIB2_D6_DESIGN.md) §2・§5、[詳細4](GFX_LIB2_D4_DESIGN.md) §2、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.3。[詳細6](GFX_LIB2_D6_DESIGN.md) §2 の詳細8単独担当を退ける。段0 C 節、sdk/include/os32/os32_gfx2.h（gfx2_submit・gfx2_fence_query）。|
|S-Q-2|3|1・4・5・6・8|HW prefix 後の副作用前 INVAL は prefix を kick し、当回 INVAL・再送/extended 0。prefix f は同じ登録に保存し次の同期で待つ。途中 NOSYS では HAL が prefix f の完了を確認済みならその値に含まれる保存 f を消費、完了証拠（同世代、0<done<n、f≠0）に含まれない同登録の保存 f は単発 SW/T 再送または次の同期拡張の直前に一度 wait し、正常完了だけ消費して進む。f=0 の prefix・done=0・別 backing でも同じ。IO は元登録で query し当回 IO、未送信破棄・再送0。D3/6/8 は同じ gx_wait_prior を使う。所有 GX の ops・a・ag とその登録の submit が返した保存 f を固定し、所属と元 ops->adapter_gen(a,&gen) の成功・gen==ag を待ちの前に照合する。開始時失効は STALE。元 ops->fence_wait(a,f,…) が新故障を検出した回は IO。STALE なら再 bind せず同じ ops/a で所属と世代を再照合し、一致した時だけ元 ops->fence_query を一度呼ぶ。query 成功後も同じ所属・ops・a/ag を照合する。いずれかで元登録を確認できなければ STALE。両照合が一致し、発行済み f の wait が STALE かつ query の failed_upto が f に達した場合だけ S-F-4 の記録済み失敗として IO。記録なしは STALE。元登録で開始した query 自体が新故障を検出した回は F2 により IO、他の照会エラーはその rc。正常完了または f=0 でも dispatch 前に所属・世代を再照合する。失敗区間は F4 に従い、failed_upto の上限だけで完了済み prefix を失敗としない。|持主採用。[詳細3](GFX_LIB2_D3_DESIGN.md) §2.3 の INVAL/未完了 prefix を採る。[詳細6](GFX_LIB2_D6_DESIGN.md) §2 の成功・IO・NOSYS のみの保存表を退ける。[詳細6](GFX_LIB2_D6_DESIGN.md) §2・S-Q-2、sys/hal/gfx/v2/fence.c（gfx2_fence_query）、sdk/include/os32/os32_gfx2.h（gfx2_submit・gfx2_fence_query）。|

## 製品の包装

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-P-1|8|2・6・7|順に GUI wire／製品 export 版・最小件数／OS32X ABI・shlib protocol。K0a＝2／2・124／3・2（独立探針は欄0で本人 API を渡す）。M2＝3／3・125／3・2、欄124は借用 init。6a＝3／4・126／3・2、欄125は gfx2_mpeg_block。R1＝3／4・126／4・3、欄125を継承。static 子は protocol=0。PowerMac は各段の静的 SDK の署名を照合する。|方向の決定（S-P-1）、[詳細6](GFX_LIB2_D6_DESIGN.md) §4、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.1・§4。[詳細8](GFX_LIB2_D8_DESIGN.md) §4 の6aなし・R1版3/125を退ける。tools/mkshlib.py（main・fix）、sys/kern/exec/exec_image_map.inc（exec_image_reject_reason）。|
|S-P-2|8|2・6|6a でPC-98 の原本、C/Rust import、子の期待値、mkshlib の件数・順序検算を一つの製品 export 定義に結ぶ。欄125の実 symbol と ELF text 番地を検算。wire 3 は GUI 通信、bind は export 4 と件数126を検査後に欄0 init(api) 成功で表を公開。外枠 OS32X の endian と内部表の ELF endian を区別。6f は子の所有 GX に積んだ先行描画を欄125から flush→wait→復元して同じ queue を確認。|方向の決定（S-P-2）、[詳細6](GFX_LIB2_D6_DESIGN.md) §4・§5、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.1・§4。現行の wire=export 検査・os32gui_* 限定計数を退ける。tools/mkshlib.py（parse_asm_table・check_table・main）、build/programs.mk（userland/libos32gui.shlib）。|
|S-P-3|8（WM 内部表）|1・2・7|段0 B の版1・32欄・136B に末尾追加。以下は欄番号、提供段、署名、offset/必要長（B）の順。32 K0b `I (*handoff_arm)(W a,W enable)` 136/140。33 K0b `I (*head_info)(W a,W head,GFX2_HeadInfo *out)` 140/144（L0 は144B要求）。34 M2a `I (*present_wm_writes)(W a,W draw_sid)` 144/148。35 M2a `I (*bind_status)(W window)` 148/152。36 M2a `I (*register_slot_check)(I (*check)(I,W,const void *))` 152/156。各欄とも版1、利用者は使用末尾までの size を確認。M2 resident は156Bを要求する。|段0 B、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.2・§2.3・§2.4・§4。|

## 呼び手の区分と走査形式

|行|持ち主|使う詳細|中身|根拠・採らなかった記述|
|---|---|---|---|---|
|S-C-1|8|1・2・3・4・5・6・7|入口で caller_access を値として固定。USER は生成 wrapper の範囲検査後に caller_access_get_user、本人 slot・AS 世代・ledger owner・現 CR3/PTE と読書き方向を照合。WM thunk は生存 service 世代と正規 shell／同世代 handler・pump 文脈を確認し TRUSTED。描画の固定 owner は LEDGER_OWNER_GSHELL、kernel AS は as=NULL、pd_phys=paging_kernel_pd_phys()。client の owner/AS は窓 dispatch で別に捕捉。TRUSTED コピーは非空なら非 NULL・加算越境なし・全域 MEM_APP_BAND_BASE 未満。通常 shell と handler のスタックローカルがともに通る。S/V・借用 DRAW は WM、G は本人 USER AS に帰属。361/submit は S-R-1 の共用 planner で、動画の実面照会・実行も生存面の owner と割当 AS を経路適合より先に検査する。WM 等の別 owner が生存 USER G を指定した場合はいずれも BUSY。窓 S の越境は S-C-2 に限る。|方向の決定（S-C-1）、段0 C 節、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.1、[詳細7](GFX_LIB2_D7_DESIGN.md) §2.1 の wm_base/wm_len と [詳細3](GFX_LIB2_D3_DESIGN.md) §2.3 の各 thunk での shell text 照合を退ける。sys/kern/exec/redir_access.c（access_capture・caller_access_page・caller_range）、sys/kern/exec/shell_service.c（g_shell_service・shell_read_context）、sys/kern/mm/pgalloc.h（LEDGER_OWNER_GSHELL）、sys/hal/gfx/gfx_core_surface.inc（__attribute__）。|
|S-C-2|8（WM 欄29の呼出側。共通本体は S-C-3）|1・2|copy_window は外部 op 4 COMMIT または82 SCROLL の dispatch 中だけ、同じ入口で現 USER frame の app_id/exec_gen/AS と窓 BIND の本人・元 S の世代を照合する。別人は BUSY、コピー0。WM の先行描画を確定後、各 op が選んだ交差ごとに、欄29は保持 S→resident grant の DRAW へ同期 COPY（native 不適合なら rows）、成功した実書込みを dirty にして戻る。この時点で front・issued は不変。WM は同じ画面交差を slot 362 present_draw で同期確定し、成功分だけ clean として issued から除く。COPY 失敗時は当該交差の確定・issued 消費0。native COPY または rows の書込み範囲が不明な IO では D1/2 がその DRAW backing を隔離し、共有する全 binding で後続の確定・SW 再送を閉じる。D8 は未確定交差を issued に残し、op 4/82 の再要求にも同じ DRAW を使わない。D1/2 が停止を確認し旧確定画像から新 DRAW を bind した後だけ、新 grant で再描画・確定する。確定失敗時は失敗分を残し op 固有の再要求・再描画へ渡す。|段0 B 欄29/C、[詳細1](GFX_LIB2_D1_DESIGN.md) §2.4・§5、[詳細2](GFX_LIB2_D2_DESIGN.md) §2.4・§5、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.4。|
|S-H-1|2|1・8|HeadInfo.fmt_scanout はその head が走査できる列挙形式の和。v1 shim は v1->modes の head 対応列を集計。GF は INDEX8/RGB565/XRGB8888 の3 bit、専有登録 head だけ bit0。通常 create(fmt0) は INVAL。USER/WM とも立つ形式の mode_count/get を走査し info.id で選ぶ。Trident の INDEX8 起動から RGB565 の ID が解決できる。|方向の決定（S-H-1）、[詳細2](GFX_LIB2_D2_DESIGN.md) §2.2、[詳細1](GFX_LIB2_D1_DESIGN.md) §2.1・§5、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.3。現 mode だけの mask を退ける。sys/hal/gfx/v2/v1_shim.c（shim_enum_head・shim_enum_mode）、sys/hal/gfx/v2/enum.c（gfx2_v1_enum_head・gfx2_v1_enum_mode）、sys/dev/video/geforce/gf_v2_enum.c（gf_v2_enum_head）。|
|S-H-2|2|1・8|GFX2_ModeInfo の末尾 reserved（offset 36、W）を scan_pool とする。全体は40 B。0 は現 head の表示 sid で固定 scan を選ぶ。fmt=0 は専有4面、packed fmt は PEGC・Cirrus・Trident。候補面を要する GeForce は V、of_fb は S を返す（PM 決定 2026-12-05）。|段0 A、[詳細8](GFX_LIB2_D8_DESIGN.md) §2.3。|
|S-H-3|2|1・5・8|TIMEOUT（-19）は flip・mode_set・present・SET/OFF が期限内に終わらず、旧表示への復元を完了し装置が健全な場合に返す。fence の待ちの期限切れは装置故障として IO。|段0 A。|
|S-Q-3|3|5|int gfx2_draw_extended(GX *g, GXSurface *dst, GXSurface *src, GXSurface *aux, const GFX2_ExtHeader *cmd); Rust は GX と3面を *mut、cmd を *const とし i32 を返す。不要面は NULL。|[詳細3](GFX_LIB2_D3_DESIGN.md) §2。|
|S-C-3|1（K1c-確定）|2・8|詳細1が window_copy.c と session_palette.c を新設し、palette_state.c・旧色入口への接続を所有する。詳細2は装置側、詳細8は session と WM の呼出側を接続する。|詳細1・2・8 §4。|

## 各詳細が消して行 ID を引く所

消す対象は下記の節のうち共有条件を再掲した箇所。装置固有の手順・画素の期待値・変異は各詳細に残し、期待の出所を対応行にする。範囲は表に実在する行だけを指す。

|詳細|対象節と引く行 ID|
|---|---|
|[詳細1](GFX_LIB2_D1_DESIGN.md)|§2.1・§5 M の形式 mask→S-H-1。§2.2・§5 F の再送・発行戻り→S-F-1〜5、S-Q-2。§2.1・§2.4・§5 B/R の退出隔離と親退避→S-O-2〜4。窓 COPY→S-C-2、実面入口→S-C-1・S-R-1。|
|[詳細2](GFX_LIB2_D2_DESIGN.md)|§2.2・§5 の形式列→S-H-1。§2.3・§2.5 の部分発行・保持・台帳→S-F-1〜5、S-I-6、S-O-2〜4。§2.4 の caller→S-C-1。§4・§5 の両 CPU 包装と ABI 探針→S-P-1〜2。窓 COPY→S-C-2、実面入口→S-R-1、部品 ABI→S-R-5。|
|[詳細3](GFX_LIB2_D3_DESIGN.md)|§2.2 の359/360 長さ・コピー・予約番号→S-L-0〜2、S-L-8、S-L-32〜42、S-I-5、S-R-1。§2.3・§4 D/F・§5 の caller・依存・台帳・同期 DMA・queue→S-C-1、S-F-1〜5、S-I-2〜3、S-I-6、S-O-3、S-Q-1〜2。|
|[詳細4](GFX_LIB2_D4_DESIGN.md)|§2・§4 4a〜4e・§5 の resolver、snapshot、停止、コピー→S-I-1〜5、S-O-1〜3、S-C-1。長さ・照会結線→S-L-0,3,7、S-R-1〜4。待ちと共有 GX→S-F-1〜4、S-Q-1〜2。consumer 宣言→S-I-7、部品 ABI→S-R-5。|
|[詳細5](GFX_LIB2_D5_DESIGN.md)|§2.1・§2.2・§4 5a〜5c・§5 の動画署名・登録・台帳・退出→S-I-1〜6、S-O-1〜3、S-R-2〜3。正長と実行→S-L-0,4,5。発行、完了、GX、caller→S-F-1〜5、S-Q-1〜2、S-C-1。consumer 宣言→S-I-7、部品 ABI→S-R-5。|
|[詳細6](GFX_LIB2_D6_DESIGN.md)|§2・§4 4b/6a/6e・§5 の共有ヘッダ・コピー・停止→S-I-1〜5、S-O-1〜3、S-C-1。MPEG 長さ・登録→S-L-0,6、S-R-2,4。queue・wait・包装→S-Q-1〜2、S-F-1〜4、S-P-1〜2。consumer 宣言→S-I-7、部品 ABI→S-R-5。|
|[詳細7](GFX_LIB2_D7_DESIGN.md)|§1.2・§2.1・§4・§5 の 359/360、長さ、段別の受入→S-L-0〜8、S-L-32〜42、S-R-1〜4、S-I-5。WM 呼出しと両 ABI の包装値→S-C-1、S-P-1。WM 末尾欄→S-P-3。|
|[詳細8](GFX_LIB2_D8_DESIGN.md)|§2.1・§4・§5 K0a/M2/R1 の版・包装→S-P-1〜2。§2.1〜2.3・§4 K0/L0 の caller、終了、ID、共有 queue→S-C-1、S-O-1〜4、S-H-1、S-Q-1〜2。359/360 と公開 fence→S-I-5、S-L-0〜8、S-L-32〜42、S-R-1〜4、S-F-1〜4。窓 dispatch と確定→S-C-2、WM 末尾欄→S-P-3。|

## fable reviewer への問い

0 件。

## 確定 (2026-12-05、sol 第 3 回「条件付きで可」、PM が反映)
以下の 4 行は該当行に優先する。
- S-C-2 の補い: COPY IO の後、旧 DRAW の隔離は op 4・82 で共通。op 4 は issued を保持し、新しい grant で再 COMMIT する。op 82 は未成功分の issued を取り消して damage に戻し、82 は再送せず 5→PAINT→4 で描き直す ([詳細2](GFX_LIB2_D2_DESIGN.md) §2.4 と [詳細8](GFX_LIB2_D8_DESIGN.md) §2.4 を揃える)。
- S-I-6 の補い: 共用の layer_direct に検証済みの nops を入れ、begin が nops 枠を予約する。D2/D3 は元の束の添字を slot に使う。
- S-Q-2/S-F-4/S-R-5 の補い: 同じ a/ag の継続は同一登録・同一 fence 番号系列に限る。D2 が別の登録に差し替えて公開する時は、公開と同時に ag を更新する。
- S-R-5 の補い: 最初の拒否判定の前に packed_set の動画照会を閉じ、検証済みの新しい登録でだけ再開する。D5 の layers・ctx・module pin は停止・drain・unbind まで保持する。
- S-O-3 の補い (詳細 8 の確かめ、2026-12-05): 停止が成功した後も、解除の処理は初回の unmap の失敗を IO として切り離しの結果に伝え、keep_as=true で held を退出の記録へ一度だけ移管する (持ち主は詳細 8)。
- S-O-4 の確認 (詳細 1 の確かめ): 専有の親の退避像の所有先は親 session。leave の tx はそこから借用する ([詳細1](GFX_LIB2_D1_DESIGN.md) §2.1 の「子 session の parent 欄」はこの行に従う)。

**ユーザーの選択の反映 (2026-12-05)**　詳細4〜6の実体・登録は後段。初期の予約口は NOSYS・出力不変。製品 shlib の包装・登録・依存子は PC-98 に限る。
