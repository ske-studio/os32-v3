# 表示 HAL の分離　第一波 E 設計票

確定 2026-12-03、往復 3 回 (sol)、ユーザー決定「A: 今の能力のまま」。公開描画は対応 packed で両機種の成功を揃え、PC-98 planar は既存 GUI と v2 FILL の NOSYS を受入とする。

PM の判断 (12-03)

- E2 は案 B。解除拒否後の detach と別装置への切替は lost 表を使う。同じ部品の再登録条件は維持する。
- E3 は案 B。kern の型付き GfxBackendV2 操作表は HAL 経由と数え、直呼びの検査は具体的な装置シンボルを対象とする。
- D は機種ごとの予備表示を 1 件ずつ許す。PowerMac の gfx_backend_of_fb と PC-98 の予備表示について、参照元と定義元を限定する。

基点 main 60a0f74d4（2026-12-03）。第二波で E1 → E2 → E3 の順に取り込む。第一波 D の成果は E1 開始時に照合する。
完了の基準は、各表示装置の登録元が一つ、共通 HAL の機種・装置別分岐がゼロ、kern・KAPI・GUI・シェル・FS の表示処理から装置への直呼びがゼロになること。従来の公開入口で下記の受入を通す。

## 1　基点で確認したこと

|場所|現状と設計上の意味|
|---|---|
|sys/include/gfx_hal.h|可変の GfxBackend が選択モード・CLIENT と v2 の表を持つ。sys/hal/gfx/gfx_hal2.h の GfxBackendV2 は ctx を取る必須操作群。独立した二枚のカードではない。|
|sys/include/gfx_hal.h|装置実体、テキスト同期復帰、予約・識別の weak 宣言に加え、設定値・GeForce の GUI 既定・ver 種別・Cirrus の probe 状態が漏れる。213–214 付近の共通 submit/get は共通に残す。|
|sys/hal/gfx/v2/backend_reg.c|v1 の番地で登録済みかを判定。v2 を持たないと shim、native v2 の全提供者で必須 hook と ABI を検査し、部品提供なら各 hook の module text 範囲も検査する（:41–47,106–107）。別 ACTIVE へ替える時の旧装置 shutdown と head 切離し前の stop に GeForce 判定がある。|
|sys/hal/gfx/v2/caps.c、enum.c、gfx2_int.h|Trident の scanout 3 形式、driver の固定文字列、PC98/PEGC の端子型、台帳番号と同値の定数を共通が持つ。name と driver は別の公開項目。|
|sys/hal/gfx/gfx_core.c|静的な受け皿と候補選択は既に機種側。面サイズ・枚数は PC98 番号で判定。KCG の可用性で所有権取得を制限。GeForce 通知の実体は共通にあり、装置から HAL に入る向き。|
|sys/hal/gfx/gfx_core_init.inc、gfx_core.c|選択と init 後の再 probe、v2 登録、次いで 200/400 行の起動。prepare だけを通る CUI 起動があり、planar の init が NULL であることにも意味がある。|
|sys/kern/sys.c、sys/kern/exec/exec_gfx_poll.h、exec_syscall.inc、exec_schedule.inc|ポンプ・協調点では無条件、syscall 出口では due 判定付き。縮小像用 absent/exec_gfx_poll.c は false と空処理。PC-98 の入力待ちにも呼出あり（sys/platform/pc98/input/kbd_fgpoll.inc）。|
|sys/kern/exec/appslot.c|終了時は weak な gf_display_owner_exit(id)。実体は sys/dev/video/geforce/diag/gf_display_test.c。現行の IRQ 保存・所有者復帰より前に診断資源を返す。|
|sys/platform/pc98/gfx_selector.c、sys/platform/powermac/display_provider.c 以降|PC-98 は設定と候補表、PowerMac は OF framebuffer の可用性とモードで選ぶ。PowerMac には unsupported の経路もある。|

PACK.md の探索先にある HAL v2 票の現行位置は docs/tasks/gui/TASK_HAL_V2.md。PLAN §1 の appslot の実体名は gf_display_owner_exit。同票 §2 の「未着手」と :48 の I1〜I3 実機 PASS は異なる時点の記録で、受入は各 E 候補で採り直す。

## 2　E1　装置名と上位層の境界

D は gfx_hal.h を編集せずに前景処理と終了通知を先行できる。E1 は D で採用した中立名を使い、同じ口を二つ作らない。以下は新設案。

~~~c
bool gfx_foreground_due(u32 now);
void gfx_foreground_poll(void);
void gfx_owner_exit(int id);
void gfx_display_stopped(void);
void gfx_display_failed(void);
int display_provider_font_ready(void);
~~~

- 前景処理は ACTIVE の描画表に結ばない。モジュールの温度監視や遅延終了は表示の選択とは別の寿命を持つ。PC-98 の機種側から常駐の GeForce glue（geforce_module.c）へ既存の条件で中継する。PowerMac・省略像は false／空。新しい周期・一覧走査は不要。
- 終了通知は機種側で診断提供者が存在する時だけ呼ぶ。共通終了経路の順序を保つ。停止通知は HAL が started を落として面を失効、失敗時だけ既存の WM 復帰依頼も送る。backend_geforce.c の weak 呼出と display/recover.c、モジュールの import/export 表も同じ取り込みで更新する。
- KCG 照会は取得時だけ行う。PC-98 は従来の module readiness、PowerMac は platform/powermac/kcg.c のファイル準備状態を返す。失敗時の CUI 文言、exit(1)、所有者に触る前の順序を維持。
- 変更先は上表の kern/core と各機種 provider、geforce_contract.h、各装置の既存契約、platform_display_fallback.h。装置実体・識別・boot reserve・V86 の同期復帰を所有者のヘッダに移し、必要な構成の weak リンクを維持。PC-98 の設定値と gfx_geforce_pref は kernel_gfx_config.inc と selector が共有する機種内ヘッダへ。Cirrus 照会は pc98/kernel.c の機種内に閉じる。
- 公開する種別番号は値を維持し、ver 表示と台帳の番号対応は提供者側で確定する。共通は番号を渡す。gfx_mode_fits は提供者の面条件を読む。planar は DISPLAY 件数を制限せず、存在する各記録に plane バイト、packed はちょうど1件に total バイトを要求する。closing、ページ数の乗算あふれ、容量不足は拒否。CLIENT の形式・面数・総量・各 offset 間容量の検査は共通。200 行でも CLIENT の予約 offset は保持する。
- E1 から属性は kernel 所有の静的な提供者記述子に置き、既存 GfxBackend をポインタ参照する。部品 entry に渡す candidate と GfxBackendV2 のサイズ・配置・引数を固定する（geforce_module.c）。部品から記述子への書込みはない。gfx_hal.h の全文は GeForce・Trident・Cirrus の imports.def が指定する ABI 世代の入力（tools/gen_sqlite_imports.py）。宣言の移設時に各 def の source と契約ヘッダを追従し、常駐 export と部品 import を再生成して kernel と .mod を組更新する。現在の部品に呼出元が残る名前だけを中継する。旧 .mod＋新 kernel は世代不一致で entry 呼出0、新しい組は entry 成功・candidate と v2 の配置および kernel 側属性の保持を検査する。
- 以下は常駐側の内部ヘッダ（新設）の完成形。コメントの段でフィールドを導入する。PC-98 と OF の機種コードが同じ宣言を実装し、候補ごとの静的記述子を返す。

~~~c
struct gfx_provider {
    GfxBackend *v1;                 /* E1: 常駐スロット */
    bool display_per_plane;         /* E1: 各 DISPLAY に plane、件数任意。偽なら total を1件 */
    int (*start_selected_mode)(int legacy200, u8 *const planes[], u32 plane_bytes); /* E2 */
    const char *driver;             /* E2 */
    u32 connector_type, shim_scanout_formats;
    bool shutdown_on_switch, stop_before_detach;
    u32 kind;                       /* E3: 公開番号・台帳番号 */
    const GfxBackendV2 *software_ops; /* E3: v1->v2 が NULL のときの明示的な表 */
    GfxSyncCtx **sync;              /* E3: 常駐する2要素の配列 */
};
const struct gfx_provider *display_provider_for(GfxBackend *be); /* E1、未知は NULL */
const struct gfx_provider *display_provider_by_kind(u32 kind);   /* E3、未知は NULL */
int display_provider_register_selected(const struct gfx_provider *p); /* E3 */
~~~

選択・prepare・init 失敗時・shutdown 復帰時は、既存の選択口が返す be または DISPLAY_FALLBACK_BACKEND を同じ display_provider_for に渡す。mode 適合判定は候補 be を引数に解決し、不明なら不適合。unsupported には kind 0 の常駐記述子を割り当て、登録口は成功0で素通りする。init fallback は選択→失効→先行 bind の後、通常の登録へ進む。shutdown fallback（gfx_core_shutdown.inc）は leave/shutdown→高さ・flip・page 復元→fallback の mode と g_backend を設定→同じ登録口→成否とも bind。登録失敗は console_return で戻り、成功は再結合→console_return。記述子は協調点をまたぐ選択と部品の解除後も同じ装置を引くために要る。

## 3　E2　planar の開始と v2 登録の分離

- sys/platform/pc98/video/backend_pc98.c と同じ機種側に planar 開始手順を置く。既存 init に単純に差し込むと、prepare 時にも GDC に触り、v2 登録より先に起動してしまう。登録成功後に呼ぶ専用の任意操作を使う。新設案は下記。共有の面・dirty・世代は共通が所有する。
登録後に共通側が高さと 400 行時の履歴を設定し、既存の静的 gfx_bind_client() を呼ぶ。bb[0] が存在すれば §2 の start_selected_mode(legacy200, bb, plane_bytes) を呼ぶ。planes は結合済み CLIENT の B/R/G/I 順の借用ポインタ、plane_bytes は 200/400 行の消去長（GFX_PLANE_SZ_200/GFX_PLANE_SZ）。ポインタは予約時 offset のまま渡し、開始関数の復帰まで使用する。先頭面欠落時は共通側で再結合・診断して戻る。開始口は完了時0、負なら同じ失敗経路。packed の開始口は NULL。
- gfx_core_init.inc の現行順序を境界条件にする。packed は現行の init → 再 probe → 登録 → 面再結合 → enter。planar は選択 → 登録 → 高さ確定 → 400 行だけ page/prev_dirty 初期化 → CLIENT 結合（200 行も 400 行 stride）→ 面の存在確認。失敗は面を再結合して started=0 で戻る。init 失敗から受け皿へ落ちる時も同じ手順を一度だけ実行。
- 機種側開始は現行の dirty リセット、テキスト非表示、4 面の RAM クリア、16 色設定、GDC start、両ページ消去、表示0・描画1、flip 有効、200 行だけ page/prev_dirty 初期化、palette・scroll の順。機種側から内部ヘッダ越しに共通の void gfx_reset_page_history(void)（display_page と prev_dirty）、void gfx_reset_dirty(void)、void gfx_set_flip_enabled(int) を呼び、現在高は共通が登録後に設定。借用した planes と plane_bytesで機種側が RAM を消し、pc98/gfx_init.c の消去・機種のページ設定を呼ぶ。4 面確認を含む _gfx_common_init の局所的な早期 return の範囲も保持する。packed の高さ更新は従来どおり started の後。
- init 失敗で fallback を許す場合は登録前に選択・面失効・CLIENT 先行 bind、登録後に通常の planar bind。登録失敗なら console_return のみ。planar で bb[0] 欠落なら再結合→診断で終了（started=0、enter 0回）。成功時は再結合→started=1→enter→診断。packed では再結合→bb[0] で started 決定→既存 enter→診断。開始口は prepare と実際の開始で装置操作の時点が異なるために要る。

- gfx_core.c の prepare は planar を選択しても開始操作を呼ばない。PowerMac の unsupported と OF の packed 経路でも PC-98 の開始操作へ入らない。PC-98 の fallback ヘッダが提供する静的な初期値は維持する。
- v2 の装置別部分は提供者の記述子に置く。下記は新設の内部フィールド。公開構造体はそのまま使う。
~~~c
const char *driver;
u32 connector_type, shim_scanout_formats;
bool shutdown_on_switch, stop_before_detach;
~~~
- driver は従来の小文字列、端子は PC98/PEGC の analog と既存の VGA、scanout は shim の Trident だけ INDEX8/RGB565/XRGB8888。他は従来値。固有の enum_conn/caps がある装置では従来の操作を優先。非登録入力の enum_conn の返値とゼロ初期値も維持。
- 変更先は v2/{backend_reg,caps,enum}.c、gfx2_int.h と各提供者記述子の初期化子。別 ACTIVE へ替える時だけ旧 ACTIVE 解除→属性が真かつ現在の v1->shutdown があれば1回→切離し→世代更新→新 ACTIVE→bridge rebind。失敗時は ACTIVE フラグだけ戻す。単独の切離しは shutdown 0回。同一 ACTIVE の再選択でも切替用 shutdown と切離しは0回。
- 切離しの属性が真なら、その時点の a->be->stop(a->ctx) を1回。失敗なら LOST_HELD とし head・面を保持、成功でも既に HELD なら保持。解除は既存 lost 処理→表を lost・ctx を adapter に置換。ACTIVE のまま解除して後で切り替えた時も shutdown はその時点の常駐 v1 スロットを参照し、detach は lost_stop(adapter) を1回（戻り0）、旧部品 stop は0回。再ロード後は検証済みの新表と新 ctx に再結合し、ACTIVE 登録で HELD なら新 stop が成功した時だけ recovered。拒否された unload の場合も失効前の表を取り戻さない。単一前景でも解除と切替の順が変わるため、この二属性で既存の寿命を表す。

## 4　E3　装置登録を一つにする

- E1 で導入する kernel 所有の提供者記述子（既存 gfx_hal.h のモード・旧操作を参照）を唯一の登録単位にする。gfx_hal2.h の v2 必須操作はその描画操作表にする。登録引数の kind と provider による二重指定を除き、番号・driver・能力は記述子から読む。GfxBackendV2 は ctx 付きの操作表として扱い、独立の登録・選択・状態を持たせない。
~~~c
int gfx2_adapter_register(const struct gfx_provider *device, u32 flags);  /* 変更案 */
~~~
- sys/hal/gfx/gfx_core_shutdown.inc の ACTIVE と列挙、装置モジュールの再登録・解除、of_fb/backend_of_fb.c・of_fb_v2.c を同時移行。常駐記述子の番地を安定したキーにし、index・gen・head・heap・alias は既存 gfx2_adapter に一組。g_backend は起動前も有効な選択参照、登録後は同じ装置を指す。bridge は旧 KAPI の DISPLAY/CLIENT を同じ面へ結び直す役に限定する。
- PC-98 の gfx_selector.c の候補表を登録元とし、Trident・GeForce・Cirrus・PEGC・planar の各実体に一つずつ記述子を結ぶ。PowerMac の display_provider.c が OF 一つを提供、unsupported は番号0で未登録。prepare は面再結合で終わり、登録も ACTIVE 化もしない。選択・init・再 probe 後、gfx_core_shutdown.inc の共通部は機種の登録口を呼ぶ。機種は選択した記述子を ACTIVE 登録し、成功した最初の一度だけ既存の each の可視条件・順で残りを非 ACTIVE 登録。選択失敗・縮小像 NOSYS で列挙しない。fallback 再選択も同じ口、モジュール load 単独では別 index を作らず、次の選択・登録で同じ記述子を再使用する。
- kind の数値対応と台帳との static assert は各提供者側へ。同期は既存 publish(kind,head,ctx) の部品 ABI を保ち、機種側が既知番号を記述子に解決、提供者ごとの静的な2 head 分の同期参照を更新する。共通 get は adapter の記述子経由。登録前の publish・NULL 解除を保持し、未知番号・head 範囲外は INVAL。gfx2_int.h の番号列と backend_reg.c の KIND_MAX 配列を外し、共通の adapter 数上限4を維持。Trident の imports、PEGC、OF と a0_weak.c の署名・省略動作を照合する。
### E3 の番号宣言と既存利用元

各行のヘッダに当該 GFX2_KIND_* を一度だけ宣言する（以下の *_kind.h は新設）。記述子の定義側で同名の LEDGER_SF_* と静的照合する。機種の selector と by_kind は自機の提供者の宣言を読む。

|番号|所有ヘッダ|同段で移す参照|
|---|---|---|
|PC98 = 1|sys/platform/pc98/video/pc98_kind.h|planar 記述子、pc98/display_dual.c の復帰先探索|
|PEGC = 2|sys/platform/pc98/video/pegc_kind.h|backend_pegc.c の同期 publish・解除、pegc_v2.c の能力報告|
|CIRRUS = 3|sys/dev/video/cirrus/cirrus_kind.h|Cirrus 記述子|
|GEFORCE = 4|sys/dev/video/geforce/geforce_kind.h|gf_v2_ops.c の能力報告、pc98/display_dual.c の ACTIVE 判定|
|TRIDENT = 5|sys/dev/video/trident/trident_kind.h|present.c の同期 publish・解除|
|OF_FB = 6|sys/dev/video/of_fb/of_fb_kind.h|powermac/display_provider.c の世代更新・同期 publish・解除・稼働判定、powermac/display_dual.c の稼働判定|

E3 着手時に D 採用 SHA から全参照を検索し、移動済みの PEGC/OF の操作・同期にも同じ宣言を配線する。共通 caps・enum・registry は記述子の属性を読む。CONSOLE_DUAL は判定値と復帰先を維持する。fixture は模型の番号を自分で宣言する。E1 と同じく E3 でも部品 imports.def の世代入力に部品が使う番号ヘッダを含め、生成・組更新・旧組拒否・新組成功を通常像で検査し、縮小像では weak の登録・解除までリンクする。

### E3 の登録時の操作表と ctx

下表の shim は記述子に指定した gfx2_v1_shim と ctx=a、lost は gfx2_lost_be と ctx=a（a は登録済み adapter）。native はその時点の v1->v2 と表自身の ctx。通常の選択・列挙で可視になった時だけ登録する。表の指定だけで未ロードの装置を列挙しない。

|常駐スロット|未ロード／最初の登録|有効時の登録|解除直後|再ロード後の次の登録|
|---|---|---|---|---|
|PC98 planar|常駐、shim|shim|部品解除なし|再選択も shim|
|PEGC|常駐、native|pegc_backend_v2、ctx=&gfx_backend_pegc|部品解除なし|再選択も同表|
|Cirrus|未検出なら列挙外、v2 が空の登録は shim|shim|解除口を通った既登録枠は lost|shim、同じ a|
|GeForce|非選択は列挙外、v2 が空の登録は shim|検証済み gf_v2_kcopy、ctx は元表の gf_v2_inst。v2 を提供しない組は shim|解除口を通った既登録枠は lost|新しく検証した表と ctx。v2 が空なら shim|
|Trident|非選択は列挙外、v2 が空の登録は shim|shim|既登録枠は解除で lost|shim、同じ a|
|OF framebuffer|ready の時だけ native|of_fb_v2、ctx=&gfx_backend_of_fb|部品解除なし|再選択も同表|
|unsupported|kind 0、登録なし|同左|対象外|対象外|

各登録でまず native の必須 hook と ABI、部品の text 範囲を検証する。不正な native は INVAL。既登録の現用表と異なる表への変更は現用表が lost の場合だけ許す。失敗は表・ctx・index・heap・ACTIVE を保持する（切替中の停止失敗は §3）。新規の5枠目は FULL。ACTIVE 登録成功後、初回だけ Trident → GeForce → Cirrus → PEGC → planar の候補順で選択済み以外を調べる。先頭2装置は選択時のみ、後の3装置は modes・probe とその成功が条件。非 ACTIVE 登録の失敗は基点どおり選択結果に波及させない。host で各行の登録可否・表・ctx と §3 の停止回数、失敗前後の枠・ACTIVE・列挙順を照合する。

- E3 は trident_imports.def:117–118、trident_module.c、a0_weak.c の void gfx2_adapter_unregister(GfxBackend *v1) を保つ。常駐の解除口は v1→display_provider_for→記述子キーの adapter の順に検索。NULL・未登録・既に lost は終了。それ以外は gfx2_adapter_lost(a,0) の後に lost 表・ctx=a を設定し、index を残す。縮小像の weak 解除は空処理のまま、weak register は新署名で NOSYS。実部品の imports と縮小像をリンクし、解除→再ロード→再選択で同じ index、新表・新 ctx、旧 hook 呼出0を検査する。
- KAPI は全段で変更不要。旧 gfx_init/200、submit、v2 の列挙・能力・描画は既存番号と返値を保つ。kcg_* 公開 API の整理は別束。内部のモジュール表を変更した段では対応する kernel と .mod を組で再ビルドする。
- 想定差分は E1 が宣言と中継数十行、E2 は既存開始手順約50行の移設と装置属性、E3 は登録元と fixture の置換。静的記述子の属性・同期参照は両機種の map で整列込みの増分を計測する。追加の画面バッファ・常駐タスクはゼロ。コード増減は未測定。各段の normal/R1・縮小像・診断像の map と起動 FD 空きを基点と比較する。新規翻訳単位が要る場合は同段で PM が common/order/ownership の一覧に反映。

候補の合流順は D → E1 → E2 → E3。基点 60a0f74d4 は PPC selector/OF、C1 registry、C14 bridge を含む。D の前景口・PEGC/OF 統合は E1 開始時に採用 SHA と実体を記録し、採用分を再実装しない。S1 は TASK_GFX_ACCEL_HAL.md:38 の診断 7aef96e69・9678b9a95 までを前提にし、main 外の ff3e05d91 と未確認の B1/B1b/B2/C は E3 後に再基点化する。PM が E1 依頼に候補 SHA と D/PPC/C1/C14/S1 の差分を記載し、E1 の core から E3 の registry・fixture 完了まで競合箇所は直列とする。

## 5　n-1b　検査と固定の移行

|段|既存検査・固定と追従|追加する観測／落とす変異|
|---|---|---|
|E1|kdebug_display は gfx_core.c と診断有無、gfx_v1_mono_clip は公開 submit と gfx_hal.h、gfx2_final_i1/i2/i3 は normal/R1/module の記号と providers.txt を読む。移す記号は fixture と import/export の所有元を同時更新。|前景の偽提供者で非 ACTIVE 時にも poll、due=false の syscall は呼出0、所有者終了1回。KCG 不可で所有権取得0。変異は poll を ACTIVE 限定、終了通知を省略。|
|E2 開始|kdebug_display の製品・診断像、gfx2_final_i1 の強い記号と計測の分離を維持。共通側の新しい機種依存は include_layers/link_layers と両機種最終リンクで確認。|偽の機種口で prepare の GDC 操作0、200/400 の stride とページ操作順、失敗後の受け皿開始1回、OF の planar 呼出0を比較。変異は prepare でも start、200 行 stride 短縮。|
|E2 registry|gfx2_enum_bounds は count 境界、gfx2_caps_size は部分コピー、gfx2_register_twice は停止確認・未確認、alias と切替失敗に固定。tests/support/fixtures/gfx2 の装置に実物と同じ属性を与える。|従来と異なる kind の偽装置にも設定した driver/端子/形式/停止動作が出ること。変異は connector 固定、stop エラーを成功化。|
|E3|gfx2_shim の「v1 registration selects shim」と空 heap を明示提供に変更。gfx2_owner_release、gfx2_gart_visible、gfx2_backing_submit、gfx2_sync_publish の共通 host fixture・登録引数を追従。gfx2_module_abi/module_text/quarantine_owner は不正登録の無変更と解放を維持。gfx2_final_i1 の gfx2_active・gfx2_adapters の強定義変異、i2/i3 の像別提供者を照合。|再登録で index・割当を保持、unload 中の古い表の呼出0、旧入口の CLIENT と v2 DISPLAY の対応を §6 の DIRECT／SHADOW 別に照合。変異は登録時に heap を毎回初期化、解除時に旧表を残す。|
|E1 面条件|gfx_core.c の同じ CLIENT に対して planar DISPLAY 0件・一部・全件は各面容量が足りれば可、一部の1件が短ければ不可。packed 0/1/2件は不可/容量次第/不可。|件数を一律1にする変異、planar に total を要求する変異。|
|E2 開始・停止|host fixture で fallback の bind 2回の間に登録、面欠落・成功の started/enter/診断順を照合。ACTIVE 解除後の切替、単独 detach、HELD 再登録で旧・lost・新表と ctx 別に呼出数を採る。|保存した旧 stop を呼ぶ変異と HELD 停止失敗を回復扱いする変異。|
|E2→E3 の固定|基点 tests/registry.toml:1341–1348 の gfx2_register_twice 全8変異（下表）。E2・E3 各段で変更した目印をその段で移し、週次指定の検査を手元で --mutate まで完走する。|E3 は両機種で記述子ごとの登録元1、繰返し選択後の index 不変を観測。層検査と参照元の検査で共通 HAL の装置名・番号別分岐、共通 HAL の装置固有型・定数・ヘッダ参照、kern/KAPI/GUI/シェル/FS から表示装置への直接参照を各0件とする。|

|gfx2_register_twice の変異 ID|検出する退行|
|---|---|
|gfx2_fallback_ignores_switch|fallback 切替失敗を成功に変え、console 復帰経路を誤る|
|gfx2_register_duplicate|同じ提供者の再登録で別枠を作る|
|gfx2_register_active|旧 ACTIVE フラグが残る|
|gfx2_stop_failure_forgotten|停止未確認の状態を失う|
|gfx2_detach_after_stop_failure|停止失敗後も detach を進める|
|gfx2_alias_full_rc|alias 枯渇時に NOSPC を返さない|
|gfx2_rebind_held_scan|保持中の走査面を再結合する|
|gfx2_poll_held_scan|poll が HELD の走査面を進める|

各段の実装者は最終差分で tests/registry.toml の sources・mutations と tests/support/gfx2_host.py の合成入力を引き直し、該当検査、新設・変更検査の --mutate、src_owner/build_sources/include_layers/link_layers/ppc_common_compile と両機種の像を組む。検査の根拠は HAL_V2_DESIGN §13 と本票の確定設計。途中は手元、各取り込み候補で PM が CI と起動受入を行う。

## 6　x86 と PowerMac の受入・分担

|利用者の入口|PC-98|PowerMac|
|---|---|---|
|CUI → GUI → 描画 → CUI|NP21/W の PEGC、9821 の設定で planar の 200/400、CLIENT、画面とテキスト復帰|同手順を OF framebuffer の既存モードで実施。unsupported では現行の失敗と CUI 継続を確認|
|gfx2 の列挙・モード・描画|gfx2_i1/i2/i3。driver 名・端子・形式・ACTIVE、描画後の面回収を基点と比較|同じ公開呼出で of_fb・INDEX8・stride と寿命を比較。機種別のコマンド・文言を足さない|
|装置固有の受入|GeForce DIRECT と Trident SHADOW、強制切替と停止失敗後の保持は Ra266 の受入で扱う|os32powerpc が OF の mode/ctx、再登録、起動失敗時の console を担当|

本線は共通契約と PC-98、os32powerpc は同じ宣言で OF の提供者と像を担当し、各段は両方を一緒に取り込む。CONSOLE_DUAL、V86 音源、固定名の時計・USB・PCI・console、PowerMac 音はプラン §4 と既存票の範囲を維持する。
ユーザー判断の未決は 0 件。推奨は三段の直列取り込み。第一波 D と既存票の合流順は PM が基点で確定する。本稿の確認は静的照合まで。ビルド・ゲスト・実機の結果は各実装段で採る。

各 E 候補で両機種の製品像と診断像をリンクし、CUI から GUI を開く→同じウィンドウで描画→閉じて CUI で ver を実行。E1 では KCG 不可の同じ起動で「Error: KCG unavailable -> CUI」、終了値1、CUI の入力復帰。E2 は同手順で planar 200/400 と OF native を確認。E3 は再起動後と再選択後に同じ公開列を反復する。各段で os32powerpc が OF の像・gfx2prob の通常起動と draw の個別結果を返す。
各段で両機種の gfx2_adapter_count() が基点構成の件数（対応 OF は1）を返し、0 から件数未満の各 index の gfx2_adapter_info が0、driver と ACTIVE が基点と一致すること。PPC の通常起動（gfx2prob.c 以降）が OF の列挙、draw は index 0 の描画・flip を担当する。
AC-DISPLAY-2 の PPC「公開 gfx2 不在」（ARCH_COMPAT_CONTRACT.md:142）は sdk/kapi_target_ppc.py と gfx2prob.c に照らして旧記載。E1 で契約の提供範囲を追従する。各構成で count/info から ACTIVE の index を選ぶ。旧 gfx_get_framebuffer は CLIENT の planes[0] と pitch を検査する。v2 の DISPLAY は DIRECT では台帳 DISPLAY、SHADOW では台帳 CLIENT に対応する（gfx_core_framebuffer.inc と v1_bridge.c の v1_alias_desc）。役割・backing・pitch と描画結果を照合する。

- 対応 packed（PC-98 PEGC と PowerMac OF の INDEX8）では gfx_init → gfx_get_framebuffer → ACTIVE の gfx2_screen_surface(DISPLAY) → gfx2_adapter_gen → gfx2_submit(FILL 1件) → gfx2_fence_wait → gfx2_present → gfx_shutdown。void の init・framebuffer・shutdown は有効面と終了後の CUI 入力で判定する。描画の int 戻り値は0、done=1、指定矩形だけ色が変わることを確認する。
- PC-98 planar の 200/400 行では各モードで既存 GUI の起動・描画・終了と CUI の ver を確認する。ACTIVE の PLANAR4 DISPLAY に同じ矩形の公開 FILL を1件送ると OS32_ERR_NOSYS、done=0。操作前後で矩形内外の画素が変わらないことを確認し、成功時の fence 待ち・present には進まない（check_op.c と submit.c）。分離で描画能力は追加しない。

OF 固有は 800×600 INDEX8、範囲外 mode と小面は INVAL、VBLANK flip は NOSYS、通常 flip は成功。AC-DISPLAY-3（同 :141）は PC98 DISPLAY 4件・OF CLIENT 1件の lease を公開 query 順で比較し、途中取得失敗で公開0・先行面解放を host で確認する。

## r1 独立レビューへの対応

|指摘|直した所|採らなかった理由|
|---|---|---|
|P1 部品 ABI|§2・4。entry の構造体を固定し kernel の属性を外置き。旧世代の entry 前拒否と新組の配置を検査。|構造体拡張と版上げは既存部品の受渡しを変えるため。|
|P1 解除後の停止|§3・5。現在表・ctx、切替と単独 detach、HELD と再ロードの回数を規定。|stop hook の保存は解除後も旧表を指すため。|
|P2 登録・同期・planar の配線|§3〜5。機種ごとの登録順・番号・同期の所有元、共通状態の更新口と完了検査を指定。|装置別の共通同期表は登録前 publish に必要な参照を提供者側に置けば不要。|
|P2 面条件と失敗|§2・3・5。件数、各記録の容量、fallback 前後の bind と診断を規定。|planar の4件必須化は CLIENT 単独起動を壊すため。|
|P2 公開入口の受入|§6。AC-DISPLAY-2/3、共通 GUI 手順・公開呼出列、段別 OF probe を追加。|PPC 全体を未提供扱いすると現在の描画・表示を検査できないため。|
|P2 合流と検査固定|§2・4・5。E1 前の基点、S1 残件、weak・imports・registry 変異の段を指定。|競合する core・fixture の並行変更を避けるため。|
|P3 出所と行番号|§1。登録本体 :99–146、票の探索元 PACK、実機記録 :48 に訂正。|全件採用。|

## r2 独立レビューへの対応

|指摘|直した所|採らなかった理由|
|---|---|---|
|P1 部品世代|§2・5。E1 の生成元、組更新、旧世代の entry 前拒否、新組の属性保持を指定。|旧世代を通す互換転送はヘッダ全文による世代照合と両立しない。|
|P2 記述子と CLIENT|§2〜4。段別の型、選択と両 fallback の解決口、面ポインタと消去長の寿命を指定。§5 の E3 で登録元・共通の装置別判断・上位直呼びを照合。|全件採用。|
|P2 Trident 解除|§4。常駐側の解決・lost への順序、weak と imports の署名、再選択の検査を指定。|呼出元の v1 から一意に引けるため解除の署名変更は不要。|
|P2 公開入口|§6。void の観測、count/info の期待値、通常 probe と draw、GUI と KCG 失敗の利用者受入を区別。|全件採用。|
|P3 登録検証|§1。native 全件の検証と部品固有の text 検証を明記。|全件採用。|


## r3 独立レビューへの対応（確定 2026-12-03）

|指摘|確定稿の対応|
|---|---|
|P1 番号宣言と利用元|§4 の6番号に所有ヘッダと利用元を割り当て、D 合流後の残存参照、部品世代、通常像・縮小像を E3 で照合する。|
|P2 操作表と ctx|§4 のスロット別表で shim・native・lost の ctx と再結合を指定し、可視条件・順序・4枠・ACTIVE の成否を検査する。|
|P1 公開描画|§5–6 にユーザー決定 A を反映。ACTIVE の packed で成功、planar で GUI 往復と FILL 拒否、面対応は DIRECT／SHADOW 別に照合する。|
|P2 停止失敗の変異|§5 に全8件の ID と観測を記し、E2・E3 の両段で目印と手元の変異結果を引き継ぐ。|
