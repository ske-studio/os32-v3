# gfx-lib2 詳細2　packed 描画面、部分確定、転送と表示切替

> 状態: **現行 (2026-12-23)** — PEGC・Cirrus・Trident・GeForce (GF)・of_fb の DRAW と確定、mode の切替、色、親の復帰。実装は main に在る。段の状態は票 `docs/tasks/gui/TASK_GFX_LIB2.md`。
> 畳み: 2026-12-23 に本文と追記 (K1b の各段の埋め・照合の直し) を今のコードに合わせて 1 つにした。畳む前の版は `git show 6d4f96856:docs/decisions/gui/GFX_LIB2_D2_DESIGN.md`。

前提はシングルタスク・協調切替。切替は 1 回の呼出しの中で終わるので、仮所有・候補の一括採用・旧配置への巻戻し・期限の引き回しは持たない (末尾の棚卸し)。

**ほかの設計との分担**

| 物 | 正 |
|---|---|
| 面・fence・LOST・写像・列挙・同期層の土台 | [HAL_V2_DESIGN](HAL_V2_DESIGN.md) |
| 標準4面 (fmt=0) の bind・起動の列・確定の列挙の共通部 | [詳細1](GFX_LIB2_D1_DESIGN.md) |
| 命令と画素の意味、実面の planner・帯の SW、GF の DRAW を V に置く形 | [詳細3](GFX_LIB2_D3_DESIGN.md) |
| 層・カーソル・動画の合成 (layers) | [詳細5](GFX_LIB2_D5_DESIGN.md) |
| GX (SDK)・WM の表・lease・session の口 | [詳細8](GFX_LIB2_D8_DESIGN.md) |
| 詳細の間の約束 (S-R-5 などの行 ID) | [境目の表 v4](GFX_LIB2_SHARED.md) |
| 親から子への引き継ぎ (装置を止めない結び直し)・子の初期値 | [GUI_HANDOFF_DESIGN](GUI_HANDOFF_DESIGN.md) |
| 直接色 (16・32 bpp) の親子 | [GFX_DIRECT_DESIGN](GFX_DIRECT_DESIGN.md) |
| Trident の GE と隠れた V | [TRIDENT_GE_DESIGN](../realhw/TRIDENT_GE_DESIGN.md) |
| of_fb の DAC の書き手 | [PPC_PALETTE_DESIGN](../ppc/PPC_PALETTE_DESIGN.md) |

**触る物 → 節 → 試験**

| 触る物 | 節 | 試験 |
|---|---|---|
| bind・解放・親の退避と復帰 | §2.1 | §5.3・§5.4 |
| head・EDID・mode の列挙 | §2.2 | §5.1 |
| dirty・確定・窓 COPY・DRAW の口 | §2.4 | §5.3 |
| mode_set・flip・故障の分け方 | §2.5 | §5.2・§5.4 |
| 色 | §2.6 | §5.1 と各提供者 |
| GF の転送・実面の判定 | §2.7 | §5.9 |
| PEGC / Cirrus / Trident / of_fb / GF の部品 | §2.8 の自分の項 | §5.5 / §5.6 / §5.7 / §5.8 / §5.9 |

略記: HAL = sys/hal/gfx/v2、P = sys/platform/pc98/video、O・C・T・G = sys/dev/video の of_fb・cirrus・trident・geforce。S = SYSMEM、V = VRAM、G の面 = GART。「拒否の 4 値」= INVAL・NOSYS・BUSY・NOSPC。

## 1　実物の確認（ハードの出所）

DRAW の経路が新設したのは面の指定と同期結果の受渡しだけで、初期化列とレジスタ番号は既存の装置のコードが持つ。

- **PEGC**: タイミングは NEC『PC-9800 Technical Databook HARDWARE』1993 年版 pp.160,350–351。CRT 同期の根拠で、公開の vblank 完了の根拠にはしない。窓への行転送と DAC の成分順は既存の P/backend_pegc_present.inc・backend_pegc.c。別の DRAW からの同期と RGB888 の完了は資料に無く、OS32 の試験の対象。
- **Cirrus (CL-GD5430)**: V→V の COPY と pattern 塗り。手本はメーカーの Alpine VGA Family Technical Reference Manual 第4版 (1995) [BitBLT registers](https://bitsavers.computerhistory.org/components/cirrusLogic/graphics/Alpine_VGA_Family_CL-GD543X_4X_Technical_Reference_Manual_4ed_Feb95.pdf#page=89)、§9.34–37 (宛先・元の pitch と番地)・§9.40 (GR31)。[同じ第4版の別の写し](https://dosdays.co.uk/media/cirrus_logic/Alpine_VGA_Family_CL-GD543X_4X_Technical_Reference_Manual_4ed_Feb95.pdf#page=11)。**CL-GD5446 専用の塗りは採らない** (5430 に無い)。
  - X.Org の [alp_xaa.c（版固定）](https://github.com/freedesktop-unofficial-mirror/xorg__driver__xf86-video-cirrus/blob/df389885adf71ed3b045c2fde9fd3ba4329e1a58/src/alp_xaa.c#L51-L135) (blob b3ddd64c2b217e2372fdee09e769692a9e3a3671): AlpSetupForScreenToScreenCopy は同一画面の pitch を GR24–27 に書き、AlpSubsequentScreenToScreenCopy が stride から両アドレスを作り、autoStart が無効の時だけ GR31 に 2 を書く。
  - 別の面への COPY は各面の byte pitch を GR24–27 に別々に書き、GR31 に 0→2 を書いて起動し、BUSY の解除を有限待ちする。**0→2 は OS32 の列で手本に無い**。前回の START (bit1) が残っても立上りを作るためで、RESET (bit2) は立てない (C/wab_cirrus.c の blt_go)。
- **Trident 9682**: MIT/X11 の xf86-video-trident 1.4.0 trident_driver.c:3263–3276 の byte pitch、同 1.3.8 src/trident_accel.c:97–181,226–561 の setup → 座標/寸法 → command → sync。[ProVidia 9682 の資料の公開抜粋](https://www.datasheetarchive.com/?q=providia9682) で確かめられるのは 8・15/16・24/32 bpp の ROP 能力だけで、byte pitch と順は MIT/X11 の実装に基づく。旧 hook の INDEX8 の制限と GE 自体の 8/16/32 bpp は別の物。
- **GeForce (Ra266 の PCI 10de:0221)**: 参照の目録は `~/os32-tmp/refs/geforce6200/INDEX.md`:1,7,11。初期化は NVIDIA 著 MIT の xf86-video-nv 8234bce src/nv_hw.c:938,983–1053,1243,1384 の 0x0220 系。ROP の設定・同形式の COPY・M2MF は MIT の xf86-video-nouveau 4ee596fb3a3f src/nv04_exa.c:31–85,170–215,386 以下 (発行順の根拠)。M2MF の method の単位は NVIDIA の [cl0039.h](https://raw.githubusercontent.com/NVIDIA/open-gpu-doc/master/classes/memory-to-memory-format/cl0039.h) (0x39):46–62,111–120 (DMA in/out、offset、pitch、行幅、行数、通知)。別のチップの head 数やメソッドだけから物理能力を推定しない。
- **of_fb**: firmware が引き渡した CLUT・pitch・bytes を使う。保護行と OSRI は OS32 の契約で、物理の手本は要らない。

**転送の向きごとの手本と可否** (GF)

| 向き | 道 |
|---|---|
| V→V (同形式) | BLIT の COPY。手本 nouveau。 |
| 帯→V | IFC か、PCI の staging からの M2MF |
| V→帯 | PCI の staging への M2MF |
| G の面→V、V→G の面 | M2MF。同形式の素 COPY (ROP=0xcc、鍵・filter・pattern・alpha なし) だけ |
| G の面→G の面 | この HW の道は無い |

## 2　境界、転送先と処理順

### 2.1　bind と実面

**表の渡し方。** 全提供者が既存の GfxBackend (sys/include/gfx_hal.h) の末尾の native_ops・native_provider・native_release を埋める (S-R-5)。型は HAL/draw_bind.h。

- HAL が確かめるのは登録 (gfx2_adapter_register) の時の NULL だけで、native_ops が有れば native_mode・bind_screen・check_native・run_native・rows・present・front_row と native_release が要る (欠けは INVAL)。palette と base_row は任意。v1 が自分の v2 の表を持つ時だけ通る be_check には置かない (shim で登録する Cirrus・Trident が抜ける)。
- 表の版・size・callback の番地は確かめない。宣言の違う部品は、読込みの時の module ABI の世代の照合 (sys/kern/module/module_image.c) が拒む。**native_ops の型を変える時は draw_bind.h が各部品の contracts と DEF_SOURCES に入っている事が前提** (§6)。
- native_mode を呼ぶのは fmt=0 の列だけで、packed の提供者は INVAL。packed の列と ID は v2 の表の enum_mode。
- Cirrus・Trident は gfx2_v1_shim で登録し、native の欄だけ部品の表から呼ぶ。

**bind する時点は 3 つ。** (a) owner が screen_surface(DRAW) を最初に呼んだ時。(b) binding を持つ head への公開 mode_set。(c) binding を持っていた親の復帰 (grant を開く前)。親から子への結び直しも (a) と同じ関数を通る (GUI_HANDOFF)。enter 自体は bind しない。

**packed の bind の順** (HAL/draw_bind.c の gfx2_bind_prepare → gfx2_bind_commit。(b) では間に物理の設定が入る)

1. raw の alias の確かめ (gfx2_raw_ready): その adapter・head の DRAW 以外の alias 全部を見て、解除の失敗の印 (GFX2_SF_KEEP) があれば IO、map か lock が残れば BUSY。**role を DISPLAY・CLIENT に絞らない** — 解除に失敗した alias は印と同時に role が 0 になる。
2. gfx2_flip_poll を 1 回呼び、その head の pending が残れば BUSY (退役の後にやり直す)。
3. adapter が OK で旧 binding が今の世代なら、旧 DRAW の fence を待つ (詳細3 §2.4)。
4. dirty と DRAW の alias の枠を確保する。枠を取った直後に usage から SCANOUT と V1 を外す (packed の DRAW の sid を flip・mode_set の usage の確かめで INVAL にするため)。層の枠も取る。
5. bind_screen(provider, head, mode, &screen)。mode は (b) では要求の mode、(a)(c) では head の今の mode。提供者は DRAW の backing を確保して 0 で埋めるだけで、物理に触らず、front も読まない。
6. commit で旧 binding を下の 2 手で返し、draw の adapter・head・role を HAL の値で上書きして公開する。ここに失敗の出口は無い。

1〜5 の失敗は取った物を返し、表示も旧 binding も変えない (fence の待ちやゼロ化で見つかった装置の故障を除く。その時は LOST)。dirty・枠・backing の不足は NOSPC。標準4面の v1 の lease・旧 scroll の確かめは packed に掛けない。

**DRAW は 0 で始まり、画面は最初の present まで前のまま** (ユーザー決定 2026-12-06「最初の present まで残す」)。bind は front にも色にも触らない。front を読んで DRAW を初期化する口は持たない。

**role。** DISPLAY・CLIENT (raw の alias) と DRAW の 3 つ。DRAW は head ごと。raw の 2 つは ACTIVE の adapter の head 0 にだけある (決定③)。

- mode の切替で、旧 DRAW の sid は全提供者で失効する。raw の sid が失効するのは shim の提供者だけ (決定②)。
- packed の DRAW の sid を mode_set・flip に渡すと INVAL (先の検査を通った後の戻り)。
- head_info の scanout_sid は、head に scan の面が在ればその sid (GF の V、of_fb の S、文字画面の S)、固定 scan の提供者では今の DISPLAY の alias。
- 公開の surface_free は scan 使用中も 0 を返して CLOSING にし、scan の参照が外れた後の gfx2_closing_sweep (fence_query・vblank_wait・submit の終わり) が backing を返す。参照が落ちた時にその場で返す手は無い。
- of_fb の物理の scan は固定 FB で、渡した S は全面コピーの入力。それでも帳簿は GF と同じで、最後に渡した S が scanout_sid になり、「scanout_sid 以外を free」が同じに当てはまる。文字画面の S も同じ帳簿に載る。

**解放の 2 手** (HAL/draw_bind.c。戻りは無い)

- **失効** (gfx2_binding_invalidate): 層を返し、DRAW の sid を STALE にし、dirty を返す。失敗しない。
- **返却** (gfx2_binding_release): native_release で提供者の ctx を返し、HAL が持つ V の backing (詳細3 §2.4) を返す。**adapter が LOST_HELD (停止を確かめられない) の間は何もせず、ctx と backing を残す**。装置がまだ触り得るため。後で返し直す専用の道は持たない。V の backing は gfx2_surf_destroy、だめなら gfx2_surf_quarantine に渡し、回復の後の drain が返す。

| 呼ぶ所 | 順と戻り |
|---|---|
| begin_display (再 enter。sys/hal/gfx/gfx_core.c) | 装置を上げる前に全 head を失効 → 返却。DRAW は owner が取り直す |
| stop_display (session の停止) | raw の lock の取消 → 全 head を失効 → 提供者の stop → 成功なら返却。停止の失敗は LOST_HELD・IO で返却しない |
| shutdown_display (CUI の leave。gfx_core_shutdown.inc) | 下の段落 |
| gfx2_adapter_unregister (部品の解除。HAL/backend_reg.c) | gfx2_adapter_lost (停止を含む) → 全 head を失効 → 返却。LOST_HELD なら IO を返し、GF の detach は拒否して text を残す。2 回目は LOST_HELD なら IO、ほかは 0。未登録は 0 |
| gfx2_bind_commit (mode_set の成功) | その head だけ |
| rebind_child (親から子への結び直し) | head ごとに失効 → 返却 → bind (GUI_HANDOFF) |

**CUI の leave。** 元の adapter を a0 に取り、「どれかの head に binding があったか」を失効の前に局所に控える。全 head を失効 → v1 の leave・shutdown → 98 への復帰 → v2 の停止の判定 (gfx2_detach_stopped_heads) → 98 の登録 → a0 の全 head の返却 → 面の作り直し。

- **返却の判定は a0 の state で行う**。v1 の shutdown の直後の state でも、切替の後の active の state でもない。v2 の停止の判定が a0 に済んでから決める。
- 戻りは、binding があって a0 が LOST_HELD なら IO。binding の無い raw の owner は、停止に失敗しても 0 (決定⑥)。98 の登録に失敗した枝は、停止の判定に頼らず返却を呼ばず、binding があった時だけ IO。保存した backend の登録の失敗はその rc が先に返る。

**親の退避** (capture_parent)。親は DRAW を取っている事が条件で、取っていない親は IO (R1-3 で raw の親の道は無くなった)。WM は譲る直前に全部確定する (ユーザー決定 2026-12-06「譲る前に全部確定」) ので、その時点の dirty は空。

- attached の head ごとに mode_id・conn_mask と scan の種類を写す。通常の面は **参照を 1 つ取って持つ** (取らないと譲っている間に面が消える)。alias は印だけ (**sid は切替のたびに作り直されるので保存しない**)。面なしは面なしと写す。
- binding を持つ head は DRAW の全画素を rows(read) で写す。色の実効の表 256 件は adapter に 1 つなので 1 回だけ。CLIENT は台帳の今の pitch×高さの分。
- lease 前の元色と有効な lease は WM が持つ (詳細8 §2.5)。

**親の復帰** (restore_packed_parent)。start_display が親の mode で装置を上げた後、grant を開く前に次の順で行う。

1. 全 head の mode と scan を戻す (gfx2_mode_apply)。渡す面は、通常の面なら保存した面、alias なら **今の** DISPLAY の alias。mode・conn_mask・scan が既に同じ head と、面なしで mode の変わらない head は呼ばない。
2. CLIENT の大きさを照合し、像を写す。**照合を mode の復帰より前にしない** — Trident は起動の mode と親の mode で大きさが違う。CLIENT と DISPLAY が同じ領域の時は、写すのを最後に回す。
3. 色を adapter に 1 回当てる (gfx2_palette_update)。**全 head の mode の後** (書込み先の INDEX8 の head が揃ってから)、head ごとではなく 1 回。公開の口は grant が無くて BUSY になるので通さない。色数 0 でも表 256 件を提供者に渡す (渡さないと、後で INDEX8 にした時に DAC と GET が食い違う)。
4. 保存した DRAW ごとに bind → rows(write) → **gfx2_dirty_mark で全面** → gfx2_commit_bound。rows を直に呼んでも dirty は増えないので、印を忘れると転送が 0 になる。
5. 層を戻し、publish_display で grant を開く。

途中の失敗は表示を止めて IO を返し、session が console (CUI) に降りる。

**head の今の mode の欄** (gfx2_planar_head_mode。名前は 4面だが全提供者で使う)。start_display の成功の後に入れ、停止・CUI の leave・復帰の失敗で 0 に戻す (例外: CUI の leave で 98 の登録に失敗した枝は、binding を返さないのと同じく欄も残す)。値は提供者の enum_head の mode_id、0 なら v1 の選択中の mode と幅・高さ・形式が一致した列挙の id。停止を表すのは mode_id=0 で、公開の connector_mask は提供者の値のまま。

**描画元と確定先**

| 装置・mode | DRAW の backing | 確定先 (front) と手段 |
|---|---|---|
| PEGC head 0、INDEX8 | 独立の S | 選択済みの線形窓へ行転送。同期先が無ければ NOSYS (成功を返さない) |
| Cirrus head 0、INDEX8 | 私有の V 1 つ (CLIENT・VIS・pattern と重ならない) | VIS (offset 0) へ BLT → idle |
| Trident head 0、INDEX8・565・XRGB | 独立の S が正。GE を使う間だけ隠れた V を併せ持つ (TRIDENT_GE_DESIGN) | device.mode.display の V。隠れた V が在れば GE の写し、無ければ S→V の CPU 行転送。DRAW と表示の pitch・base は別 |
| GF の enabled の head ごと、同 3 形式 | v1 の policy によらず HAL が取った V、取れない・適合しない時は S (詳細3 §2.4) | その head の実 scan。home (off 0) は検証済みの CPU 窓＋同期、予約 V は転送→fence、V→V は COPY |
| of_fb head 0、firmware の INDEX8 | 独立の S (pitch = 幅) | saved (論理番号) を更新してから固定 FB へ (§2.8) |

raw の CLIENT・DISPLAY は従来の backing と確定経路のままで、DRAW と重ならない。どちらの確定も自分の元から確定先だけを更新し、相手の未確定の内容を残す。

### 2.2　表示機能の報告

「不可」は物理の口が無い事、「未結線」は低層の機能があっても公開していない事。SW の同期提示は画素を全部写し終えた後の成功で、待ちを作って vblank を模擬しない。存在しない head は INVAL、有効な要求の未対応は NOSYS。

| 提供者 | head・connector・EDID | gamma・DPMS | vblank・flip |
|---|---|---|---|
| PEGC | head 0、固定接続、EDID 不可 | 不可。色は DAC | GDC edge は内部用、公開 wait は未結線。同期提示だけ |
| Cirrus | WAB の head 0、固定接続、EDID 不可 | DAC だけ | wait・独立したページ flip 不可 |
| Trident 9682 | head 0。DDC1 の 1 試料は EDID block でない | gamma 未結線。DPMS は有効な状態だけ物理 | 内部の待ちは公開に未結線。物理 flip の hook なし |
| GF 0221 | head の状態、DCB の route/head_mask と DDC の有効 block。未接続・読出し不能を合成しない | enabled の TrueColor に gamma、INDEX8 は palette。DPMS は route の実装に従う | 有効な head の待ちと実 front の切替。着地を確かめる |
| of_fb | 単一 head・固定 mode、EDID 不可 | 不可。色は DAC の書き手か SW 再写像 | 不可。flags=0 の全面コピーは SW flip、vblank 指定は NOSYS |

| 公開値 | 固定接続 (PEGC・Cirrus・Trident・of_fb) | GF |
|---|---|---|
| Caps | heads・connectors 1、gamma_bits 0、flip_vblank 0。palette_entries 256 (of_fb は 0。PPC_PALETTE_DESIGN) | heads・connectors 2、gamma_bits 8、flip_vblank 1。使えるかは head ごとに照合 |
| HeadInfo・ConnectorInfo | attached・connector_mask・possible_heads・clone_mask が 1、ON、edid_blocks 0。preferred_mode_id は 0 | enabled の時 attached=1・mask=1<<route、無効は 0。possible_heads=route.head_mask&3、clone_mask 0 |
| EDID | block 0 は NOSYS、1 以上は INVAL | 検出した範囲の外は INVAL、範囲の読出し故障は IO、未検出の block 0 は NOSYS |

走査形式は S-H-1。

**EDID の判定の順** (gfx2_connector_edid。全提供者で同じ): ①adapter・出力の不正と block>255 は INVAL (**connector の照会より前** — GF では照会が DDC に触れ、IO が先に返り得る)。②connector の照会の負はそのまま。③block >= edid_blocks なら、block も edid_blocks も 0 の時だけ NOSYS、ほかは INVAL (提供者の edid を呼ばない)。④128 B の一時出力で読み、成功の時だけ転記。1 block を合成して報告しない。

**GF の EDID の範囲の記憶** (G/gf_v2_enum.c の静的な表、route ごと)。世代の境は 3 つ: 部品の読み直し、route の connector・i2c・type・head_mask の変化、有効な base EDID (先頭 8 バイトと checksum) の取得の成功 (減る向きも置き換える)。**DDC の失敗は切断の証拠にしない** — status は UNKNOWN、範囲は前のまま、既知の block の読出しは IO。部品を残した解除・再登録と stop は境にしない (画面の接続は変わらない)。EDID を持つ route に独立した sense は無く、TV は EDID を持たない。

**GF の flip・vblank の待ちの前の確かめ** (scan_ready): enabled でない head・DPMS が ON でない head・channel の heads の bit が無い head は発行前の NOSYS。channel が動いていない・epoch が違う時は IO。失敗の時 seen と公開の scan は変えない。

**scan_pool** (GFX2_ModeInfo の末尾の reserved)。GF は GFX2_POOL_VRAM、of_fb は GFX2_POOL_SYSMEM、PEGC・Cirrus・Trident・標準4面は 0 (現表示の sid を要求する。S-H-2、PM 決定 2026-12-05)。値は HAL が入れる (決定①)。

### 2.3　詳細3に渡す適合境界

- 装置の能力は、実際の面 (base・pitch・形式・予約) で判定する。旧 hook の能力や通常の V・G の能力から、私有の面の適合を推定しない。
- 転送の可否は §1 の向きの表。G の面の転送は DMA handle・両面の offset/bytes/pitch・行幅・行数を check と emit で共有する。帯→V→G の面、G の面→V→帯 は各辺で前の fence を待つ。片方向だけ可能な V を GX の再利用面に選ばない。
- 経路の選択 (本人の AS の mapping か予約 V か、予約 V の寿命、前の辺の失敗の後) は HAL と GX が持ち (詳細3 §2.3)、GF は辺ごとの口だけを持つ。
- GF の STRETCH は形式と DMA の重複の条件を満たし、詳細4 の filter/端の厳密性が立つ時だけ。
- 固定の全幅 mask の通常の塗り・COPY を、拡張の MASKED_ROP の任意 mask に流用しない。
- packed では display_fmt と transfer_fmt は同じ。rows は write=1 が帯→DRAW。呼び手の pitch と実面の pitch は独立で、幅×cpp バイトだけを動かす。帯は借りるだけで、戻る時に同期が完了している。
- lock・map・staging を介す転送でも、呼び手の確かめは入口の S-C-1 を掛ける。

### 2.4　部分確定と窓コピー

**dirty** は binding ごとの 1 bit/画素の表 (行は 8 画素に切り上げ)。DRAW を使う口は binding を引く 1 つの関数 (gfx2_binding_get) を通り、**binding の世代が adapter の今の世代と違えば STALE**。gfx2_adapter_lost が世代を進めるので、故障の後に旧 binding で描く事も確定する事も無い。

| LOST の間の口 | 戻り |
|---|---|
| present_draw、raw の present・flip・色などの表示の口 (context を通る) | IO (owner・grant の BUSY より先) |
| submit・screen_surface(DRAW)・DRAW の lock・DRAW の desc・copy_window | STALE |
| gfx2_check_actual | 旧い世代を渡すと STALE、今の世代なら IO (S-R-1) |
| 公開の mode_set | 回復の口として残る (§2.5) |

**回復。** GF は公開 mode_set の成功で、または leave→enter。PEGC・Cirrus・Trident・of_fb・標準4面は leave→enter だけ。

- PEGC・Cirrus は提供者の mode_set が NOSYS。Trident は reset の後の故障で準備の印が落ち、次の mode の設定が入口で IO。
- of_fb は stop が saved と mode の列を消すので、公開 mode_set では戻せない (決定⑤)。

**命令の反映。** HAL は宛先が DRAW の時だけ、書いた密な矩形か疎な区間を dirty に足す。

- HOSTDATA・READBACK で DRAW が相手の時は、装置の判定に合わなければ rows を直に呼ぶ。SRCKEY の無い PUT は切り詰めた矩形、鍵の穴ができた行は残った連続区間ごと。GET は 0。
- **番号の 0〜15 の検査は display_fmt が 0 (標準4面) の binding だけ**。packed の INDEX8 は 0〜255 が有効 (HOSTDATA と窓 COPY の両方)。
- 装置が受けない命令は帯の SW (詳細3 の ROUTE_BAND)。INDEX8 の DRAW で前景 (不透過の MONO は背景も) が 256 以上なら INVAL。
- **値が変わらない同色の上書きも「書いた画素」** として通知する。落とすと、raw の経路で変わった front を DRAW の値に戻せない。
- 全部が透過・鍵で飛ぶ命令は、書込み 0・通知 0 で、次の確定の転送も 0。
- DRAW→S は S だけに書き、DRAW への通知は 0。重なる COPY は、書く前の元の画素で計算した結果と一致する事。
- DRAW の lock は READONLY も含めて NOSYS で、面の状態を変えない (世代が古ければ STALE が先)。

**確定** (present_draw)。要求と画面の交差の全画素が dirty なら 1 矩形、そうでなければ上の行から・左から、1 行の連続区間ごと。成功した分だけ dirty から消す。最初の負で止め、残りは dirty に残す。LOST の分け方は §2.5 と同じ (拒否の 4 値以外)。dirty が空なら転送 0。

- 外接矩形にしない。穴には raw の経路で変えた front の画素が在り得る。
- 失敗した front は戻さない (区間の退避・再提示・全面の予約は持たない)。止まった画面はアプリの終了か leave で戻る。
- **「確定の転送先が今は無い」は NOSYS** で、LOST にせず dirty を残す (PEGC の窓の失効)。提供者の同期先を結び直した後の同じ present_draw が残りを出す。

**窓 COPY** (gfx2_bind_window・gfx2_copy_window、S-C-2)。宛先は head 0 の binding の DRAW。範囲外と寸法 0 以下は INVAL で、clip しない。形式は変換せず、窓の S の形式が DRAW の transfer_fmt と違えば bind で INVAL。帯は S の pitch と `src.x × cpp` で読む (罠: src.x をバイトのまま足すと INDEX8 だけ正しく、565・XRGB で崩れる。2026-12-09)。窓の持ち主は WM が copy_window の前に照合する。rows の負はそのまま返す。**今のコードは IO だけを LOST にし、TIMEOUT などでは OK のまま続く。詳細8 と違うので、コードを §2.5 の分け方に直す** (§7)。

**入口の許可。** GX は所有 handle だけが mode・flip・leave をでき、借用 GX は描画だけ (SDK の中の区別)。kernel は入口で世代・head・owner・grant を 1 回照合し、別の owner は BUSY。

### 2.5　公開 mode_set・flip の順序

**gfx2_mode_set** (HAL/modeset.c)。入口は表示の休止 (display_busy) の BUSY → adapter・呼び手の INVAL → 非 ACTIVE の NOSYS → owner・grant の BUSY → head・conn_mask と connector → mode_find の INVAL → sid の STALE・INVAL。その後、

- **M1** fmt=0 で adapter が OK: 標準4面の分け目 (詳細1 §2.1)。
- **M2** fmt が 1 以上で scan_pool が 0 (固定 scan。PEGC・Cirrus・Trident): 渡された面が現 head の DISPLAY の alias でなければ INVAL。adapter が OK で mode_id と conn_mask が今と同じなら、提供者も bind も呼ばず 0 (sid・binding・dirty はそのまま)。LOST の間は早く返さない。
- **M3** M2 に入らなかった時: 面の adapter・SCANOUT・形式・寸法・整列の比較 (不一致 INVAL)。固定 scan には掛けない (Trident の寸法の違う mode を現表示の sid で指定できる)。別の head がその面を層付きで走査していれば BUSY。
- **M4** 物理の前の確かめと確保。binding を持つ head は gfx2_bind_prepare。持たない固定 scan の head は gfx2_raw_ready だけ。渡された sid の種類は見ない。負はそのまま返す (何も変わっていない)。層が在れば止める (詳細5)。
- **M5** gfx2_mode_apply: 面の quiesce → LOST_HELD なら提供者の stop (失敗は STALE) → 提供者の mode_set → 負なら下の 2 分け → 成功なら回復・旧 scan の切離し・scan の参照の差替え・head の欄・policy の見直し → shim の提供者なら gfx_reinit_surface_roles(1, 0) (決定②)。
- **M6** M4 で prepare した時だけ、M5 が負なら gfx2_bind_abort、0 なら gfx2_bind_commit。最後に層を作り直す。

固定 scan で DISPLAY の alias 自体の解除が失敗していると、M4 の IO ではなく入口の sid の STALE になる (取り直しは INVAL)。M4 の IO は CLIENT の alias の印の時。この印と map・lock の残りが製品でできるのは、同期が DIRECT の提供者 (今は Trident) だけ。of_fb と GF の raw の alias の lock は INVAL。

**負の rc の 2 分け。** 提供者は、**旧表示が生きている時にだけ拒否の 4 値を返す** (物理を変える前と、触った後で旧表示に戻せた時)。戻せなければ rc の種類に依らず IO。HAL は 4 値以外を装置の故障として扱う。

- adapter が OK なら gfx2_adapter_lost (停止を 1 回試み、だめなら LOST_HELD。世代が進む)。
- 既に OK でない時 (回復の試みの失敗) は、提供者の stop を 1 回呼び、その結果で LOST_HELD か LOST にする。世代は進めない。**LOST_HELD からでも停止が通れば LOST** — そうしないと、止まった装置の旧 ctx が次の解放の所で返らない。

| 結果 | 表示と scan | DRAW | SDK の候補 (scan_pool が非零の GF・of_fb だけ) |
|---|---|---|---|
| 切替の前の拒否 | 旧のまま | 旧のまま (旧 sid が有効) | 新しい候補を free |
| 成功 | 新 mode。GF の scan は新候補、of_fb の物理は固定 FB のまま帳簿だけ新候補 | 新しい DRAW (0) | 旧い候補を free |
| 装置の故障 (IO・TIMEOUT) | 不定。LOST。scan の参照は停止を確かめるまで持つ | 使えない。新しい ctx はその場で返す。旧 binding は head に残り、次の解放の所で返る (決定④) | free しない |

SDK は戻りの値でなく、まず世代 (gfx2_adapter_gen。LOST の間も読める) で故障を知る。世代が同じ時だけ head_info を 1 回読み、scanout_sid でない候補を free する。読めない時は close の leave の後に free する。**head_info を先に読まない** — LOST でも scan_sid を返す。

**公開 flip** (HAL/display.c)。context (LOST の IO、owner の BUSY) → scan の面が無い head は INVAL (mode_set を通っていない固定 scan も) → pending の BUSY → flags → sid と usage の INVAL (DRAW の sid はここ) → **binding を持つ head は BUSY** (DRAW の確定は present_draw の 1 本) → 層の BUSY → 面の fence → 提供者。AGAIN は pending に載せ、後の poll で退役する。

**期限。** 既存の定数 (GFX2_MODESET_DL、GF の stage の待ち) のまま。入口の絶対期限を低層へ引き回さない。待ちが切れた時は提供者の TIMEOUT か IO。

**Trident の mode の設定** (T/backend_trident.c の tri_hal_mode)。reset の前の動画の停止の失敗は BUSY (旧表示のまま)。それ以後の失敗 (mode_failure) は元の rc に依らず IO。寸法の違う切替で CLIENT の **番地は変わらない** (起動時に全候補が収まる所を選ぶ)。変わるのは寸法・pitch・大きさ・世代と raw の sid。prepare は、稼働中でも CLIENT の形式が INDEX8 でなければ台帳を既定の mode に作り直す — しないと TrueColor の親の下で選択から外れて 98 に落ちる (2026-12-09)。装置の今の mode の欄は、その時に書き換えない。

**GF の mode の設定** (G/gf_v2_display.c の gf_v2_mode_set)。

- LUT は表示の表の set_mode の取引の中 (公開の前) で書き、失敗は GF4_ESTATE にして旧の front へ戻し、公開の口では IO。後から書くと、失敗した時に新しい面を走査したまま HAL が参照を取らず、呼び手が走査中の面を解放できた (2026-12-10)。LUT を当てない呼び手は palette に NULL を渡す。
- 復帰できなかった切替 (ctx の recovery_rc が非零) は rc の値に依らず IO。復帰できた時は元の rc (PLL の BUSY など)。home の枝と通常の枝の両方。
- 回復の試みの再開 (gf_v2_start) の失敗は IO。GART の表の作り直しは装置に触った後に確保に失敗し得るので、NOSPC を拒否として返さない。
- gf_v2_start は **GART を再開する前に** epoch を今の channel の値にする。後にすると、再開に失敗した後の gf_v2_stop が epoch の不一致だけを見て、今の channel を確かめずに 0 を返す。
- 通常の V は現 head の route に合う 1 つの connector、DISPLAY の alias は home へ戻る指定 (head 0 だけ。LUT は §2.6)。scan と home の帳簿は成功の後に確定する。

### 2.6　色表と DAC

| scan | N、lease_mask/first/count | 入力・読戻し・更新先 |
|---|---|---|
| PEGC・GF の INDEX8 | 256、0/16/240 | RGB888、M=255。GF は enabled の INDEX8 の head 全部に同じ更新 |
| Cirrus・Trident の INDEX8 | 256、0/16/240 | M=63。成分 c を q=(c×M+127)/255 に 1 度だけ丸め、DAC は q、論理表は (q×255+M/2)/M |
| of_fb の INDEX8 | 256、0/16/240 | GET は要求値。DAC の書き手が在ればその色、無ければ固定 CLUT の二乗距離最小 (同距離は最小の索引) に写して saved を再提示 |
| 565・XRGB | 0、0/0/0 | 公開の更新は NOSYS。GX の通常 INDEX8 は既定の論理 256 色 (詳細3) |

**色の表は adapter に 1 つ**で、head ごとの色は無い。公開の口も提供者の口も head を取らない。kernel が持つのは実効の表 (gfx2_pal、システムに 1 配列) と N と貸せる範囲だけ。N は enabled の head に INDEX8 が 1 つでもあれば 256、無ければ 0。

**更新は 1 本** (HAL/session_palette.c の gfx2_palette_update)。公開の口 (owner・grant・範囲を確かめた後)・親の復帰・内部の旧口がここを通る。

1. 今の mode の dac_bits が 1〜7 なら HAL が実効値に丸める (0 と 8 は丸めない)。**部品は丸めの式を持たない** — 受けた実効値を 2 bit 右へ寄せれば、M=63 の全ての q で q に戻る。実効値をもう一度丸めても変わらないので、復帰にも使える。
2. 提供者の登録の apply_palette に渡す。全部の提供者が結ぶ (部品は native 表の palette、PEGC・of_fb は v2 の palette へ渡すだけの関数)。提供者は grant を見ない (復帰は grant の前)。
3. 拒否の 4 値以外の負は gfx2_adapter_lost。負なら影は旧のまま。先に書いた head の DAC は戻さない。
4. 層を塗り直し (詳細5)、最後に影と先頭 16 色の旧の影を確定する。更新が見えるようになるのはこの時点で、kernel は通知を送らない (lease の交換と通知は WM。詳細8 §2.5)。

apply_palette の無い提供者の枝も同じ 2 分けを持つが、製品の提供者は通らない。

- 公開の更新は、色数 0 (INDEX8 の head が無い) なら HAL の入口で NOSYS。復帰の表だけは色数 0 でも提供者に届き、GF は cache に、Trident は d->dac に控える (次に INDEX8 になった時の色)。
- 初期の 256 色は、部品が実際に書いた値を enter の時に gfx2_pal_set で影に入れる (Cirrus・Trident は 6 bit の展開値、of_fb は CLUT か既定色、GF は LUT の記録)。bind では入れない (enter が影を既定に戻すのが先)。子の初期化でも同じ関数を通る。
- GF の書込みの負は rc の値に依らず IO。cache は全部の head に成功した後に確定する。mode の設定で INDEX8 になる head には cache の表が当たり、2 つの head は同じ表になる。home への復帰でも、保存した home の色ではなく cache を当てる (cache がまだ無い時だけ home の色)。
- 色数の移り変わり: ほかに INDEX8 の head が残る切替は表・N を変えない。最後の INDEX8 の head が TrueColor になれば N=0、戻れば控えた表で再開する。
- lease の A→B は「A の元色まで戻した像に B を重ねる」。重ねた表は WM が作って渡す。
- 旧口 (gfx_set_palette_hal・gfx_lease_palette) は KAPI から無くなり、今の呼び手は試験だけ。消す範囲は §7。機種の復帰の口 (display_provider_restore_palette → of_fb_restore_palette) は、PowerMac の文字画面の復帰 (sys/platform/powermac/console_text.c) が文字の 2 色を戻すのに使う。4 bit を ×17 にして上の 1 本に渡す。adapter が OK でなければ IO (単色の口は何も書かない)、直接色の mode では何もしない (GFX_DIRECT)。旧 89 (読戻し) の値は最近の RGB444 = (c+8)/17。

色を揃えたのはユーザー決定 2026-12-10「OK」(「⑨ は揃える」。票の決定の節)。

### 2.7　GF の転送と実面の判定

**実面の判定** (G/gf_v2_preflight.c の gf_v2_plan)。**check と emit が同じ判定を読む**。形の判定 → 両面の解決 → COPY は gf_draw_plan、ほかは低層の check (詳細3 が FILL・MONO・HOSTDATA・READBACK・STRETCH・部分 mask まで広げた)。clip が空の照会は形の判定だけ。emit は最初に判定し、負ならパケットを 1 つも出さずにそのまま返す。

| 判定 | 低層の戻り | 判定の戻り | その後 |
|---|---|---|---|
| 形が対応の外 (鍵、柄付きの G の面との COPY、G の面どうしなど) | 形の判定 | NOSYS | SW か帯 |
| 実面の正当な不適合 (基点が 256 B・pitch が 64 B に整列していない、16 bit の欄に入らない、面の bytes や予約・GART の範囲に収まらない、形式が用途に無い、同じ DMA の中で別の面どうしが重なる) | GF3_ERANGE・GF3_EFORMAT・GF3_EUNSUPPORTED | NOSYS | HW にしない。LOST にもならない |
| 予約の台帳に無い面 (ID・世代が合わない) | GF3_ESTATE ほか | IO | HAL は負を保持して返す。製品の経路では起きない |
| 引数の欠け | GF3_EINVAL | INVAL | 製品の入力では起きない |

2 行目を INVAL で返さない理由: HAL は文法・面・範囲を確かめ、矩形を切り詰めてから渡すので、ここに来る ERANGE・EFORMAT は「HW がその面を扱えない」だけ。INVAL にすると、SW で描ける命令が引数の不正になる。

**DRAW の口** (G/gf_draw_transfer.h。部品の内部)

| 口 | 約束 |
|---|---|
| gf_draw_rows(draw, write, r, band) | S は CPU の行の写し、V は予約 V への転送 (戻る時に fence の待ちまで終わる)。submit は DRAW の rows の負を、READBACK の STALE を除いて故障と読むので、拒否になる入力 (形式・範囲外) を渡さない |
| gf_draw_present(head, draw, r) | 下の順 |
| gf_draw_present_emit(head, draw, r) | 鏡が無く装置の COPY が使える時は、命令列に COPY を積んで待たずに返る。非対応は NOSYS で呼び手が present に戻り、ほかの負はそのまま返す |
| gf_draw_home(front_bytes, span, ram, dl) | home への CPU の書込み。呼ぶのは確定の道だけ |

確定の順: ①head が enabled でない・front の形式が 3 つの外は NOSYS。**front は呼ぶたびに確定済みの表示の状態から引く** (ctx に持たない)。②矩形が DRAW の外は INVAL、空は 0。③DRAW が V なら front へ同じ座標の COPY。COPY が適合しない front には、帯に読んで出す (詳細3 §2.4)。④S なら、front が予約 V で upload、home で gf_draw_home。

gf_draw_home は、CPU の窓を超える front は NOSYS。**先に発行済みの fence を待ってから** 行ごとに機種の point → 書込み、最後に BAR0 を 1 回読む。待ちを後ろへ回すと、raw 宛の HW の描画が CPU の書込みを上書きする。

raw の alias は v1 の storage を借りるので、HW の命令のたびに今の予約を引く (番号を控えない)。

### 2.8　提供者ごとの細部

**PEGC** (P/pegc_draw.c)。DRAW は 640×480 の 75 ページを KERNEL の所有で取る。present は呼ぶたびに同期先を引き、無ければ NOSYS、書込みと flush の負はそのまま返す。同期は SHADOW だけ。check_native は常に NOSUPPORT (描画は帯の SW)。公開の口から届かない引数 (head・形式・範囲) の検査は置かない (of_fb も同じ)。

**Cirrus** (C/cirrus_draw.c)。mode は 1 つ。

- 私有の V は 1 つで、pattern の直後 (CIRRUS_DRAW_OFF = 0x96008) から 307,200 B。1 MiB に VIS・CLIENT・DRAW が収まり、4 枚目 (計 1,228,800 B) は入らない。窓が足りない時と占有中は NOSPC。占有は部品のポインタ 1 個で、native_release が落とす。
- 旧い DRAW を持ったまま bind が成功する手順は無い。DRAW を持って LOST になった後の公開 mode_set は NOSPC (bind の準備が先に断る)、持たない時は提供者の NOSYS。
- HW は密な FILL (PATCOPY) と同じ面の COPY (SRCCOPY、鍵なし・同寸)。低層の戻りは、0 が idle まで完了、発行前の不適合は NOSYS、idle の待ちの失敗は IO。固定の 640×480 に不適合は起きないので、CPU への回り道は持たない。
- **停止を確かめる所は初期化の塗り** (cirrus_init の VIS と CLIENT の 2 回)。shim の stop は BUSY を見ないので、故障の後の再 enter でここが idle を確かめる。**2 回とも戻りを見る** — 1 回目が通って 2 回目で止まる事がある。失敗は窓を閉じ、リレーを 98 側へ戻し、その起動の間は選ばれない。CUI からの再 enter は 98 で上がり、全画面の子の終了なら親の復帰は IO で CUI に降りる。

**Trident** (T/trident_draw.c、T/present.c)。S は gfx2_sysmem_alloc (kmalloc の heap に 307,200 B は入らない)。tri_transfer は「S→今の表示の V」だけを受け、cpp・形式・両面の最終行の終端・decode と mapped と declared の最小を、書く前に見て INVAL。転送の前に GE の idle を待ち (raw の CLIENT への GE と重ねない)、失敗は IO。同期層の負はそのまま返す。GE で描く条件と、隠れた V と S の一致は TRIDENT_GE_DESIGN。

**of_fb** (O/of_fb_draw.c、O/backend_of_fb.c)。saved は確定した論理番号の像 (pitch = 幅)。

- 確定は切り詰めた矩形の番号 **だけ** を saved に写す。物理の行は (row−origin+height)%height とし、保護行は書かない (saved は更新する)。物理は [x&~3, (right+3)&~3) の語で書き、両端の隣は saved から補う (**DRAW の未確定の隣を漏らさない**)。行の端の padding は触らない。語はメモリ順で組み、CPU の endian に依らない。
- origin・色の写像が変わったら saved から全面を再提示する。DRAW から再提示しない。GET も saved も番号を区別し、同じ色に写った別の番号を混ぜない。
- mode_set・flags=0 の flip は、適合する S (固定 ID 1、INDEX8、同寸) から saved を全部置き換える SW の全面コピー。
- 同期先は RAM の shadow で read32 を持たないので、DIRECT と設定しても実効は SHADOW。DIRECT の利用者が居ないので read32 は足さない。
- firmware の幅は 65,535 まで受けるので、1 行が帯に収まるとは限らない (帯の分割は詳細3)。
- OSRI の表示は [OSRI_VIEWER_DESIGN](OSRI_VIEWER_DESIGN.md) §6 の通常の転送と leave に従う。

**GF** (G/gf_draw_bind.c)。ctx は head と DRAW の面を持つ。S の面は、確保の前に owner (KERNEL) と bytes = pitch×h を入れる (gfx2_sysmem_alloc が bytes からページ数を、free が owner を読む)。DRAW が V の時は HAL の面を借りるだけで、release は自分で取った S だけを返す。GF の台帳だけに取る私有の V は採らない — HAL の heap と二重の管理になり、heap は後から載った予約を知らない。gfx2_present は同期の ctx が無く、転送せずに 0 を返す。

## 3　メモリの見積もり

動的な RAM は head ごとに DRAW (pitch×高さ) と dirty ((幅+7)/8×高さ)。640×480 の INDEX8 で 300 KiB と 37.5 KiB。親の退避は CLIENT と head ごとの DRAW の像と色の表 1 KiB。of_fb の saved は幅×高さ。全画面の静的配列を kernel に置かない。

## 4　ファイルと決定

| 機能 | ファイル |
|---|---|
| native 表の型・bind・解放 | HAL/draw_bind.h・draw_bind.c |
| dirty と確定 | HAL/draw_dirty.c (合成は layer_present.c) |
| mode の切替 | HAL/modeset.c |
| 列挙・EDID・head の mode の欄 | HAL/enum.c |
| 色 | HAL/session_palette.c・palette_state.c、公開の口は display.c |
| 窓 COPY | HAL/window_copy.c |
| 退避と復帰・再 enter・leave | sys/hal/gfx/gfx_core.c・gfx_core_shutdown.inc |
| 登録の表 | sys/platform/pc98/gfx_selector.c、sys/platform/powermac/display_provider.c |
| 提供者 | P/pegc_draw.c、C/cirrus_draw.c、T/trident_draw.c・present.c、O/of_fb_draw.c・backend_of_fb.c、G/gf_draw_bind.c・gf_draw_transfer.c・gf_v2_preflight.c・gf_v2_display.c |

**K1b-核の 6 件の決定 (2026-12-09)**

| 件 | 決定と理由 |
|---|---|
| ① scan_pool の出所と固定 scan の範囲 | 値は提供者の列挙でなく HAL が、登録の表 (struct gfx_provider) の scan_pool から全部の mode に入れる。mode ごとに pool が違う提供者は無い。固定 scan の判定は「fmt が 1 以上で scan_pool が 0」だけに掛ける。fixed_scan の立つ行は 0、立たない行は非零 |
| ② 切替で raw の sid を失効させる所 | HAL の成功の後の 1 か所、shim の提供者だけ。v2 の表の提供者は raw の面の形が変わらない (GF の raw の DISPLAY は home の面のままで、home へ戻る mode_set に渡す物でもある)。呼ぶのは v1_bridge_rebind の直呼びでなく gfx_reinit_surface_roles(1, 0) — CLIENT を結び直してから alias を作る。結び直さないと旧 API の描画が古い pitch で書く |
| ③ GF の head 1 の raw の role | 持たない。screen_surface(1, DISPLAY/CLIENT) と present(1) は INVAL。head 1 の raw の表示は mode_set・flip に渡した V、DRAW は head ごとの binding。head 1 に mode が無い間の DRAW は NOSYS |
| ④ mode_set が故障し停止も確かめられない時の ctx | 公開前の新しい ctx は、**state を見ずにその場で返す** (装置の命令の宛先になっていない)。旧 binding には触らず、解放の所の規則に任せる。backing が HAL の V の時は、ctx はその場、V は HAL の面の規則 (詳細3 §2.4) |
| ⑤ of_fb の LOST の間の公開 mode_set | BUSY。grant の判定 (adapter の OK と enter の時の世代を含む) が mode_find より先。提供者には届かない。SDK は世代で故障を知るので、機種の間で見え方は同じ |
| ⑥ DRAW を持たない owner の leave で停止だけ失敗 | 0。leave の IO は「返せなかった ctx が残った」知らせで、返す物が無い。GUI の子の leave は binding の有無に依らず IO (親の復帰の判定に使う) |

## 5　受入 fixture

変異の一覧の正は tests/registry.toml。host の模型は 32 bit で、実機の DAC・走査・発色は対象外。確かめは製品の入口 (公開の口・提供者の表) から行い、画素・戻り・sid・世代を見る。

**疎な命令の確定の手順** (packed の全提供者で同じ。DRAW の中の 16×8 の領域、座標はその左上から)

0. PUT で 100+i にして全面を確定。鍵 COPY の走行では (6,2) だけ 9 にしておく。
1. 疎な命令を 1 つ。MONO は (2,1) から 8×2、bits={0xa0,0x50}、前景 200、背景透過 → 書くのは (2,1)・(4,1)・(3,2)・(5,2)。鍵 COPY は S の左上 4×3 ({7,9,7,9}・{9,7,7,9}・{7,7,7,7}) を鍵 7〜7 で (5,2) へ → 書くのは (6,2)・(8,2)・(5,3)・(8,3) で全部 9。**S の行の歩みは写す幅 4 と違う値** にする (製品の S は幅 7・pitch 8 で、右の 3 画素は番兵 0xee)。同じ値だと歩みと幅の取り違えが通る。
2. raw の経路で領域の front を全部、DRAW と違う色 C にする。
3. 部分の present_draw (MONO は (2,1) の 2×2、鍵は (5,2) の 2×2)。矩形の中の書いた画素だけが新しい値、穴と矩形の外は C。鍵の (6,2) は C から 9 に戻る (同色の上書き)。
4. 全面の present_draw で残りの書いた画素が出て、穴は C のまま。
5. もう 1 回は転送 0。
6. GET は書いた画素だけ新しい値。全部が透過の MONO は確定の転送 0。

### 5.1　HAL の列挙と色の入口

| 検査 | 入力 → 観測 |
|---|---|
| gfx2_enum_bounds | packed と専有4面の列挙、端の mode・head の INVAL と出力不変、fmt_scanout の bit 0。EDID: blocks=0 の block 0 は NOSYS・1 は INVAL (edid の呼出し 0)、block 256 は connector の照会も 0 回の INVAL (照会が IO でも入口が先)、blocks=2 は 1 が転記・2 が INVAL、故障は IO で出力不変 |
| gfx2_present_retry | 色の範囲の端、転送の失敗の後の再試行、部分転送の後の残り。RGB888: dac_bits 6 で {0x000103, 0x7f80fe, 0xff0000} → 提供者と影が {0x000004, 0x7d82ff, 0xff0000}、8 では要求値のまま。色数 0 は NOSYS・提供者 0 回 (apply_palette の無い提供者には届く)。BUSY は影が旧・LOST なし、IO は LOST 1 回 |

### 5.2　mode の切替と scan_pool

| 検査 | 入力 → 観測 |
|---|---|
| gfx2_modeset_failure | 提供者の IO → LOST・世代 +1・stop 1 回・head の欄と scan は前のまま。quiesce の失敗 → 提供者 0 回・世代不変。PowerMac の入口は grant の無い時 BUSY |
| gfx2_scan_pool | 固定 packed の mode 設定: 公開 mode_get の末尾の値、通常の面は INVAL で提供者 0 回、同じ要求は早い 0、寸法の違う DISPLAY の alias は成功。v2 の表の提供者では raw の alias の作り直し 0 回 |

登録の値そのものは gfx_provider_boundary、shim の結び直しの 1 回は gfx2_planar_landing、SDK の候補の順は gfx2_draw_l0 が見る。

### 5.3　packed の共通の核

gfx2_packed_core は、代わりの packed の提供者 (2 head、DRAW ごとに別の ctx) を製品の session と HAL に載せる。

| 入力 | 観測 |
|---|---|
| enter → DRAW の取得の失敗 → 成功 → 1 画素の PUT と確定 | enter の後の bind 0 回。NOSPC で出力・枠・dirty・raw が前のまま。成功は DRAW が 0・dirty 空・front 不変・転送 0。変わるのは 1 画素だけ。AGAIN の flip が残れば BUSY、退役すれば成功 |
| head 1 | mode の前の DRAW は NOSYS、raw の role と present(1) は INVAL、head 1 の確定は head 1 の front だけ、head 0 の sid・DRAW は不変 |
| mode_set の拒否 | 確保の NOSPC は提供者 0 回。提供者の BUSY は新しい ctx の返却 1 回で旧 sid のまま |
| mode_set の成功 | 旧 DRAW は STALE、新 DRAW は 0、raw の sid は不変、scanout_sid は新候補。binding を持つ head の flip は、scan の sid が BUSY、DRAW の sid が INVAL |
| mode_set の故障 | 拒否の 4 値は OK のまま。IO・TIMEOUT は LOST・世代 +1。停止の可否で LOST と LOST_HELD。旧 DRAW の口は §2.4 の表 (submit は旧い世代でも今の世代でも STALE)、窓 COPY は故障の前の成功を対照に STALE。続く leave で、LOST は 0・旧 ctx の返却 1 回、LOST_HELD は IO・返却 0 回・dirty の返却 1 回 |
| 回復の試みの故障 | 世代は不変、stop は 1 回 (LOST_HELD からは事前の 1 回と合わせて 2 回)、結果で LOST か LOST_HELD |
| raw の alias の lock・解除の失敗 | lock 中は BUSY、解除の失敗 (実際に失敗させる) の後は IO。固定 scan の DISPLAY 自体は STALE、取り直しは INVAL。どれも提供者 0 回 |
| binding を持つ親の往復 | 順が「全 head の mode → 色 1 回 (0 から 256 件、RGB888 のまま) → bind → 書戻し → 全面の確定 → grant」。譲っている間の scan の参照 1、復帰の後の参照の数は譲る前と同じ。色・bind・確定の失敗は IO・console。head 0 が TrueColor で head 1 が INDEX8 でも、全 head が TrueColor でも、色 256 件が提供者に届く |
| leave・再 enter・session の停止 | head 1 だけの DRAW でも片付く。raw の owner は停止の失敗でも 0。DRAW の lock 3 種は NOSYS |
| INDEX8 の描画 | 番号 0・15・16・255 の PUT と窓 COPY、上の疎な手順、右下へ 1 画素ずれた鍵 COPY の全画素、16,384 画素を超える幅の分割と境の画素 |

帯の SW の単体は gfx2_packed_sw (詳細3)。

### 5.4　GeForce の回復と部品の解除

| 検査 | 入力 → 観測 |
|---|---|
| gfx2_gf_recover | LOST の後、旧 epoch 1 と 2 × 待ちの成否の 4 通りで GART の再開を失敗させる → 戻りは IO、世代不変、今の channel の fence の発行 2 回 (**stop の回数だけでは早い 0 を見分けられない**)、待ちが通れば LOST・だめなら LOST_HELD |
| gfx2_gf_pll | 旧 encoder の停止の後の PLL の BUSY。通常の枝と home の枝 × 復帰の成否 → 復帰できれば BUSY・OK・世代不変、だめなら IO・LOST。LUT の失敗は IO・LOST。どれも公開の後処理 0 回 |
| gfx2_gf_detach | head 1 に DRAW。stop → 完了した fence の回収 → ctx の返却 → 解除の戻り、の順。停止の失敗は sid が STALE・dirty の返却・ctx の返却 0 回・IO・detach の拒否。もう一度も IO |

### 5.5　PEGC の受入

gfx2_pegc_draw (製品の submit・present_draw・色・leave を通す)。

- 2 領域 (x=7・19、y=3、2×2、pitch 5) の PUT → 片方の確定 → もう片方。番号 91。疎な手順、重なる COPY、DRAW→S (確定の転送 0)。
- 同期の窓を外すと present_draw は NOSYS・front 不変・OK のまま・同じ sid。結び直すと同じ present_draw が残りを出し、もう 1 回は 0。
- S と DRAW の pitch が違う 2 行の窓 COPY (末尾 255)。EDID の block 0 は NOSYS・1 は INVAL・番兵不変。vblank を持つと報告しない。
- 初期の全 256 色と、0・1・127・128・254・255 の成分が DAC と GET で一致。DRAW は旧描画を含まず、raw の alias の lock は INVAL。

### 5.6　Cirrus の受入

gfx2_cirrus_draw (WAB の登録・BLT は模型。転送の数は GR31 の START の立上り)。

- 同じ mode は START 0 回で sid と dirty が不変。窓を狭めた初回は NOSPC で出力と VIS が不変。疎な手順、密な FILL と同じ面の COPY は START が 1 回ずつ。
- 発行した BLT の BUSY が残る → 確定は IO・LOST・dirty が残る・DRAW は STALE。続く公開 mode_set は NOSPC で旧 DRAW と VIS が不変。
- LOST の後の leave → 再 enter を 3 通り: ①BUSY のまま → START 0 回で 98 に落ち、VIS・CLIENT・旧 DRAW は不変。②2 回目の塗りだけ止まる → 98 に落ち、VIS は 0、CLIENT は不変。③BUSY が落ちた → Cirrus で上がり、VIS と CLIENT が 0、DRAW を取り直せて 0。
- 色: 番号 20 から {0x000103, 0x7f80fe, 0xff0000} → DAC (0,0,1)・(31,32,63)・(63,0,0)、GET {0x000004, 0x7d82ff, 0xff0000}。離れた 2 つの範囲の更新がその間を変えない。初期の 256 色は DAC の展開値。親子の往復の後も同じ。

### 5.7　Trident の受入

gfx2_trident_draw (実際の部品の初期化と台帳の configure を通す。同期は SHADOW と DIRECT)。GE の画素は gfx2_trident_ge。

- 3 形式の 2 矩形 (最終 2 行、行の余白)、疎な手順、窓 COPY、異 pitch の DRAW→S と重なる COPY。
- 寸法の違う mode を現表示の sid で → 成功、旧 raw と DRAW の sid は STALE、取り直した desc と bb の先頭・pitch・大きさが台帳の CLIENT と一致し、旧描画が新しい最終行の右端まで front に出る。
- DIRECT の CLIENT の lock 中は BUSY、解除の失敗の後は IO、DISPLAY では STALE・INVAL。
- 動画の停止の失敗は BUSY・旧表示。reset の後の失敗は (元が BUSY でも) IO・LOST で、公開 mode_set では戻らず、leave→enter で DRAW が取れる。
- 色は Cirrus と同じ 3 色。565 の間の更新は NOSYS・DAC 0 回で、INDEX8 に戻すと切替の前の色。INDEX8・565 の親子の組で、親の末尾の画素・DRAW・色・mode が戻る。

### 5.8　of_fb の受入

| 検査 | 入力 → 観測 |
|---|---|
| gfx2_of_pixels | 幅の端の語の中の 1 画素だけの確定 → saved はその番号だけ、両隣は未確定を漏らさず、padding と保護行は書込み 0、origin を回した後も同じ。RGB888 の最近の番号、grant が閉じていても適用の口は通る |
| gfx2_of_session | 製品の enter〜leave。番号 15・16・213・255 の PUT と窓 COPY、疎な手順。通常の S の mode_set・flip → scanout_sid がその S、scan 中の free は 0 で CLOSING、続けて別の S で flip できる。DIRECT と設定しても SHADOW、raw の lock は INVAL。同じ色に写した番号 3 と 4 が、片方の色の変更で分かれる。vblank 付きの flip は NOSYS。親が通常の S を走査した往復で scanout_sid・参照・色 256 件が戻る。mode_set の IO → LOST・世代 +1、もう 1 回の公開 mode_set は **BUSY**・提供者 0 回、leave→enter で新しい DRAW (0)。OSRI は OSRI_VIEWER_DESIGN §6 |

### 5.9　GeForce の表示と DRAW の受入

gfx2_gf_display (表示の物理設定・DMA は模型)。

- 形式ごとの PUT・GET・確定 (INDEX8 は home、565・XRGB は通常の V)。head 1 の操作で head 0 の raw の sid・front・DRAW が変わらない。疎な命令、窓、重なる COPY。
- 2 つの head が INDEX8 の時、head 1 の LUT の書込みに (rc の写しなら BUSY になる) 負を返す → IO・LOST・世代 +1、影と cache は旧、head 0 の LUT は新しい値のまま、続く更新は IO。LOST の後の旧口も提供者を呼ばない。
- mode の設定の中の LUT の失敗 → IO・LOST・走査は旧の面に戻る。
- INDEX8 → TrueColor → 色の変更 → INDEX8、home への復帰で、2 つの head が同じ今の表。全 head が TrueColor の間の更新は NOSYS。TrueColor の親の往復の後、INDEX8 に戻した LUT と GET が親の色。
- GART の再開の失敗を公開 mode_set から leave まで通す。確定の転送の故障は IO・LOST で、mode_set の後に新しい DRAW。DPMS が OFF の flip・wait は NOSYS。
- 公開の EDID: 2 block → DDC の故障の間は block 1 が 2 回とも IO → 1 block で読めた後は INVAL。どれも番兵不変。

同じ GeForce の契約を見る検査 (spec は別の設計): gfx2_gf_transfer — 向きごとの byte 一致・行端と番兵・fence の待ち、形式 3 × head 2 × DRAW の S/V 2 の確定、home では **最初の point より前に** 残した fence の待ちが済む事、不適合の NOSYS と世代のずれの IO でパケット 0。gfx2_gf_route — 製品の v1 の停止と 98 への復帰。停止の失敗で binding を持つ leave は IO・LOST_HELD・ctx の返却 0 回、active は PC-98、順は停止 → 出力の選択 → 98 の表示の復帰 → 復帰セルの確かめ → カーソル。gfx2_gf_connector・gfx2_gf_palette・gfx2_gf_flip — 提供者の口の単体。

### 5.10　最初の段の host 模型

この 7 本は 2026-12-05 の最初の段の物で、**2026-12-06 の棚卸しで外した仕組み** (切替の tx、Trident の仮配置、期限の引き回し、候補の一括採用、present の全面退避) の順序を期待 RED として含む。実装の手本にしない。期待 RED は製品の欠けではない。

| 検査 | 今も意味のある観測 |
|---|---|
| gfx2_endpoint_restore | 発行の拒否 (BUSY) の後の head・旧い論理画素 |
| gfx2_candidate_window | tri_hal_mode の戻り (停止の失敗は BUSY、bind の失敗は IO)、経路を切り替え直さない、候補の末行 |
| gfx2_packed_lease | lease の失効と復元の回数 |
| gfx2_tmds_budget | GF の TMDS の発行・復元が期限を採り直さない |
| gfx2_candidate_generation | 登録の失敗の後の旧 adapter の状態 |
| gfx2_packed_prefix | 成功した先頭の後の故障・拒否での kick (S-F-5) |
| gfx2_packed_recovery | 模型だけ (製品の present は復元しない) |

## 6　ビルドと検査の固定

- **native_ops か GfxBackend を変える時**: 型のヘッダは tools/prototypes/ の cirrus・trident・geforce の imports.def の contracts と、build/ の 3 つの module の DEF_SOURCES に在る。足し忘れると世代が変わらず、欄の違う古い部品が読めてしまう。
- 核・geforce.mod・hwdev.mod は同じビルドの組で配る (像の CRC の照合が、違う組を拒む)。G/accel.h や表示の表の署名を変えると HWDEV の契約の生成物も変わる。生成して同じ変更に入れる。
- 登録の表 (gfx_selector.c・display_provider.c) の行は gfx_provider_boundary の変異の目印で、gfx2_session_switch の runner は display_provider.c を文字列で切り出す。並びを変える時は両方を見る。
- sys/hal/gfx/gfx_scroll.c などを sources に持つ検査を新しく登録する時は、tests/infra/collection_contract.py の期待の集合と削除の模型の 2 か所にも足す。期待を登録から導かない (登録の漏れを見つけるための独立の写し)。
- fixture に代わりの定義を足す時は、製品の .c をリンクする・模型・「届いたら trap」のどれか。製品に weak や試験用の分岐を足さない。

## 7　残っている作業

- 最初の段の 7 本 (§5.10) の整理。模型の直しは台帳 GFX2-D12-FIXTURE-MODEL、外した仕組みの期待 RED の撤去は票。
- 実機の観測: GF の 2 head の発色と flip の着地、Trident の 3 形式の LFB の端と別 base の同期、Trident を稼働中 (active) のまま台帳を作り直してから close する順。host の模型では見えない。票。Cirrus は NP21/W 専用 (ユーザー決定 2026-09-29) なので実機の確かめは無い。
- 未確認: GF の video の文脈が持つ色の控え (G/display/palette.c) は、v2 の色の更新では古いまま。次の video の start が表を渡し直すので使われない見込み (コードの読みだけ)。
- 旧口の色の撤去。消すのは gfx_set_palette_hal・gfx_lease_palette・display_provider_set_palette・of_fb_palette の 4 つと、apply_palette の無い枝。**先に試験を公開の口 (gfx2_palette) へ移す**。display_provider_restore_palette と of_fb_restore_palette は PowerMac の文字画面が使うので、残すか先に置き換える。最初の段の 7 本の整理も同じ段で行う。票。
- 窓 COPY の LOST の分け方 (§2.4) を直す。次に HAL/window_copy.c を触る時。票。
- HAL/display.c の flip_poll は、flip_done の NOSYS を着地として扱う枝を残している (この設計は外すと決めていた)。今の提供者では pending ができず届かないので、消してよい (PM 決定 2026-12-23)。票。
- 公開 flip の成功を GX から通す試験はV3_PLAN §9 の GFX2-FLIP-PUBLIC。

## 8　採らなかった物（シングルタスクの棚卸し）

ユーザー指示 (2026-12-06)「設計書のシングルタスクで過剰な部分を訂正」による。**また足さない事。**

| 採らない物 | 代わりに足りる物 |
|---|---|
| 表の版・size・常駐範囲の検査、候補の表の一括採用 | module ABI の世代の照合 |
| 切替の tx、着地の状態、started/restored の記録 | session と gfx2_mode_set・gfx2_flip。成功の後の commit |
| 入口の絶対期限の引き回し、行ごと・LUT の entry ごとの期限 | 既存の定数の期限 |
| Trident の仮配置と旧配置への巻戻し | 既存の configure |
| 通知の仮保存、範囲不明の IO の後の DRAW の隔離と張り替え | adapter の LOST |
| present の区間の退避・復元・緊急の CUI | 故障は LOST、画面は leave で戻る |
| 仮所有中の BUSY、全入口の照合 | 入口の owner・grant の照合 1 回 |
| 色の途中の失敗の巻戻し | IO で LOST。完了点は 1 つ |
| Cirrus の旧 DRAW を残す再結線、CPU での確定 | 私有の V は 1 つ、占有中は NOSPC |
| 部品を残した解除で EDID の範囲を捨てる入口 | §2.2 の 3 つの境 |
| mode_set だけで of_fb の装置を用意し直す口、CLIENT だけの別の帳簿 | leave→enter、共通の scan の帳簿 |

関係するユーザー決定 (原文は票の §0): 2026-12-05 PowerMac は描画ライブラリを静的リンク / 2026-12-06「最初の present まで残す」「譲る前に全部確定」/ 2026-12-10「OK」(⑨ は揃える) / 2026-12-11「⑥受入れ・⑦後で確かめる (推奨)」と 2026-12-15 の U72 (⑦ の試験の取り下げ)。
