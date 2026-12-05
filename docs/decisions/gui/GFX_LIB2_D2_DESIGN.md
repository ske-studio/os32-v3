# gfx-lib2 詳細2 r5　packed 描画面、部分確定、転送と表示切替

> 出所: gfx-lib2 の d2/DESIGN.final.md（2026-12-05、fable reviewer 全体承認、P1 0件）。
> 状態: **現行 (2026-12-05)** — 確定 (fixture 先行) (2026-12-05、境目の表 SHARED v4 に合わせた r5、sol の確かめ CHECK.r5、PM が末尾の行を反映)。実装の最初の段は host の fixture と変異だけ。



## r4→r5 の変更

- 共用契約の記述を [境目の表 v4](GFX_LIB2_SHARED.md) の行参照に替えた。参照には末尾「確定」の補いを含む。
- K0 の旧停止・新始動・旧側復元の引数と結果を定め、候補表を旧登録から独立させた。
- Trident の予約結果を module に渡し、最後の DISPLAY lease を外す際の復元を K0 が所有する。
- GF の TMDS 期限、束末尾の kick、通常 present の全面予約を fixture と変異に結んだ。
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

登録は段0 B の native_ops と不透明 provider の対。先頭8 B の所在を検証して version=1・size>=32 を読み、次に先頭32 B の所在と6欄の実在と module の常駐/実行範囲を検査する。native_mode は head/形式別の現在の列を索引順に返し、末尾 INVAL。bind_screen の一時出力を成功時だけ採用。head/mode/adapter_gen が一致する間だけ ctx を使う。packed に PLANAR4 の専有印を付けない。各 module と組込が同じ表を登録する。 部品登録と解除は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。

```c
/* 新設 HAL/draw_bind.h。段0 B の型と提供者私有の切替表を宣言。 */
struct packed_scan { struct gfx2_alias_desc view; u32 reservation_id, reservation_gen; const struct gfx2_surf *pin; };
struct packed_set; struct packed_tx; struct packed_endpoint { const struct packed_set *set; void *ctx; u32 head; GFX2_ModeInfo mode; struct packed_scan scan; };
enum landing { WAITING, NEW_SCAN, OLD_FINAL, UNKNOWN_SCAN }; struct issue_result { bool started, restored; enum landing land; };
struct packed_step { bool started, completed; }; /* 負 rc でも記録を返す */
struct packed_request { enum { ENTER, MODE_SET, FLIP } op; u32 head, mode_id, conn_mask, flip_flags; const struct gfx2_surf *surface; };
struct packed_display_ops {
    int (*prepare)(void *provider,const struct packed_request *req,const GFX2_ModeInfo *mode,u32 issue_end,struct packed_tx **tx,struct packed_scan *candidate); /* 表示 I/O なし、成功出力を K0 が保持 */
    int (*prepare_old)(const struct packed_endpoint *old,u32 end,struct packed_tx **old_tx);
    int (*stop)(struct packed_tx *tx,u32 end,struct packed_step *out);
    int (*start)(struct packed_tx *new_tx,const struct packed_request *req,u32 issue_end,u32 restore_end,struct packed_step *out,struct issue_result *mode_result);

    int (*issue)(struct packed_tx *tx,const struct packed_request *req,u32 issue_end,u32 restore_end,struct issue_result *result);
    int (*observe)(struct packed_tx *tx,u32 end,enum landing *state,struct packed_scan *actual);
    int (*front_rows)(struct packed_tx *tx,const struct packed_scan *scan,u32 write,const struct gfx2_rect *r,u8 *band,u32 pitch,u32 end);
    int (*restore)(struct packed_tx *old_tx,u32 end,struct packed_step *out); /* 停止時は再始動を含む。旧側の像から復帰を確認 */
    void (*release)(struct packed_tx *tx);
    int (*palette_snapshot)(void *provider,u32 head,u32 rgb[256],u32 end);
    int (*palette_apply)(void *provider,u32 head,u32 first,u32 count,const u32 *rgb,u32 end);
};
int k0_packed_switch(const struct packed_endpoint *old,struct packed_endpoint *next,const struct packed_request *req,u32 issue_end,u32 work_end,u32 end);
```

K0 は mode=0 を対象 route の preferred、明示 ID を対象 provider/head の列から解決する。不一致は INVAL。初回の req->surface=NULL では固定機は対象 mode の固定枠、GF は適合する home を優先し、他は対象 head/寸法の scan V を非公開で予約する。next.scan は prepare が選定する候補、observe の actual が確定値。CUI 初回／別装置／別 mode は K0 が prepare_old で旧側 tx を作り、旧 scan・ctx を保持し、確定画素・色・route・復帰像を旧停止前に採取する。初回の旧側は K0 の CUI 復帰情報を使う。新側は別の tx で prepare→bind_screen→仮所有→必要な旧停止・新始動→issue 一回→observe と進める。始動が mode を設定する提供者はその設定自体を issue として result を渡す。全物理操作の started を累積する。現表示が対象と一致すると確認できる場合だけ発行を省く。新 view と旧 pin は公開まで別保持。front_rows(read)→帯→新 D の rows(write)、初期色適用後に K0 が grant を公開する。失敗時は §2.5。 enter は選択 route の mask、mode_set は caller の mask、flip は現 route と caller の flags を req に固定し prepare/issue/observe で共有する。prepare の成功出口で提供者が私有 pending_bind[head]=tx を設定し、B の bind_screen(provider,head,mode,&tmp) は予約した candidate と mode を照合して ctx を構成する。bind_screen は成功・失敗とも復帰前に slot を NULL に戻し、bind 前の中止では release が解除する。
部品 ABI、loader の検査、解除・公開点は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5。登録交代時は同表 S-Q-2・S-F-4・S-R-5 の「確定」を適用する。GF の v1/v2 コピーと provider 一式は候補専用領域に作る。旧 be が指す gf_v2_kcopy への先行代入を除く。候補 adapter の heap/caps と activate を準備し、旧 shutdown/detach は K0 の切替だけが行う。表検証後の準備失敗は候補だけを破棄する。tools/module_schema.py に draw_bind.h を登録する。既存 v2 の mode_set/flip/flip_done は packed の issue/observe と装置本体を共有する。
新設 struct packed_aliases { struct gfx2_surf *display,*client,*draw; }; HAL は3 slot を非公開で予約し、DISPLAY/CLIENT に raw view と従来 usage、DRAW に tmp.draw と ALIAS のみ（SCANOUT/V1 を除外）を設定。screen_surface は現 binding の該当 role だけを返す。raw mode/flip は DRAW を INVAL。HeadInfo は通常 GF V が scan ならその通常 sid、固定 scan/home は公開 DISPLAY sid。SHADOW の raw DISPLAY が CLIENT を指す時は内部 scan.view で物理宛先を解決する。GF は予約 id/gen で装置 hold、HAL は通常面 pin を別保持。of_fb の要求 S は全面コピー完了まで借用する。公開切替で旧3 alias を失効→旧 scan/hold と fence 退役→pin/装置予約/ctx 解放。通常要求 sid の世代・owner は維持し、通常 free は scan 使用中 BUSY、退役後は本人が行う。仮 alias の失敗は slot を取り消し、pin の解放は停止確認後に限る。 head の現 scan と退役待ち scan が各々 packed_scan の pin・予約 id/gen・hold を所有する。scan_sid は HeadInfo の公開値だけに使い、sys/hal/gfx/v2/surface.c（gfx2_scan_ref_get・gfx2_scan_ref_swap） と sys/hal/gfx/v2/display.c（gfx2_flip_poll・gfx2_head_detach） の退役・detach、および poll は保存した内部 scan を直接外す。通常面なら実 pin の scan_ref、固定面なら提供者予約を各1回解く。SHADOW の CLIENT alias に物理参照を足さない。
check_native の rc=0 で how が HW/SW の場合だけ run_native へ進む。NOSUPPORT の実命令は発行前 NOSYS。run_native の成功時は書いた密な矩形または疎な行区間を native_changes.rect へ渡し、読取り・全透過は通知0。戻り時には同期完了している。再送は [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-3・S-Q-2。

display_fmt と transfer_fmt は packed では同形式。write=0 は DRAW→帯、1 は帯→DRAW。幅×cpp バイトを各行で扱い、呼出側 pitch と実面 pitch は独立。面の範囲、最終行の末尾、整列・CPU 可視性、VA 長を発行前に検査し、符号や積の桁あふれで範囲を広げない。空交差は I/O 0。rows は caller の帯を保持せず同期完了する。非同期 HW を使う通常 submit は従来の emit/kick/fence に渡す。

|装置・mode|描画元（GET/PUT）|確定画像と選択 front|使える通常面・確定手段|
|---|---|---|---|
|PEGC head 0 INDEX8|独立 S shadow|選択済み線形窓の確定画素|通常 S。同期先を bind して行ごとに shadow→選択窓。未登録・失効時は成功を返さない。|
|Cirrus head 0 INDEX8|旧 CLIENT と非重複の私有 V（再結線時は S 可）|可視 VIS V、offset 0|通常 S。D の密な素塗り/同面 COPY だけ合致時 BLT、rows は非表示窓。確定は非表示→可視の交差 BLT→idle。発行前に BLT 不適合なら検証済み CPU 各行転送。|
|Trident head 0 SHADOW、I/565/XRGB|独立 S|device.mode.display の V|通常 S。D と表示の pitch/base を別々に使う。DIRECT は現在の raw front と独立した同形式の非表示 V または S を bind。|
|GF RAM、enabled head ごとの I/565/XRGB|独立 S（RAM 描画用）|その head の実 scan、home off=0 または予約 V|S/V/G。off=0 は検証済み CPU 窓＋同期、予約 V は HOSTDATA→fence。幅・cpp・src/dst pitch は実 mode から得る。head 1 に head 0 の選択先を使わない。|
|GF DIRECT、同形式|独立した D=V 優先、S 代替|raw DISPLAY=現 front、raw CLIENT は従来の意味|選択 front 全体を同期で D に初期化。D の非可視 V と front V は適合時 COPY、S は PUT。GET は常に D。|
|of_fb head 0、firmware INDEX8|独立 S shadow|saved は確定番号、物理 FB は固定 CLUT の索引|通常 S。saved の論理 pitch は幅。物理 pitch と origin は表示側だけに適用。同期全面コピーの flip は SW。|

旧 gfx_*・raw CLIENT/DISPLAY は従来の backing と確定経路を使用。SHADOW の両 alias が同じ CLIENT を指しても D と重ならない。各 present はそれぞれの元から確定先だけを更新し、相手の未確定内容を保存する。Cirrus は VIS・旧 CLIENT・pattern と別の VRAM 範囲を予約し、通常 bind の確保不能は NOSPC。旧 D を残す再結線では新 D に一時 S を予約し、S→VIS は CPU 行転送。旧 V の退役後もその binding の S を使える。GF と Trident の DIRECT では次の代替がある。

V の候補は同形式 PUT/GET 双方向、非可視、front/hold/DMA 予約と非重複の全条件を満たす時に採用。不足／事前不適合なら S を試す。S も確保不能なら NOSPC。装置故障は IO。通常面の V/G 能力を装置私有の CLIENT V から推定しない。

|列挙・既定（enter 0）|mode_set / flip の要求面と実 scan|
|---|---|
|PEGC・Cirrus、既定表0＝公開 ID 1、固定640×480 INDEX8|scan_pool=0。同じ固定 mode と現表示用 sid の組だけを受け、設置済み窓／VIS を選ぶ。別面への再配置・raw flip は NOSYS。旧 set_mode=NULL を呼ばない。|
|Trident、検出後の default_mode が指す hw_mode|scan_pool=0。対応 mode は§2.5 の仮配置を発行した後の mode.display。現表示の alias で固定 scan の選択を要求する。任意 sid の差替え・物理 flip は NOSYS。サイズ検査は選ぶ mode の実面で行う。|
|GF RAM/DIRECT、head の route に属す preferred_mode_id|要求の適合 V を pin して物理 base/pitch を照合。home は head 0 の保持済み route/mode/front を照合する。head 1 は自 head の予約 V。|
|of_fb、固定 ID 1、firmware 寸法|適合 S は全面置換の入力。mode_set と flags=0 の flip が saved を更新し、実 scan は固定 FB。入力 sid を物理 scan の alias として公開しない。|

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
connector/head 不正・block>255 は先に INVAL。sys/hal/gfx/v2/enum.c（gfx2_connector_edid） は block 0 の無能力を先に分け、128 B の一時出力を成功時だけ転記。GF wait/flip は channel running・epoch 一致・ready・heads/wanted_heads の該当 bit・head enabled・DPMS ON を検査する。OFF/無効な表示への要求は発行前 NOSYS、現世代の channel 故障は IO、seen と公開 scan は失敗時不変（復元時の alias 世代は §2.5）。 GF は route/接続世代ごとに最後の有効な検出 block 数を保持し、独立した sense の valid→切断、DCB route の再構成（connector/i2c/type/head_mask の変更）、adapter の detach/reprobe で世代を替えて破棄。sys/dev/video/geforce/gf_v2_enum.c（gf_v2_enum_conn） の一時 DDC 障害で初期値 digital OFF や DPMS OFF を切断証拠にせず、独立 sense のない DVI では DDC 失敗時 status=UNKNOWN・既知範囲保持とし、既知 block の今回の失敗は IO。新世代は有効な base EDID の取得成功で block 数を再設定する。HAL は enabled かつ同じ adapter_gen/head の公開 binding にだけ mode/scan を反映し、無効 head は scanout_sid=0。

走査形式は [境目の表 v4](GFX_LIB2_SHARED.md) の S-H-1。実面入口は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1・S-C-1。T を選べる GX は同期 READBACK→整数 SW→HOSTDATA とし、rows の中から T を呼ばない。
mode_get の scan_pool は GeForce で GFX2_POOL_VRAM、of_fb の固定 INDEX8 mode で GFX2_POOL_SYSMEM。PEGC・Cirrus・Trident は0で現表示 sid を要求する。専有4面も0を返し、fmt=0 で識別する（S-H-2、PM 決定 2026-12-05）。

### 2.3　詳細3に渡す適合境界

- Trident の旧フックを再使用できるのは INDEX8・GE 初期化済み・対応 feature・実 src/dst がその CLIENT と同一 base/pitch/形式の場合。非表示 D に HW を結線する場合は面引数付き低層へ渡し、byte pitch、off/pitch を加えた終端座標、領域所有と実 mode cpp を副作用前に検査する。SHADOW S は GE 対象外。565/XRGB や色鍵 COPY/LINE/mono pattern は低層単独で now_hw としない。詳細3の操作、色鍵の向き、線端、pattern 位相、mask の照合と実面 dispatch が通った入力だけ加える。
- GF の通常 V は scan の3形式と通常 ARGB の対応入力だけ。G→V/V→G は同形式の素 COPY（ROP=0xcc、鍵・filter・pattern・alpha なし）に限り、DMA handle、双方の offset/bytes/pitch、行幅、行数を check と emit で共有。G→G はこの HW 路なし。S は CPU、S→V は HOSTDATA、V→S は READBACK。G と帯との転送は本人 AS の同期 CPU access が可能ならその mapping、ほかは予約 V を介す。帯→V→G、G→V→帯の各辺で前の fence を待つ。片方向だけ可能な V を GX の再利用面に選ばない。
- GF の V→V COPY は同形式・範囲・重なり方向を事前判定。STRETCH は sys/dev/video/geforce/accel_scale.c（gf3_scale_emit） の形式と DMA 重複条件を満たし、詳細4の filter/端の厳密性が立つ時だけ。mask 固定の通常 fill/copy を拡張 MASKED_ROP の任意 mask に使わない。GF の最初の状態設定後に拒否された場合を詳細3の発行境界試験に渡す。

lock/map、staging V を介す帯転送でも [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1 を入口で適用する。
GF の純粋判定 gf_plan(ctx,ex,how) は check_actual と emit の両方から呼び、HAL/check_op.c は負 rc を保持する。部分発行・完了・再送は [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1〜5・S-Q-2、DIRECT 束は [境目の表 v4](GFX_LIB2_SHARED.md) の S-I-6。停止・隔離に入った束は末尾 kick を省き、健全な発行前拒否で prefix を送る場合を分ける。§5 で GF の ring 公開を数える。
Trident 新設 int tri_transfer(struct trident_device *d,const struct tri_surface *src,u8 *src_ram,const struct tri_surface *dst,u8 *dst_ram,const struct gfx2_rect *r,u32 end)。RAM は実ポインタ、V は off/bytes。両 pitch/cpp、decode・mapping 範囲を全行事前検査→新設 tri_packed_sync(d,end)→V 読出しは明示 src.off の aligned read32 で端 lane を抜く→帯→dst.off/pitch 用 sync target の write_rows・flush/readback 完了。SHADOW 既定の read を front 読出しに使わない。V 事前不適合時は S に読み、present は同じ S→V。発行後故障で S に切り替えない。 GE 発行後にも同じ end で idle を待つ。sys/dev/video/trident/accel.c（ge_poll・tri_sync） の BUSY 持続時に status をクリアしても結果は IO。期限到達で完了不明なら D 隔離／front 復元に渡す。

### 2.4　部分確定と窓コピー

新設の binding ごとに実画素の dirty を bitset（1 bit/画素、bind 時予約）で持つ。HAL が native_changes.rect の成功通知を反映。失敗時の通知は破棄し、既知の旧 dirty を保つ。実書込み不明ならその DRAW を隔離。実装は呼出し中の通知を一時 bitset に記録して成功時 OR、既存 dirty と混同しない。DRAW を含む命令は同期経路限定。sys/hal/gfx/v2/submit.c（surface） と sys/hal/gfx/v2/lock.c（gfx2_lock・gfx2_unlock） の汎用 ALIAS 分岐より前に role=DRAW を分ける。GET/PUT は D の rows、RW/DISCARD lock は NOSYS。READONLY は D→読取専用 snapshot、unlock は写像解除だけ。raw は元の lock 経路。
|HAL の入口・検査|同期実行と dirty の反映点|
|---|---|
|実面 check_native が HW/SW|HAL は ex->src/dst 各々の role/head/gen から binding または通常 view を解決。dst が DRAW なら dst.ctx、src だけ DRAW なら src.ctx で B を呼び、実装が ex の両面を扱える場合だけ native。成功通知は宛先座標で、宛先 DRAW にだけ dirty を反映。|
|検証済み HOSTDATA／READBACK|int rows(ctx,write,r,p,pitch)。成功 PUT は clip 済み密な r を OR、GET は更新0。|
|共通 SW|新設 packed_sw(src_binding,dst_binding,ex,changed)。通常面は sv/dv、各 DRAW は自分の rows を読む／書く。同一 backing の重複 COPY で dy>sy は下から、他は上から行を処理し、横重複は書く前に元行全体を帯へ読む。単純な行順で保てない演算は必要な元範囲を最初に退避。D→S は S にだけ書き、D の通知0。D 宛は実 store 区間だけ通知。|
|画面の許可|新設 session_access(caller,adapter,head,op)。GX は所有 handle のみ mode/flip/leave、借用 GX は許可された描画操作のみ。同一 app でもここで切替を BUSY。HAL は raw mode/flip、screen lookup、画面 alias の submit/lock/PUT、raw/draw present、raw dpms、gamma、palette（全対象 head を先に照合）、cursor_image/move/show、WM palette_replace、画面を変える extended/overlay、旧 gfx_* の全書込み（画面への unlock 書戻しを含む）を装置 dispatch・LUT/cache 更新前に [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1 の呼び手、adapter_gen、現 head と active grant で照合。通常 sid が現 scan と backing を共有する書込みにも適用。仮所有中は BUSY、旧 void thunk は拒否処理で終了。K0 の復元は非公開 tx で行う。|
Cirrus の事前 idle 失敗は未発行 IO、最初の BLT 状態書込み以後の idle 失敗は発行後 IO。sys/dev/video/cirrus/wab_cirrus.c（wab_cirrus_copy） の同じ −1 を呼出側で推測せず、BLT 本体が段階を区別して返す。全経路とも発行前不適合 NOSYS は不変、事前故障 IO は停止・故障処理（CPU 再送なし）。途中 IO で D が部分更新または範囲不明なら隔離し確定を拒否。停止を確認し、装置を再初期化して旧確定表示を復元後、確定正本から新 D を bind し再描画を要求する。front 転送途中 IO は既完了区間だけ clean、失敗区間以降は dirty を保持し受付停止。発行前に確保した区間の旧確定画素を保存して転送し、次段の保持条件に従って区間または全面を復元・再提示してから再試行可。復元不能は隔離・emergency CUI。

```c
struct front_undo { struct gfx2_rect span; u8 *old; bool started, pending; };
rc = packed_save_span(b, span, work_end); if (rc) return rc; /* undo.started=false に初期化、退避失敗は発行0 */
rc = packed_present_until(b, span, work_end, &b->undo.started); /* 最初の装置副作用／saved store の点で記録 */
if (rc && b->undo.started) { b->undo.pending = true; return packed_recover_span(b, rc, end); }
if (rc) return rc; packed_clean(b, &span); /* 未発行時は dirty を保持、復元書込み0 */
```

各 span は1行とし、同じ x 範囲の隣接行も行ごとに完了・復元を判定する。dirty が空なら転送0。present 前に DRAW の writer fence と front の先行参照を同期する。穴には raw front で変更した画素を含み得る。退避時は選択した実 scan、of_fb だけは saved の論理番号を読む。下絵を保持する詳細5には成功区間だけを反映し、cursor/overlay 合成中は保持された確定下絵を復帰元に用いる。 packed_recover_span は受付停止→提供者私有 quiesce_front(tx,scan,end) で writer 完了・同じ base/pitch/route・色・他の全画素保持を確認→退避 span を元の scan に front_rows(write)→提示完了確認で pending を解除し元の rc を返す。次回の入口は pending を検査し、旧 span の回復完了前に退避帯を再利用しない。完了不能なら隔離、以後の present は IO。復元による clean は0。 of_fb は同期 CPU store の復帰を静止点にし、同じ saved・origin・OSRI・写像で再提示する。shutdown/enter は saved を解放／消去するので区間復元から呼ばない。装置が同一 front の保持を保証できない経路では、present の最初の書込み前に K0 が全面の確定画像・mode/route・色を退避し、各成功 span の確定値で退避像も更新する。退避不能なら発行前に失敗。故障時は停止確認→同じ scan を再始動→更新済み全面像（raw 画素・成功済み行を含む）と色を復元→確認。物理切替を伴えば新 alias で再公開し D/残 dirty を保持する。保持・復元を証明できなければ隔離する。 通常 present で区間復元を選ぶのは同期 CPU 経路の PEGC と of_fb。Cirrus・Trident・GF は装置停止・再始動を要し得るため、最初の転送前に全面を予約する。

of_fb の各行は clip 済み [x,right) の番号だけ saved に写す。物理行を (row−origin+height)%height とし、保護行は書込み0。OSRI 表示中の保護行直下 400 行の [0,640) を除外する。物理語は [x&~3,(right+3)&~3) について各 lane を更新済み saved から写像し、保護対象 lane は現物を保持。端 padding は触らない。PPC のメモリ順に4 byteを組み、ホストの u32 シフト順に依存しない。origin 変更・OSRI 解除・色変更は saved を再提示する。新しい確定番号は隠れている間も保存する。 初回 packed bind から解除まで osri_transfer(pixels=NULL) は packed binding の saved を transfer(NULL,…) で再提示する。external_scanout が0でも shadow から saved を更新しない（sys/dev/video/of_fb/of_fb_osri.inc（osri_transfer））。

窓 COPY は [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-2（末尾「確定」を含む）。装置担当は src/dst を対で clip し、形式変換を要する帯は詳細3の整数変換を通して D の rows に渡す。

### 2.5　全 packed 提供者の enter・公開 mode_set・flip の順序

|局面|保持と公開条件|
|---|---|
|enter|§2.1 の K0 が旧 provider/scan（初回は CUI）、新 provider/head/mode と候補 scan を受け、非公開で初期物理設定と bind を統括する。初回失敗は端末復帰・grant なし、親からの取得失敗は下表の旧表示へ戻る。|
|切替準備|予約・退出・親退避は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2〜4。旧 scan・D・要求新 scan と backing が重なる alias／通常面の lock と先行参照を検査し、旧確定画素は raw 更新を含めて採取する。|
|固定面・Trident の準備|Cirrus の同一 provider/head/mode/front/所有・grant の mode 再指定は同期と適合確認後に成功0。再配置・新 D・alias 更新は0、dirty 保持。所有移行等で再結線が必要なら旧 D を pin し新 S に初期化する。Trident は新設 tri_layout_prepare(d,mode,old,&layout) で cpp/pitch・固定表示枠・CLIENT・D・pattern の予約を計算。自 tx の旧 DISPLAY・CLIENT・D・pattern は重複の退避対象とし、他の生存診断面は BUSY。固定枠と重なる旧内容は発行前に RAM に退避し、旧 D の予約は保持する。新 D は必要なら S。sys/dev/video/trident/resources.c（configure） 以下の configure を非公開 layout の検証・予約と commit に分け、旧 ledger slot/lease と allocator の block リストを保持。旧 CLIENT の未確定値（SHADOW RAM も含む）と pattern・D・確定 front のうち上書きされる各 backing を別々に退避し、同一実範囲だけ共有する。issue は layout 指定で mode・route・frame・同期窓を設定。旧 HW 退役を確認し、成功公開時に新 layout の採用と旧 lease の取消しを完了する。途中失敗は発行停止を確認し、旧配置・窓・画素・色を戻してから仮 layout を解く。旧 D と新固定枠が衝突する場合は旧 D 全体を S に退避してから設定し、復元時は旧枠へ書き戻す。|
|発行～着地|仮所有にして grant、raw/描画を閉じる（BUSY）。mode_set/flip 発行→内部 poll で base と必要な vblank 完了を期限まで確認。旧・新 scan の参照を pin。内部 pending は公開しない。|
|成功|着地した head の確定正本全体を新 D に同期初期化し、対象 head の色を適用→転送 fence 待ち→新 scan/DRAW sid、mode、grant、空 dirty をまとめて公開。旧 alias を失効し、HW 参照解除後に旧資源を回収。|
|未着地・無変更を確認|旧停止なし・新始動の変更なしを K0 が確認した上で、（new_issue.started=false または新装置が物理状態への変更なしを証明）を満たし、pending を解消し今後遅れて着地しないことを確認。旧表示と旧参照のまま旧 grant/sid を再開。期限切れは TIMEOUT(-19)、それ以外は原因 rc。|
|着地後の読出し・色適用失敗／着地不明|受付を閉じたまま drain/停止→保持した旧 scan/route を物理再 bind→旧確定画素と色を同期復元→旧 D/dirty を新 sid で再公開。期限切れで復元済みなら TIMEOUT、装置故障なら IO。旧 sid は STALE。旧表示の復帰不能なら IO・隔離・K0 emergency CUI。停止未確認の V/G/AS は保持。|

Trident の core と module は次の仮配置を trident.h で共有する。core は reserve 成功時だけ view を返し、ticket が RAM と窓の寿命を publish/discard まで保持する。
```c
struct tri_layout_view {
    u8 *client;
    struct tri_surface display, client_surface;
    struct { volatile u8 *base; u32 pitch, bytes; } sync;
};
int reserve_layout(const struct tri_mode *mode,u32 bytes,struct tri_layout_ticket **ticket,struct tri_layout_view *view);
void publish_layout(struct tri_layout_ticket *ticket);
void discard_layout(struct tri_layout_ticket *ticket);
```
module は候補 allocator の固定枠を view.display/client_surface から作り、issue・CLIENT 初期化・同期読戻しには tx が保持する候補 view を渡す。復帰には旧 tx の旧 CLIENT・面・窓を渡す。core は reserve 時に対象 lease の token/sid/gen/count と解除可能な文脈を検証する。着地・初期化成功後の閉 grant 内で publish が検証済み lease を外し、mode 復元は K0 tx が所有する。この解除で restore_on_leave hook を呼ばず、通常の release は従来の hook を使う。ledger・allocator・sync を揃えてから grant を開く。discard は旧 lease と公開窓を保持する。
旧停止は旧 set の stop(old_tx)、新始動は新 set の start(new_tx)、未完の新側を止める時は同じ新 set の stop(new_tx) を各期限・結果付きで呼ぶ。各操作の started は [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-5 の開始出力を使う。completed は当該停止／始動の確認。始動が mode 発行を兼ねるときは mode_result を issue の結果に使い、二重発行を省く。旧停止途中 IO と新始動後の未発行拒否はいずれも旧側の復帰確認を要する。停止途中なら旧 tx で静止を確認してから再始動し、確認不能なら閉 grant・隔離で IO を返す。新側の副作用を止めて遅延着地の消滅を確認し、旧 set の restore(old_tx) または CUI 復帰を一度実施する。旧 scan/route・確定画素・色の一致後に旧 D/dirty を新 sid で開く。旧 of_fb の saved は旧 tx の復帰像に含め、停止による解放後も論理番号を再提示できる。
新設私有口 rows_until(ctx,write,r,p,pitch,end)、lut_until(provider,head,rgb,end)。B の rows/present と通常入口は同じ本体を呼び、切替・復元は tx の期限を直接渡す。GF 停止の独自1秒を廃し、quiesce の各 fence／停止待ち直前に残時間を再計算する。CPU 行と LUT 各 entry の前後、MMIO poll・再始動でも同じ期限を検査し、残時間0なら次の I/O を開始しない。復元予算を使い切れば IO、grant 失効・未退役資源隔離、K0 emergency CUI。 GF RAM/DIRECT は base＋要求 vblank、固定 PEGC/Cirrus は現 mode/窓、Trident は再設定後の実 display、of_fb は全面 saved 置換・物理再提示の同期完了を NEW_SCAN の証拠にする。再結線の成功で新 binding 公開・旧 alias 失効。固定面の不適合は発行0。of_fb は切替前に saved、origin、保護行、OSRI 表示状態と再提示元、色写像を保持。巻戻しで提示状態と saved を戻して同じ保護条件で再表示し、隠れた番号を保持する。 入口で単調時刻 t と予算 B（flip は有効 timeout、mode は既存 1000000 µs）を一度採る。終了=t+B、通常作業期限=t+B/2、発行期限=t+B/4。準備・発行は第1期限、observe・色・D 初期化は第2期限、停止・巻戻しは終了まで。started/land/restored は rc が負でも有効。初期値は false/OLD_FINAL/false、[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-5 の開始点で着地を UNKNOWN_SCAN とし、保留登録時は WAITING とする。各低層へ同じ絶対期限（相対引数なら残時間）を渡し、再 poll で延長しない。予算不足は発行前 TIMEOUT。同期 CPU 行ループも期限を検査。 observe の WAITING/rc=0 は hold 生存中だけ再観測。issue の restored は mode/route/base の低層復元を示し、画素と LUT の検査は HAL に残る。NEW_SCAN/0 は必要な base・vblank 確定、OLD_FINAL は旧 base と hold 消滅・後発着地不可を確認した状態（失敗原因 rc、期限なら TIMEOUT）。旧 base だけなら WAITING。UNKNOWN_SCAN は確認故障 IO または期限 TIMEOUT、drain/復元へ進む。NOSYS 完了を成功とする sys/hal/gfx/v2/display.c（gfx2_flip_poll） を除去する。未発行 NOSYS は拒否、発行後の観測 NOSYS は UNKNOWN_SCAN/IO。退出は [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2〜3。 GF は change_begin/end と flip に同表 S-F-5 を接続する。旧新 base 同値でも要求後の vblank と hold 退役を確認するまで WAITING。部分発行の IO は UNKNOWN_SCAN。低層が旧 mode/route/base を復元し遅延発行を取消した場合だけ restored=true,OLD_FINAL。同一 endpoint の復帰が確認済みなら HAL は再度 mode を発行せず旧画素・色を確認／復元し、新 sid で再公開する。
GF 私有 change_begin(c,issue_end,restore_end)、change_end(c,rc,issue_end,restore_end)、tx_restore(c,restore_end)、restart_until(c,end)、flip_done_until(c,head,observe_end,&retired) に変更。transaction.c の復元・stage.h の待ち・gf_v2_display.c の観測から stage_deadline の新規採番を外し、encoder/CRTC/LUT/再始動へ現在の段の end を渡す。予算は単調 u32 時刻の符号付き差が有効な半周期未満とし、各待ち直前に left=(i32)(end-now)、left<=0 なら TIMEOUT、相対待ちには left のみを渡す。時計故障は IO。復元に入る時も入口で記録した restore_end を使う。 packed 切替の期限を script 後・CRTC owner 復帰まで引き継ぐ。gf4_tmds_load は ROM script 復帰直後の FP_TG 読取りと、出口の FP_OWNER 書込みの前にも期限を検査する。

### 2.6　色表と DAC

|scan|N、lease_mask/first/count|入力・読戻し・更新先|
|---|---|---|
|PEGC/GF INDEX8|256、0/16/240|RGB888、M=255。GF は enabled INDEX8 head 全部に同じ更新を完了させる。|
|Cirrus/Trident INDEX8|256、0/16/240|M=63。RGB888 各成分 c を q=(c*M+127)/255 に一度だけ丸め、DAC に q を書く。論理表は (q*255+M/2)/M。|
|of_fb INDEX8|256、0/16/240|要求 RGB888 を保存し palette_get で返す。実効 RGB は固定 CLUT 上の二乗距離最小、同距離は最小索引。GET は番号。確定済み saved だけを再写像。|
|565/XRGB|0、0/0/0|物理 palette/lease の非空更新は NOSYS。GX 通常 INDEX8 の既定論理256色は先頭16色=既定 RGB444×17、残り黒。|

色数照会は段0 A slot356 の first=count=0、rgb=NULL で N を返す。enter で提供者が初期化した全色を session/head に取り込む。新設の session 更新に raw gfx2_palette、WM palette_replace、移行中の旧 slot 88/174 を接続し、旧89は同表を最近 RGB444 に戻す。旧入力のみ ×17。owner/grant→全範囲/値検証→旧表と旧 lease 退避→旧 lease 復元分と新 lease 適用分の和集合を全対象 head に適用→成功時のみ表・lease・通知を確定。途中失敗は適用済みの head/区間と部分適用し得る失敗区間を旧色に戻す。GF の物理復元単位は次段落の全 LUT。復元不能なら隔離して IO。旧 void の失敗は旧論理表のまま故障を通知し、成功通知0。GF 内部の palette cache も成功と同時に公開する。

§2.1 の palette_snapshot/apply が初期値と更新を受け渡す。PEGC/Cirrus は初期化と以降の DAC 書込み成功値を全256色記録、Trident は d->dac の6 bit を展開、GF INDEX8 は各 head の有効 palette、of_fb は初期恒等写像時の firmware CLUT と以降の要求 RGB を保持する。head 単位に session 表・lease 前の元表を保存。A→B は A の元色まで一旦戻した像に B を重ね、返却は B と A が重なる位置も元表に戻す。 INDEX8→TrueColor は旧 INDEX 表と lease 前の色を控え N=0・lease=空を公開。INDEX8 に戻る際は保存した lease 前の全色（初回は provider の初期全色）を適用して N=256、空 lease で再開。INDEX8 同士の切替は同じ session の有効表を引継ぐ。親復帰は親の旧表と lease を復元する。 GF は mode 発行前（sys/dev/video/geforce/display/modeset.c（ms_row） の内蔵 LUT 書込みより前）、色だけの操作でも最初の apply 前に全対象 head の DAC/LUT と home・g->pal/pal_set を退避。sys/dev/video/geforce/display/gamma.c（gf4_palette_set） の先行 shadow 更新を一時値に移す。mode 着地後に一部 head の色が失敗した場合は失敗 head も含めて旧 mode/route、画素、書込みを試みた各 head の全256 entry を次の私有保存像から復元し、装置 cache/home と session/lease を旧値で公開する。home 復帰も全色完了まで home.valid を保持。復元不能 IO は grant を開かない。 短い論理更新も物理は256 entry を送るため、失敗位置が lease 外でも同じ全色復元を行う。TrueColor 化は対象 head だけ N=0、他の enabled INDEX8 head の有効表・lease・DAC を維持し、共有設定で触れたらその head 固有の表を再適用してから公開する。
GF 私有 struct gf_color_undo は affected mask と各対象 head の旧 gf4_head_image（mode、enabled、palette[768]、gamma[3][256] の u16 全値、lut_dirty）、旧 home と g->pal/pal_set を保持。tx の prepare で gf_color_save(ctx,mask,&undo)、旧 mode/route の復帰後に gf_color_restore(ctx,&undo,end) を呼ぶ。各 head の保存像から旧 INDEX8 は palette の各 byte、旧 TrueColor は各 gamma の上位8 bit を gf4_lut_load の期限付き本体に送り、全対象完了後に16 bit の影・cache・home を戻す。汎用 RGB888 snapshot/apply は INDEX 色の受渡しだけに使う。

## 3　部品の大きさの見積もり

共通の bind・確定・切替は K1c 全体枠の text/rodata +3〜6 KiB、各提供者 +1〜2 KiB を設計予算とする（未実測）。GF/Cirrus/Trident は各装置の module、PEGC は x86、of_fb は PPC に入る。全画面の静的配列を kernel・MINIMAL・kdebug.bin に置かない。
動的 RAM は head ごとに D=draw_pitch×height（旧 CLIENT と別領域）、dirty と通知一時領域は合計 2×ceil(width×height/8) B。640×480 INDEX8、pitch=640 の独立 D は 300 KiB、2枚の bitset は 75 KiB。色表は1表1 KiB 以下。通常 present の区間復元は width×cpp B。全面復元はこれに width×height×cpp B と mode/route・対象 head の色の保存像を加える。640×480 INDEX8 で画素 300 KiB、XRGB8888 で 1200 KiB。全 mode 切替用には旧 front 全体の packed 画素、旧/新 D の同時保持、一行の転送帯は切替前に必要量を計算して予約。of_fb の saved は既存 width×height B を使う。kernel 圧縮像508 KiB、FD 空き64 KiB以上、kdebug.bin image/mem 各256 KiBの既存条件を実装段で確認する。 Cirrus 1 MiB は VIS・CLIENT・D で 921600 B＋pattern。再設定で4枚目の V（合計1228800 B）を要求せず、再結線時の新 S に RAM 307200 B を見込む。

## 4　ファイルと段の分け方

各行の新設 .c は同じ段で build/sources/ownership.mk と対象実行集合に登録。共通は build/sources/common.mk と order.mk、PEGC は PC-98 の列、of_fb は build/platform/powermac.mk、装置は build/{cirrus,trident,geforce}-module.mk と対応組込集合。既存ファイルには入口・状態所有に必要な変更だけを入れる。行数は概算。

|段（各0.5〜1日単位）|新設ファイル・担当機能|既存の接続点と変更目安|
|---|---|---|
|詳細2の最初の段|§5「順序 + host の fixture の試験」の fixture と変異だけ。|模擬 endpoint・時計・窓・装置発行の履歴で期待を検証する。穴が見えた行を直してから製品段に進む。|
|K0、詳細1/2/8共通|段0の ABI/表検査。両 CPU の探針と製品包装は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1〜2。|段0 確定時の申し送りに従い、実 calls/returns が一致してから後続を開始する。|
|K1c bind（K0後、詳細1と共通）|HAL/draw_bind.c 約100行、head に結ぶ native 表と D の生存管理。|HAL/backend_reg.c、enum.c、modeset.c、v1_bridge.c、surface.c 各10〜35行。表検査、初回/公開 bind、役割の解決。|
|K1c 確定|HAL/draw_present.c 約120行、正確な dirty と同期 present。|HAL/check_op.c、submit.c、display.c、fence.c 各10〜45行。実面判定、通知、失敗 fence を接続。|
|K1c 切替|HAL/draw_rebind.c 約140行、旧/新予約と最終 rc。|HAL/display.c、modeset.c 各15〜35行。同ファイルの接続は bind・確定の後。|
|K1b PEGC|P/pegc_draw.c 約75行、shadow/同期窓。|P/pegc_v2.c、backend_pegc.c、backend_pegc_present.inc 各5〜20行。status 付き部分転送、RGB888。|
|K1b Cirrus|C/cirrus_draw.c 約110行、私有非表示 V と同期 BLT。|C/backend_cirrus.c、wab_cirrus.c、cirrus_body.c の entry/export、cirrus_module.c 各10〜30行。旧 void hook と新同期口は同じ装置処理から結果を得る。|
|K1b Trident|T/trident_draw.c 約125行、SHADOW/DIRECT の面解決と明示面 GE。|T/backend_trident.c、present.c、accel.c、palette.c、resources.c、trident_body.c の entry/export、trident_module.c 各10〜30行。GE 事前検査を実行と共有。|
|K1b of_fb|O/of_fb_draw.c 約65行、rows/確定の native 表。|O/backend_of_fb.c 約45行で saved と整列語の更新、of_fb_osri.inc、of_fb_v2.c と sys/platform/powermac/display_provider.c 各10行で登録。|
|K1b GF 転送|G/gf_draw_transfer.c 約130行、S/V/G と head 指定 front。|G/backend_geforce.c、gf_v2_ops.c、accel_copy.c、accel_scale.c 各10〜35行、check/emit の適合判定を共用。|
|K1b GF 表示・寿命（転送後）|G/gf_draw_bind.c 約100行、着地・復元用の実面を提供。|G/gf_v2_display.c 約45行、gf_v2_fence.c、gf_v2_life.c、gf_v2_enum.c、display/{flip,modeset,gamma}.c、geforce_body.c の entry/export、geforce_module.c 各10〜25行。通常表と module 候補の結線を同段に置く。|
|K1c 色・窓（K1c-確定）|window_copy.c、session_palette.c と旧色入口への共通接続は詳細1が一度実装する（S-C-3）。|詳細2は packed 提供者の色適用・同期 rows、詳細8は WM の BIND/COMMIT と lease/issued の通知を接続。|
|各段の試験|tests/support/fixtures/gfx2/ に操作別 fixture（1機能1本）、tests/gfx/ の runner と tests/registry.toml に同段登録。|各 fixture 約50〜150行。対象装置の段は K1c 後に並行可。共通ファイル変更は先に K1c、最後に両像の統合受入。|

段0の値渡し探針は x86 で NP21/W、PPC で QEMU mac99 を使う。PC-98 は静的/shlib、PowerMac は静的で C→Rust・Rust→C を個別記録する。包装・版は [境目の表 v4](GFX_LIB2_SHARED.md) の S-P-1〜2。
PPC 受入は IDE 有効の mac99 に APM の ext2 HDD を IDE 接続し、RAM root image を渡さず pm_root_boot の HDD 分岐で / を mount する。build/ppc-user.mk で描画ライブラリを静的リンクした探針を同じ root に収録する。

## 5　順序と受入 fixture・変異

### 順序 + host の fixture の試験（最初の実装段）

|順序と注入点|host で照合する結果|落とす変異|
|---|---|---|
|旧 of_fb の saved に同じ物理色の別番号を置く。旧停止の最初の副作用後に IO。別試行では旧停止・新始動成功後に新 issue を未発行拒否。|前者は新始動0、旧側の復元1。後者は新停止→旧復元各1。旧 scan・論理画素・色・dirty 一致。新側の結果から旧 grant を開いた回数0。|activate でも旧停止する、新側の OLD_FINAL を旧復帰に使う。|
|Trident 明示 mode で旧窓と候補窓に別の base/pitch/末尾印。成功と候補初期化失敗を各1回。|成功は候補 CLIENT・候補窓の最終行を読んでから publish。失敗は旧窓・旧 CLIENT の未確定模様と lease を復元。|候補読戻しを公開窓へ、復帰先を候補窓へ変更。|
|最後の DISPLAY lease と restore_on_leave のある Trident で切替成功。|reserve→mode 発行→publish。mode 発行1回、lease 解除1回、従来の復元 hook 0回。|publish で通常 release の復元 hook を発行。|
|GF の発行・復元各々で ROM script から期限直前に戻す。最初の MMIO 前、別試行では CRTC owner 復帰前に時計を期限へ進める。|入口の期限と全発行時刻を照合。期限の再採番0、期限後の MMIO と owner 書込み0。|script 後に now+2秒、owner 復帰を検査前へ移動。|
|GF の成功 prefix→次の fence_emit 故障。対照は成功 prefix→健全な発行前拒否、印が未送信。|停止後の束末尾 kick 0回。対照は prefix を1回送る。戻りと台帳は [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-4〜5・S-I-6・S-Q-2。|停止後も kick、または健全な prefix の kick も省略。|
|GF の別候補表を検証後、activate 準備を失敗させる。次の試行は成功させる。|失敗時は旧 v1/v2 の各欄の値、gen・scan/hold が一致し装置発行0。成功時の登録世代・照会の開閉は [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-5 の「確定」。|旧 kcopy へ先に代入、候補準備で旧 shutdown、別登録で旧 ag を公開。|
|Cirrus・Trident・GF の通常 present で全面退避の予約を失敗させる。|発行0、確定画素と dirty は入力時と一致。成功予約後に第2行で IO の試行では第1行と矩形外の raw 画素も復元。|予約を最初の store の後へ移動、成功行を退避像へ反映しない。|

### 製品接続後の受入

|段・入力順|host／ゲストの合格条件|検出する変異|
|---|---|---|
|固定 packed の mode 設定（PM 決定 2026-12-05）|PEGC・Cirrus・Trident の scan_pool=0。現 head の表示 sid で選択し候補の確保・返却0回。|固定 packed に V の候補を要求。|
|K0 値渡し。GXRect={−3,5,11,17}、GXColor={0,0x81a203f4}、欄29 の window=7、dx=23、dy=−29を上記の各リンク境界へ渡す。|6通りで callee の全フィールド、後続の dx/dy、返り値 −19 が一致。|PPC 静的リンクの C→Rust だけ、次は Rust→C だけをポインタ渡しにし、各片方向の不一致を検出。|
|K1c 各 head/mode を列挙→bind 失敗→成功→detach。|末尾 INVAL、失敗 out の採用0、成功 D が実 head/gen に帰属。drain 完了まで表/ctx が生存。|失敗 out の採用、退役前に module 解放。|
|各 packed 提供者の D に2矩形 PUT→先の矩形 present→残りを GET/present。|先の交差だけが選択 front に現れ、未確定分を D で読める。GF は head と off=0/予約 V、Trident は SHADOW/DIRECT、各対応 cpp で guard/padding も一致。|head 0 固定、cpp=1 固定、古い pitch、dirty 全消去。|
|疎な MONO・同色鍵 COPY→飛ばされた穴の raw DIRECT 色を変更→矩形指定→次の矩形。|離れた実区間だけ確定。穴の raw 色と矩形外の旧 front を保存し、外側の dirty を次回確定。全透過は転送0。|外接矩形化、raw 色を D で上書き。|
|PEGC 同期窓の選択失敗→再 bind、Cirrus BLT の事前不適合→CPU、起動後 idle 失敗。|窓無しで clean しない。CPU は交差のみ。起動後は IO、再送0、D 書込み途中なら D 隔離、VIS 確定途中なら更新済み全面像から復元。|void return を成功扱い、起動後 CPU で再実行。|
|Trident INDEX8/565/XRGB に同座標で異なる base/pitch の面を与えて check→run。|旧 hook は INDEX8 CLIENT 限定。明示面 GE は表 §2.3 の実条件でのみ D に書く。SHADOW と pitch 不適合は SW、front は present 前のまま。|fmt のみで GE、または off/pitch の行補正を省略。|
|of_fb の幅4の語内で x=1,w=1 を確定、未確定の両隣・異 pitch の padding を置く。origin を回して保護行、OSRI の x=639/640 境界をまたぎ、色変更→OSRI 解除。|saved は対象番号だけ更新。保護画素・padding に書込み0。解除後の物理値は最新 saved の最近索引。shadow の隣番号は漏れない。|丸めた幅を saved に複写、origin 前に保護判定、再表示元を shadow に変更。|
|窓 BIND 後、COPY 非対応の D で COMMIT と SCROLL に途中 IO を注入。|異 pitch の帯転送と caller・隔離・再描画を [境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1〜2（確定の補い込み）で照合。|帯幅を pitch に置換、両 op で同じ issued 処理。|
|GF RAM/DIRECT・of_fb の enter と flip/mode の各予約で一つずつ失敗、成功時は着地前・初期読出し中にも受付を試す。|enter 失敗は grant なし、切替前の失敗は旧 sid/grant/画素を維持。仮所有時点の grant が閉じていることを観測。再結線成功時に新 D=新 front 全体、dirty 空、旧画面 alias=STALE、AGAIN 0件。|先に flip、初期化前に grant を開く。|
|flip の期限切れで着地前無変更を確認／着地不明から復元／着地後の読出し IO／旧再 bind 失敗。mode_set にも同じ障害を注入。|無変更は旧 sid、復元は新 sid で旧 scan・色・旧 dirty/D を再現。期限切れ復元済み TIMEOUT、読出し故障 IO、復元不能 IO・emergency CUI。遅延着地なし。|void poll で成功、rollback 時に旧 dirty を消去、未停止の資源を解放。|
|G→V→帯と帯→V→G。両面で offset・pitch を変え、fence 未完の時点で free/stop。|行端・guard を含む byte 一致、範囲外は発行0。最後の fence まで V と G の頁・AS の保持を [境目の表 v4](GFX_LIB2_SHARED.md) の S-O-2〜3 で照合。|双方に dst pitch を使う、最後の fence 前に staging V を返す。|
|GF の最初の HW 命令の状態設定後に失敗し、query/wait と再送を試す。|[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1〜5・S-R-1。|失敗対象 f を捨てる、発行済み op を再送する。|
|GF 無接続/有効 EDID、Trident DDC1、各固定 mode の gamma/DPMS/vblank/flip を照会・要求。|§2.2 の検出・SW 提示・未対応が一致。of_fb の全面 copy は完了後成功、vblank 指定は NOSYS。|固定 head に EDID 合成、SW copy を物理 flip と報告。|
|各 DAC に 0,1,127,128,254,255→GET。離れた旧 lease と新 lease の後半または2台目 head で適用失敗。|§2.6 の論理値・実効色、of_fb 同距離時の最小索引、TrueColor N=0。失敗後は両区間/対象 head の旧色・旧 lease、成功通知0。|8bit を RGB444 経由、後半だけ巻戻し、早期通知。|
|統合ゲスト。両機種とも同じ enter→PUT/GET→部分 present→palette_get→leave。|同じ入力に同じ論理番号・status と CUI 復帰。装置の物理差は §2.2/2.6 と一致。PC-98 の各利用可能提供者と PowerMac の of_fb で確認。未搭載の実機は対象構成を記して持越し。|GET を front 読みに変更、PPC のみ呼び手で色を変換。|

|版1 size=32/36/28、先頭8 B・必要32 B の末端切れ。3部品の実 entry→export→loader→gfx_provider。candidate の異版・短い size・範囲外 callback を各1回。display 表の末尾だけ module 常駐域外|前2件だけ採用、拒否時は旧登録不変。旧 v1/v2/native/provider の組が同一。正常候補だけ一括採用。旧 v1/v2/native/provider/display 全ポインタと active が一致|完全一致に変更、size を読む前の所在検査を省く。版の照合省略、v1 だけ早期登録。display 全体の範囲照合を省略|
|各固定 mode に別 sid、GF RAM の別 head、新 scan に writer fence／lock。GF 通常 V で flip、次に DRAW sid を mode/flip へ。of_fb 通常 S もコピー後に lookup。SHADOW で公開 DISPLAY=RAM CLIENT、内部 scan=別 V を detach|要求不適合は拒否。of_fb は要求 S から saved を更新。未完中は物理発行0、期限切れ旧 grant 維持。通常 sid と世代は同じ。GF scan pin は退役まで、of_fb 入力 pin は同期完了まで。DRAW は INVAL・発行0。V hold/pin だけ1回退役、CLIENT の物理参照操作0|要求 sid を無条件公開、新 scan の待ちを省略。DRAW に SCANOUT を付与、通常 sid を alias と一緒に失効。scan_sid から退役対象を逆引き|
|同じ app の借用 GX の mode/flip、仮所有 callback の raw mode/flip・旧 fill・通常 scan 書込み・lookup・空 present、異なる owner/AS。仮所有 callback から raw DPMS OFF・gamma/ palette 書込み・cursor 3口|借用 GX の切替と仮所有／grant 不一致を BUSY（旧 void は書込み0）。物理・dirty・世代不変。すべて BUSY、電源・LUT・cursor の装置発行0|app ID だけで許可、旧口で grant 省略。raw dispatch を session_access の前に移す|
|各 provider で旧描画→DRAW PUT→raw present→DRAW GET/present、各 role で lock|旧書込みは D に漏れず DRAW の未確定画素も raw 経路に漏れない。RW DRAW=NOSYS、raw は従来値。SW/rows/native の実区間のみ clean|CLIENT 共用、汎用 alias unlock、SW touched を採用|
|異 pitch の D→S と、行ごとに異なる D を右下へ重複 COPY（透過穴あり）|退避元から計算した全画素と guard が一致。前者の D 通知0、後者は宛先実区間だけ|常に dst.ctx で読む、上から走査、穴を通知|
|GF の同一 op で現世代の発行前故障／純粋な不適合／発行後故障、G に本人／別 AS／resident|[境目の表 v4](GFX_LIB2_SHARED.md) の S-C-1・S-R-1・S-F-3〜5。|全 rc を NOSYS に変換、AS 照合を外す。|
|前束で HW 成功、次束が全拒否／SW のみ／emit 内の時計 IO／最初の ring 書込み後 IO。前束だけ HW 成功／同じ束内に HW 成功 prefix 1件、各々次の emit 成功→fence_emit 失敗|[境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1〜5・S-Q-2。|全体 issued を転記、前束の f または prefix の f で失敗対象を上書き。|
|of_fb の同色に写る別番号、OSRI 下の番号を 初回 enter→隠れた番号を present→flip せず解除、別試行で flip→初期化失敗|GET と saved は各番号を区別、origin/OSRI・物理保護域と解除後の番号一致|external_scanout=0 で shadow を再コピー、物理 CLUT 索引から D 再構成|
|GF RAM/DIRECT・of_fb の成功／発行前拒否／復元、旧 base 観測後に遅延着地、poll を繰返す。旧提供者停止成功→別提供者 issue が未発行拒否（親と CUI）|成功だけ新正本を公開、拒否は旧 sid、復元は旧内容で新 sid。絶対終了内、旧 base だけで再開0。新側に残る始動を止め、旧側で復帰1回、親は新 sid と旧画素・dirty・色、端末は CUI|期限の再生成、NOSYS を着地に変更。新側 OLD_FINAL だけで旧 grant を開く|
|同じ base に vblank flip、GF 部分書込み後 IO／change_end 復元済み。時計を進めて停止→旧画素→LUT 途中で最終期限到達。raw mode_set で別 connector mask、raw flip で同一 base の vblank flags、tx_restore 開始直前まで時計を進める|edge 前成功0。部分発行は復元、低層復元済みは mode 二重発行0。期限消尽は IO・閉 grant・pin 隔離、以後 I/O 0。prepare と issue が入口の種別・mask/flags を受け、復元中も当初 end で終了|同 base 即成功、停止で1秒追加、LUT ごとに期限再生成。既定 route 固定、tx_restore 冒頭で期限を再生成|
|D 書込みと front 確定で別々に途中 IO、front は発行前 IO と半書込み IO を分ける。Trident BUSY を固定しリセット書込みのみ成功。成功行の次で半書込み、矩形外に独自 raw 色、of_fb の saved・OSRI も使用|未発行 front は復元0、半書込みは §2.4 の提供者別復元で旧画素一致。GE reset は IO・clean 0。D 障害は D 隔離・present 不可。front 障害は D 保持、失敗区間 dirty、停止・旧確定画素の再提示前は再試行不可。回復後の先行行・失敗行・矩形外・色が各期待値に一致|front 障害で D 解放、失敗区間を clean。区間復元で shutdown/enter、全面復元で先行成功行を消す|
|GF mode/home 着地後の 1色変更で論理区間外の第200 entry で LUT 失敗、INDEX8↔TrueColor、重なる A/B と離れた B を切替・返却。非恒等16 bit gamma の TrueColor→INDEX8 で LUT 途中失敗|故障時は各 DAC・LUT・g->pal・session・grant が旧状態。他 head の INDEX 色・lease 保持、失敗 head 全256色一致。成功返却は全色 A 前と一致、N と通知数一致。旧 TrueColor mode、gamma の下位 bit も含む全影と実 LUT=旧 gamma>>8 が head ごとに一致|論理区間のみ復元、共通の旧色で巻戻し、A 適用色を元色に採用。RGB888 palette_apply で TrueColor を復元|
|固定 connector block 0/1、GF 有効 block 読出し故障、DPMS OFF と ON で flip/wait。GF で2 block 検出→同一 DDC 故障を反復→detach/reprobe で再接続し1 block 検出|順に NOSYS/INVAL/IO、OFF は発行前 NOSYS、ON は base/vblank 条件で成功。失敗時出力 sentinel 不変。旧 block 1 は毎回 IO、再検出後は INVAL|block 数で一律 INVAL、enabled だけで flip。digital 初期 OFF で範囲を捨てる、再接続後も旧範囲を流用|
|CUI から Trident 明示非既定→異寸法の DIRECT mode。仮 configure 後の route/初期化失敗も注入。旧 CLIENT に未確定模様を置き新固定枠を重ねて失敗|初回 issue 1回。成功は新 pitch/幅/最終行一致。失敗は旧 mode/lease/D/dirty・旧画素一致、初回失敗は CUI。旧 CLIENT 全 byte、lease sid/gen/count、旧 sync base/pitch と未確定 dirty が一致|旧幾何で読む、先に lease を破棄。仮 configure で lease regen、旧 CLIENT を VIS から戻す|
|Cirrus 1 MiB で dirty を残し同じ mode、続いて所有移行の再結線。S 予約失敗／成功|同一設定は発行0・sid/dirty 不変。失敗は旧 V/表示保持、成功は S から異 pitch の VIS へ正確に確定|4枚目の V 必須、先に旧 V を解放|
|実 provider の初期 DAC/cache/firmware CLUT に先頭・中間・末尾の異なる値を与え初回 enter→全256色 GET|各 entry が装置初期値の §2.6 の展開値。GF は別 head の LUT も識別|16色以降を黒、前 head の色で初期化|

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
- HAL/fence.c の公開 wait の入口順を [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-1 に合わせる。
- HAL/fence.c の refresh が新たな故障通知を成功扱いする枝を [境目の表 v4](GFX_LIB2_SHARED.md) の S-F-2 に合わせる。
- HAL/submit.c の故障停止後の末尾 kick を §5 の成功 prefix の fixture で検出し、省く。
- HAL/display.c の完了観測で NOSYS を成功着地として扱う枝を §2.5 の観測結果に合わせる。
- G/gf_v2_ops.c が現世代の装置故障を NOSYS に変える枝を [境目の表 v4](GFX_LIB2_SHARED.md) の S-R-1 に合わせる。

## 段 0 への問い

0件。

## SHARED への問い

0件。

## 確定時の PM の反映 (sol の CHECK.r5 より)
- P2（fixture の行の追加）・§5 223行・新始動そのものの途中 IO が未試験。→ started=true/completed=false を注入し、新側停止→旧側復元各1回、issue 0回を照合し、新側停止を飛ばす変異を落とす。
- P2（fixture の行の追加）・§5 228行・候補拒否時の動画照会の閉鎖順が未試験。→ 初回拒否判定時に旧動画 callback 0回を照合し、照会を拒否判定後に閉じる変異を落とす。

**ユーザーの選択の反映 (2026-12-05)**　PowerMac は描画ライブラリを静的リンクし、段0の値渡しを静的境界で確かめる。
