# ソフト OPNA の部品化 (opna.mod) の設計

> 状態: **確定 (2026-12-23)** — 合成の核を `/boot/opna.mod` (番号 17) にして、最初の soft_opna_open の時に読む。段は M1 (本線: 共通と PC-98) → M2 (PowerPC: PowerMac の組み) → S6 (PowerPC: PowerMac でソフト OPNA を使う)。U1・U2 はユーザー決定済み (§8)。段の状態は票 TASK_AV_HAL が持つ。
>
> 完了の基準: (1) PC-98 の kernel.elf に OPNA の書庫の成員が 0 で、常駐が約 157 KiB 減る。(2) 本物の opna.mod を部品の読み込みの道で読んだ sampl1 の PCM が基準とバイト一致。(3) NP21/W と Ra266 で mucom と V86 のソフト FM が今までどおり鳴る。(4) PowerMac の常駐が S5 の前の大きさ (約 2,168 KiB) に戻り、全 6 構成が組めて、載せる構成の root が LZ4 後 1 MiB に収まる。

出所: ユーザー決定 2026-12-20「部品化」(必要な時だけ読む、起動 FD には置かない、Pentium 以上だけ、ハードの FM で足りればハードで・足りなければソフトに逃げる)。
前提: シングルタスク・協調切替、KAPI 不変、整数だけ、PC-98 の PCM はバイト一致。攻撃者・装置の故障・起きない場面への手当ては入れない。大きさは 2026-12-23 の組みの map (kernel.map・fm.map・PPCKERN.map) の集計で、段ごとに測り直す。

## 1. 形 (両機種同じ)
- 部品に入れるのは **合成の核 (lib/os32_opna の書庫) だけ**。sys/dev/sound/soft_opna の 3 本、chip の登録、V86 の使い手 (sys/platform/pc98/legacy/v86_sound_opna.c) は常駐に残す。
- 読むのは **最初の soft_opna_open の時**。起動時は読まない。読んだ後は電源断まで残す (U1)。
- chip の登録 (soft_opna_register) と caps は核を使わないので起動時のまま。契約は「**soft_opna_open の成功 = 部品も使える**」で、呼ぶ側 (mucom・V86・HAL) に ready の分岐を作らない。
- 核だけにする理由: 常駐から呼ぶ口は 5 本、部品から常駐へ戻るのは 4 本で済む。soft_opna 3 本ごと入れると import が約 18 本に増え、減るのは 3 KiB。

## 2. 大きさ (単位 B)
| 物 | PC-98 kernel.elf | PowerMac PPCKERN (S5) | 部品化の後 |
|---|---|---|---|
| 核 .text (os32_opna) | 77,026 | 66,864 (S5 の render の道だけ) | 部品へ |
| 核 .text (Rust の core) | 1,782 | 18,556 | 部品へ |
| 核の表 (os32_opna) | .rodata 78,615 | .rodata 46,812 + .data.rel.ro 31,672 | 部品へ |
| 核の表 (core) | .rodata 3,721 | .data.rel.ro 23,171 | 部品へ |
| 核の BSS | 0 | 0 | — (状態 71,552 B と ADPCM 256 KiB は open の時の頁) |
| **核の合計** | **161,192 (157.4 KiB)** | **187,123 (182.7 KiB、像では頁揃えで約 184 KiB)** | 常駐 0 |
| soft_opna 3 本 | .text 2,803・.rodata 136・.bss 92 | S5 では未リンク | 常駐に残す |
| v86_sound_opna.c | .text 333 | 無い | 常駐に残す |
| fm.mod の中の ADPCM-B | 4,555 | 無い | そのまま (U2) |

- 減る量 (概算。新しい常駐の opna_module.c・kexports の +0.6 KiB 程度を含まない): PC-98 の常駐 約 −157 KiB、PowerMac 製品の常駐は実測 −180 KiB (残り 164 → 344 KiB)。
- 部品の大きさ (概算): PC-98 約 172 KiB (本体 161 + 再配置表 11 以下)、PowerMac 実測 213,403 B。読み込みの時の連続の確保は PC-98 45 頁以下・PowerMac 59 頁以下で、同じ open が続けて取る ADPCM の 64 頁を超えない。
- PowerMac の core が大きい (41.7 KiB、PC-98 は 5.5 KiB) のは panic の整形の道と表が残るため。原因は未確認で、削りはこの設計の外 (§8 P3)。
- PowerMac の再配置の種別は ADDR32・ADDR16_HA・ADDR16_LO・REL24 だけで、pack (tools/ppc/module_rela.py) が扱える物。他の種別が出れば pack が断るので、新しい受入は要らない。

## 3. 境目の契約 (M1 が作り、M2・S6 が使う)
```c
/* sys/include/opna_module_contract.h (新、共通) */
#define OPNA_MODULE_OPS_VERSION 1
struct opna_core_ops {                 /* 5 本とも部品の .text */
    int      (*init)(void *state, unsigned bytes, unsigned char *ram, unsigned ram_bytes, unsigned *level);
    unsigned (*read)(void *state, unsigned reg, unsigned status, unsigned *value, unsigned *level);
    unsigned (*write)(void *state, unsigned reg, unsigned char data, unsigned *level);
    unsigned (*render)(void *state, unsigned char *out, unsigned limit, unsigned *edge, unsigned *level);
    int      (*rhythm_pack)(void *state, const unsigned char *pack, unsigned len, unsigned char *pcm, unsigned pcm_bytes);
};
int opna_module_need(void);            /* 0 / OS32_ERR_NOSYS / OS32_ERR_NOSPC */
__attribute__((noreturn)) void synth_panic(void);

/* sys/dev/sound/soft_opna/opna_body.c (新、部品の側) */
static const struct opna_core_ops ops = {opna_kernel_init, opna_kernel_read, opna_kernel_write,
                                         opna_kernel_render, opna_rhythm_pack};
const struct opna_core_ops *opna_module_init(void) { return &ops; }
const struct { u32 version; const struct opna_core_ops *(*init)(void); } opna_module_ops =
    {OPNA_MODULE_OPS_VERSION, opna_module_init};

/* sys/dev/sound/soft_opna/opna_module.c (新、常駐・共通) */
static const struct opna_core_ops *core;
static struct module_handle handle;
static int start(struct module_record *r, u32 entry, u32 *exports)
{
    (void)r; (void)exports;            /* exports の候補は触らない */
    core = ((const struct opna_core_ops *(*)(void))(uptr)entry)();
    return 0;
}
int opna_module_need(void)
{
    if (module_exports(handle)) return 0;
    handle = (struct module_handle){0};            /* 失敗した回の記録は ABSENT に戻っている */
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = {
        .path = SYS_OPNA_MOD, .name = "opna",
        .policy = { KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, OPNA_MODULE_ABI_GEN, pair,
                    OPNA_MODULE_OPS_VERSION, pair_valid, OPNA_IMPORT_COUNT,
                    opna_import_contracts, opna_export_contracts, MODULE_ID_OPNA },
        .imports = opna_kexports, .lifecycle = {.start = start}
    };
    int rc = module_load(&request, &handle);
    if (!rc) rc = module_start(handle);
    return !rc ? 0 : rc == MODULE_NO_PAGES ? OS32_ERR_NOSPC : OS32_ERR_NOSYS;
}
int opna_kernel_init(void *s, unsigned n, unsigned char *ram, unsigned m, unsigned *lv)
{ return core->init(s, n, ram, m, lv); }
/* opna_kernel_read・opna_kernel_write・opna_kernel_render・opna_rhythm_pack も同じ 1 行。名前と型は lib/os32_opna の opna_kernel.h・opna.h のまま */
```
- 常駐の門が今の名前を持つので、soft_opna 3 本の変更は 1 か所だけ: sys/dev/sound/soft_opna/soft_opna.c の soft_opna_open で、`soft_output()` が通った直後・頁を取る前に `int need = opna_module_need(); if (need) return need;`。soft_opna_chip.c・soft_opna_run.c・v86_sound_opna.c は変えない。
- 門を通るのは opna_module_need が 0 を返した後だけ (soft_opna_open の成功の後にしか state が無い) なので、門に空の確かめは要らない。
- 製品の像には読み込みのログも時間の測定も入れない (PC-98 の kprintf は利用者の画面に出る。V86 ではゲストの画面)。rc と読んだ回数は kdebug の部品の記録の表示 (sys/kern/module/debug_probe.c) で読む。待ちの実測は KDEBUG=1 の測定像でだけ行い、製品の像はその分のバイトを持たない。
- export: 部品の表 1 個 (ops_slots 1。awacs と同じ「init が表の番地を返す」形)。
- import (tools/prototypes/opna_imports.def、両機種同じ 4 本): `synth_panic`、`kmemcpy`、`kmemset`、`memcmp` (sys/kern/kstring.h の名前のまま)。4 本とも context は `normal,exception` (V86 の I/O の捕捉が #GP の中から read・write を呼ぶ)、irq は false。リンクは `--defsym memcpy=kmemcpy --defsym memset=kmemset` (build/ppc-fep-module.mk の fep.elf と同じ)。除算 (`__udivdi3`・`__divdi3`) は両機種とも書庫の compiler_builtins の物を使い、別の物を組まない (fm.elf と同じ)。
- 部品の方針の行 (tools/module_schema.py の COMPONENTS): name OPNA、path `/boot/opna.mod`、module_id 17、required False、ops_version 1、ops_slots 1、image_max 262144、mem_max 262144、load_span_max 327680、reloc_max 16384、export_max 1、init_symbol `opna_module_init`、imports_symbol `opna_import_slots`、ops_symbol `opna_module_ops`。MODULE_RECORD_CAP 16 → 17 (番号は 15 が PCM86、16 が AWACS で使用中。17 が空きの最小)。
- 割り込み: ソフト OPNA の核を IRQ から呼ぶ道は無い。render は通常の文脈 (HAL の snd2_chip_run からの chip_run、V86 は slice の合間の soft_opna_supply)。V86 の I/O の捕捉 (v86_gp_emulate.inc → v86_sound_io → soft_opna_read・write) は #GP の例外の文脈で、部品の番地への普通の間接呼び出し。部品の頁はカーネルの写像に在る (fm.mod が同じ形で呼ばれている)。

## 4. 読む時・読めない時 (両機種同じ)
| 項目 | 決め |
|---|---|
| 読む時 | 最初の soft_opna_open。mucom (snd2_chip_open → chip_open) と V86 (v86_call.c の v86_sound_boot) の両方がここを通る |
| V86 | v86_sound_boot はゲストに入る前 (最初の slice の前) に soft_opna_open を呼ぶので、読み込みはゲストの外で終わる。CTRL+STOP は読み終えてから効く (停止は fm->stop を立てるだけで、今の load_pack の途中と同じ扱い) |
| 読まない機械 | PCM の装置が無い・Pentium 未満 (soft_output が SND2_DEV_SOFT_CPU と形式を先に見て NOSYS)。起動 FD もここで返るので読み込みを試さない |
| ハードの FM | userland/cmds/mucom/play.c の chip を開く節 (`use_device`・`prefer_soft` の分岐) は変えない。ハードの FM で曲の要る機能 (ADPCM の RAM・リズム) が足りればハードで鳴らし、足りなければソフトへ逃げる道が両方残る。sampl1 を composer で鳴らす時だけソフトを優先する例外もそのまま。ハードで鳴る時は opna.mod を読まない |
| 外す時 | 外さない (U1) |
| 読めない時 | ファイルが無い・版や対が合わない・start の失敗 → OS32_ERR_NOSYS。頁が無い → OS32_ERR_NOSPC。失敗した回の記録は ABSENT に戻り、soft の chip は open の失敗で fault にならない (snd2_chip.c の acquire) ので、次の open でまた読む |
| 見える文言 | mucom は soft の chip の open が失敗した時、既存の文言 `mucom: sound component unavailable` を出して終了コード 1 (今は無言。play.c の `snd2_chip_open(devices->soft_dev, …)` の失敗の枝に puts を 1 行)。両機種同じ。新しい文言は作らない |
| 実機の更新の後 | カーネルと部品を入れ替えて (hsync boot) 再起動する前は、対の CRC が合わないので NOSYS (上の文言)。再起動で直る |
| 媒体 | 部品・mucom・rhythm.pak は同じ root に在る。CD や FD で起動して媒体が抜かれていれば NOSYS、戻せば次の open で読める。読み込みは VFS だけに依るので root の種類 (ext2・ISO・RAM root) を問わない (fep.mod が ISO の root から同じ道で読まれている) |
| 待ち | open が 1 回だけ長くなる (172〜236 KiB の読み込みと再配置)。見積もりは持たず、HDD 起動と CD 起動で 1 回ずつ実測する (M1・M2 の受入)。参考: 同じ open が読む rhythm.pak は 12,528 B |
| 起動 FD (PC-98) | opna.mod を置かない (build/packages.yaml の fd.exclude に 1 件。理由は fm.mod・pcm.mod と同じ「CUI で音を使わない」)。核が抜けた分 vmkernel.lz4 が小さくなる (量は M1 で測る) |
| 救済 FD (PowerMac) | 置かない。`KB_ROOT_OPNA` を PPC_RESCUE_FLAGS で空にする |

- 起動の後に部品を読むのはこれが最初 (今の module_load の呼び手 16 件は全部起動時)。読むのは通常の文脈 (IRQ・例外の外) で、頁の持ち主は LEDGER_KIND_MODULE (アプリの終了の回収の対象外)、対の CRC は起動時の値を持ち続ける (platform_module_pair)。読み込みの途中で前景が畳まれる道は無い (CTRL+STOP はカーネルの中では要求が残るだけ)。

## 5. M1 (本線): 共通と PC-98
本線の実装者はこの節と §3・§4 だけで作る。PowerMac の像は変えない (module_schema.h を使う物の追従だけ)。

| ファイル | 中身 | 行 |
|---|---|---|
| sys/include/opna_module_contract.h (新) | §3 の契約 | 20 |
| sys/dev/sound/soft_opna/opna_body.c (新) | 部品の側の表と init | 12 |
| sys/dev/sound/soft_opna/opna_module.c (新) | 常駐: start・opna_module_need・門 5 本 | 60 |
| sys/dev/sound/soft_opna/soft_opna.c | soft_opna_open に 1 か所 (§3) | +2 |
| userland/cmds/mucom/play.c | soft の open の失敗の枝に既存の文言 (§4) | +3 |
| tools/prototypes/opna_imports.def (新) | import 4 本 (§3) | 15 |
| tools/gen_sqlite_imports.py | `--module` の choices に `opna` の 1 語 | +1 |
| tools/module_schema.py → sys/kern/module/module_schema.h (生成) | 方針の行、上限 17 | +12 |
| sys/kern/module/module_runtime.h | 冒頭の「Boot-only module transactions」と module_load の前の「Normal boot context only. No SERVICES_READY unload/reload API」の 2 文を「通常の文脈 (IRQ・例外の外)。起動の後は読み込みだけで、取り外しと読み直しの口は無い」に | ±4 |
| sys/include/config.h | `SYS_OPNA_MOD "/boot/opna.mod"` | +1 |
| build/opna-module.mk・build/opna-module.ld (新) | fm-module.mk の形: 生成物 6 個、opna_body.o + import の slots・stubs + 書庫を `--gc-sections -u opna_module_ops --emit-relocs` で opna.elf に、pack (`--module-id 17`)。**R1 の側も fm と同じに**: `$(R1_OUT)/opna.mod` の pack の規則と、`C_KERNEL_OBJ`・`R1_OBJECTS` への opna_kexports.o | 45 |
| sys/conf/features に 1 枚、build/sources/order.mk・ownership.mk | 部品の mk の選択 (MODULE_FEATURES に opna)。opna_module.c を soft_opna 3 本と同じ列に。生成物 5 個 (import_slots・import_stubs・imports.h・kexports・provider_types) の所有者を awacs の行と同じ形で登録 | 20 |
| build/os32snd.mk・build/kernel.mk | 常駐の 2 つのリンク (kernel.elf・R1) から `$(OPNA_KERNEL_LINK)` を外す。書庫の規則は残し、依存先を opna.elf にする。KERNEL_PAIRED_MODULES に opna.mod | ±8 |
| build/core.yaml・build/packages.yaml・tools/pc98_in2_image.py | fm.mod と同じ core の札で `/boot/opna.mod`、fd.exclude に 1 件、試験の像の一覧に 1 語 | +8 |

合計 約 210 行 (試験は別)。synth_panic は sys/platform/pc98/kernel.c の今の物を import で使う (変えない)。

### M1 の試験
| 検査 | する事 |
|---|---|
| 新しい host の試験 1 本 (期待の出所: この設計 §3・§4) | i386 の実行 (irq12_delivery と同じ `-m32`)。**組み上がった本物の opna.mod を、本物の sys/kern/module/module_image.c・module_runtime.c で読む** (VFS・台帳・頁は偽物。対は部品のヘッダの値を渡す)。常駐の側は opna_module.c・soft_opna 3 本・snd2_chip.c の実物。場面: (a) sampl1 の PCM が mucom88_pcm の基準とバイト一致、(b) ファイルが無い → open が NOSYS で state の頁を取らない、(c) start の後の失敗 (偽の台帳で前置きの頁の返却を 1 回失敗させる) → NOSYS、次の open で成功、(d) 2 回目の open は VFS を開かない |
| 同じ試験の変異 (3 行) | soft_opna_open の `opna_module_need` の呼び出しを外す → (b)。need の `module_exports(handle)` の早戻りを外す → (d)。`handle` を 0 に戻す行を外す → (c) |
| opna_kernel_link (書き直す) | 「kernel.elf と R1 の kernel.elf に OPNA の書庫の成員が 0」と「opna.elf の命令が整数だけ・386 まで」「opna.elf の未解決が import の 4 本だけ」。提供元 (`__udivdi3` など) の検査は外す。registry.toml の変異 5 行のうち build/os32snd.mk の `-u opna_render_span …` を目印にしている 2 行 (undefined・libgcc) は build/opna-module.mk のリンクの行へ移す。sse の変異は opna_body.c へ移す |
| tests/sound/awacs_boot.py | `MODULE_RECORD_CAP != 16` を 17 に |
| soft_opna.c を直に組む 4 本 (pcm_default・pcm86_fifo の model.c・irq12_delivery・mucom88_pcm) | `int opna_module_need(void) { return 0; }` を 1 行ずつ |
| 回す検査 (直さない) | soft_opna_chip、irq12_delivery_regress、hal_routes、block_module_pairs、mucom88_player、v86_clock_guest、層の検査 (include_layers・link_layers)、PowerMac の側は ppc_media_build (module_schema.h の追従) |

### M1 の受入
- NP21/W: mucom の sampl1 が鳴る、V86 のソフト FM が鳴る、kdebug の表で OPNA の記録が起動直後は無く・最初の再生の後に RUNNING で 1 個。opna.mod を外した像で mucom が §4 の文言を出して戻り、起動は止まらない。
- 実機 Ra266: mucom と V86 のソフト FM、最初の open の待ちを HDD 起動と CD 起動で 1 回ずつ (測定像)。起動 FD の空きと vmkernel.lz4 の大きさを記録する。
- 追従の表 (ROLES §4-3): ソース一覧、対の一覧、module_schema.h を使う物 (記録の表が 1 件分増える)、変異の目印。KAPI の指紋は不変。

## 6. M2 (PowerPC): PowerMac の組み
**M2 が M1 から前提にする物 (これだけ)**: (1) sys/include/opna_module_contract.h、(2) sys/dev/sound/soft_opna/opna_body.c、(3) tools/prototypes/opna_imports.def と生成器の `opna`、(4) module_schema.py の OPNA の行 (番号 17・上限 17) と config.h の道、(5) opna_module.c (S6 で使う)。M1 が main に入ってから始める。S5 (書庫の組み・配置と FP の検査・ppc_opna) は今の形で先に取り込んでよい。

| ファイル | 中身 | 行 |
|---|---|---|
| build/ppc-opna-module.mk (新) | ppc-awacs-module.mk の形 + 書庫: 生成物、opna_body.o、import の slots・stubs、`powerpc-elf-ld --emit-relocs --gc-sections --defsym memcpy=kmemcpy --defsym memset=kmemset -u opna_module_ops -e opna_module_init -T build/ppc-module.ld`、pack (`--module-id 17`)、所有者の登録 5 行 | 35 |
| build/ppc-opna.mk | 常駐のリンクの 2 行 (`KB_EXTRA += $(PPC_OPNA_ARCHIVE)`・`KB_KEEP_OPNA`) を外す。書庫と layout.ok の規則は残す | −3 |
| build/targets/ppc-powermac.mk | `KB_ROOT_OPNA` (FEATURE_USERSHELL=1 の時だけ opna.mod)、root の一覧に `/boot/opna.mod`、PPC_RESCUE_FLAGS に `KB_ROOT_OPNA=`、ppc-opna-module.mk の include を今の ppc-opna.mk と同じ `ifeq ($(FEATURE_USERSHELL),1)` の中へ | +8 |
| tests (ppc_fd_media) | 救済 FD の一覧に「OPNA.MOD が無い」を 1 行 | +2 |

- **条件は 1 つ**: 常駐の opna_module.c・opna_kexports.o・synth_panic (PowerMac の起動の本体の、シェルの有る構成の中)・部品・root への収録を、全部 `FEATURE_USERSHELL=1` に揃える。awacs.mod の条件 (KB_EXEC) とは違う。
- LZ4 後の root の上限は 1 MiB。S5 → M2・S6 の実測は次のとおり。kboot-sh は ppc-flags.mk が kboot-link-sh に揃える。救済 FD と実 CD の導入用起動像は PPC_RESCUE_FLAGS を共用し、部品を載せない。GUI を手で受け入れる像 (PPC_C_GUI=1) と画面の色の検査の像 (ppc_palette_dac) は、上限に収めるため曲と演奏の物を外す。部品は HDD 導入のまとめが必須にするので載せる。実 CD が HDD に導入する製品には載せる。

| 像 | 常駐 (KiB) | root 圧縮長 (B) | 予約枠使用量 (KiB、頁揃えと予備頁込み) |
|---|---:|---:|---:|
| kboot-sh・kboot-link-sh | 2,352 → 2,176 | 443,199 → 544,400 | 440 → 536 |
| powermac | 2,352 → 2,172 | 784,099 → 987,695 | 772 → 972 |

- 検査: ppc_media_build、ppc_boot、ppc_boot_74xx、全 6 構成、ppc_opna (opna.elf の整数命令検査と部品用書庫の PCM 照合)、ppc_fd_media、ppc_install_media、awacs_boot。常駐と root の大きさを票に記録する。
- 受入 (QEMU): 像が今までどおり起動する。試験像だけ、音の装置が無い時に opna_module_need で module_load・module_start を通し、rc = 0 を調べる。

## 7. S6 (PowerPC): PowerMac でソフト OPNA を使う
PPC_SOUND_DESIGN の S6 (soft_opna 3 本・既定・登録・mucomplay) に次を足す。
- build/sources の列: soft_opna 3 本と opna_module.c を pc98 だけの列から共通へ (ownership.mk の OWN_COMPILE)。opna_kexports.o を常駐へ (§6 の条件)。
- tools/ppc/install_packages.py の必須の集合に `/boot/opna.mod`。製品 root は ISO 9660 Level 2 で mucomplay.bin と libos32snd.shlib の名前を保つ。rhythm.pak も含め、同じ root から HDD に導入する。
- 受入: QEMU は音の装置が無いので soft_output が NOSYS を返し、読み込みを試さない (mucom は §4 の文言)。実機 (PowerMac3,3) で mucom の sampl1 を 60 秒 (underruns 0)、最初の open の待ちを 1 回測る。実機の受入はこの最終の形で 1 回だけ行う。

## 8. 決定と残り
ユーザー決定 (2026-12-23、2 つとも推奨どおり):
- **U1 外さない** (「残す」) — 目的は常駐の像の上限 (PowerMac) と起動 FD の空き (PC-98) で、RAM ではない。起動の後に部品を外した実績は無く、外すなら試験と確かめが増える。本線 PM も同意見。
- **U2 fm.mod の ADPCM-B はそのまま** (「そのまま」) — fm.elf に入っているのは ADPCM-B の 7 口 (opna_b_*) とその下の 4,555 B だけで、常駐の側ではそれが全部落ちている (生きているコードの重なりは無い)。実機の OPNA に ADPCM の RAM が無い時に fm.mod がソフトの ADPCM-B を PCM の流れに混ぜる物で、HAL の補充 (IRQ からも走る) が呼ぶ。opna.mod に寄せると FM 音源の有る機械では起動時に読む事になる。本線 PM も同意見。
PM で決められる物:
- P3 PowerMac の core 41.7 KiB の削りは M2 の実測の後に別の小さい段。
- P4 PowerMac の部品 (236 KiB 以下) が上限 256 KiB を超えたら、方針の行の数字だけ上げる。

## 9. 今の実物との関係
- docs/decisions/sound/SYNTH_OPNA_DESIGN.md の「合成器のカーネル常駐量は 0」は今の実物 (常駐に 161 KiB) と合っていない。M1 の後は「常駐は門だけ、核は opna.mod」になるので、M1 の文書の追従で 1 行直す。
- build/sources/ownership.mk で soft_opna 3 本と opna_module.c は両機種、v86_sound_opna.c は pc98 だけ。
