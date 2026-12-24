# 段 G: PowerMac の GUI の部品 (libos32gui) を shlib にして GUI のアプリを動かす — 設計 r2
出所: ppc-gui-shlib/DESIGN.final.md、Fable r2 に Opus・sol のレビューを反映、PM 確定 (2026-12-24)

> 状態: **実装中 (2026-12-24)** — G0 (単独の生成目標) と G1 (起動の時の読み込み・案内) まで。以下の現状と未確認の印は設計時点。

> 読んだ木: gui-shlib-read (main 177aefb4e)。大きさは ppc-hidpad-h7 の作業木 (1c4a8f124、12-24 に組んだ PC-98 と PowerMac の実物) を ls・size・nm・readelf で読んだ。ビルド・試験・QEMU は回していない。
> 印: **[確]** = 実物で確かめた、**[推]** = 推測、**[未]** = 組んだ事・動かした事が無い。

## r1 → r2 の変更 (採否の番号)

1. 起動権限は `APP_MK_sh.powermac` に `--launcher`。c-gui/sh.bin の別規則を消す。apps.mk の launcher の選択 の絞りは端末のために外す (§6・§7)。
2. prepare の失敗の出口を 1 つにし、必ず `console_text_gdc_start()`。loading の出す順を書いた (§3)。
3. G0 の条件を「SDAREL 0、.got2/.fixup は data の範囲内」に。逆アセンブルで r13・r2 を 1 回見て報告 (§4・§8)。
4. .g16 と preload16 の規則を build/assets.mk から build/font-fetch.mk へ (§7、G2)。
5. 順を G0 → G1 → (A2 → B1 → B2 → C1) → G2 → G3 → G5 に。G2 は deploy.yaml の行で GUI.PKG。install_packages.py に足す案は捨てた。N3 との分担を書いた (§3・§5・§8)。
6. 試しの像との 2 重の避け方を 1 行 (§5)。
7. 検査の漏れを §8 に足し、「手元で回す」と「入れた後の週次」を分けた。
8. 「Loading gshell...」の違いを §2 に足し、G1 で PC-98 の文言に揃える。
9. `--api 51`、Rust の target・stamp・guarded linker、リンクの順と group をコマンド列で (§4)。
10. shlib が無いだけなら gshell は始まる、配置の拒否だけ CUI へ、を §1・§2・§3 に。
11. 荷物の項目はディレクトリも数える。GUI.PKG の数で書き直した (§5)。
12. G0 の検査を 3 点に削り、G4 を G3 に畳み、§3 の「束に足す」を消した。
13. G5 の完了条件に「音と GUI の両方を使う試験のアプリを開いて閉じて空きが戻る」。変異 2 本。
14. root の残り 4 KB は PR #68 と H7 を重ねた製品 CD の値 (H7 だけなら 925,696 B) と注記 (§5)。
- §9 は「PM が決めた事」の表に替えた。

## 0. 要旨

- カーネルの shlib の仕組み (sys/kern/mm/shlib.c) は **PowerMac の製品の像に既にリンクされ、音 (libos32snd.shlib) で動いている** [確: PPCKERN.ELF の nm に shlib_addrspace_attach・gui_frames、HOOK_shlib = FEATURE_EXEC (build/sources/hooks.mk の HOOK_shlib)]。足りないのは「GUI の像を組む・置く・起動時に読む・断りを見せる」の 4 つで、新しい仕組みは要らない。KAPI は足さない。
- root には何も足さない。GUI の物は **HDD の GUI.PKG だけ** (N2 の C1 の後、deploy.yaml の行から)。PC-98 の起動 FD (MINIMAL に GUI が無い、build/packages.yaml の MINIMAL) と同じ形。
- 製品で GUI を起動する口 (`os32gui`・`GUI=1`) はこの段に含める (§6)。含めないと利用者の入口で受け入れられない。

## 1. 実物の確認

### 1-1. PC-98 の shlib の一生 [確]

| 局面 | 所 | 中身 |
|---|---|---|
| 組む | build/programs.mk の libos32gui.shlib、sdk/link/shlib.ld、userland/rust/libos32gui/src/shlib.rs の global_asm! | `cargo -p libos32gui --features shlib` → gx_shlib_context.o (`-DGX_SHLIB`) + libmath・gfx2・libcfg・libhost・libc・libgcc と `--allow-multiple-definition` でリンク → objcopy → `mkshlib.py --api 51`。先頭 4 KB が表 (version 3、125 本) |
| 置く | userland/deploy.yaml の libos32gui.shlib | `/sys/lib/libos32gui.shlib`、tags [gui] → GUI.PKG (Normal 以上)。起動 FD には無い |
| 起動時に読む | sys/platform/pc98/kernel.c の platform_boot_services → shlib.c の shlib_init (load_image) | 常駐シェルの前に 1 回。無ければ黙って未ロード。ページごとに LEDGER_OWNER_SHLIB で確保、text は arch_exec_publish (shlib.c の load_image) |
| 版と配置の照合 | shlib.c の load_image と os32x_hdr.c の os32x_layout_check | OS32X の世代・KAPI の配置・min_api、flags == SHLIB、load_addr、表の magic・protocol・ページ数・entry の範囲。アプリの側は stub.rs の bind が版と本数を見て合わなければ終了 |
| 起動を断る | sys/kern/exec/exec_image_map.inc の exec_image_reject_reason | shlib_protocol≠0 で未ロードなら "Error: required shared library is not loaded" |
| アプリごとの .data の写し | exec_image_map.inc の exec_ring3_extra_pages → shlib.c の attach_image | text は同じ物理ページを RO+USER、data+bss は原本から 1 ページずつ写して RW+USER。物理の予算に data_pages を足す (exec_launch.inc の exec_launch) |
| 切り離し・後始末 | sys/kern/exec/exec_finish.inc の exec_free_private → shlib.c の shlib_addrspace_detach・detach_image | text の対応を外し、アプリの持ち分の data を解放、空の PT を落とす。原本は残る |
| GUI を断る案内 | sys/platform/pc98/kernel_gui_shlib.inc の kernel_gui_shlib_ready、kernel.c の pc98_shell_prepare・pc98_shell_failure、sys/kern/init/shell_loop.c の shell_loop_run | 配置違い・要求版の時だけ GUI を始めずに CUI へ。**shlib が無いだけなら gshell は始まる** (kernel_gui_shlib.inc の kernel_gui_shlib_ready、gshell は静的)。アプリの起動が上の行で断られる。gshell の読み込み失敗・3 回落ちたを足した 4 文言を次の CUI の画面に赤で出す |

### 1-2. PowerMac で足りない物

1. `shlib_init()` を呼ぶ所が無い (sys/platform/powermac/exec_boot.c の pm_exec_boot、ppc_kernel.c の platform_boot_run)。
2. shlib.c の load_image が PPC32 のフラグを落とすのは音の像だけ。GUI の像 (SHLIB|PPC32) はフラグの照合 で黙って断られる。
3. sdk/link/ppc/shlib.ld の __shlib_base が 0x80080000 固定 (音専用)。.got・.got2・.fixup の行き先も無い。
4. tools/mkshlib.py の main が PowerMac では `--entries` (音) を必須にしている。
5. build/ppc-user.mk に GUI の shlib の規則が無い (PPC_CLIENT_LIB は静的の gui-client)。`-DGX_SHLIB` の context.o も無い。
6. GUI のアプリを組む汎用の Rust の規則が無い (term・mpegrs の個別だけ)。
7. HDD の荷物に gshell・shlib・アプリ・フォントが無い。.g16 を作る規則は build/assets.mk の g16 生成規則 (PowerMac は font-fetch.mk だけを読む、ppc-powermac.mk の font-fetch.mk の取り込み)。
8. sys/platform/powermac/shell_loop_ops.c の prepare・gui_default・loading が `OS32_C_GUI` の時だけ GUI を用意し、gui_default は固定値。loading は "Loading /bin/gshell.bin" (PC-98 は "Loading gshell...")。
9. 断りの文言が PC-98 の置き場にある (kernel_gui_shlib.inc、kernel.c の pc98_shell_failure)。
10. 製品の sh.bin に起動権限が無い: sh.bin は `APP_CONF_SH` を通らず `APP_MK_sh.powermac` (build/apps.mk の APP_MK_sh.powermac、ppc-user.mk の sh.bin) で決まる。apps.mk の launcher の選択 の launcher の絞り (pc98 だけ) は端末に効く。
11. os32x_hdr.c の os32x_layout_check と sdk/mkos32x.py の main が PowerMac の「音 + GUI」のアプリを断る。

## 2. PC-98 と PowerMac を並べる

| 項目 | PC-98 (今) | PowerMac (この段の後) | 違いの扱い |
|---|---|---|---|
| 読み込みの時機 | 起動時に 1 回、常駐シェルの前 | 同じ (pm_exec_boot の exec_init の後) | 揃える。呼ぶ 1 行は各機種の起動の順の中 (起動の骨格の共通化は別の段) |
| 置き場 | /sys/lib/libos32gui.shlib、HDD だけ | 同じ | 揃える |
| 版と配置の照合 | shlib.c の load_image、stub.rs の bind | 同じコード。PPC32 のフラグだけ落としてから比べる | 物理 (CPU が違う印)。可否は arch_exec_image_accept が先に見ている |
| OS32X ヘッダ・表のバイト順 | ヘッダは LE の並び、表は LE | ヘッダは LE の並び (os32x_decode が le32_rd)、**表は BE** (カーネルと同じ向きで直に読む) | 物理。mkshlib.py は elf.endian で読み書きする (音で実績) |
| ページの属性 | text RO+USER (全アプリで同じ物理)、data RW+USER (アプリごと) | 同じ呼び出し (paging_addrspace_map_user、音で実績) | 同じ。実行不可の印は両機種とも付けない (7450 はページ単位の実行禁止が無い) |
| cache の同期 | arch_exec_publish は無操作 [推] | 既にある実装を使う: dcbst → sync → icbi → sync; isync (sys/arch/ppc/exec_cache.c の arch_exec_publish [確])。shlib.c の load_image が text の全ページに呼ぶ | 物理。共通の口の裏 |
| 小データ・TOC | 無し | r13・r2 を使わない: C は -msdata=none (build/arch/ppc.mk の -msdata)、libc.a・libgcc.a に SDAREL の再配置 0 件 [確]、Rust は static [推] | 物理。検査で .sdata 由来の再配置が無い事を見る (§4) |
| shlib が無い時 | gshell は始まる。アプリだけ "Error: required shared library is not loaded" | 同じ | 揃える |
| gshell が無い時 | "gshell load failed -> CUI shell" | 同じ文言 | 揃える (文言を共通の所へ、§3) |
| 読み込み中の 1 行 | "Loading gshell..."・"Loading shell..." | 今は "Loading /bin/gshell.bin" → PC-98 の文言に | 理由なし → 揃える (G1) |
| 配置違い・要求版の案内 | "GUI shlib: rebuild required (KAPI data layout) -> CUI shell" ほか。GUI を始めない | 同じ文言・同じ分かれ方。出す先は FB の文字端末 | 文言は揃える。出す面は物理 |
| 画面が GUI に使えない時 | 無い | "GUI: display mode not supported -> CUI shell" | 物理 (256 色の表・OF の FB)。PM 決定 9-4 |
| 音 + GUI のアプリ | 可 (重なりは shlib.c の shlib_sound_acquire) | 可にする (禁止 2 か所を外す) | 理由なし → 揃える (段 G5) |
| GUI の自動起動 | system.cfg の `GUI=1` (kernel.c の pc98_gui_default) | 同じキー | 揃える |
| 荷物の区分 | GUI.PKG (Normal 以上) | 同じ (C1 の後に G2) | 揃える |
| 端末の名前と区分 | /usr/bin/t5a_display.bin (GUI.PKG、本線が DEBUG から変える) | 同じ | 揃える (ユーザー 2026-12-24) |
| sh.bin の起動権限 | 有り | 有り (`APP_MK_sh.powermac`) | 揃える |

## 3. 部品の境目

新しい仕組みは作らない。共通に寄せるのは文言だけ。

```c
/* (1) sys/kern/mm/shlib.c load_image — 63 行目を置き換え (共通) */
u32 flags = oh.flags & ~OS32X_FLAG_PPC32;  /* 機種の可否は os32x_layout_check が済ませた */

/* (2) sys/platform/powermac/exec_boot.c pm_exec_boot — exec_init() の後に 1 行 */
shlib_init();                               /* 無ければ黙って未ロード。返り値は見ない (PC-98 と同じ) */

/* (3) sys/include/gui_fallback.h + sys/kern/init/gui_fallback.c (新規、共通、FEATURE_EXEC の束) */
struct gui_fallback { const char *warning; const char *help; };  /* help は NULL あり */
/* GUI を始める前。0 = 進める。1 = CUI へ (out に文言)。shlib_reject_reason() を読むだけ */
int gui_fallback_shlib(struct gui_fallback *out);
/* gshell の exec が負で戻った後。必ず warning を入れる (crashed 3x / newer kernel / rebuild / load failed) */
void gui_fallback_exec(int rc, int layout_rejected, struct gui_fallback *out);
```

- PC-98: kernel_gui_shlib.inc と pc98_shell_failure は文言の選びを (3) に替え、TVRAM に出す所と直列の `[boot]` の行は今のまま残す。文言は 1 字も変えない。
- PowerMac: shell_loop_ops.c の `prepare`・`failure`・`loading` を次の形に。`OS32_C_GUI` の分岐は gui_default の 1 か所だけ残す (試しの像は自動で GUI に入る)。

```c
static struct gui_fallback pending;                 /* 次の CUI の loading で 1 回出して消す */
/* gui_default: OS32_C_GUI なら 1、製品は sysconfig_get_int(SYS_SYSTEM_CFG, "GUI", 0) == 1 (PC-98 と同じキー) */
static int prepare(int gui) {                       /* 0 進める / 1 KCG 無し / 2 GUI の前提無し */
    int why = 0;
    if (gui) {
        if (!kcg_file_ready()) why = 1;
        else if (gui_fallback_shlib(&pending)) why = 2;            /* 配置違い・要求版だけ。無いだけなら 0 */
        else if (!pm_rh_full_colors()->clut) why = 3;
        else {
            gfx_prepare_backend();
            if (of_fb_ready() && g_backend == &gfx_backend_of_fb) {
                gfx_client_to_gshell(); shell_print("Loading gshell...\n", ATTR_WHITE); console_text_gdc_stop(); return 0;
            }
            why = 3;
        }
        if (why == 3) { pending.warning = "GUI: display mode not supported -> CUI shell"; pending.help = 0; why = 2; }
    }
    console_text_gdc_start();                       /* 出口は 1 つ。CUI と、GUI を断った全部がここを通る */
    return why;
}
/* failure: gui なら gui_fallback_exec(rc, exec_layout_rejected(), &pending) だけ。CUI は今のまま停止 */
static void loading(const char *path, int gui) {
    if (gui) return;                            /* 行は prepare が画面を止める前に出す */
    if (pending.warning) { shell_print(pending.warning, 赤); 改行;
                           if (pending.help) { shell_print(pending.help, 赤); 改行; } pending = (struct gui_fallback){0}; }
    shell_print("Loading shell...\n", ATTR_WHITE);        /* 案内 → 補足 → Loading の順 (PC-98 の画面の並びと同じ) */
}
```

- 共通ループは prepare(1) が断ると prepare(0) を呼ばずに CUI を起こす (shell_loop.c の shell_loop_run)。だから prepare の中で文字端末を戻す。GUI が負で戻った後は result が表示を手放し、次の周の prepare(0) が戻す (今と同じ)。
- `gui_fallback_shlib` は shlib_reject_reason() が LAYOUT・MIN_API の時だけ 1。**ファイルが無い・未ロードは 0** (PC-98 と同じ分かれ方)。その時 gshell が在れば GUI は始まり、アプリの起動だけが断られる。gshell も無ければ exec が負で戻り "gshell load failed -> CUI shell"。
- GUI の前後の画面消去 (N3 との分担でこの段): `delay_clear` を `idle_wait_step(); console_session_clear();` に (sys/kern/console/console.c の console_session_clear は共通)。boot.log と sfs は N3 のまま。
- tests/support/gfx_powermac_shell.c は今の prepare を前提にする (断った時 sink == 0)。上の形はそれを保つ。shlib の拒否・表示の条件・CUI への復帰の 3 場合を同じ fixture に足す。
- **absent/exec_shlib.c**: 触らない。HOOK_shlib は FEATURE_EXEC と同じ値で、absent の束は FEATURE_EXEC=1 の時だけ引かれる (build/select.mk の absent の選択) ので、どの像にも入っていない [確]。消すかはフックの仕組みの持ち主 (本線) の片付け。
- 触らない物: shlib.c の attach・detach・read_page、exec の予算、stub.rs、shlib.rs の表、KAPI。

## 4. PPC の生成物

| 点 | 設計 | 確かさ |
|---|---|---|
| target と再配置 | sdk/rust/powerpc-os32-none.json (cpu 750、BE、relocation-model static、panic abort)。gshell・term・guiprob と同じ。位置依存で実行時の再配置なし、`.long` は R_PPC_ADDR32 [推]。text+data は 128 ページ以下 (音と重ならない、shlib.c の shlib_sound_acquire) | [確] この target で libos32gui の本体 (静的) は組めて guiprob が動いている |
| cargo | 下のコマンド列。静的の gui-client と target-dir を分ける (feature が違うと組み直しが往復する) | [未] `--features shlib` を PPC で組んだ事が無い。global_asm の `.section .shlib_hdr,"a",@progbits` と `.long sym` は PPC のアセンブラでも通るはず [推] |
| .rodata の中の番地 | static なので vtable・&str の番地は .rodata に入りリンク時に決まる。text 側 (全アプリ共有) に置いてよい | [推]。x86 の shlib.ld は `.data.rel.ro*` を data 側へ送る。PPC は `.data*` が拾う |
| 小データ r13/r2 | 使わない (§2)。crt0 を通らないので、使っていたら r13 が未設定で壊れる | libc・libgcc は [確]、Rust の出力は [未] → 検査は SDAREL の再配置 0 を見る。G0 で最終 ELF を逆アセンブルし、r13・r2 を基準にした読み書きが無い事を 1 回確かめて報告に書く (検査には入れない) |
| C の部品とリンクの順 | context.o (`-DGX_SHLIB`) を group の前に置き、libos32gfx2.a の同じ member が引かれないようにする (programs.mk の libos32gui.shlib と同じ)。group は gfx2・cfg/host/utf8・Rust の順、その後に -lc -lgcc。`--allow-multiple-definition` は付けない (G0 の実物で大域の定義の重複は 0 件)。link_guard.py・check_link_target.py が nano の割り当て器なしの GUI の像を通すかは [未] (音は -lc だけで通っている) | [未] `--no-undefined` で閉じるか。x86 は KAPI の割り当て器を GX_SHLIB で選ぶ。PPC の nano の割り当て器 (libos32nano.a) を引かずに閉じる事を map で確かめる |
| sdk/link/ppc/shlib.ld | **今のままでは使えない** (0x80080000 固定)。直し: 基点を x86 と同じ `. = DEFINED(__os32_sound_image) ? 0x80080000 : 0x80000000;` に、音のリンク (build/ppc-user.mk の PPC_SND) に `--defsym=__os32_sound_image=1` を足す。`.data` に `*(.got .got.* .got2 .fixup)` を足し、ASSERT の文言から sound を外す。.got2/.fixup は data の範囲 (__shlib_data_start〜end) に入る事が条件 | 音の .shlib がバイト不変である事を完了条件に [未] |
| mkshlib.py | PowerMac で `--entries` 無しを許す (GUI の表を check_table で照合、base = MEM_SHLIB_BASE)。**`--api 51` を付ける** (既定は 1、PC-98 は 51)。bss の出し方 (`__bss_end - image_end`) と PPC32 のフラグは今の PPC の枝のまま | [確] 読んだ。GUI の PPC の像を通した事は無い [未] |

```make
PPC_GUISH := $(PPC_USER_OUT)/gui-shlib
PPC_GUISH_LIB := $(PPC_GUISH)/cargo/powerpc-os32-none/release/liblibos32gui.a
$(PPC_GUISH_LIB): ppc-guish-cargo       # 既存の PPC の cargo と同じ環境 (ppc-user.mk の ppc-client-cargo): target・stamp・cross の PATH
	cd userland/rust && PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_PPC_RESIDENT=1 OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release -p libos32gui --features shlib --target ../../sdk/rust/powerpc-os32-none.json --target-dir $(abspath $(PPC_GUISH)/cargo)
$(PPC_GUISH)/context.o: userland/lib/gfx/v2/context.c
	$(CC) $(PPC_USER_FLAGS) -I. -Isys/include -DGX_SHLIB -MMD -MP -c $< -o $@
$(PPC_GUISH)/libos32gui.elf: ...        # 音 (ppc-user.mk の PPC_SND) と同じ guarded linker。inputs.json・map も同じ形
	$(PPC_GUARDED_LD) -m elf32ppc --no-undefined --gc-sections -z noexecstack -T sdk/link/ppc/shlib.ld -Map=$(PPC_GUISH)/libos32gui.map -o $@ \
	  $(PPC_GUISH)/context.o --start-group $(PPC_GFX2) $(PPC_CLIENT_OBJ) $(PPC_GUISH_LIB) --end-group -L$(dir $(PPC_USER_LIBC)) -L$(dir $(PPC_USER_LIBGCC)) -lc -lgcc
	$(OBJCOPY) -O binary $@ $(PPC_GUISH)/libos32gui.raw
	python3 -B tools/mkshlib.py $(PPC_GUISH)/libos32gui.raw $(PPC_GUISH)/libos32gui.shlib --elf $@ --api 51 --target $(SDK_TARGET)
```

## 5. 置き場と大きさ

**root には足さない。** 製品 CD の root の残り 4 KB は PR #68 (音) と H7 を重ねて組んだ製品 CD の値 (1,044,480 B)。H7 だけの木では 925,696 B。どちらでも GUI の物 (最小 600 KB 超) は入らない。

置き場は **userland/deploy.yaml の行** (C1 の後)。新しい一覧は作らない。

| 物 | 置き場 (HDD) | 荷物 | 大きさ | 出所 |
|---|---|---|---|---|
| libos32gui.shlib | /sys/lib/ | GUI | 226,195 B | G0 実測 (OS32X ヘッダ 64 B 込み) |
| gshell.bin (features 無しの製品版) | /bin/ | GUI | 約 372 KB | 試しの像 371,568 B [確] (c_gui_accept 付き) |
| filer.bin・edit_gui.bin・about.bin | /usr/bin/ | GUI | 約 71・61・23 KB [推] | PC-98 63,424・54,592・20,896 B × 1.12 |
| フォント 5 本 (東雲 TTF・g16、Inconsolata、許諾 2) | /usr/share/fonts/ | GUI | 2,358 KB [確] | C1 が既に GUI.PKG に入れる (§5-1)。G2 では足さない |
| 端末 t5a_display.bin | /usr/bin/ | GUI | 60,528 B [確] | 今の c-gui/term.bin と同じ中身 (既に stub 経由)。PM 決定 9-2 |

- **G2 で deploy.yaml にする事**: gshell・shlib・filer・edit_gui・about・t5a_display の 6 行を PowerMac にも出す (B1 が付けた `machines: [pc98]` の印があれば外す。tags は 6 行とも gui、端末も gui (§10))。host の道は B1 の `host_for`・`--dir user=` の決まりに従う (A2 の後の置き場 system/・diag/)。§4-1 は読んでいないので行の書き方は実装者が B1 の実物に合わせる [未]。
- **項目の数** (ファイル + ディレクトリ、mkpkg.py の split_files・entry_dirs): GUI.PKG = ファイル 10 (実行像 5 + フォント 5) + ディレクトリ 7 (/bin・/sys・/sys/lib・/usr・/usr/bin・/usr/share・/usr/share/fonts) (端末で +1) = **18 項目**。128 に遠く、分かれない。展開の順は BOOT → MINIMAL → GUI → NORMAL → DEBUG (packages.yaml の 展開順)。
- **試しの像との 2 重**: PPC_C_GUI=1 の像は gshell (c_gui_accept 付き) を root に持つ。C1 の後は同じ出力先の gshell が GUI.PKG にも入り、root と荷物で 2 重になる。避け方: 試しの像は root だけで使う物なので、PPC_C_GUI=1 の時は荷物の計画から tags gui・test の行を外す (計画に絞りの口が無ければ、試しの像では荷物を組まない)。term・sh は試しの像の root から外す (PM 決定 9-5)。
- **CD 起動の利用者に見える事**: CUI で起動する (今と同じ)。`os32gui` を打つと "gshell load failed -> CUI shell" が出て CUI に戻る。system.cfg に書けない旨の黄色の行 (M_GUI_TIMEOUT) も出る [推: cmd_sys.c の os32gui]。GUI は HDD に Normal 以上で入れた後だけ。PC-98 の起動 FD と同じ。
- **常駐のメモリ**: HDD 起動で shlib が在れば常に + 60 ページ (240 KiB、表 1 + text・rodata 46 + data と bss の原本 13) [G0 実測、PC-98 は 55 ページ]。Minimal の導入と CD 起動は 0。GUI のアプリ 1 本あたり shlib の data と bss 13 ページ (52 KiB) + 自分の像。gshell は GUI の間だけ 662 KB [確]。

## 6. 製品で GUI を起動できるようにするか

**この段に含める。** TASK_PPC_ALIGN_X86 §6 の G1・G2 と同じ範囲で、分けると shlib を利用者の入口で受け入れられない。

| 要る物 | 今 | する事 |
|---|---|---|
| `os32gui` (切り替え・on・off・-t) | 共通のシェルに既にある (cmd_sys.c の os32gui)。PowerMac の製品でも打てるが prepare が 2 を返す | §3 の prepare |
| 自動起動 | PC-98 は system.cfg の `GUI=1`。**`AUTOGUI` という名前は木に無い** | gui_default を同じキーに |
| Settings・GUI → CUI・落ちた時・日本語入力 | gshell の内蔵と共通ループ (shell_loop.c の shell_loop_run)、settings.db・sqlite.mod・fep.mod は HDD に既にある | 変更なし (文言だけ §3)。受入で見る |
| 端末と sh | sh.bin に起動権限が無い | `APP_MK_sh.powermac` に `--launcher` (製品の sh.bin のヘッダが 1 ビット変わる)。c-gui/sh.bin の別規則 (ppc-user.mk の c-gui/sh.bin) を消す。端末は apps.mk の launcher の選択 の pc98 の絞りを外して app.conf の launcher を効かせる |
| `os32gui -t` (gserial の時間切れ) | PowerMac は直列が記録だけ。LAN の rshell の側の動きは読んでいない | [未] G3 で確かめ、違えば PM に上げる |

G4 実機は範囲外 (画面 1920x1200 と CLUT の条件、U41)。受入は QEMU mac99。

## 7. ファイルごとの変更

| ファイル | 新/変 | 行 | 段 |
|---|---|---|---|
| sdk/link/ppc/shlib.ld | 変 | 6 | G0 |
| tools/mkshlib.py | 変 | 8 | G0 |
| build/ppc-user.mk (shlib の規則、音に defsym) | 変 | 30 | G0 |
| tests/gfx/ppc_gui_shlib_image.py + registry | 新 | 60 | G0 |
| sys/kern/mm/shlib.c | 変 | 2 | G1 |
| sys/include/gui_fallback.h、sys/kern/init/gui_fallback.c | 新 | 15 + 45 | G1 |
| build/sources/common.mk・ownership.mk (新しい 2 本) | 変 | 4 | G1 |
| sys/platform/pc98/kernel_gui_shlib.inc、kernel.c (failure) | 変 | 25 | G1 |
| sys/platform/powermac/exec_boot.c、shell_loop_ops.c | 変 | 2 + 55 | G1 |
| tests/support/gfx_powermac_shell.c (3 場合)、gui_fallback_host.py + registry | 変・新 | 25 + 70 | G1 |
| build/font-fetch.mk ← build/assets.mk (.g16・preload16 の規則を移す) | 変 | 15 | G2 |
| build/apps.mk (`APP_MK_sh.powermac`・launcher の選択)、build/ppc-user.mk (`PPC_RUST_APP` の型、term → t5a_display、c-gui/sh.bin を消す) | 変 | 50 | G2 |
| userland/deploy.yaml (6 行の印)、build/targets/ppc-powermac.mk (試しの像から term・sh、荷物の絞り) | 変 | 20 | G2 |
| tests: C1 の後の期待 (expand_plan(machine='powermac') から引くので写しは無い)、ppc_gui_media の expect と変異 | 変 | 20 | G2 |
| tests/system/ppc_gui_product.py + registry (weekly_only) | 新 | 150 | G3 |
| docs: ARCH_COMPAT_CONTRACT §9、TASK_PPC_ALIGN_X86 §6、DEFERRED_TESTS、ppc_gui_accept.md、08_build.md、design/platform/powermac/README.md | 変 | 40 | G3 |
| sys/kern/exec/os32x_hdr.c の os32x_layout_check、sdk/mkos32x.py の main、試験のアプリ 1 本、対の検査 | 変・新 | 10 + 60 | G5 |

## 8. 段の分け方

順: **G0 → G1 → (荷物の共通化 A2 → B1 → B2 → C1、APP_AND_PACKAGE_UNIFY_DESIGN §7) → G2 → G3 → G5**。一直線、実装は 1 枠。どの段も 6 構成を組んでから返す。G0・G1 は C1 を待たない (荷物に触らない)。

「手元」= 実装者が返す前に回す: 週次専用でない触った検査 (os32-touched-checks で引く) + 名指しの週次。「週次」= 入れた後の週次で見る (手元では回さない)。

| 段 | 中身 | 手元で回す | 入れた後の週次 | 足す検査 (変異) | 完了条件 |
|---|---|---|---|---|---|
| **G0** 半日 | PPC の libos32gui.shlib を組む。像には入れない | ppc_sndl_exec、gfx2_draw_abi・gfx2_mpeg_export (mkshlib が入力)、include_layers・link_layers の powermac | ppc_sndl_image・ppc_sndl_host・ppc_media_build | `ppc_gui_shlib_image` (host): PPC32 の印・SDAREL の再配置 0・128 ページ以下の 3 点だけ (表・番地・ページ数は mkshlib.py が断る)。変異 2: mkshlib の PPC32 を外す、C の 1 本を -msdata=sysv で組む | 音の .shlib と製品の全生成物がバイト不変。.got2/.fixup が data の範囲内。逆アセンブルで r13・r2 の基準の読み書きが無い事、text・data・bss のページ数の実測、§4 の [未] の結果を報告に書く |
| **G1** 1 日 | §3 の全部 (PPC32 の印、shlib_init、文言の共通化、prepare・failure・loading・delay_clear、Loading の文言) | gfx_powermac_shell、src_owner、gui_fallback_host、include_layers・link_layers の powermac。PC-98 は `make all` | shell_switch_gate、input_exec_entry、ppc_link_session、pcm_boot_order、gfx2_ext2d_entry、build_sources、ppc_boot・ppc_boot_74xx、ring3_instructions | `gui_fallback_host` (host): 理由 → 文言の表。変異 2: MIN_API と LAYOUT の文言を入れ替え、prepare の出口の console_text_gdc_start を消す (gfx_powermac_shell が落ちる) | PC-98 の文言がバイト列で前と同じ (strings の差分)。CD 起動の PowerMac で `os32gui` → "gshell load failed -> CUI shell" の後に "Loading shell..." (rshell で 1 回、NOICOUNT)。root の増分 0 |
| (N2) | A2 → B1 → B2 → C1 | — | — | — | 別の設計。G2 は C1 が main に入ってから |
| **G2** 1 日 | deploy.yaml の 6 行、`PPC_RUST_APP` の型、起動権限、.g16 の規則の移動、試しの像から term・sh | 触った週次専用でない検査、ppc_hdd_install_7450 (名指しの 1 本) | ppc_install_media、ppc_media_build、ppc_fd_media、build_identity、third_party_licenses、ppc_sndl_product、ppc_gui_media、ほかの ppc_hdd_install_* | 新規なし。変異 2: deploy.yaml の shlib の行に `machines: [pc98]` → GUI.PKG に無い、`APP_MK_sh.powermac` の --launcher を消す → sh.bin のヘッダ | GUI.PKG 18 項目、実行像と .shlib の全部に PPC32、PC-98 の荷物は不変。root.iso の差は sh.bin のヘッダの 1 ビットと試しの像だけ。PC-98 の .g16 がバイト不変 |
| **G3** 1 日 | 受入、自動の検査、文書。台帳 **PPC-GUI-TERM-SH-1 を閉じる** | ext2_format_shell (gui の case を PowerMac に戻す)、文書の検査 | ppc_gui_product | `ppc_gui_product` (weekly_only、mac99 7450・7400): Normal の導入 → HDD 起動 → rshell で `os32gui` → 端末を起動して `ver` → CUI へ戻る。変異 1: pm_exec_boot の shlib_init を消す → "required shared library is not loaded" | 下の受入が 7450・7400 で通る。icount 無しで先に数える。ARCH_COMPAT §9 の 2 行を「揃った」に |
| **G5** 半日 | PowerMac の「音 + GUI」の禁止を外す (os32x_hdr.c の os32x_layout_check、mkos32x.py の main) | 触った週次専用でない検査 (ppc_sndl_exec ほか) | midi_abi、ppc_sndl_image・host・product | 変異 2 (既存の「断る」の変異の付け替え) | 音と GUI の両方を使う小さい試験のアプリ 1 本を gshell から開いて閉じ、空きページが開く前と同じに戻る (QEMU、HDD 起動)。音だけのアプリの生成物が不変 |

受入 (G3、利用者の入口、PC-98 と同じ手順。pc98emu に依頼、HDD 起動が主):
1. 製品 CD から Normal で導入 → HDD 起動 → `os32gui` → デスクトップ。`os32gui on` → 再起動で GUI から始まる → `os32gui off`。
2. Start → File Manager、Programs → t5a_display・edit_gui・about、Start → Settings... が開く。
3. 端末で `sh` → `ver`・`ls` → `exit` (台帳の sh → tick → exit・再入力・入れ子の復帰)。エディタで日本語 1 語を入れて保存。
4. ホイールで一覧・エディタ・端末が 3 行ずつ送られる (QEMU の usb-mouse のホイールが usbmouse.mod まで届くかは [未]。届かなければ報告して PM へ)。
5. Start → CUI mode → CUI → `os32gui` で戻る。アプリを 3 本開閉した後の空きページが開く前と同じ (`mem`)。
6. CD 起動で `os32gui` → 案内が出て CUI に戻る。Minimal の導入の HDD でも同じ。

## 9. PM が決めた事 (2026-12-24、U107・U109・U112 から)

| 番 | 決めた事 | 設計の所 |
|---|---|---|
| 9-1 | CD 起動では GUI を出さない。HDD だけ | §5 |
| 9-2 | 端末は /usr/bin/t5a_display.bin、荷物は GUI (ユーザー 2026-12-24、§10) | §5・§8 G2 |
| 9-3 | 消えた (順を変え、C1 の後に GUI.PKG へ入れる) | §8 |
| 9-4 | "GUI: display mode not supported -> CUI shell" を 1 本足す | §2・§3 |
| 9-5 | guiprob は静的のまま。試しの像から term・sh を外す | §5・§8 G2 |

## 10. 確定 (2026-12-24、PM。Fable r2 に Opus・sol の第 1 回を反映)

- **Loading の文言 (採否 8)**: 画面に出す行だけ PC-98 の文言 (Loading gshell... / Loading shell...) にする。直列の記録の行 "Loading /sys/shell.bin"・"Loading /bin/gshell.bin"・"... returned N" は、試験と道具が待つ目印なので直列だけに残す (PC-98 の boot_diag_exec に当たる)。PowerMac の kprintf は console_printf と別の実体で記録 (pm_log_write) だけに出て、画面は shell_print なので、今の kprintf の行はそのまま残し、shell_print の行を足すだけで済む (製品の PPCKERN.ELF の nm で別の番地と確認)。14 本の追従はしない。
- **G1 の追従**: (a) gfx_powermac_shell の変異 pm_shell_no_sink・pm_shell_keep_sink は old が字下げ込みの行。模擬の C に sysconfig_get_int・gui_fallback_*・exec_layout_rejected が要る。試験は今 -DOS32_C_GUI の側だけを組むので、製品の側も見る。(b) tools/ppc/link_sh_run.py の MUTATIONS 'term-wait' は `return gui ? 2 : 0;` が目印。(c) tests/gfx/gfx2_pegc_draw.py は PC-98 の kernel.c の pc98_shell_loading〜pc98_shell_failure を切り出し、fixtures/gfx2/pc98_boot_display.c が gshell_warning を自前で持つ。
- **G2 の週次**: ppc_hdd_install_{7450,7400,replace,failure,reinstall}。手元は 7450 の 1 本だけ。
- **G5 の追従**: tests/registry.toml の snd_ppc_all・snd_ppc_gui は os32x_hdr.c の禁止の行が目印で、行ごと消える。2 本を新しい判定へ付け替える。
- **端末は GUI.PKG (Normal 以上)**: ユーザー 2026-12-24「OK」(問い「GUI の端末を、両機種とも「Normal」の導入に入れてよいですか？」、os32pm の中継)。名前と置き場は /usr/bin/t5a_display.bin のまま。PC-98 の userland/deploy.yaml の行は本線が tags: [gui] に変える。本文の DEBUG・Full の記述 (§5・§6・§8・§9-2) はこれで置き換える: GUI.PKG は 18 項目、受入は Normal の導入で行う。
- 常駐のページ数などの概算は、G0 の実測で置き換える。
