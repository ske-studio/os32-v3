## 第8部 ビルドシステム (GCC/NASM/Make)

### §8-1 ビルド手順

```bash
# 全体ビルド (カーネルおよびプログラム, 統合環境イメージ images/os32_boot.d88 等を生成)
make all

# パッケージ生成 + ISOイメージ生成 (CDインストーラ用)
make iso

# 掃除
make clean
```

#### USER の静的ライブラリと診断

PC-98 は `make libs programs`、PowerMac は `make ARCH=ppc PLATFORM=powermac libs programs` で組む。両方とも `all` に含む。
静的ライブラリは `build/libs.mk` の同じ一覧から作る。PC-98 は `build/out/lib/` にアーカイブを置き、オブジェクトはソースの隣に置く。
PowerMac は `PPC_USER_OUT` (既定は `build/out/ppc-powermac/user/`) とその下の `obj/` に分ける。
tilemap の x86 アセンブリは PC-98 だけで組む。

`build/apps.mk` は命令と診断の直下・対象 CPU・対象機種の C ソースを拾う。別の入口と Rust の試験もここに登録する。
PowerMac では `userland/` からの相対パスを出力先にも使い (例: `diag/powermac/paldac.bin`)、受入の像で短い名前が必要な時だけ写す。組み立ての一覧を増やしても、製品の RAM root や HDD の配布対象は増えない。

#### host 画面比較試験用の日本語フォント (IPAex)

`ipaexg.ttf` / `ipaexm.ttf` (IPAex フォント Ver.004.01) は**リポジトリに含めない** (ユーザー決定
2026-09-30)。host 画面比較試験の `assets/fonts/ipaexg16.kcgfont` は `assets/fonts/ipaexg.ttf` を
要求し、無ければ `tools/fetch_fonts.py` (`build/assets.mk` の規則) が IPA (文字情報技術促進協議会) の
公式配布 `https://moji.or.jp/wp-content/ipafont/IPAexfont/IPAexfont00401.zip` (SHA-256
`bcf8374a…7974b`、スクリプトに固定) を取得して 2 本を `assets/fonts/` に展開する (zip と各 ttf の
SHA-256 を照合。第三者ミラーは使わない。プロキシは `https_proxy` 等の環境変数)。
**取得の前に IPA Font License Agreement v1.0 への同意が要る**:

- 端末から `make fonts` または host 画面比較試験を実行すると、同梱のライセンス全文
  (`assets/fonts/IPA_Font_License_Agreement_v1.0.txt`) を標準出力に出して `同意しますか [y/N]` と聞く。
  `y` 以外なら rc=2 で止まり、最後に案内が 1 行出る。
- 端末が無い (CI・パイプ・`</dev/null`) ときは **`OS32_ACCEPT_IPA_LICENSE=1`** を付けたときだけ同意と
  みなす。無ければ rc=2。GitHub Actions (§8-6) はリポジトリ所有者が同意している前提でこれを付け、
  取れた ttf を zip の SHA-256 を key に `actions/cache` で持つ。
- 同意は `assets/fonts/.license_accepted` (日時とライセンス文の SHA-256。追跡しない) に記録され、
  次回は聞かない。
- 2 本が揃っていて SHA-256 が合えば、何も聞かず何も取らない (mtime だけ更新)。取り直しは
  `python3 tools/fetch_fonts.py --force`、オフラインのホストは手で取った zip を `--zip PATH` で渡す。
- **`make clean` (と `clean-assets`) は ttf も `.license_accepted` も消さない** — 同意を聞くのは初回
  ビルドの 1 回だけ。消したいときだけ `make fonts-clean` (ttf 2 本と同意の記録を消す)。
- ttf と旧 `.kcgfont` はゲストに配らない。`make all` は旧 font を生成せず、KCG 部品が ROM を読む。
  host 試験 fixture のライセンス条件は `assets/fonts/README.OS32`。


### §8-2 ビルドパイプライン

`libos32cmd.shlib` と同じ版の `cmd_imports.h` から `shared.o` を組み、SDK に収める。
os32-userland は `SHARED ?= $(NAMES)` で C コマンド 48 本にこの起動部品を使う。
ライブラリ本体は Normal の `/sys/lib` に置き、SDK・Minimal・起動 FD には入れない。
シェルと内蔵コマンド、復旧用の hsync、Rust アプリは引き続き静的にリンクする。

`make all` は `os32-userland/Makefile` があれば機種別 SDK で `os32-userland/commands` と `os32-userland/apps` の一覧から組み、未取得なら外部コマンドと man ページ、GUI アプリ (about・filer・edit_gui)、各プログラム固有の文言を省く。

候補 SHA を `wt/int-*` に push し、`restructure-build` の同じ run の最新 attempt が選択計画の集計まで成功したことを確かめる。清潔な候補作業木で fetch した origin/main を基点に、計画で選んだ機種の起動記録（媒体なしは `"boots": []`）を揃えて `python3 -B tools/ci/land_gate.py <SHA> --evidence <JSON>` を回す。 [CI 設計](design/tools/ci/ci_v2.md)

```
=== カーネルビルド ===
boot/*.asm      →  nasm (-f bin / -f elf32)  →  boot/*.bin / boot/*.o
カーネル側 *.asm →  nasm (-f elf32)           →  build/out/obj/**/*.o
カーネル側 *.c   →  gcc (-m32 -ffreestanding) →  build/out/obj/**/*.o (+ .d)
                                               ↓
build/out/obj/**/*.o → ld (-T os32.ld)           → build/out/kernel.elf (0x100000〜、SQLite を含まない core)
                                               (+ build/out/kernel.map)
kernel.elf      →  objcopy (-O binary)       → build/out/kernel.bin (カーネル本体)
                                               ↓
kernel.bin             → mkvmkernel.py      → build/out/vmkernel.lz4 (LZ4圧縮カーネルイメージ)
                                               LZ4 高圧縮 (HC level 12、展開側は同じ形式で無変更)。
                                               配布像は MAX_IMAGE_SIZE を超えると出力を消して失敗。
                                               形式は VK32 v2 (エントリごとの展開後 CRC32 +
                                               完全長 + ファイル全体の CRC32)。両ローダが
                                               全部検査して外れたら止まる。
kernel.elf のリンクに build/out/build_id.c   → tools/gen_build_id.py (コミット ID。中身が
                                               変わったときだけ書くので、組み直すのは
                                               build_id.o とリンクだけ)。

※ カーネル関連のビルド成果物はすべて `build/out/` に集約される (`BUILD_OUT`、gitignore対象)。
  `tools/gen_unicode` の出力 `unicode.bin` も同ディレクトリへ移動される。
  表示の訳は `tools/gen_messages.py` が `assets/i18n/*.po` から番号のヘッダと `messages.db` を作る (出力も同ディレクトリ、git に入れない)。
  カーネル側の `.o/.d` は既定も別 `BUILD_OUT` も `$(BUILD_OUT)/obj/`。boot・SDK・userland と
  `lib/*_prog.o` は従来の出力先を使う。古いソース隣のカーネル `.d` は読み込まない。

配置変更で問題が起きた時だけ使う比較手順は `tools/build_compare.sh <基点> HEAD`。`HEAD` には作業中の変更と未追跡の
新規ソースも含み、2 つの一時ツリーで `make kernel kernel-r1` を実行する。
`OS32_BUILD_COMMIT=layout-compare SOURCE_DATE_EPOCH=946684800` でコミット表示と日時を固定し、
core・VK32・各 `.mod` (hwdev は現行の `hwdev.mod`)・kdebug と R1 の同じ集合をバイト比較する。
一致しなければログの隣の `function-diff.txt` に objdump の関数差を残す。通常のビルドは両環境変数を
指定せず、従来の git ID と実日時を使う。`OS32_BUILD_COMMIT` は最大23文字のASCII ID。

移動の準備は `tools/move_files.py <対応表.json> --dry-run` (移動・差分・分割パスの警告)。
適用時は `git mv` と入力の置換後に生成ヘッダを再生成する。`tools/include_resolve.py -o includes.json` は
`make all` の実際の `-I` 順で非活性分岐を含む引用 include を解決する (未解決は `null`)。
走査ルートの正典は `tools/source_roots.py`。


=== HDD デプロイ ===
boot_hdd.asm    →  nasm (-f bin)             →  boot_hdd.bin (512B IPL, LBA 0)
loader_hdd.asm + boot_main.c + ext2_mini.c + lz4_mini.c
                →  nasm + gcc + ld (-T loader.ld) → loader_hdd.bin (LBA 2-17、最大 8KB)
build/out/vmkernel.lz4 → ext2 FS 内 /boot/vmkernel.lz4 に配置 (nhd_deploy.py)
build/out/kdebug.bin   → ext2 FS 内 /boot/kdebug.bin (デバッグ部品、vmkernel.lz4 の Image CRC と対。
                         対で配る — nhd_deploy の copy --dest /boot、hsync boot。2026-10-21 決定: 開発用で FD の空きを圧迫するため FD には載せず、インストール後に hsync boot で入れる。票 TASK_DBGREF §3-9)

=== FDD デプロイ (FAT12) ===
boot_fat.asm    →  nasm (-f bin)             →  boot_fat.bin (1024B FAT12 IPL)
loader_fat_new.asm →  nasm (-f bin)          →  loader_fat_new.bin
mkpkg.py --fd-args (中身 = CD の BOOT + MINIMAL、build/packages.yaml の fd:)
  → mkfat12.py --tree で FAT12 イメージを構築:
  /LOADER.BIN = loader_fat_new.bin (1.44MB は loader_fat144.bin),
  /VMKRNL.LZ4 = build/out/vmkernel.lz4, ほかは MINIMAL の各ファイル (8.3 名)
                                             ↓
                     images/os32_boot.d88 および .img、images/os32_boot144.img

=== 外部プログラム ===
userland/**/*.c → gcc -m32                   → *.o
                → ld -T sdk/link/app.ld      → *.elf (newlib-nano -lc -lgcc リンク)
                → objcopy                    → *.raw
                → sdk/mkos32x.py             → *.bin (OS32X ヘッダ付き)

apps/ と game/ は staged SDK (build/sdk/) だけを使い、それぞれの
Makefile が同じ流れを回す。OS のソースツリーは参照しない。

=== GUI シェルと共有ライブラリ (2026-09-06) ===
userland/gshell (Rust, cargo)  → libgshell.a
  + crt0 + libos32gfx2 (GFX2_OBJ) → ld -T sdk/link/app_sys.ld → userland/gshell.bin (シェル帯 0x400000、make gshell)
userland/rust/libos32gui       → ld -T sdk/link/shlib.ld     → userland/libos32gui.elf/.raw
                → tools/mkshlib.py --api 42 → userland/libos32gui.shlib (/sys/lib、make shlib)
                   (ジャンプ表は末尾追記のみ)
GUI アプリ      → libos32gui_stub (ジャンプ表への薄いスタブ) を静的リンク、描画を直接呼ぶ場合は libos32gfx2 もリンク
```

**PC-98 の像と媒体の容量**

- PC-98 の通常・R1 共通で `vmkernel.lz4` の公開上限は [物理メモリ配置](02_memory.md) に従う。標準 2HD の 1,221 データクラスタから必須部品とディレクトリの 519、余白の 64 を引いた値（1 クラスタ 1,024 B）を HDD・CD・両 FD の共通配布像の生成に適用する。[mkvmkernel.py](../tools/mkvmkernel.py) が [boot_defs.h](../boot/boot_defs.h) の `MAX_IMAGE_SIZE` を読む。
- FD 生成時は `mkfat12 --boot-budget` で必須部品を配置して予算を測る。超過時はビルドを止める。生成後の FAT と各ファイルを読み戻し、64 KiB の空きを確認する。CI の `BUILD_INFO.txt` に両 FD のクラスタ幅、カーネル長と占有数、空き数とバイト数、余白、2HD 予算を記録する。
- HDD 第二段の読込み上限は集積域の 1 MiB。カーネルや FD の部品に依存せず、[一度のリンク](../build/boot.mk)で作る。集積域の配置と寿命は [物理メモリ配置](02_memory.md) を参照。
- 生 FD は [FAT12 の媒体定義](../tools/mkfat12.py) で容量が決まり、D88 は [変換時](../tools/mkd88.py) にヘッダとセクタごとの付加情報を加える。媒体ごとのバイト数は [ディスク仕様](03_disk.md) の表を参照。ISO の論理ブロックは [ISO 9660 の定義](../sys/fs/isofs/iso9660.h) で 2,048 B。配布 ISO 全体のバイト数は生成したファイルで確認する。

日常のターゲット (`make all` に含まれる): `kernel` `programs` `libs` `gshell` `shlib`。検査は登録 ID で回す
([§8-4 登録検査](#検査の3段))。`emu_agent` (ローカル AI) の `make` は
許可リスト (`tools/emu_agent/agent.py` の `MAKE_TARGETS`) に載ったターゲットしか実行しない。
`make all` の最後、および各配備 (`deploy` / `deploy-kernel` / `deploy-nhd` / `nhd_deploy.py sync`) の書込み前に、使う成果物から `build/out/deploy-set.json` を生成する。生成に失敗した場合は配備先へ書き込まない。配備時の期待表は最後に HostDrv/NHD へ配ったものの表で、FD の中身は含まない。`deploy-fd` と部分同期 `sync --tag` は期待表を再生成しない。期待集合・allow-list・名札照合と外部対象外の扱いは 票 T2H_EXTERNAL_GATE。

**コンパイラとフラグ** (実体は `build/config.mk`。ここは読むための写しで、値は config.mk が正しい):

| 対象 | コンパイラ | 主なフラグ |
|---|---|---|
| カーネル | i386-elf-gcc | `-std=gnu11 -Werror=implicit-function-declaration -Werror=implicit-int -Werror=vla -m32 -march=i386 -ffreestanding -fno-pie -fno-stack-protector -O2` (言語指定は `C_STD` / `C_DIALECT_ERRORS`、機械の旗は `CFLAGS_MACHINE`) |
| ブートローダ (C) | i386-elf-gcc | 同じ言語指定 (`CFLAGS_BOOT`) + `-Os` |
| SQLite | i386-elf-gcc | **`-std=gnu89`** (`C_STD_SQLITE`) + 機械の旗 + `-Os -ffunction-sections -fdata-sections` (サイズ優先)。userland の SQLite 単体も gnu89 |
| userland・SDK の実装 | i386-elf-gcc | カーネルと同じ言語指定 + `sdk/link/app.ld` でリンク。両機種で install・cdinst とその共通部品、hsync・cfg の本体、libos32cfg は `-Os` |
| 外部プログラム (apps / game) | i386-elf-gcc | 各 Makefile の `-std=gnu89` のまま (公開 SDK ヘッダの C89 互換の検証例) |
| アセンブラ | NASM | `-f elf32` (カーネル) / `-f bin` (ブートセクタ) |

クロスコンパイラは `$CROSS_DIR` (既定 `/usr/local/cross`)。構築手順は §8-5。

インクルードパスは `Makefile` で細かく制御されており、基本的にソースファイルから他のヘッダディレクトリは `-I` によって自動解決できるため `#include "file.h"` で問題なく参照可能。

[部品表](../sys/conf/modules.mk) の ON と NEED で機種と機能を選び、[共通規則](../build/module.mk) が SRCS の本体と import 用の slots・stubs をリンクする。
GEN_EXTRA は標準の生成物に加えるファイル名、PRE_OBJS は先頭にリンクする既存のオブジェクト (PowerMac の FEP が割り込み操作に使う mmu.o)。
RESIDENT は生成ヘッダを使う常駐側、OWNER は生成物の所属を指定する。常駐側の出力だけ所属が違うときは EXPORT_OWNER を使う。PC-98 の kdebug・hwdev は MK で個別規則を読む。GeForce のように同名のソースを含む組は TREE_SRCS に書くと、出力にディレクトリの階層が残る。
SQLite は両機種とも出力先の sqlite/ で組む。PowerMac の `$(KB_OUT)/sqlite.mod` は link-sh の root に入れる。製品は配布用の pair を付けて MINIMAL.PKG の `/boot/sqlite.mod` に入れ、CD と C-GUI の RAM root には載せない。
PC-98 では選択結果 MOD_BUILT を配布順に並べ、通常と R1 で同じ部品をそれぞれの VK32 に合わせて詰める。
`make kernel` は [KERNEL_PAIRED_MODULES](../build/kernel.mk) の部品を組み、VK32 の CRC と対にする。
SQLite は既存 VA0/module 生成器で GNU89 の engine/VFS を組み、typed facade を
初期化 export から受け取る。`/boot` の部品・Unicode 表を含む一式を `hsync boot`
で更新する。`vmkernel.old` への巻戻しでは、同じ像と対の部品も一緒に復元する。

#### 起動時に読む部品の形式 (KMOD v1)

`/boot` の部品 (`kdebug.bin`・`*.mod`) はヘッダと表の順序を共有する。機種ごとの値は [module_schema.py](../tools/module_schema.py) の `MODULE_FORMATS`、ヘッダへの格納は [mkmod.py](../tools/mkmod.py) が定める。

| 機種 | 形式 (語 1) | 対象タグ (語 34) | reloc 1 件 |
|---|---|---|---|
| PC-98 | v1 | 0 | 4 B (書込位置) |
| PowerMac | v2 | 20 | 12 B (書込位置・種別・再配置先) |

- **並び**: `header (144 B、u32 LE × 36 語) → reloc 表 → import 表 → export 表 → 名前表 → (4096 B 整列) → payload (text / rodata / data) → bss (ファイルには無い)`。C の構造体を cast して読まず、語ごとに little-endian で decode する。
- **ヘッダの語** (添字): 0 magic `'KMOD'`、1 format、2 header_size 144、3 image_size (= payload_offset + payload_size)、4 KAPI 機能版、5 memory_layout 世代、6 module_abi_gen (`.def` 全文の FNV-1a)、7 module_id、8 phase (2 = POST_ROOT)、9 flags (bit0 = 対の CRC あり)、10 mem_size、11 payload_offset、12 payload_size、13〜20 text/ro/data/bss の off・size、21〜26 reloc/import/export 表の offset・**件数**、27〜28 名前表の offset・**バイト長** (NUL を含む、`tools/mkmod.py`)、29 init、30 stop、31 pair_image_crc、32 image_crc、33 ops_version、34 対象タグ、35 予約 (0)。
- **基点**: 表の offset (21・23・25・27) は容器の先頭基点。節・init・stop・reloc の書込位置・import slot・export の入口は body 基点 (`body_base = container_base + payload_offset`、body は VA 0 でリンクした像)。`load_span = payload_offset + mem_size` を 1 回で確保する。
- **表の 1 件**: reloc は上表の機種別形式。import は `{u32 name_hash; u16 type_ver; u16 kind; u32 slot_off}` 12 B、export は `{u32 name_hash; u16 slot; u16 ver; u32 entry_off}` 12 B。名前表は import の順、続いて export の順に NUL 区切りの名前を並べたもの。
- **PC-98 ローダーが拒否する条件** (`sys/kern/module/module_image.c`。本体は最初の 144 B だけで header の検査を済ませてから `load_span` を確保し、どれかが外れたら init を一度も呼ばずに断る):
  - header (`:60`): magic・format・header_size が違う / image_size がファイルの実長と違うか部品の image 上限を超える / module_id が呼び手の期待と違う / phase が違う / 必須の flags が無いか未知の flags がある / stop を許さない部品で stop ≠ 0 / 対象タグが機種と違う / 語 35 が 0 でない。
  - 大きさ (`:69`): payload_offset が 4096 未満・4096 の倍数でない・ファイル長を超える / payload_size ≠ image_size − payload_offset / mem_size が 4096 の倍数でない・mem 上限を超える・payload_size 未満 / load_span が overflow するか上限を超える。
  - 節 (`:79`): text/ro/data/bss が mem_size からはみ出す、text/ro/data が payload_size からはみ出す、bss が payload の中に始まる、節どうしが重なる / init が text の外 / stop ≠ 0 で text の外。
  - 表 (`:91`): 各表が `[144, payload_offset)` からはみ出す、reloc・export の件数が部品の上限を超える (import の件数は世代の照合で本体の契約と完全一致させる)、4 つの表どうしが重なる。
  - 世代 (`:119`): KAPI 版・layout・module_abi_gen・ops_version・import の件数が本体と違う → `ABI_MISMATCH`。対の CRC が必須なのに本体の Image CRC が無い、または pair_image_crc が違う。
  - CRC (`:154`): image_crc 欄 (バイト 128〜131) を 0 にした容器全体の CRC32 が違う。
  - import (`:162`): kind が 1〜5 でないか本体の契約と違う、type_ver・name_hash が契約と違う、名前が空・63 B 超・hash と合わない、slot が 4 B 整列でないか `.data` の外、slot または name_hash の重複。
  - export (`:178`): slot が 1〜ops の口数の外か重複、入口が text の外、ver・name_hash が契約と違う、名前が hash と合わない、name_hash の重複。名前表を import→export の順に読み切って長さがちょうど合わない (`:193`)。
  - reloc (`:197`): 書込位置の 4 B が payload の外、元の値 (VA 0 基点) が mem_size を超える (one-past は可)、reloc どうしの 4 B が重なる、import slot と重なる。再配置のときも base + mem_size の overflow を断る (`:228`)。
- **KDEBUG (ID 1)**: POST_ROOT・対の CRC 必須・stop 無し・ops の版は `KDEBUG_OPS_VERSION`、口は `tools/module_schema.py` の `KDEBUG_OPS_NAMES`。部品ごとの ops の名前と順序は [schema の `COMPONENTS`](../tools/module_schema.py) に従う。大きさと表の件数の上限は次の表。
- **KDEBUG の口と呼ぶ文脈** (番号は `KDEBUG_OPS_NAMES` の順): `selftest_*`・`crt_diag_bootlog` は起動の通常文脈、`gcap_capture` と `dbg_call` は KAPI (`v86_gdc_capture`・`kdebug_call`) の通常文脈、`gcap_active` から `gcap_detach` までは #GP・V86 入場・IRQ 停止中の例外文脈 (`.def` で印を付けた import だけを呼べる)、`gcap_release` と `nic_trace` は通常文脈だけ (IRQ・tick・irq_save の中は不可)、`hwdev_core_get` は HWDEV の核 (`docs/design/hwdev/hwdev_imports.md`)。部品が無い・口が空のときは本体が呼ばずに OFF の振る舞い (KAPI は `OS32_ERR_NOSYS`、他は 0 か何もしない) をする。部品の `init` は候補表を埋めて返すだけで、割当・登録・装置の操作・import の呼出しをしない。そのため init が失敗しても回収だけで元に戻る。
- **KDEBUG=0 でも本体に残るもの**: lifecycle の監査 (`sys/kern/kaudit.c`、`audit_runs` の回数は ON と同じ) と自己試験の計数 (`sys/kern/kselftest_report.c`)。部品に移したのは kselftest の試験本体・`v86 -g` の記録器・crt_diag で、OFF ではファイルを開かず 0 B。

#### 起動時に読む部品の大きさの上限と由来

値の正は [tools/module_schema.py](../tools/module_schema.py) の `COMPONENTS` (生成 `sys/kern/module/module_schema.h`)。ここは値・由来・今の余裕の参照で、変えるときは schema と一緒にこの表を直す。
ユーザー決定 (2026-10-28): 「上限は物理の制約が無ければ広げてよい」。2026-10-22 の HWDEV の上限固定の決定を上書きし、物理の制約を確認して、制約が無ければ schema とこの表の上限を広げる。

欄: image = ファイル (容器) の長さ、mem = body (BSS 込み)、load_span = `payload_offset + mem_size` (上の「起動時に読む部品の形式」)、表 = reloc / export の件数 (import の件数は上限を持たず、本体の契約と完全一致で照合する)。
由来の区分: **実測** (日付・値)、**導出** (式)、**決定** (誰が・いつ・票)、**由来不明** (値だけ — 当時の推測を添える)。「式に一致」は今回 (2026-10-22) 数字を照合しただけで、当時の記載は無い。
今の大きさは main 79ba4b0 (HWDEV M3b) と同じ木の成果物 (`~/wt/os32-v3/hwdev_m3b/build/out/`、2026-10-22 09:23) のヘッダ word 3・10・11・22・24・26 を読んだ値 (KDEBUG は M3c 取り込み後の値を併記、HWDEV は層4統合木 `981ed9e5` に本容量変更を加えた成果物、2026-11-04 の実測)。余裕の % は 今 ÷ 上限。

| 部品 (ID) | image / mem / load_span の上限 | reloc / export の上限 | 由来 | 今の大きさ (% = 今 ÷ 上限) |
|---|---|---|---|---|
| KDEBUG (1) | 262,144 / 262,144 / 524,288 | 16,384 / 64 | **由来不明** (値だけ — DBGREF 設計 r4 2026-10-14 で理由なしに入り、S0 9c905de で実装。当時の見積りは移す 3 対象 38,067 B・(票 TASK_DBGREF §1-2 の表) で、その 7 倍の 2 の冪の丸めと推測)。load_span は T4a-2 a53c242 で欄を足したときの値で、image_max + mem_max に一致 (旧検査を狭めない値と読める、記載なし)。2026-10-22 の HWDEV 設計の当時の見積り (記録はアーカイブ) が上限 256 KiB の維持と核 ≤192 KiB を M5 の合格条件にすると**決定** | **M3c 取り込み後 (5d597d6、GF を部品へ出した後) 109,060 (42%) / 126,976 (48%) / 143,360 (27%)** (表の件数は M3c 後は未測定)。M3c の前 (2531f49) は 240,036 (92%) / 249,856 (95%) / 274,432 (52%)、表 2,972 (18%) / 19 (30%) |
| SQLITE (2) | 524,288 / 524,288 / 544,768 | 4,096 / 1 | **実測** (T4a-2 2026-10-18、試作の容器 394,104 B・reloc 3,040) と **導出** (load_span = body 512 KiB + 表の prefix 20,480 B)。512 KiB・4,096 への丸め方は書かれていない | 398,456 (76%) / 385,024 (73%) / 401,408 (74%)、表 3,129 (76%) / 1 |
| FEP (3) | 131,072 / 131,072 / 147,456 | 4,096 / 1 | `COMPONENTS` の FEP 行。load_span は mem_max + 表の prefix 16,384 B | 59,752 (46%) / 65,536 (50%) / 73,728 (50%)、表 1,207 (29%) / 1 (2026-12-23) |
| KCG (5) | 16,384 / 81,920 / 86,016 | 256 / 1 | image と表は **由来不明** (T5c-1 ddce74f、当時 kcg.mod 4,644 B。MEMMAP_V3 D14 の見積り「モジュール 4KB」の 4 倍と推測)。mem は image_max + cache 64 KiB (`KCG_ROM_CACHE_BYTES`、BSS、[MEMMAP_V3 D14](decisions/MEMMAP_V3.md) の予算 = **決定** D14) に**式に一致**、load_span は mem_max + 1 頁に一致 | 4,672 (29%) / 69,632 (85%) / 73,728 (86%)、表 23 (9%) / 1 |
| FM (6) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | **由来不明** (値だけ — T5c-2a 78f648a、FEP の値の写しと推測) | 9,776 (15%) / 20,480 (31%) / 24,576 (30%)、表 260 (13%) / 1 |
| PCM (7) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | **由来不明** (値だけ — T5c-2b 0ae7c69、同上) | 9,868 (15%) / 8,192 (12%) / 12,288 (15%)、表 213 (10%) / 1 |
| V86 (8) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | **由来不明** (値だけ — T5c-3 884e20e、同上) | 11,606 (18%) / 16,384 (25%) / 20,480 (25%)、表 337 (16%) / 1 |
| E82557 (9、旧 LAN) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | **由来不明** (値だけ — T5c-4 8d9c5db、同上) | 14,424 (22%) / 12,288 (19%) / 16,384 (20%)、表 332 (16%) / 1 (2026-12-23) |
| CIRRUS (10) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | **由来不明** (値だけ — T5c-5b a77b893、同上) | 9,624 (15%) / 8,192 (12%) / 12,288 (15%)、表 106 (5%) / 1 |
| HWDEV (11) | 262,144 / 262,144 / 327,680 | 16,384 / 2 | **決定** (2026-11-04、GF 層 4 で実測 200,704 B、物理の制約が無いので PM が広げた。メモリは `pgalloc` から取り固定の帯を持たない、`sys/kern/module/module_runtime.c` の `pgalloc_alloc_phys` 呼出し)。reloc は実測 1,523 件が現上限内 | 148,336 (57%) / 200,704 (77%) / 208,896 (64%)、text 78,363 B・rodata 61,608 B・data 172 B・BSS 57,716 B、表 1,523 (9%) / 1 |
| GEFORCE (12) | 262,144 / 393,216 / 458,752 | 8,192 / 2 | **決定** (2026-11-11、HAL v2 I3 の統合で mem の終わりが 305,616 B になり 256 KiB を超えたため PM が mem を 384 KiB に拡大。load_span は従来の表の余裕 64 KiB を加えた 448 KiB。`sys/kern/module/module_runtime.c` が `pgalloc_alloc_phys` から取り、固定の帯は無い。image は 256 KiB を維持) | HAL v2 I3 の mem の終わり 305,616 B (78%)、頁切上げ 307,200 B。容器と表を含む値は I3 の RESULT.md の実測を参照 |
| TRIDENT (13) | 65,536 / 65,536 / 81,920 | 2,048 / 4 | `COMPONENTS` の TRIDENT 行 | 未測定 |
| USB (14) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | `COMPONENTS` の USB 行 | 18,304 (28%) / 16,384 (25%) / 20,480 (25%)、表 122 (6%) / 1 (2026-12-23) |
| PCM86 (15)・AWACS (16) | `COMPONENTS` の行 | 同左 | `COMPONENTS` の PCM86・AWACS 行 | pcm86.mod 5,236。awacs.mod は未測定 |
| OPNA (17) | 262,144 / 262,144 / 327,680 | 16,384 / 1 | **決定** (2026-12-23、[OPNA_MODULE_DESIGN](decisions/sound/OPNA_MODULE_DESIGN.md) §3) | PC-98 で image 166,080 (63%)・mem 163,840 (63%) |
| LGY98 (18) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | E82557 と同じ値 ([NIC_MODULES_DESIGN](decisions/network/NIC_MODULES_DESIGN.md) §7 の S0) | 11,436 (17%) / 53,248 (81%) / 57,344 (70%)、表 307 (15%) / 1 (2026-12-23) |
| ATAPI (20、旧 ATAPI_ISO。番号 4 は欠番) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | USB と同じ値 ([USB_PARTS_DESIGN](decisions/usb/USB_PARTS_DESIGN.md) §3) | 7,865 (12%) / 4,096 (6%) / 8,192 (10%)、表 99 (5%) / 1 (2026-12-23) |
| OHCI (21) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | USB と同じ値 ([USB_PARTS_DESIGN](decisions/usb/USB_PARTS_DESIGN.md) §3) | 10,492 (16%) / 12,288 (19%) / 16,384 (20%)、表 50 (2%) / 1 (2026-12-23) |
| USBKBD (23) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | USB と同じ値 ([USB_PARTS_DESIGN](decisions/usb/USB_PARTS_DESIGN.md) §3) | 6,380 (10%) / 4,096 (6%) / 8,192 (10%)、表 35 (2%) / 1 (2026-12-23) |
| USBMOUSE (24) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | USB と同じ値 ([USB_PARTS_DESIGN](decisions/usb/USB_PARTS_DESIGN.md) §3) | 5,888 (9%) / 4,096 (6%) / 8,192 (10%)、表 31 (2%) / 1 (2026-12-23) |
| XGIP (25) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | USB と同じ値 ([USB_PARTS_DESIGN](decisions/usb/USB_PARTS_DESIGN.md) §3) | 6,700 (10%) / 4,096 (6%) / 8,192 (10%)、表 25 (1%) / 1 (2026-12-23) |
| USBSTOR (26) | 65,536 / 65,536 / 81,920 | 2,048 / 1 | USB と同じ値 ([USB_STORAGE_DESIGN](decisions/usb/USB_STORAGE_DESIGN.md) §9) | PC-98 8,996 (14%) / 8,192 (13%) / 12,288 (15%)、表 76 (4%) / 1 (2026-12-25) |

番号 22 (ehci.mod)・27 (usbaudio.mod) は予約だけで、`COMPONENTS` に行は無い。19 は GEM の予約 ([NIC_MODULES_DESIGN](decisions/network/NIC_MODULES_DESIGN.md) §5)。

- export_max は各部品の ops 件数から **導出**。HWDEV・GEFORCE は `initialize` と `get_probe_decls` の 2、TRIDENT は `initialize`・`prepare`・`restore`・`get_probe_decls` の 4、他の独立部品は `initialize` の 1。KDEBUG の 64 は上の由来不明に含む。
- load_span の上限が mem_max + 表最大の頁切上げより小さい部品がある (HWDEV: reloc を上限まで使うと prefix > 65,536 B)。load_span は別に検査するので読み込みは安全側に断る。

### §8-3 ディレクトリ構造

```
os32-v3/
├── boot/           ブートローダー (16bit/32bit ASM + C)
├── sys/            カーネルのソースと構成
│   ├── arch/       CPU 依存の入口・例外・仮想記憶 (x86、ppc)
│   ├── conf/       機能とイメージの構成 (features/、images/)
│   ├── dev/        装置ドライバ、表示バックエンド、HWDEV
│   ├── fs/         VFS、ext2、FAT、ISO9660、SerialFS
│   ├── hal/        描画・入力・音声・時計などの HAL
│   ├── include/    共通ヘッダと機種・装置との契約
│   ├── input/      入力方針・コンテキスト・キーマップ
│   ├── kapi/       KernelAPI の実装
│   ├── kern/       起動 (init/)、メモリ (mm/)、実行 (exec/)、割り込み、コンソール、FEP
│   ├── net/        ネットワークの共通層 (link と一括転送の link_bulk.inc)
│   └── platform/   機種依存の実装 (pc98/、powermac/)。PC-98 の V86 モニタは pc98/legacy/
├── lib/            汎用ライブラリ (utf8, path, sqlite3, zlib 等。vendor したものは各ディレクトリの README.OS32 が出所とライセンスの正典)
├── os32-userland/  公開サブモジュール (外部コマンドと man ページ、GUI アプリ (about・filer・edit_gui)、各プログラム固有の文言)
├── userland/       ユーザー空間 (shell/, gshell/ (GUI シェル, Rust), system/, rust/ (libos32gui 等), lib/)
│   ├── cmds/       命令。直下は共通、pc98/ は PC-98 専用
│   ├── diag/       診断。直下は共通、x86/ は CPU 専用、pc98/ は機種専用
│   └── rust/x86/   x86 専用の Rust クレート
├── tests/          登録検査の本体、登録表 registry.toml、実行・集計の入口
├── .github/        統合と手動の CI は workflows/restructure-build.yml
├── apps/           git submodule (ske-studio/os32-apps) — 標準アプリ。make external / make apps
├── game/           git submodule (ske-studio/os32-game) — 対戦スゴロク RPG。make external / make game
├── docs/hw/        PC-98 資料のローカルミラー (git 管理外、tools/sync_hwdocs.sh)
├── sdk/            配布 SDK (allocator/ (nano入力台帳・表示), include/, crt/, link/ (app.ld / app_sys.ld / shlib.ld), rust/, example/)、kapi.json と生成器
├── build/          モジュール化 Makefile 群 (config.mk, kernel.mk, programs.mk, libs.mk, deploy.mk, image.mk, sdk.mk 等) + リンカスクリプト
│   └── out/        ビルド成果物 (kernel.bin, sqlite.mod, kdebug.bin, vmkernel.lz4, unicode.bin, kernel.elf/.map、カーネルの .o/.d は obj/)
├── assets/         データアセット (DB, 辞書, profile 等)
├── tools/          ホスト上でのイメージ生成・デプロイ・運用ツール (nhd_deploy, mkshlib, emu_agent/ (ローカル AI の実機操作), np21w_mcp/, np21w_ctl (NP21/W の停止・起動))
├── packages/       生成された .PKG (make packages)
├── images/         生成されたブートイメージ (make all / iso)
├── Makefile        マスタービルドスクリプト (build/*.mk を include)
├── .env            ローカル環境設定 (CROSS_DIR / NP21W_DIR / HOSTDRV_DIR)
└── docs/           仕様書ドキュメント群
```

ファイルごとの役割は DEVELOPMENT.md §2 (ファイル地図)。P3 の移動前後のパスは `tools/ci/replay/move_map.json` で引ける。

#### 新しい CPU・機種に着手する前に

| 役割 | 追加先の決め方 |
|---|---|
| CPU の命令・例外・MMU | `sys/arch/<CPU>/` の中を例外処理などの役割で分ける。 |
| 機種の起動情報・割り込みの配線・装置の番地 | `sys/platform/<機種>/` にまとめる。 |
| 装置のドライバ | `sys/dev/` の装置の種類に合う場所に足す。同じ装置を使う機種は実装を共有する。 |
| OS の機能 | 上の図で同じ機能を担当する共通の場所に足す。たとえば起動の流れは `sys/kern/init/`、ファイルシステムは `sys/fs/` が持つ。 |
| 機能の有無 | 機能別のソース集合は `sys/conf/features/`、像ごとの構成は `sys/conf/images/` に置く。 |
| ユーザーランド | シェル・コマンド・ライブラリは `userland/` の役割別の木を共有する。libc の移植は POLICY_DEV §1 に従う。 |
| ビルド | CPU・機種ごとのソース集合を `build/arch/`・`build/platform/` に登録し、`build/select.mk` で選ぶ。集合と並べ順は [select の設計](design/build/select.md) を参照。 |
| ホストの試験・道具 | 試験は `tests/<対象>/`、道具は `tools/` の同じ役割のものに足す。対象 CPU が違うときは引数で選ぶ。 |
| 文書 | 設計は `docs/design/` でソースの配置に合わせ、決定と作業票は領域別の木に足す。CPU・機種別の参考資料は `docs/ppc/` のようにまとめる。 |

1. PM は上の図と表で、移植する各部に対応する既存の実装を探す。新しいディレクトリやビルド用の mk が要る場合は、作る前に役割と配置先を設計に記す。
2. 共通コードから機種や装置を使う箇所は、固定名の `platform_<名>.h` や `include/<名>_contract.h` のどれを使うか設計で決める。依存ごとの選び方は [`include_layers` の設計 §8「違反を 0 にした時の直し方」](design/tools/check_layers.md) を参照。
3. PM は実装依頼にこの節へのリンクと、今回の役割・配置先の対応表を載せる。ソースの登録と実装後の検査は [os32-arch-sep §1・§3](../.claude/skills/os32-arch-sep/SKILL.md) に従う。

### §8-4 ホスト側イメージ生成ツール

`make deploy`・`make deploy-kernel`・`make deploy-nhd`・`make dist-iso` は外の木を必要とする。各作業木で先に `git submodule update --init os32-userland` を実行する。

PowerMac の製品ビルド後に `python3 -B tools/hostdrv_deploy.py sync --machine powermac` で hostdrv-powermac/ を作る。出力先は HOSTDRV_POWERMAC_DIR で変更できる。CI では PowerMac の成果物に hostdrv-powermac.tar.gz を同梱する。[HDD の更新と復旧](decisions/ppc/PPC_HSYNC_DESIGN.md) を参照。

> **ゲストを止めた後の NHD (2026-11-15)**: 変異の像などでゲストを hlt で止めたまま NP21/W を停止した後は、次を配備する前に `nhd_deploy.py pull` → `e2fsck -fn` で調べ、エラーがあれば `e2fsck -fy` で直す (W4e の変異の後に本 NHD の ext2 に書きかけが残った)。

#### `tools/nhd_deploy.py` (現行の標準デプロイツール)
NHD HDDイメージの管理をホスト側で一元化するデプロイメントツール。`deploy.yaml` に基づき、カーネル・ローダー・全ファイルを一括デプロイする。

```bash
python3 tools/nhd_deploy.py init       # NP21/WからNHDをコピー+パーティション更新+フォーマット+マウント
python3 tools/nhd_deploy.py sync       # deploy.yaml に基づくフルデプロイ
python3 tools/nhd_deploy.py write-boot boot/loader_hdd.bin  # ブート領域書き込み
python3 tools/nhd_deploy.py sync-from-hostdrv  # HostDrv (C:\os32) から ext2 へ同期
python3 tools/nhd_deploy.py deploy     # ローカルNHD (build/nhd/os32.nhd、無ければ自動 pull) をNP21/Wにコピー
python3 tools/nhd_deploy.py copy userland/shell.bin  # 個別ファイルのデプロイ
make deploy                                                # HostDrv 同期 → ゲストで hsync (再起動不要)
# 他: mount / umount / ls / rm / mkdirs / format / write-boot
```
- 配備対象・ゲストパス・タグは層ごとの deploy.yaml で定義する
  (`build/core.yaml`, `userland/`, `apps/`, `game/`)。マージは `tools/deploy_manifests.py`
- ext2ファイルシステムへの書き込みはLinux loopデバイス経由
  (sudo NOPASSWD 推奨: `mount, umount, losetup, e2fsck, mkfs.ext2, mke2fs, cp, mkdir, rm`)
- `config.h` の `SYS_*` 定数と `deploy.yaml` のパスは必ず整合させること

> ⚠️ **NP21/W 実行中は `deploy` が反映されない**: NP21/W が os32.nhd を開いたままの
> 状態ではコピーが失敗またはサイレントに無効化される。**必ず
> `tools/np21w_ctl.py stop` → `make deploy-kernel` → `tools/np21w_ctl.py start --ini np21x64w.ini`
> の順で実行**し、デプロイ後は `ver` の Build タイムスタンプで反映を確認すること
> ([反映確認](POLICY_DEBUG.md#2-バイナリ反映の確認-最優先) / [HostDrv の共有状態](design/drivers/hostdrv/hostdrvfs.md#落とし穴))。

<a id="ビルドターゲット"></a>
Makefile ターゲットとの対応 (`build/deploy.mk`)。**このリポジトリで
ターゲット一覧の正典はこの表**で、他のドキュメントはここを指すこと:

| ターゲット | 動作 |
|-----------|------|
| `make fd144` | **1.44MB フロッピーイメージ** `images/os32_boot144.img` (生イメージ、1,474,560 バイト)。2HD の `images/os32_boot.d88` とは別物で、既定は 2HD のまま。2026-09-24 から `make all` も作る (中身が CD の MINIMAL と同じなので容量の検査を毎回通す)。票 TASK_FD144 |
| `make deploy` | HostDrv (`C:\os32`) への同期 — 再起動不要 |
| `make deploy-kernel` | HostDrv同期 + HostDrv→ext2同期 + NHDコピー — **要NP21/W再起動**。名前に反して**カーネル単独ではなく一式** (ユーザーランド・`/sys` も NHD へ書く) |
| `make nhd-migrate-pt` | 旧配置の区画表を PC-98 標準配置へ + ローダ + カーネルを同時に (KAPI v64 への初回だけ、[下の節](#区画表の移行-v64))。NP21/W 停止中 ([D1]) |
| `make deploy-boot` | ブートローダー (loader_hdd.bin) をNHDブート領域へ書き込み |
| `make deploy-nhd` | deploy.yaml フルデプロイ + NHDコピー — **要NP21/W再起動** |
| `make prune-source-extra` / `make prune-source-extra-delete` | HostDrv 配備元の名札外ファイルを一覧 (dry-run) / 削除。拡張子を限定せず、設定保護・allow-list は除外。正典は 票 T2H_EXTERNAL_GATE |
| `make prune-stale` / `make prune-stale-delete` | 配備先 (HostDrv + NHD) に残ったマニフェストに無い *.bin を一覧 / 削除。deploy 系は既定で削除まで行う (`NO_PRUNE=1` で一覧のみ) |
| `make sdk-dist` / `make clean-sdk` | 選択機種の `build/dist/os32-sdk-<KAPI>-<target>.tar.gz` を作る／その機種の SDK と配布物を削除する。両機種の見本は `sdk/example/console`。PowerMac は `ARCH=ppc PLATFORM=powermac` を付ける。 |
| `make apps` / `make game` | 外部リポジトリ (git submodule `apps/` = os32-apps、`game/` = os32-game) を SDK 経由でビルド。空なら `git submodule update --init` を促す |
| `make external` | H-7 の再開条件 (票 T2H_EXTERNAL_GATE) を満たし承認後に、上記 2 つをまとめてビルド。再開後は KAPI / SDK ライブラリ変更時にも再ビルドする。ポインタ更新条件は下記参照 |
| `make clean-external` | 外部リポジトリの生成物を削除 |
| `make deploy` → ゲストで `hsync` | HostDrv 経由の配送 — 再起動不要。全体同期では `/sys` のうち `/sys/lib/libos32cmd.shlib` だけをコマンドと一緒に写す。中断や `hsync bin`・`hsync sys` の片方だけの更新で版がずれたら、引数なしの `hsync` で揃える |
| `make nhd-pull` | Windows 側 NHD を作業イメージ `build/nhd/os32.nhd` に取り込む (フォーマットしない)。deploy 系は無ければ自動で pull する |
| `make nhd-init` | 初回セットアップ — **フォーマットするのでゲスト側データが消える** |
| `make nhd-mount` / `make nhd-umount` | 作業イメージの手動マウント・アンマウント |

配備元が欠けると `make all` が `deploy-set.json` の生成で止まる。

`make kernel` はカーネルの像と対の部品 ([KERNEL_PAIRED_MODULES](../build/kernel.mk) に列挙、像の CRC を埋めるため一緒に組み直す) を組む。ビルド側のターゲットは `make all` / `kernel` / `libs` / `programs` / `sdk` /
`apps` / `game` / `clean` / `clean-kernel` / `clean-libs` / `clean-programs`。
KernelAPI の構造体を変えたときは `make clean` → `make all` が必須
(古い `.o` が残ると ABI 不整合で静かに壊れる)。

#### 外部アプリ用の SDK

`make sdk` は PC-98 用を `build/sdk/`、`make ARCH=ppc PLATFORM=powermac sdk` は PowerMac 用を `build/sdk-ppc/` に配る。
両機種の SDK に `libos32msg.a`、`include/msg/`、`bin/gen_messages.py` と本体の po を配る。Rust 用に `rust/` に libos32gui_stub、libos32gui/src/textcore.rs、msg.rs、rust-toolchain.toml も入る。
[手本](../sdk/README.md) の hello を配布物と対象のクロスツールチェーンだけで組み、両機種で ELF の対象機種と OS32X のヘッダ・本体長を確認する。
配布した `lib/libos32nano.json` が壊れていれば `link_guard.py` がリンクを拒否する。

#### T2h の試験専用 kernel と隔離 NHD

`make kernel-r1` は `OS32_R1_FIXTURE` を付け、object / 依存ファイルを
`build/out/r1/obj/`、像・map・`manifest.json` を `build/out/r1/` に作る。
製品の object と像は共有しない。撤去前の隔離試験では CPU 入口を模擬して
実台帳と停止経路を検査し、clean を挟まない両ビルド順で製品 hash が変わらないことを
確認した。両順ビルドは先頭 runner だけが `$TMPDIR` 内のソースの写しで行い、
その写しだけで `__DATE__` / `__TIME__` を `SOURCE_DATE_EPOCH` で固定した。

試験像だけにある BSS `r1_fixture_arm[7]` の各添字に
`R1_FIXTURE_ARM` (`sys/kern/r1_fixture.h`) を `emu_write_mem` で書くと一度だけ発火する。
1 は次の timer IRQ で割当て、2 は次の #UD で解放を要求し、`R1 context` で停止する。
4 は USER syscall 中の開いた V86 session の終了で #UD を起こし、
`exec teardown stopped` に至る。arm は停止前に消費し、未 arm / 不正値は無操作。
復旧型は 3 = V86 session 構築後の CPL0 #UD (K1)、5 = 子の終了時に生存親を毒化
(5a)、0 = PARKED を resume commit 前に毒化 (5b)、6 = CLIENT lease attach の
公開前に一度だけ FULL を返す。0 / 5 / 6 は同じ添字の `r1_fixture_id` と
`r1_fixture_generation` に対象 app ID と AS 世代を先に書き、最後に arm を publish する。
`r1_fixture_generation` に書く世代は `OS32: owner-start` 行の `gen=`、番地は `build/out/r1/kernel.map`。
ID・世代不一致では arm を消費しない。0 は PARKED + `parked_from_wait`、5 は生存中の
RUNNING 親に限る。3 は USER syscall 中の開いた session に限り、終了中には発火しない。
host 試験は移譲後の通常文脈での解放・次起動、親の syscall 出口 kill、PARKED の abort 保持と
PD 読込み前 kill、隔離 owner の page 保持と `owner-exit` の pages / leftover、
lease 失敗後の描画停止と次の待機返却時の再 attach を検査する。
製品 KAPI には操作口を追加しない。実ゲストでの停止・復旧確認は PM の R1c で行う。

`nhd_deploy.py <command> --profile t2h` は remote を
`NP21W_DIR/os32_t2h_install.nhd`、local を `build/nhd/os32_t2h.nhd`、
mount を `/tmp/os32_t2h`、来歴を `build/nhd/os32_t2h.nhd.pulled` に固定する。
`OS32_NHD_REMOTE` / `OS32_NHD_LOCAL` / `OS32_NHD_MOUNT` / `OS32_NHD_STAMP` が
異なる名前を指定すれば拒否する。既定像への symlink / hardlink も拒否する。

各交換・復元は **stop → umount (残っていれば) → pull → copy または sync → deploy → start**。
停止・起動には `np21w_ctl.py` を使う ([D1])。隔離 NHD の上書きも各回 [D2] の対象。
`pull --profile t2h` は既存 local も必ず取り直す。
正常一式は `sync --profile t2h` (本体全層、外部 apps/game は H-7 で除外) で同期する。
`make deploy-kernel-r1 PROFILE=t2h` は試験像を隔離 local の `/boot/vmkernel.lz4` に
copy する段だけを担当する。続けて `deploy --profile t2h` で反映する。

`verify-set --profile t2h --set build/out/deploy-set.json` は h1 の期待表の全ファイルの
存在・size・sha256 を読み取り照合し、管理ディレクトリ (`/boot`、`/sys`、`/bin`、
`/sbin`、`/usr`、`/etc`) の余剰も列挙する。欠損・改変・余剰は非 0 終了。
allow-list の集合は `deploy-set.json` を正とし、`check: optional` の絶対パスを受け付ける。
設定は無くてもよく、存在時も内容は検査しない。末尾要素の `*` は同じ階層の 0 本以上を許す
(例: `/var/log/*`)。再帰 glob・旧 `exists`・未知の検査種別は拒否する。
期待表にある `/home` 等の配備ファイルも照合するが、その周囲のユーザーデータは余剰にしない。
`generations-manifest.json` は配備集合ではないので渡さない。

**manifest の一覧** (取り違えやすいので 1 表にまとめる。2026-10-16、反省会 10/14 の 6):

| 名前 | 作る道具 | 中身 | 読む側 |
|---|---|---|---|
| `build/out/deploy-set.json` | `tools/gen_deploy_set.py` | 配備の期待集合 (ゲストのパス・size・SHA-256、`check` の種別) | `nhd_deploy.py verify-set`、`deploy_source_check.py`、CI の成果物 |
| `build/out/generations-manifest.json` | `tools/gen_generation_manifest.py` | 成果物の世代表 (build ID と各成果物の hash、apps/game は除く)。配備集合ではない | `gen_deploy_set.py`、世代の照合 |
| `.deploy/manifest.txt` (HostDrv の `C:\os32` と NHD) | `tools/hostdrv_deploy.py` | hsync の名札 (この配備元の一式と KAPI の版)。1 件でも失敗したら消す | ゲストの `hsync` (KAPI の門、無ければ `manifest_absent`) |
| `build/out/layout-manifest.json` | `tools/gen_memmap.py --manifest --write` (T3a0) | ELF から導いた配置の半開区間 (code/data/BSS/NOLOAD・鎖・SLACK・shell、owner/用途/ページ数/世代/hash) | T3 の配置予算と写しの照合 |
ゲストが書いた後は **stop → umount → pull → verify-set**。
`np21w_ctl.py start` は起動前にこの作業木の t2h stamp を失効させる
(別 ini の起動も安全側に失効)。remote の hash が変わった場合も、pull を省いた照合・配備を拒否する。

`make kernel` とカーネルを運ぶ配備ターゲットは、ELF/bin/VK32 の更新後に
世代表 → 配置表の順で生成する。`make all` は全成果物が揃ってから同じ順で生成する。
再リンク時の追従は、配備せず次の手順で確認できる (各照合の終了コードは 0):

```sh
make all MUTATE=0
python3 tools/gen_memmap.py --manifest --check
make kernel MUTATE=0
python3 tools/gen_memmap.py --manifest --check
make kernel MUTATE=0
python3 tools/gen_memmap.py --manifest --check
```

<a id="検査の3段"></a>
#### 登録検査の回し方

検査の入力が変わったら同じ候補で `tests/registry.toml` の `sources` を更新する。

登録検査の本数は `lint` が数える登録 ID の数。構成ごとの行数と変異の件数は別に数え、実行対象はその回の選択計画で確認する。

対象の契約を [登録仕様](design/tools/checks/registry_v2.md) と `tests/registry.toml` で確認し、`python3 -B -m tests.infra.ci run --check <id>` を回す。追加・変更した検査は `--mutate` 付きで回し、登録は `python3 -B -m tests.infra.ci lint` で照合する。担当ごとの完了条件は [ROLES §0](tasks/agents/ROLES.md)。

通常 CI は変更パスと所属に合う登録構成の和を選ぶ。媒体は製品宣言で計算する。取り込み時は清潔な候補 HEAD から同じ基点で照合する。

週次の全件は、pc98emu の Windows タスクスケジューラ「pc98emu weekly」が毎週月曜 01:00 JST に実行する（U63、初回 12-07、ログオン中のみ、スリープ解除なし）。GitHub では workflow_dispatch で手動実行できる。手元で週次の全構成を回すときは、リポジトリのルートで `python3 -B -m tests.infra.ci run --gate weekly` を実行する。変異も回すときは `--mutate` を付ける。
- Ubuntu の apt 依存は [build-setup](../.github/actions/build-setup/action.yml) の一覧を参照。Python は `requirements.txt` と `markdown-it-py`、Rust は `rust-toolchain.toml`（`rust-src` を含む）に従い、フォントは `tools/preflight.sh --fix-fonts` で揃える。
- 媒体用の手元の版は xorriso 1.5.6、genisoimage 9:1.1.11-5、hfsutils 3.2.6、libfaketime 0.9.10 系。媒体のサブ make は `env -i` で起動するため、xorriso は apt で共有ライブラリごと入れる。CI の固定版は [ppc-setup](../.github/actions/ppc-setup/action.yml) を参照。
- PPC ゲスト用に `qemu-system-ppc`（手元は 10.2.1）、`seabios`、`/usr/share/qemu/openbios-ppc` が要る。ネットワーク検査は IPv4 ループバックに UDP ソケットを bind できる環境で回す。
- `CROSS_DIR=$HOME/opt/cross` と `PPC_CROSS_DIR=$HOME/opt/cross-ppc` を export する。両方に GCC 13.2.0、binutils、newlib を揃え、`PATH` に Rust とホストツールを通す。
- ディスク上の書き込み可能な `TMPDIR` と `HOST32_RUNNERS=qemu` を export する。標準位置以外の libfaketime を使うときは `LIBFAKETIME` に共有ライブラリの絶対パスを渡す。
- KAPI 互換検査用に、比較する祖先コミットの完全な SHA を `OS32_KAPI_BASE` に設定する。作業ブランチでは `git merge-base origin/main HEAD` で求める。
- 直列実行では数時間を見込む。週次の登録済み見積もりだけで約 3 時間あり、未計測の検査、コールドビルド、変異の時間は別にかかる。

<a id="kapi-v63-移行"></a>
#### KAPI v63 への移行 (データ欄の固定配置、票 TASK_KAPI_DATA_FIELDS (アーカイブ: `docs/archive/kernel_v21/TASK_KAPI_DATA_FIELDS.md`))

以下は v63 移行当時の記録。v63 で KernelAPI のデータ欄を 0x4B8 に固定し、OS32X ヘッダを v3 にした
([KAPI_SPEC.md §4-0](KAPI_SPEC.md#4-0-データ欄の固定配置とヘッダ-v3-v63票-task_kapi_data_fields))。**v62 以前のバイナリ (アプリ・常駐シェル・
`libos32gui.shlib`) は一度だけ全部断られる**ので、初回は次の順で入れ替える:

1. `make clean && make clean-external` — 古い `.o` は crt の `kapi` の改名
   (`os32_kapi_v63`) でリンクが落ちるが、`.bin` は残るので必ず消す
2. `make all external` (実機向けは `make fd144` も) — 全部ヘッダ v3 で作り直す
3. **NHD は NP21/W を止めて一式** (`make deploy-nhd`、カーネル・`/sys`・shlib・
   userland をまとめて。順序は問わない)。実機は **FD / CD を入れ直す**
4. HostDrv + `hsync` だけでは移れない — 旧 `hsync` は名札の `kapi=` を見ないし、
   `/sys` (常駐シェル) が旧いまま新カーネルに載ると起動時に止まる
   (`FATAL: shell.bin: ABI or layout mismatch; rebuild required`)

**同一の形式・ABI・配置・shlib 世代内の機能版更新では「カーネルを先、ユーザーランドを後」** (v64 以降、ユーザー決裁 2026-09-24)。
データ欄が固定なので、この条件内で新しいカーネルは古いユーザーランドを動かせる。OS32X (現行 v5) の世代照合契約は [KAPI_SPEC.md §4](KAPI_SPEC.md#4-kernelapi-構造体レイアウト)、現行値は [sdk/kapi.json](../sdk/kapi.json) を参照。
逆 (新しいユーザーランド + 古いカーネル) は、`min_api_ver` (exec と shlib ローダ) と
`hsync` の「配備物の版 > カーネルの版」の拒否 (`reason=kapi_newer_than_kernel`) が止める。
shlib ローダが要求版で断ったときは、GUI を選んでいても CUI shell で起動し
`GUI shlib: needs a newer kernel -> CUI shell` (カーネルを先に更新する案内) を出す —
配置違いの `ABI or layout mismatch; rebuild required` とは直し方が逆なので案内を分けてある。

<a id="区画表の移行-v64"></a>
**v64 の区画表の移行 (NHD、票 TASK_HDD_INSTALL (アーカイブ: `docs/archive/realhw_v21/TASK_HDD_INSTALL.md`) N3)**:
v64 のカーネルとローダは区画表 (LBA 1) を **PC-98 標準配置**でしか読まない
(開始 = +8/+9/+10-11。2026-09-23 までの OS32 は +6/+7/+8-9 の独自配置で書いていた)。
旧配置の NHD を新しいカーネルで起動すると `/` (hd0) がマウントできず、新しいローダは
`No OS32 partition in LBA 1` で止まる。**`make deploy-kernel` だけでは移行しない**
(カーネルと ext2 の中身しか替えない)。NP21/W を止めて ([D1])、次の 1 操作で
区画表・第二段ローダ (LBA 2〜17)・`/boot/vmkernel.lz4` を**同時に**入れ替える:

```bash
make all                      # boot/loader_hdd.bin と build/out/vmkernel.lz4
make nhd-migrate-pt           # = python3 tools/nhd_deploy.py migrate-pt (push まで)
```

`migrate-pt` は空でない項目が**ちょうど 1 つ**の OS32 区画 (sid 0xE2) で、旧配置で読んだ
範囲の先頭に ext2 があり FS が区画に収まるときだけ、**同じ開始 LBA・長さ**を標準配置で
書き直す (カーネル → ローダ → 区画表の順、区画表は読み戻して比較)。それ以外は NHD を
1 バイトも変えずに断る。既に標準配置なら何も書かない。`--no-push` で NP21/W 側へ送らずに
止められる。確認は起動 → `/` のマウント → 既存ファイルの md5 (受入 H2)。
CD / FD のインストーラ (`cdinst` / `install`) は段 2 から標準配置・BIOS 幾何で書く。
空の hd0 か OS32 の区画 1 つ (旧配置の 8/17 の NHD を含む) を**作り直す**ので、旧配置の NHD は
`migrate-pt` の代わりに入れ直してもよい (中のファイルは消える)。規則は
TASK_HDD_INSTALL (アーカイブ: `docs/archive/realhw_v21/TASK_HDD_INSTALL.md`) の「段 2 の実装メモ」。

- **旧配置の NHD には下の HostDrv の手順 (`make deploy` → ゲストで `hsync boot`) を使わない。**
  カーネルだけが v64 になり、次の起動で `/` がマウントできない (ローダは旧いままなので起動は
  進み、カーネルが `[EXT2] hd0: partition table is in the pre-v64 OS32 layout; migrate it
  (host: make nhd-migrate-pt) or reinstall` を出す)。ホスト側の `deploy` / `deploy-kernel`
  (`sync-from-hostdrv`) / `deploy-nhd` (`sync`) は、ローカルの NHD が旧配置でこのツリーの
  KAPI が v64 以上なら**配らずに断る** (`nhd_deploy.py` の `legacy_pt_guard`、`--force` でも
  通さない)。「旧配置か」は自動で移行できるかと**別に**判定する — 旧配置の OS32 項目に別の区画が
  並んでいて `migrate-pt` が断る NHD も断る (その理由も出す)。OS32 の項目が無い・どちらの配置でも
  読めない NHD も断る。通すのは **NHD のヘッダが無いファイル** (警告を出す) と**ファイルが無いとき**だけで、開けない・読めない・切り詰められた NHD や、移行の可否を調べる途中の例外 (OSError を含む) は断る。ただし **`deploy` (NP21/W の NHD を丸ごと上書きする push) は、ヘッダの無い・0 バイトの NHD も断る** (壊れたローカルの像で NP21/W の NHD を潰さない)。ローカルの NHD の読み取りの失敗 (OSError、旧配置の移行の可否を調べる途中のものを含む) は版に関係なく、`deploy` / `sync` / `sync-from-hostdrv` / `migrate-pt` のどれでも断る。
  ローカルの NHD が無いときは、取り込み (`ensure_local_nhd`) の**後・マウントの前**にもう一度見る。
  `hsync` はゲスト側なので止められない — 先に `make nhd-migrate-pt`。
- **現行の `format N` は書込み許可のある端末で対象 HD の全マウントを解除して実行する**。マウント中は BUSY、区画の位置を BIOS 幾何で決められないと NOPART で終了する。当たる場面: DA 80h の HDD から起動して `format 1`
  (HDD ローダは自分の DA しか AH=84h を聞かない)、段 0 より前のローダ (0x7E00 のブート情報域を
  書かない) で起動した標準配置の NHD。FD から起動し直せば 80h / 81h の両方が得られる。
  マウント (読むだけ) は IDENTIFY の幾何でも通る。
- **逆の組み合わせ (v63 以前のカーネル + 標準配置の表) も危険**。旧カーネルは +6〜+9 を
  開始と読むので、標準配置の OS32 項目 (1632 = シリンダ 12) を **LBA 12** と解釈する。
  そのカーネルで `format 0` を打つと LBA 12 から書き、第二段ローダ (LBA 2〜17) と ext2 を
  壊す。移行した NHD・`hdprep` した HDD を旧カーネルで起動しない (FD 起動の FD も v64 に
  揃える)。

HostDrv 経由 (NP21/W を止めない) で v63 以降の稼働機を v64 以降へ上げる手順:

1. ホストで `make all external` → `make deploy` (HostDrv に一式と名札 `kapi_version=64…`)
2. ゲストで **`hsync boot`** — `/boot` だけに絞った同期は「版が新しい」の拒否から
   外してある (`NOTE: /boot だけの同期なので…` が出る)。配置違い
   (`kapi_layout_mismatch`) と名札の欠落・不正は `/boot` でも断る
3. 再起動 (`NOTE: /boot を更新した -> 再起動が必要`)
4. **`ver` の `API: v64` で版を確かめる** — 上がっていなければここで止まる
   (次の `hsync` は `kapi_newer_than_kernel` で断るので、壊れはしない)

名札の上限は 2026-12-17 に 320 件から 640 件に広げた。外部込み (`make external`) の一式は 320 件を超えるので、旧版 (320) の hsync が入った NHD・実機は、`/boot` だけの同期でも名札の不正として断る。先に外部抜きの一式 (`clean-external` の後の `make deploy`、320 件以下) で `hsync boot` → 再起動 → `hsync` で新しい hsync を入れてから、外部込みの配備に移る。
5. `hsync` (ユーザーランド)、続けて `hsync sys` (常駐シェル・`libos32gui.shlib`)
   → shlib を替えたらもう一度再起動

`/boot` 以外 (`hsync bin`、全体同期、`/bootx` のような似た名前) は従来どおり断る。
**`make deploy-kernel` はカーネル単独の配備ではない** — HostDrv 同期の後に
HostDrv の中身 (ユーザーランド・`/sys` を含む一式) を NHD の ext2 へ書き、
NP21/W の停止が要る ([D1])。停止できるならこちらで一式を入れても順序の問題は出ない。

#### LAN 配信の起動

PC-98・PowerMac とも、流れの形式を切り替える時は次の順で更新する。

1. ホストの道具はそのまま、公開先 root だけを新しい成果物に替える。
2. 旧い像で `sfs run hsync boot` を実行し、`reboot` 後に `ver` を確認する。
3. ホストの道具を同じ版に替える。`sfs run hsync` → `sfs run hsync sys` → `reboot` → `ver` の順で残りを更新する。

戻す時も現在の道具で旧い成果物から boot を同期し、再起動後に道具を戻して残りを同期する。版が混在する間は一覧と rshell は使えるが、LAN のファイル転送と CD は使えない。救済 FD の生の SFS はどちらの道具でも使える。

PC-98 では `sfs lan peer <相手のMAC>` と `sfs lan on` を設定する。次の起動から /host は常に見え、`ls /host` や `hsync -n boot` を直接使える。on 直後のシリアル経由の `sfs run` でも常駐を始める。`sfs lan off` でシリアルに戻すには再起動する。ネット CD 用 FD では netcd.cfg が優先される。

- サービス運用では `tools/systemd/update_host_agent.sh <instance> <commit>` で再起動後に道具を更新する。公開する成果物を替えるには `/etc/os32/host-agent/<instance>.json` の `root` を新しい成果物の hostdrv の絶対パスに替え、`sudo systemctl restart os32-host-agent@<instance>.service`。root は `os32-host` が読めるディレクトリにする ([README](../tools/systemd/README.md) の setfacl)。開けない時は `raw SFS: …` が `journalctl -u os32-host-agent@<instance>.service` に出て、実機からは応答なしに見える。
- 手動起動は `sudo systemctl stop os32-host-agent@<instance>.service` の後に `sudo python3 tools/host_agent_service.py --config <設定> --root <成果物>/hostdrv`。サービスが動いたままでは NIC のロックで断られる。以下の `$CONFIG` はこの設定ファイルのパス。ネット CD の FD 起動では末尾に `--iso /path/os32.iso` を付ける (alias は `install`)。

設定がない時の最小例。iface はノートの NIC、peer はゲストの MAC に合わせ、root と state-dir は実際のディレクトリに替える。既定は読み取り専用。導入と権限は [systemd の手順](../tools/systemd/README.md) を参照。

```json
{
  "backend": "bridge", "iface": "enp1s0", "peer": "02:00:00:00:00:01",
  "root": "/srv/os32/hostdrv", "state-dir": "/var/lib/os32-host-agent/enp1s0",
  "frame-endpoint": "127.0.0.1:8026", "operator-endpoint": "127.0.0.1:8027"
}
```

#### HDD 起動のまま第二段を更新・復元する（Ra266）

Ra266 は導入記録によると 2026-12-25 に第二段を `6a895d32d` で入れ直した。この版の予算は 510,976 バイト。実機の HDD は読み直していない。古い第二段の HDD は `install --stage2 hd0 write` で書き換えるまで旧上限のまま。救済 FD も新しいローダで作り直す。

[第二段の保守](03_disk.md#既設-hdd-の第二段の保守)は PC-98 の hd0 専用。
新しい小像（導入済み第二段の上限以内、KAPI v101 以上）と同版の対部品・`/sbin/install.bin` を先に配備し、
HDD から起動して `ver` で照合しておく。起動できた旧小像と対部品は外部にも残す。
**書込みの承認の前の条件**: 救済 FD で起動して対象を読める事を確かめておく (HDD から起動できなくなった時の戻しが救済 FD のため)。区画は複数でもよい (最初の OS32 区画の開始が LBA 18 以上で、ほかの区画も LBA 2〜17 に重ならない事を `install` が確かめる)。ただし区画が複数の HDD を扱えるのは d8448464d (2026-12-24) 以降の救済 FD だけ。
`hsync boot` だけでは第二段や `/sbin/install.bin` は更新されない。
引数なしの `install` は新規導入用なので使わない。

1. **先に NP21/W で予行する。** 同じ版の小像を入れた隔離 NHD と書込み可能な HostDrv で、
   以下の `/sbin/install.bin` を CUI 前景で直接実行する（`sfs run` は付けない）。
   確認値違いで退避も書込みもないこと、更新・温かい再起動・復元・再起動と両方の `ver` を確認する。
   NHD は停止中に比較する。ヘッダ長 512 B を確認し、LBA 0・1 は元と一致、2〜17 は更新時に
   ゼロ埋めした像、復元時に旧 8,192 B と一致すること。区画は同じ初期状態から HDD 起動だけを
   行った対照と比較する。下記の救済 FD からも同じ退避物で戻せることを確かめる。
2. ノートで同一配布物の `hostdrv.tar.gz` を展開し、`hostdrv` の実パスを `H` とする。
   第二段は通常のファイル配備に含まれない。同じビルドの `boot/loader_hdd.bin` を
   `$H/s2.bin` に置く（配布 FD 像の `/SYS/LOADER_H.BIN` でも同じ）。
   rshell の行長に収めるため短い名前を使う。長さ（1〜8,192 B）と末尾をゼロで 8,192 B にした
   CRC32 をノート側で確認する。既存の `stage2.bin` と `stage2.id` は組で別に保管し、両名を空ける。
   `sudo python3 tools/host_agent_service.py --config "$CONFIG" --root "$H" --allow-write stage2.bin --allow-write stage2.id`
   で配信する。Ra266 で `sfs lan peer` にノートの MAC を設定し、`sfs lan on` の後、最初の `sfs run` で LAN SerialFS の常駐を始める。
3. ノートの rshell で次の行を実行する。シリアルでは照会・更新・復元とも
   `python3 tools/rshell_serial.py --port /dev/ttyUSB0 --sfs-lan --timeout 60 cmd 'sfs run …'`
   のように行全体を 1 引数で渡す。`sfs run` は常駐 LAN の /host を使う。
   前景で許可される HDD 上の実体を絶対パスで指定する。

   ```text
   sfs run /sbin/install.bin --stage2 hd0 write /host/s2.bin
   ```

   表示された hd0 の型名・ATA シリアル・総セクタ数と `Current CRC32`（旧値）を控え、
   `New CRC32`（新値）がノート側で求めた値と一致することを確認する。この段階では退避も書込みもない。
   対象・範囲・旧新 CRC32・予行結果・復元方法を示し、実機の書込みごとに
   [D2 の個別承認](CONSTRAINTS.md)を得る。以下の各欄を承認された値で置き換える。
   CRC32 は 16 進 8 桁、総セクタ数は 10 進。シリアルに空白があれば空白も含めて二重引用符で囲む。
   一つでも異なると退避前に止まる。キーの入力はない。

   ```text
   sfs run /sbin/install.bin --stage2 hd0 write /host/s2.bin --confirm <旧CRC32> <新CRC32> <ATAシリアル> <総セクタ数>
   ```

4. ノートに退避物 2 点があり、退避と識別の照合、`flush ok` または未対応で読み戻し済みの表示、
   `Stage 2 verified`、旧新 CRC32 の一致を確認する。**電源を切らずに温かい再起動**を行い、
   `ver` の commit・Image CRC・サイズと部品の pair を照合する。Ra266 はここまでで確認を終える。
   FLUSH CACHE に対応しないドライブでは読み戻しにキャッシュが含まれるため、冷間起動でも照合する。
5. `INCOMPLETE` や応答途絶なら再起動や更新の再実行をせず、退避物を保持する。
   `No HDD write` ならその回の HDD 書込みはない (書込みの前に止まった。ただし退避の途中で止まった時は /host に退避物が残り得る。`No HDD write` が無ければ書込みが始まっている)。書込み後の失敗でまだ操作できる時は、
   手順 3 の像を配信したまま確認値なしの行で**今の** CRC32 を再取得し、シリアルと総セクタ数を
   退避時の控えと照合する。大像を配った後なら先に小像と
   その対部品に戻す。復元についても個別承認を得て次を実行する。

   ```text
   sfs run /sbin/install.bin --stage2 hd0 restore --confirm <今のCRC32> <ATAシリアル> <総セクタ数>
   ```

   退避物・識別記録の照合と手順 4 の表示、復元後の値が旧 CRC32 に一致することを確認して
   温かい再起動と `ver` へ進む。HDD から起動できない場合は同じ退避物を配信し、
   次節の救済 FD で `/sbin/install.bin --stage2 hd0 restore` とキーボードの `y` で戻す。

#### 救済 FD での第二段の更新と復元

[第二段の保守](03_disk.md#既設-hdd-の第二段の保守)は PC-98 の既設 hd0 用。
引数なしの `install` は新規導入の入口なので使わない。`hsync boot` は第二段を更新しない。

1. 起動済みの小像（導入済み第二段の上限以内）と同版の対部品を対象外にも保存する。
   同じ構成の NP21/W で先に救済 FD を起動し、対象の識別と /boot の読書き、以下の更新・復元と
   HDD 起動を実演する。/boot の読書き試験は第二段の比較区間の外で済ませる。
2. PM 決定 2026-12-14 に従い、退避先に外部の `/host` を用意する。NP21/W は書込み可能な HostDrv、
   Ra266 は [LAN 版 SerialFS](decisions/realhw/RA266.md) を使う。ノートの
   `sudo python3 tools/host_agent_service.py --config <設定> --root <成果物>/hostdrv` には `--allow-write stage2.bin --allow-write stage2.id` を指定し、
   FD の `/etc/netcd.cfg` に `SFS_LAN=1` と `SFS_LAN_PEER`（ノートの MAC）を設定して
   起動し、常駐の `/host` が使えることを確認する。使えない場合は作業を止める。
   既存の控えは組で別に保管し、両名とも未使用にする。救済 FD 自身には保存しない。
3. 同版の KAPI v101 以上の救済 FD を使う。更新・復元とも実機の画面とキーボードで操作する。
   NP21/W ではゲスト画面を見てゲストにキーを入力する。CUI 前景で
   `/sbin/install.bin --stage2 hd0 update` を実行する。BIOS 幾何が不明、IPL の識別失敗、
   IPL と BIOS の幾何の不一致、区画との重複があれば退避前に中止する。
   LBA 2〜17 の 8,192 B を `/host/stage2.bin`、ドライブ番号・ATA シリアル・総セクタ数・退避物の
   CRC32 を `/host/stage2.id` に保存し、両方を再読してから確認を求める。
   /host の書込みや照合に失敗したら HDD には書かない。既存ファイルも上書きしない。
4. 画面の `[y/N]` で待つ。**実機では個別承認が必要。** 表示された hd0 の型名・シリアル・セクタ数、範囲、外部で読めた退避物
   2 点、旧・新 CRC32、復元方法、NP21/W の戻し試験の結果を示し、[D2](CONSTRAINTS.md) の
   ユーザー個別承認を得る。新 CRC32 は採用した `boot/loader_hdd.bin` を末尾ゼロで
   8,192 B にして計算した値と照合する。対象や値が違う場合、未承認の場合は `n` で中止する。
5. 承認後に `y` を入力する。各セクタの照合後に IDENTIFY で対応を調べ、対応時は
   `flush ok`、未対応時は「このドライブは FLUSH CACHE に対応しない。読み戻しで照合済み」
   が出る。続く `Stage 2 verified` と新 CRC32 を確認し、FD を外して小像のまま HDD から
   再起動する。**未対応でフラッシュを省いた時は電源を切らずに温かい再起動をする**。
   `ver` の commit・Image CRC・サイズと部品の pair を照合・記録し、起動を確認してから
   数秒待って電源を切る (ドライブの内部の書き込みが終わるのを待つ)。Ra266 の更新では冷間起動の確認は不要。
6. IDENTIFY・フラッシュ・照合の失敗で `INCOMPLETE` が出たら HDD 起動には進まず、
   (対応の印を出すのに E7h を断るドライブでは、照合が済んでいても `INCOMPLETE` になる。その時も中身の照合は済んでいるが、手順どおり止めて PM に知らせる)
   配信を止めて退避物を残し、救済 FD から復元する。大像を配った後なら先に小像の配信元へ戻し、
   `/boot/vmkernel.old` が控えと一致すればそれを、違えば外部の控えを使い、小像と同版の
   対部品を戻して照合する。旧第二段にも戻す場合は同じ退避物 2 点を /host に置き、
   `/sbin/install.bin --stage2 hd0 restore` を実行する。PM 決定 2026-12-14 の案 A に従い、
   現在のドライブ番号・ATA シリアル・総セクタ数と退避物の CRC32 のどれかが記録と違えば書かない。
   書きかけの第二段でも復元できる。画面の `[y/N]` で対象を再確認し、実機では復元についても
   個別承認を得てから `y` を入力する。手順 5 と同じ対応別の表示、`Stage 2 verified` と旧 CRC32 を
   確認してから HDD で再起動し、旧組合せの `ver` を照合する。復元でも未対応時は電源を切らずに温かい再起動をする。

NP21/W では HDD 起動試験と分けて、更新・復元それぞれの書込み範囲を予行で確かめる。
救済 FD が起動時に hd0 を自動マウントすると、区画内の数セクタが変わる（req290 では 11 セクタ）。
各操作の直前と同じ NHD から、同じ救済 FD で起動するだけの対照も取る。`install.bin` は対照で実行しない。
NHD の比較はエミュレータ停止中に行い、HDD 起動による更新を含めない。ATA シリアルが同じ
仮想ディスクもあるので、起動ドライブの割当先と実ファイルを控える。ヘッダ長 512 B を確認し、
次のすべてが一致した場合に合格とする。

- 先頭 1,536 B（ヘッダ、LBA 0 の IPL、LBA 1 の区画表）は操作前と同じ。
- LBA 2〜17 の 8,192 B は更新後はゼロ埋めした新第二段、復元後は退避物と同じ。
- オフセット 9,728 B 以降（全区画を含む）は FD 起動だけの対照と同じ。変更セクタ数だけで判定しない。

<a id="配備3経路"></a>
#### 配備 3 経路の使い分け (正典)

| 経路 | コマンド | 何が起きるか | 再起動 |
|---|---|---|:---:|
| **HostDrv** | `make deploy` | 成果物を `C:\os32` へ同期。ゲストは `/host` マウントで読む。速い反復用 | 不要 |
| **NHD** | `make deploy-kernel` | HostDrv 同期 + カーネル・プログラム・データを NHD の ext2 へ丸ごと書く | **必要** |
| **ブートセクタ** | `make deploy-boot` | `boot/loader_hdd.bin` を NHD のブート領域 (LBA 2〜17) へ。ローダを変えたときだけ | **必要** |

起動 FD 2 種は `make all` で生成だけ行い、`NP21W_DIR` へのコピーは `make deploy-fd` で明示する。
U3 の予行・実機更新の準備は `make deploy-u3 HOSTDRV_DIR=<空の作業根>` を使う — 配信中の木に直接配備しない。配備の後は同じ回の `deploy-set.json` で検査して公開する (下の「世代の準備」の手順、`tools/prepare_hostdrv_tree.py`、U43)。1 回の make 呼出しで FD → HostDrv の順に同じ build を配り、HostDrv の書込み前に期待表を生成する。`make deploy` → `make deploy-fd` を別々に呼ぶとカーネルが再生成され、FD と HostDrv は別 build になる。

- **NHD への書き込みは NP21/W を止めてから** ([D1])。停止 → 配備 → 起動の順。
  `emu_pause`、breakpoint 停止、HTTP 無応答はプロセス終了の証拠にならない。
- **HostDrv だけでは検証にならない** ([V1])。ゲストの PATH は NHD の `/usr/bin` を先に見るので、
  古いバイナリが黙って動き、合格したように見える。
- ユーザーランドは `make deploy` → ゲストで `hsync` で再起動なしに差し替えられる
  (ホットデプロイの物理末尾 256KB 窓は 2026-09-09 に撤去)
  (カーネルと `/sys` は不可)。
- 配備マニフェストは所有層ごとに分かれている (`build/core.yaml`、`userland/deploy.yaml`、
  `apps/deploy.yaml`、`game/deploy.yaml`)。統合は `tools/deploy_manifests.py`。
  `host_only: true` の fixture (`/test/int80.img`、`v86 -b` 用) は HostDrv 同期だけに含め、NHD 同期と CD パッケージには含めない。
  マニフェストに無いバイナリは配備先で stale 化するので、`make deploy*` が
  `tools/prune_stale.py` で刈る (`NO_PRUNE=1` で一覧のみ)。
- **配備元には世代の名札が付く** (票 H4)。`make deploy` は全件成功の後にだけ
  `C:\os32\.deploy\manifest.txt` を書き、1 件でも失敗したら既にある名札を消す。
  中身は行指向の平文 (`format` / `build` / `generated` / `kapi` / `kapi_version` / `count`
  + `---` + 1 行 1 ファイル)。format=2 (KAPI v63〜) の `kapi=` は配備した OS32X バイナリの
  ヘッダ v3 から取る配置 (10 進) で、v3 でないもの・値の食い違うものが 1 つでもあれば
  名札を書かない (= 配備失敗)。
  `build` は `<短い SHA>`(+`dirty`) で、**「同じか違うか」を見るための名札。順序は表さない**。
  ゲストの `hsync` は起動時にこれを読んで 1 行目に `DEPLOY build=… count=… generated=…` を出し、
  `hsync --expect-build <ID>` は名札が違えば**1 件も書かずに**断る
  (`reason=build_mismatch`)。名札が無い / 壊れているときも「一致」とは扱わず、
  全体同期では断る (`manifest_absent` / `manifest_invalid`)。範囲を絞った同期
  (`hsync usr`) では表示だけして続ける — 名札はルートの世代を表すもので、
  絞った範囲の正しさは保証しないため。**読めて不一致と分かった場合は絞り込み
  でも断る** (「確かめた結果おかしい」と「確かめられない」は別)。
  **KAPI の門** (v63〜): 名札の `kapi=` がカーネルの配置と違う
  (`kapi_layout_mismatch`)、`kapi_version` がカーネルより新しい
  (`kapi_newer_than_kernel`)、名札が無い・壊れている・旧形式 (format=1) のときは、
  `--expect-build` の有無にも範囲にもよらず**既定で 1 件も書かずに断る**。
  越えるのは `--force-kapi` だけ (`-f` は同一判定の省略で別の意味なので開けない)。
  防ぐのは **「`make deploy` を忘れたまま `hsync` して、ゲストの新しいファイルを
  ホストの古いもので上書きする」** 事故 — 内容の違いは内容比較で分かるが、
  どちらが意図した版かは分からないため。詳細は `docs/manpages/hsync.1`。
  調査で名札を書かせたくないときは `hostdrv_deploy.py sync --no-manifest`
  (このときと `--tag` の部分配備では、**古い名札も消す**)。
  **名札が消えると、以後の `hsync` は KAPI の門で `manifest_absent` になり
  `--force-kapi` 無しでは 1 件も書かない** — 戻すには `make deploy` を通しで打つ。
  なお**コピーと名札の更新は原子的ではない**: 全件コピーの後・名札を書く前に
  ホストが落ちると、新しい本体と古い名札が混在し得る。作業根への配備をやり直し、
  下の手順で今回の JSON と照合してから公開する。
- 環境変数: `HOSTDRV_DIR` (既定 `/mnt/c/os32`)、`NP21W_DIR` (既定 `/tmp/np21w`)。
- 判断と検証の進め方は本節、反映確認の手順は
  [POLICY_DEBUG.md §2](POLICY_DEBUG.md)。

#### hsync に配信する全量の木を公開する

分割時も配備パスは同じ。同期前に `mount --usr` と `df` で /usr を確認する。
付いていなければ `mount --usr on`、FD からの復旧では `mount /hd0/usr DEV ext2` の後に
`hsync --root /hd0` を使う。[分割時の同期](manpages/hsync.1)を参照。

対象構成で `make all` を完走する。設定 fixture と GUI の G16 を含む全量を揃え、
次の配備までソースと構成を保つ。以下はリポジトリの根から実行する Bash の例。
`releases` には配信中の木の外にあるディレクトリを指定する。

```bash
set -e
releases="$HOME/os32-releases"
mkdir -p "$releases"
batch=$(mktemp -d "$releases/build.XXXXXXXX")
mkdir "$batch/stage"
```

用途に応じて次のどちらか一方を実行する。HostDrv 専用なら次の 1 行。

```bash
make deploy HOSTDRV_DIR="$batch/stage"
```

U3 の予行・実機更新では、次の呼出しで起動 FD と作業根を一緒に配備する。
この回の `fd/os32_boot.d88` または `fd/os32_boot144.img` を公開木と組にして使う。

```bash
mkdir "$batch/fd"
make deploy-u3 HOSTDRV_DIR="$batch/stage" NP21W_DIR="$batch/fd"
```

どちらも配備成功直後、次のビルドより前に今回の JSON を保存して公開する。

```bash
cp build/out/deploy-set.json "$batch/deploy-set.json"
python3 tools/prepare_hostdrv_tree.py --root "$batch/stage" \
    --deploy-set "$batch/deploy-set.json" --publish "$batch/hostdrv"
```

コマンドは JSON の必須ファイルを目録・実サイズ・SHA-256 と照合し、目録の全行を
本体のサイズ・CRC と照合する。成功すると同一 FS の未使用パスに木を移す。
公開済みの木はそのまま保持し、次の配備は新しい作業根から始める。
`--tag` や `--no-manifest` による作業用の部分配備は公開の対象外。

CI 成果物を受け取る場合は、同じ run・attempt の一式から `hostdrv.tar.gz` と
`deploy-set.json` を取り出す。新しい空ディレクトリに tar を展開し、上の公開コマンドの
`--root` に展開先の内側の `hostdrv/`、`--deploy-set` に取り出した JSON を指定する。
U3 では同じ成果物の起動 FD を使う。

NP21/W は停止中に HostDrv の共有先を公開木の実パスに設定して起動する。
LAN は「LAN 配信の起動」に従って公開先を替える。シリアルは旧配信を終了し、
`rshell_serial.py --serve-host` にその実パスを渡して起動し直す。
Ra266 は boot の更新、再起動、全体・sys の更新、最後の再起動と `ver` 確認まで
同じ木を配信する。途中で配信を再開するときも同じ実パスを指定する。

#### submodule (`apps/` `game/`) の扱い

標準アプリとゲームは別リポジトリ (`ske-studio/os32-apps` / `ske-studio/os32-game`) で、
`apps/` `game/` に git submodule として置き、`make sdk` が作る `build/sdk/` を指してビルドする。

**現在は v3 のビルド対象外 (H-7)**。再開の条件・監査・受入は正典 票 T2H_EXTERNAL_GATE に従う。

再開が決まった後の初期化・ビルド:

```bash
git submodule update --init     # 初回 / clone 直後
make external                  # apps + game (make apps / make game で個別)
```

H-7 の条件を満たして再開が承認された後 (票 T2H_EXTERNAL_GATE) は KAPI または SDK のライブラリ (libos32gfx2 等) を変えたときも両方を再ビルドする。
アプリは静的リンクなので、旧 `.bin` に新ライブラリの変更は反映されない。
再ビルドだけでは submodule のコミットもポインタも変わらない。submodule 側のソース変更で
参照先が変わった場合にだけ、検証した組み合わせのポインタを親リポジトリで更新する。
コミット・push はユーザーの明示的な指示がある場合のみ行う。

#### `tools/hostdrv_deploy.py`
HostDrv デプロイ先 (`HOSTDRV_DIR`, 既定 `C:\os32`) への差分同期。sudo 不要で高速。`make deploy` から呼ばれる。

#### `tools/mkpkg.py` と CD のパッケージ

PC-98 の `make all` は `images/os32_install_pc98dev.iso` を生成する。NP21/W を停止し、同じビルドの起動 FD とこの開発盤をその名前で配備し、INI の FD・CD に指定して起動する。
両機種を収録する公開盤は `make dist-iso` で `images/os32_install.iso` に生成する。
PowerMac の公開 CD は HDD への導入用。RAM root は救済 FD と同じ `roots.fdroot` から FD 専用の `/etc/netcd.cfg` を除く。
シェル、install・cdinst・fdisk・fsck、less・grep・hexdump、鍵盤・ディスク・LAN の部品、フォント、手引き、許諾文を載せる。
`/sys/licenses/ppcbsd.lz4` は ISO 9660 の短縮名で、install は HDD に `powermac-bsd.lz4` として写す。上限 1 MiB は LZ4 圧縮枠に掛かる。
`build/out/ppc-powermac/boot.iso` は検査専用で配布しない。診断設定の混入を検出するため既定では `/etc/system.cfg` も省く。

公開インストール CD に問題が起きた時は `tools/ci/compare_install_iso.py` で ISO 9660 と HFS のパス・各ファイルの SHA-256、Apple の起動情報を照合し、時刻は除く。


CD インストール媒体の `.PKG` を作る。`make packages`
(`make iso` / `make all` から) が次を呼ぶ:

```bash
python3 tools/mkpkg.py --plan build/packages.yaml --output packages/ --base .
python3 tools/mkpkg.py --plan build/packages.yaml --check-plan   # 組んだ後に振り分けを検査 (glob が 0 件なら誤り)
python3 tools/mkpkg.py --list packages/NORMAL.PKG                # 中身の一覧
```

**中身は配備の正典 (`build/core.yaml` + `userland/deploy.yaml`) の `tags:` から決める。**
[`build/packages.yaml`](../build/packages.yaml) に書くのはタグとパッケージの対応と、
配備マニフェストに載らない媒体だけの物 (ブートセクタ、`/etc/settings.db`) だけ。
2026-09-24 までは一覧を別の YAML に手で写していて、配備 179 本のうち 27 本
(gshell / libos32gui.shlib / 既定フォント …) が CD に入っていなかった。

| パッケージ | 中身 (タグ) | cdinst の選択肢 | 2026-09-25 の実測 |
|---|---|---|---|
| `BOOT.PKG` | IPL + ローダ (`type: boot`、セクタへ直接書く。分割しない、無圧縮) | 全部 | 2 本 / 6,376 B |
| `MINIMAL.PKG` | `core` + `base` — **CUI のレスキュー兼インストーラ** (下)。カーネル、unicode.bin、shell、filetypes、settings.tsv、install / cdinst / hsync、less / grep / hexdump / lz4 / cfg + 媒体だけの settings.db。FD への収録条件は下の「起動 FD と MINIMAL」 | 1. Minimal 以上 | 13 本 / 861,245 B |
| `GUI.PKG` | `gui` — gshell、libos32gui.shlib、shlib を使うアプリ (filer / edit_gui / about / 端末 t5a_display)。shlib を使う試験アプリ (gui_demo / gdi_test / v12_api_test …) は `test` のまま DEBUG | 2. Normal 以上 | 13 本 / 3,139,217 B (2026-12-24) |
| `NORMAL.PKG` | `programs` / `docs` / `data` — コマンドとアプリ (sh / more / find / sort / head / tail / wc / tee / touch / sleep / diff / du / cal / man / ime / v86 …)、man ページ、FEP 辞書 (NORMAL2.PKG に `kkc.dic` と `kkc.con` を収め、ゲストの `/db/` に置く)。**TTF は入れない** (2026-09-30: 日本語 OpenType は同梱しない、サブセット TTF は廃止) | 2. Normal 以上 | 95 本 / 6,569,090 B (2026-09-30、サブセット TTF 3,348,916 B と MGX 7 本を外した後。外す前は 10,130,774 B) |
| `DEBUG.PKG` | `test` — 試験バイナリと試験用データ | 3. Full | PC-98 は 108 本 / 1,438,543 B、PowerMac は 91 本 / 2,057,762 B (2026-12-25) |

cdinst の展開は依存の順 BOOT → MINIMAL → GUI → NORMAL → DEBUG。Minimal だけの HDD で
`/etc/system.cfg` が `GUI=1` でも、gshell が無いのでカーネルは `gshell load failed -> CUI shell`
を出して CUI で上がる (`sys/kern/init/shell_loop.c` のシェルのループ。shlib が無いのは
`[shlib] ... not found (GUI shlib disabled)` で、拒否理由は立たない)。

**MINIMAL =「起動して、HDD に入れて、壊れたときに直して、残りを取ってこられる」
レスキュー兼インストーラ** (2026-09-25、ユーザー決定)。起動 FD に収録する分は下の `fd` 定義で選ぶ。2026-09-24 までは「CUI のシェル + 基本コマンド」で既定フォント (184KB)
と一般コマンドも入れていて、2HD の FD の残りが 55KB しかなく、カーネルが約 4KB 増えただけで
FD が作れなくなった (`mkfat12.py` の「ディスク容量不足」)。

| 残す (MINIMAL) | 理由 |
|---|---|
| カーネル、unicode.bin、shell.bin (組み込みコマンド)、filetypes、settings.tsv / settings.db (FD は profile も) | 起動と設定 |
| install / cdinst | HDD へ入れる |
| hsync | 残り (NORMAL 以降) を `/host` から取ってくる。NP21/W は HostDrv、実機は SerialFS 経由で利用できる ([KAPI_SPEC.md v66](KAPI_SPEC.md#シリアル越しの-host-v66)、§8-6 の実機更新手順) |
| less / grep / hexdump / lz4 | 壊れたファイルを見る。FD への収録は下の `fd` 定義に従う |
| cfg | 設定を直す |

NORMAL へ移した物: more / find / sort / head / tail / wc / tee / touch / sleep /
diff / du / cal / man。残すコマンド・FD の profile・インストーラはこれらを呼ばない。

**フォントの経路**: 全媒体で KCG 部品の ROM/cache を使う。旧 font ファイルは配備・hsync・CD/FD の一覧に含めない。部品欠落・確保失敗・init 失敗時も TVRAM CUI で操作を続ける。GUI は KCG 部品が RUNNING のときだけ起動する。

- **タグの規則**: 配備マニフェストの 1 行はちょうど 1 つのパッケージに当たるタグを持つ。
  `userland/diag/` の試験バイナリの配布タグは [userland/deploy.yaml](../userland/deploy.yaml) を参照。
  パッケージに入れない物は `build/packages.yaml` の `exclude:` に**理由つきで**書く (今は無い)。
- **分割**: 1 本の項目数 (ファイル + ディレクトリ) が消費側の上限 128
  (`userland/lib/rt/pkg.h` の `PKG_MAX_ENTRIES`) を超えると、mkpkg が `NAME.PKG`,
  `NAME2.PKG`, … (最大 9) に分け、cdinst は連番を欠けるまで順に展開する。ベース名は
  ISO 9660 の 8.3 に連番 1 桁を足せるよう 7 文字以下。
- **パス長**: 格納パスは UTF-8 で 123 バイトまで (`/hd0` 前置 + NUL で 128)。
- **古い PKG**: `--plan` は出力先の他の `*.PKG` を消す (ISO は `packages/` を丸ごと焼く)。
- **apps/ と game/** (private submodule) は CD に入れない。`make all` では作られず CI では空なので、
  入れると媒体の中身が環境で変わる。これらは `make deploy` + `hsync` で配る。
- 配布物を確認する項目:
  振り分けの否定側、分割、実物の mkpkg で作った PKG と ISO の中の PKG を読み戻して
  配備の全ファイルが同じバイト列で揃うこと、cdinst.c のベース名と展開順との一致、
  GUI.PKG = `gui` タグ、旧 font が全一覧に無いこと、
  起動 FD の収録規則と空きの下限 (下)。
- 試験用に `--defs` (ファイル一覧を直に書いた YAML) と `--name` (1 本) の形も残してある。

##### PKG の LZSS データ部

`pkg.h` / `mkpkg.py` の PKG1 は、32 バイトのヘッダ、ファイル表、表の終端
1 バイト、データ部の順。データ部は表の順に全ファイルを連結したもので、
ヘッダの flags bit 0 が立つ場合だけ LZSS を使う。LZSS の先頭 4 バイトは
展開長 (little endian)。窓は 4096 バイトを空白 (0x20) で初期化し、書込位置は
4096 − 18 から始める。フラグは下位ビットから 8 トークン分を読み、1 は
リテラル 1 バイト、0 は参照 2 バイト (位置 = 第1バイト + 第2バイト上位4ビット
× 256、長さ = 第2バイト下位4ビット + 3、最大18)。最後は展開長で止める。

参照は **1 バイトずつ読み、出力と窓へ書き戻す**。参照元と書込先が重なる
場合は、その参照自身が書いたバイトも再利用する。窓はファイル境界でリセット
しない。圧縮器もこの逐次コピーと同じ値で一致を判定する必要がある。
`cdinst.c` は `pkg.c` に展開を委ね、ホストの `mkpkg.read_pkg` も同じ規則を使う。
撤去前の圧縮試験では固定種 0〜299 (既知の失敗入力は種250、SHA-256 を
試験に固定) と窓・重複参照・末尾の境界を、Python と実物の32ビット
`pkg_parse` / `pkg_extract` で照合した。変異では更新前の窓だけを見る
旧圧縮器を復元し、両方の読み手で破損が検出されることも確認した。

##### 起動 FD と MINIMAL

起動 FD (2HD `images/os32_boot.d88` / 1.44MB `images/os32_boot144.img`) の内容は **(BOOT + MINIMAL − `fd.exclude`) + `fd.only`**。FAT 上の配置名には `fd.rename` を適用する。対象と理由は [build/packages.yaml の `fd`](../build/packages.yaml) に集約している。

`build/image.mk` は `python3 tools/mkpkg.py --plan build/packages.yaml --fd-args --fd-loader <LOADER.BIN のもと>` で `mkfat12.py --tree` の引数を得る。FD の IPL が読む `/LOADER.BIN` と起動用 `/etc/profile` は FD 専用。

たとえば filer は、`/etc` と `/` の `st_dev` が一致し、`vfs_devname("/")` が FD のときに `/etc/filetypes` の短い名前 `/etc/filetype` を読む。
短い名前へ落ちるのは LFN の無い FS (FAT) の上だけ — HDD で正規名が欠けたり壊れたりしても、
FD ルートの上に HDD の ext2 を載せても、残っている短い名前を黙って掴まない (ホスト試験:
`test_packages.py` case 8、`test_sh_truncation.py` 25n〜25q)。旧フォントの 8.3 名
`/sys/font/default.kcg` を読む旧フォントローダ (`kernel/boot_font.c`) は b37783b2 (T7a-1b) で撤去済み。
今のフォントは KCG の部品 (`kcg.mod`、窓口は `sys/dev/video/kcg/kcg_module.c`) から取る。
FD に旧フォントを手で置いても読まない。**install.bin (FD → HDD) は
`fd.rename` を逆に当てて正規名で写し**、ブート領域へ書く物と FD だけの物は写さない
(`userland/system/install.c` の `fd_renames` / `fd_only`。当時の記録では case 9 が packages.yaml と
突き合わせ、実物の install.c を回して HDD の集合 = MINIMAL − `fd.exclude` を見る)。

FD 上のパスはすべて 8.3 に収まること (mkfat12 は収まらない名前を黙って切り詰めるので、
mkpkg が先に断る)。**`core` / `base` に足した物は `fd.exclude` 以外 FD にも入る** — 空きは 2026-09-25 に
**2HD 359KB / 1221KB、1.44MB 568KB / 1424KB** (MINIMAL をレスキュー兼インストーラに絞った後。
絞る前は 2HD が数 KB 溢れて作れず、1.44MB は 211KB)。2026-11-08 (アプリの .text を読み取り専用にして末尾をページの境目に揃え、2HD が 54KB に減ったので `fd.exclude` に hexdump.bin を足した後 — ユーザー決定) は **2HD 75KB、1.44MB 266KB** (1.44MB は hexdump を外す前の値)。2026-11-11 に sqlite.mod を除外した後は **2HD 443KB、1.44MB 655KB**。2026-12-23: 許諾の文を LZ4 にし、lz4 を足し、less・hexdump を戻した後は **2HD 140,288 B、1.44MB 361,984 B**。2026-12-28: 許諾の文の LZ4 を高圧縮にした後は **2HD 84,992 B、1.44MB 307,200 B** (直す前は 76,800 B)。
[mkfat12.py](../tools/mkfat12.py) は起動 FD の空きが 64 KiB 未満なら生成を失敗させる。MINIMAL を変更したら `make all` の FD の行 (`クラスタ使用: … 残り …KB`) で残量を確認する。
以前 FD にだけあった試験用の `/bin/timetest.bin` / `/bin/pcmtest.bin` は外した。撤去前の配布試験では case 7 が
実物の 2 つのイメージを FAT12 として読み戻し、構成とバイト列で等しいことを確かめた。case 7b は
配布物の `os32_boot.d88` のセクタを並べ直して `os32_boot.img` (RAW) と同じバイト列かを確かめた
(各トラックの R が重複なく 1〜spt であることも)。

#### 命令を足す時に書く場所

一般の命令は `os32-userland/` に .c と .1 を置き、commands に名前を足す。
GUI アプリは `os32-userland/userland/rust/<名前>/` に置き、同じ木の `userland/rust/Cargo.toml` の members と `apps` に名前を足す。
本体の命令を足す時は `userland/cmds/<名>.c` を置くと、両機種で自動的に組まれる。
配備先は `userland/deploy.yaml` に命令ごとに 1 行追加する。
CPU・機種専用の命令と診断は、それぞれの下の `<CPU>/`・`<機種>/` に置く。
追加のコンパイルフラグ・リンク入力・依存は `build/apps.mk` に書く。
所属は最も近いディレクトリの既定を使い、例外だけを `build/sources/ownership.mk` に書く。

#### `build/app.conf` (OS32X ヘッダ設定)

`sdk/mkos32x.py` に渡す引数をプログラムごとに決めるデータファイル。`build/app-rules.mk` の
`userland/%.bin` ルールが `awk` で引き、キーはリポジトリルートからの拡張子なしパス
(例: `userland/diag/gfx200_test`)。`#` 始まりはコメント、行が無いプログラムは既定値。

| 列 | 意味 | 省略時 |
|---|---|---|
| 1 | プログラム名 (キー) | — |
| 2 | 要求 KAPI バージョン (`--api`) | 7 |
| 3 | ヒープサイズ (`--heap`)。`0` で mkos32x の既定 | 0 |
| 4 | `gfx` = 全画面 GFX の宣言 (`--gfx` → `OS32X_FLAG_GFX` = 0x0001)<br>`cui` = CUI 専用の宣言 (`--cui-only` → `OS32X_FLAG_CUI_ONLY` = 0x0010)<br>`launcher` = 起動要求者の宣言 (`--launcher` → `OS32X_FLAG_LAUNCHER` = 0x0020) | 無し |

4 列目は宣言ビットで、`gfx` / `cui` / `launcher` のどれか 1 つ (または省略)。

`gfx` は「このプログラムは画面を丸ごと取る」という宣言 (票 T8 D1a)。`gfx_init` /
`gfx_init_200` を呼ぶプログラム — 直接でも `tilemap_init` のようにライブラリ経由でも — に立てる。
全画面モードに入らず gshell のウィンドウ内で描く GUI アプリには立てない。立て忘れると GUI 中の
起動で画面の所有権を取れず、WM が上書きするか カーネルが `gfx_init` を蹴る (蹴られたアプリは
そのまま畳まれる — 断っただけでは描画 KAPI で描き続けて GUI を壊すため)。

`cui` は「GUI から起動してはいけない」という宣言 (票 T8-2)。`v86_selftest` / `v86_disktest` /
`v86_boot2` を呼ぶ V86 / VDM 系に立てる。これらは CPL=3 のプログラムだが KAPI の
向こうで低位メモリ・BIOS・テキスト VRAM を丸ごと使うので、`--cpl0` の砦では捕まらない
(`userland/cmds/pc98/v86.bin` の flags は 0x0 だった = 受入 F5 の不合格)。GUI からの `exec_start` は
`OS32_ERR_INVAL` で断り、CUI からは従来どおり通す。

`launcher` は「このプログラムは `launch_req` で WM に外部プログラムの起動を頼む」という宣言
(票 T9 D1a)。カーネルの要求表はこの宣言を持たない CPL=3 からの `launch_req` を `OS32_ERR_INVAL`
で断る (認証ではなく協調的な宣言)。端末 (`userland/diag/t5a_display`) と
`userland/sh` — 常駐シェルと同じソースを `-DSHELL_AS_APP` で app.ld の 0x80100000 (私有 VA) にリンクした CPL=3 版 — に
立てる。GUI アプリの通常の起動経路 (`session_launch`) はこの宣言と無関係。

`apps/` `game/` は staged SDK 側でそれぞれの `Makefile` が `mkos32x` を呼ぶので、
そちらの GFX プログラムには各リポジトリで `--gfx` を付ける。

#### C ソース検査 (clang)

登録検査の `c_dialect`・`p2v`・`ring3_instructions` は各構成の製品入力を検査する。
手動の整列監査で使う clang と Python のバインディングは次節を参照する。

#### `tools/audit_cast_align.sh`

同じ AST 判定で全実ビルド TU の整列要件が上がる cast を列挙する手動監査。
候補の仕分けは登録検査とは別に人が行う。解析失敗は非0、候補があっても終了0。

```bash
tools/audit_cast_align.sh kernel   # userland/・SDK 以外の実ビルド TU
tools/audit_cast_align.sh user     # userland/・SDK の実ビルド TU
tools/audit_cast_align.sh all
```

候補が出ても実際に壊れるとは限らない。仕分けの記録は
`docs/archive/arch_port/M0_PORTABILITY_AUDIT.md`。
旧5本 (正規表現版) は比較のあと撤去した (ユーザー決定 2026-10-01、git の履歴 `8612b06` 以前とリポジトリ外のバックアップに残る)。
重複していた `create_fat12_d88.py` は撤去。FD生成は `tools/mkfat12.py` を使う。

#### 索引からの到達

`python3 -B -m tests.infra.ci run --check docs_navigation` で現行の文書を確かめる。相対パスと見出しの実在は `docs_links` が見る。

#### `tools/move_docs.py`

**文書を動かし、リポジトリ中の `.md` の参照を追従させる** (検査ではなく、手で回す道具)。
受入完了した票を `docs/archive/<領域>/` へ落とすときに使う。`git mv` だけでは指していた側の
相対リンクが黙って壊れ、登録検査 `docs_links` が次に回るまで気づけない。

```bash
python3 tools/move_docs.py --into docs/archive/network docs/tasks/network/TASK_N0.md --dry-run
python3 tools/move_docs.py --map moves.tsv          # 1 行 "移動元<TAB>移動先"
python3 tools/move_docs.py SRC DST [SRC DST ...]
```

動かす一覧は道具の中に持たず、引数か TSV で外から与える。書き換えるのは 3 つの形だけで本文には
触らない — (1) `](相対パス#見出し)` と参照定義、(2) 地の文のルート相対パス言及、(3) 表示文字がパスそのもののリンクのラベル。
動いた文書自身の中のリンクは深さが変わるので全部引き直す。`--dry-run` で一覧だけ出せる。
運用 (何を落として何を残すか、落としたあとに守ること) は
`docs/POLICY_ARCHIVE.md`。実行後は登録検査の docs_links と docs_navigation を回す。

**`--ext` / `--rewrite-only`** — 追従させるのは `.md` だけではない。票の番号や設計の正典は
ヘッダやモジュールの先頭コメントに「仕様: `docs/tasks/…`」と書く慣例があり、文書だけ動かすと
そこが古いまま残る (2026-09-16 のアーカイブで 27 ファイル取り残した)。

```bash
python3 tools/move_docs.py --map moves.tsv --rewrite-only \
    --ext .c,.h,.inc,.asm,.py,.rs,.mk,.toml,.yaml,.json,.sh,.1 \
    --exclude docs/hw,lib/sqlite3,lib/microtar,lib/zlib --dry-run
```

`--ext` は書き換え対象の拡張子 (既定 `.md`)。並べた拡張子**だけ**が対象になるので、`.md` も
一緒に書き換えるなら明示して並べる。`--exclude` はリポジトリ相対の接頭辞で、取り込んだ第三者の
ソースを外す。`--rewrite-only` は `git mv` を行わず**参照の書き換えだけ**を行う (移動が済んだ
後に取りこぼした種類のファイルを追従させるとき。移動元が無く移動先があることを確かめてから
当てる)。`.md` 以外では (2) 素のパス言及だけを当て、Markdown のリンク規則 (1)(3) は当てない
(C の `tbl[i](x)` に化けて当たる余地を残さないため)。**文字列リテラルの中も区別せずに当たる**
ので、ヘルプ文に文書パスを埋めている場合は `--dry-run` の一覧で確かめてから走らせる。
コメントだけの書き換えなら `.o` は変わらないはずで、疑わしければ `git archive HEAD` で展開した
無垢な木と同じフラグでコンパイルして md5 を突き合わせる。

### §8-5 開発環境の構築

Ubuntu (WSL2 では Ubuntu 側のシェル) で OS32 のリポジトリのルートから実行する。

#### ホストの道具と Python

まず `sudo apt update` を実行し、次の CI 用 action にあるパッケージを `sudo apt install` で入れる。足りない道具と必要な版は、該当する action の導入手順で確認する。

| 用途 | 道具と CI の用意 |
|---|---|
| 本体ビルドとホスト試験 | [build-setup](../.github/actions/build-setup/action.yml)。NASM、ISO 作成の genisoimage、ext2 の作成・検査の e2fsprogs、32 ビット試験の qemu-user を含む。公開のインストール盤 (両機種の統一盤 `make dist-iso`、docs/decisions/INSTALL_CD_LAYOUT_DESIGN.md) を手元で作る時は、これに加えて HFS の hfsutils (hmount 等)・再現性の libfaketime・xorriso と、PowerPC のクロスの道具が要る。PC-98 だけの `make all` は開発盤 images/os32_install_pc98dev.iso を作り、これらは要らない。 |
| PowerPC クロスの構築 | [ppc-setup](../.github/actions/ppc-setup/action.yml) の構築依存を入れる。 |
| 登録検査 | [検査用 workflow](../.github/workflows/restructure-check-bundle.yml)が構成ごとの依存を導入する。 |

Python の依存は [requirements.txt](../requirements.txt) から入れる。Ubuntu の `python3-venv` を用意し、apt の clang バインディングも読める仮想環境を使う。次回のビルド時も同じ環境を有効にする。

```bash
/usr/bin/python3 -m venv --system-site-packages "$HOME/.venvs/os32"
source "$HOME/.venvs/os32/bin/activate"
python3 -m pip install -r requirements.txt
```

#### i386 と PowerPC のクロスコンパイラ

[PC-98 用の構築スクリプト](../tools/ci/build_cross.sh) は `i386-elf-*` と newlib の nano 構成を作る。通常構成の printf をリンクするとプログラムが大きくなり、ブート FD に収まらない。[PowerMac 用の構築スクリプト](../tools/ci/build_cross_ppc.sh) は `powerpc-elf-*` と対応する newlib を別の場所に作る。binutils・GCC・newlib の版と構築オプションは各スクリプトで確認できる。

```bash
export CROSS_DIR="$HOME/opt/cross"
export PPC_CROSS_DIR="$HOME/opt/cross-ppc"
tools/ci/build_cross.sh --prefix "$CROSS_DIR" --jobs "$(nproc)"
tools/ci/build_cross_ppc.sh --prefix "$PPC_CROSS_DIR" --jobs "$(nproc)"
export PATH="$CROSS_DIR/bin:$PATH"
```

#### Rust とフォント

初回は rustup を入れ、リポジトリのルートで [rust-toolchain.toml](../rust-toolchain.toml) が指定する nightly と rust-src を入れる。Cargo は rust-src から OS32 用の core・alloc をビルドする。

```bash
curl -sSf https://sh.rustup.rs | sh -s -- -y --default-toolchain none
source "$HOME/.cargo/env"   # ~/.cargo/bin を PATH に加える
rustup toolchain install
rustup show active-toolchain
```

フォントは [§8-1 のライセンスと取得手順](#8-1-ビルド手順) を確認し、端末で `make fonts` を実行する。

#### 作業木の設定と NP21/W

[.env.sample](../.env.sample) をルートの `.env` にコピーし、`CROSS_DIR` と `PPC_CROSS_DIR` を上で使った絶対パスに設定する (後者は行を追加する)。Make はこのファイルを自動で読む。新しい作業木には `.env` がないため、そこでは上の `export CROSS_DIR`・`export PPC_CROSS_DIR` をシェルで実行する。

NP21/W を使う場合は [INSTALL.md](../INSTALL.md) に従い、`NP21W_DIR` にエミュレータのディレクトリを WSL 側の絶対パスで設定する。開発用の ai-debug 版は WSL の `~/np21w-src` で `make build && make deploy` を実行して Windows 側にミラーする。OS32 の成果物は OS32 のルートで `make deploy` を実行して HostDrv の共有先 `C:\os32` (WSL 側の `/mnt/c/os32`) に置く。配備とゲストでの確認は [デバッグ方針](POLICY_DEBUG.md) と [run-os32](../.claude/skills/run-os32/SKILL.md) を参照。

#### エミュレータ専用の機械 (pc98emu)

NP21/W の受入は、同じ LAN の別の Windows 機械で回せる (ユーザー決定 2026-11-19)。その機械には Windows + WSL2 (mirrored) と `gh` (読み取りだけの token) とリポジトリの clone を置き、NP21/W の ai-debug 版・ROM・NHD はこの機械から ssh で写す (ROM は外へ出さない)。像は CI の build の配布物を `gh run download` で取るので、クロスコンパイラは要らない。自前ビルドの NP21/W は無署名なので、Windows の Smart App Control を切っておく。枠 (ポート・ini・NHD・HostDrv の組) と依頼の形はスキル [os32-emu-remote](../.claude/skills/os32-emu-remote/SKILL.md)。

実機ノートの常駐サービスは `/opt/os32` の作業木を使い、G4 にも相対パスで起動する作業木がある。pc98emu は運用の台本を import または git archive で取り出す。道具の置き場を変える場合は両方へ知らせ、サービスの起動元、コピー、台本が実行時に開くヘッダ・ソースまで確かめる。apps・game の入力は配布した SDK。外部ビルドの再開条件は T2H_EXTERNAL_GATE に従う。

#### ビルドと検査で確かめる

```bash
make all
make ARCH=ppc PLATFORM=powermac all iso
python3 -B -m tests.infra.ci lint
python3 -B -m tests.infra.ci run --check docs_links
```

名指し専用を除く登録検査の全件は `python3 -B -m tests.infra.ci run --gate weekly --mutate` で実行する (§8-4)。PowerMac G4 の製品の像は `make ARCH=ppc PLATFORM=powermac` で作る。像の選択と出力先は本章の PowerPC 製品規則、CI の構成は [§8-6](#8-6-github-actions-での本体ビルド)、機種の技術資料は [docs/ppc/](ppc/README.md) を参照。

#### nano allocator の入力台帳 (T2f f1a)

SDK用nano/adapterの入力は [`sdk/allocator/nano_inputs.json`](../sdk/allocator/nano_inputs.json)
に置く。schema 3 では両機種共通の構築入力を `toolchain`、SDK のソースと member の変換規則を
`sdk_build` に置き、ABI と構築済みの hash だけを `targets` の各 target に記録する。
`sdk/target_profile.py` から `--target x86-pc98` (PC-98、`CROSS_DIR`) または
`--target ppc-powermac` (PowerMac、`PPC_CROSS_DIR`) で一組を選ぶ。
`sdk/allocator/build_nano.py` は入力検査の後に SDK のソースと元ソースの hash、member 名を照合する。
構築用 receipt は target と ABI を含む。構築スクリプトの変更後や member の追加後は、
保存した構築入力で `--record-built --source --tarball --config` を再実行するか、
機種に合う構築スクリプトで再構築する。以下は PC-98 の例。
ARM Ltd (2012, 2013) のnanoファイルのBSD 3-clause表示を
[`nano.LICENSE`](../sdk/allocator/nano.LICENSE) に全文保持し、配布全体の
`COPYING.NEWLIB` もhashで記録した。f1bで追加のソース/patchを使う際はその入力と表示も追加する。

手元の実toolchainはnewlib 4.4.0.20231231 / GCC 13.2.0、`CFLAGS=-g -O2`。
構築スクリプトのnewlib設定と一致し、`libc_nano.a` / `libg_nano.a` は存在しない。
nanoは通常名の `libc.a` / `libg.a` に入り、両者のSHA256は
`d7a35f3fe99d533d16dca01694a4effd7a149dd7367e610de03e8ae5441e83d8`。
`build/config.mk` の検索順で `-lc` が `$(CROSS_DIR)/i386-elf/lib/libc.a` を選ぶ。
malloc/freeは `libc_a-malloc.o`、calloc/reallocは各非reentrant wrapper、
`_malloc_r` / `_free_r` / `_calloc_r` / `_realloc_r` は
`libc_a-mallocr.o` / `libc_a-freer.o` / `libc_a-callocr.o` / `libc_a-reallocr.o`。
台帳は全12 reentrant入口、整列/統計wrapper、sbrkr/lockの計22メンバーを記録する。
当初9メンバーは手元の `build-newlib-nano` の実objectともbyte一致した。
`_mallocr.c` が `<newlib.h>` の `_NANO_MALLOC` を見て `nano-mallocr.c` を取り込む。

f7 から USER ELF は `build/out/lib/libos32nano.a` (検証済み libc の6 memberを
私有化したもの + adapter) を `-lc` より前にリンクする。`make sdk` は archive、
`libos32nano.json` (adapter/CRT/私有member の hash)、リンク検査器とライセンスを配る。
`link_guard.py` は選択された全入力 (多重定義の負け側を含む) を hash で検査する。
未結線の memalign/valloc/mallinfo/usable-size/mallopt/cfree 等はリンクエラー。
allocator を一切含まない freestanding ELF は archive 不要だが、同じ入力検査を通る。
resident の shell/gshell は libc の nano を維持し、別ビルドの adapter が固定 primary
morecore だけを持つ。USER の `_sbrk` と malloc は adapter の primary を共有する。
不正な初期引渡し (`sbrk_heap_limit < aligned _end`) は以後の全 sbrk を ENOMEM に固定する。
副 arena の先頭1 pageに管理情報を置き、nano の呼出しが失敗して戻った後に状態を切り替える。
各 arena の free list は独立し、pointer 所属で free/realloc を振り分ける。空副 arena は
unmap 成功時だけ list から確定除去し、失敗時は復元する。primary/BSS は返さない。
65536 bytes 以上も f7 では nano 経路で、大塊の直接 map は f8 で切り替える。

`python3 tools/check_nano_inputs.py --target x86-pc98 --cross-dir "$CROSS_DIR"` は実アーカイブ/memberのhash、提供symbol、
実 `-lc` リンクmapを検査する。i386出力はrelocatableとして検査し、実行はしない。
receiptの無いtoolchainは **f1a参照ホスト (PMの開発ホストで採取した構築)** の固定台帳と照合する。
他ホストや手作り/旧build_cross.sh構築では、同じ入力でもDWARFのbuild path差により
`archives SHA256 differs` になり得る。失敗時の診断も参照ホストと以下の復旧路を示す。
元のsource/tarball/config.logと同階層のMakefileが残っていれば、実入力を検証して
その構築固有のreceiptを作る (台帳/hashを手修正して通さない):

```bash
python3 tools/check_nano_inputs.py --target x86-pc98 --cross-dir "$CROSS_DIR" --record-built \
  --source "$NEWLIB_SOURCE" --tarball "$NEWLIB_TARBALL" \
  --config "$NEWLIB_BUILD/i386-elf/newlib/config.log"
```

各変数はそのtoolchainを作った未改変の実入力へ設定する。元の入力が残っていない場合は
`tools/ci/build_cross.sh --prefix "$CROSS_DIR" --work "$CROSS_WORK" < /dev/null`
で作り直す (§8-5冒頭の手順)。構築スクリプトが同じ検証とreceipt生成を行う。
CI再構築ではDWARF内のbuild path等が異なり得るため、手元のアーカイブhashとのbyte一致は要求しない。
`tools/ci/build_cross.sh` はtarball/関連ソースの固定hash・実configure・CFLAGS・nano提供元を
検査した後、構築固有のhashをprefix直下の `os32-nano-build.json` に記録する。
同じ検査器がreceiptの由来・設定・builder hashと実アーカイブ/memberを照合する。
手作りtoolchainのreceiptにあるbuilderは、記録時の `build_cross.sh` を示す名目上の値で、
そのスクリプトで構築した証明ではない。`build_cross.sh` を変えると記録し直しが要る。
`receipt builder differs` の場合も、保存した実入力を使って上記コマンドでreceiptを再記録し、
入力が無ければスクリプトで再構築する。builderの比較はcache_keyと同じファイル全体の
SHA256 (正規化なし) なので、コメントだけの変更も両方を無効化する。
これは署名や再現可能ビルドの証明ではなく、信頼するCI構築における入力と出力の記録。
構築後の改変は失敗する。台帳をCIの出力で上書きしない。
CIキャッシュキーは `check_nano_inputs.py --target x86-pc98 --cache-key` が、toolchainの
upstream/configure/GCC/target/ABI/multilib/CFLAGS/patchesとbuilder内容を正規化JSONからSHA256化する。
さらに `sorted(local.members)` / `sorted(local.archives)` の名前だけを含める。
名前を追加すると古いreceiptを持つキャッシュを作り直し、hash値だけの変更ではキーは変わらない。
SDK節・local hash値・symbolsは除外する。OS/GCC/newlib版をキーのprefixにも付ける。
旧キーのキャッシュは再構築する。検査器だけの変更は再構築せず、現在の検査器でreceiptを再検査する。
GitHub Actionsでの新規構築はf1a作業中は未実施、PMがCI runで確認する。
システムの `libc.a` の手編集・allocator公開切替は行わない。

### §8-6 GitHub Actions での本体ビルド

#### 候補の push 前の照合

移行後は PM が最新の origin/main の完全 SHA を基点に、清潔な detached HEAD の候補作業木を用意する。両クロス環境を設定し、候補ルート、基点の完全 SHA、適用順の `段名=完全SHA`（親が一つのコミットごとに一つ）を渡す。

```bash
tools/ci/build_candidate.py "$candidate" "$base" "A=$sha_a" "B=$sha_b"
```

1. 道具は段の通常コミットを順に適用する。各親との差分に `git apply --3way --index` を使う。
   - 衝突が `tests/registry.toml` だけで、全ての塊で diff3 の基点が空、両側が同じ位置に行を追加しただけなら、道具が候補側、適用する段の順に両方を残す。TOML を解析し、id の重複がないことを確認して続ける。`python3 -B -m tests.infra.ci lint` は全段を適用し、候補を確定してから実行する。条件外の衝突や検査の失敗では停止する。
   - 衝突などで停止したら、候補専用の detached HEAD の作業木で破棄する変更と未追跡ファイルを確認し、`git reset --hard <基点>`、`git clean -fd` の順で戻す。
   - 衝突した段の枝を前の段の先端（最初の段なら基点）に載せ直して衝突を解く。解決後の完全 SHA で段の列を更新し、同じ基点から全段をやり直す。
2. 索引の追加・削除と未反映の有無を確認し、`yes` を返して候補コミットを確定する。
3. 文書だけの候補・載せ直しも同じ SHA で lint、plan まで成功したら、PM が末尾の `<SHA> OK` の SHA を同じ候補枝に push する。main が進んだら新基点の清潔な detached HEAD で全段を先頭から組み直し、手順を繰り返す。途中の変更や SHA 不一致があれば照合をやり直す。

GHCR イメージの公開は [CI イメージ設計](decisions/tools/CI_IMAGE_DESIGN.md) を参照。restructure-build の artifacts・powerpc・x86 と PPC の検査の束は、plan が照会したこのイメージのコンテナの中で動く (作業木は `/__w/os32-v3/os32-v3`)。イメージが引けない時と、入力の鍵 (`tools/ci/image/inputs.txt`) に合うタグが無い時は、plan のログに `ci_image=none (VM setup)` が出て、元の VM の setup で動く。host の束・plan・collect は VM のまま。

今回の checks 成果物には実失敗の構成ログと evidence/ 以下の証拠を収める。

main への push では、同じ SHA・基点の `wt/int-*` の最新 attempt で計画と集計の成功を確認できれば、plan に候補の run ID を記録して残りを省く。`tools/ci_fetch.sh --sha <SHA>` はその候補から VERIFIED の媒体を取る。確認できなければ通常どおり実行する。

[restructure-build.yml](../.github/workflows/restructure-build.yml) が変更の所属から媒体・検査・変異を選ぶ。文書だけの変更では文書に関わる検査を回し、媒体のビルドを省く。公開契約はパスと所属に合う登録構成、登録更新は変更 ID と登録検査を選ぶ。共有機構・ABI・一般ビルド規則・影響不明は直接の行と構造の行、週次・手動全件では週次専用を含める。選び方は ci_v2 §10、取り込み条件は [ci_v2 §0](design/tools/ci/ci_v2.md)。選択計画の集計は同文書 §4 に従う。

build-setup が時間切れになった時や、runner イメージの更新で apt のキャッシュが外れ始めた時は、PM が `gh workflow run cache-warm --ref main` を実行する。手動起動は workflow が既定枝の main に入ってから使える。main を指定すると、同じキーを使う `wt/int-*` のジョブから再利用できる。既定では `ubuntu-24.04` と `ubuntu-latest` の apt と、24.04 で構築する i386 を準備する。PPC のコンパイラも準備する場合は `-f warm_ppc=true` を付ける。

1. 手動実行の各 runner のログで、ジョブ末尾の `Cache saved with key: apt-debs-v1-…` を確認し、キー全体を控える。既にヒットしていた場合は `Cache apt archives` の `Cache restored from key:` で確認する。
2. 次の候補 CI で、対応する runner の `Cache apt archives` に同じキーの `Cache restored from key:` が出ることを確認する。キーには ImageVersion が入るため、イメージ更新で違うキーになった場合は対象のイメージで再度準備する。

外のリポジトリ (os32-zsnes など) が os32-v3 を別のパスに置いて `.github/actions/build-setup` を呼ぶと、入れ子のローカルの composite action (`.github/actions/cache`) の後始末が `Input required and not supplied: path` になり、クロスコンパイラのキャッシュの保存が空振りする (os32-v3 本体の run では起きない)。キャッシュはリポジトリごとなので、外のリポジトリはワークフローの側で同じキー (`build_cross.sh` の GCC_VER・NEWLIB_VER と `check_nano_inputs.py --target x86-pc98 --cache-key`) を計算し、`actions/cache/save@v4` で `~/opt/cross` を保存する (os32-zsnes e9c08f7、run 47116795424 で保存を確認)。

媒体の無い main の SHA は、Git 履歴と PyYAML がある作業木で `tools/ci_fetch.sh --sha <SHA> --media-ancestor` を使う。
文書差分だけを第一親へたどり、直近の取得可能な PC-98 媒体の SHA と run を表示する。`--dry-run` で取得前に確認できる。

### CPU・機種のビルド選択

PowerMac の製品 CD で Normal 以上を選ぶと、GUI.PKG から gshell・共有ライブラリ・
フォント・端末・ファイラ・エディタ・About が HDD に入る。HDD 起動後に `os32gui` で切り替える。
[GUI の受入](design/tools/ppc_gui_accept.md) の `PPC_C_GUI=1` は guiprob 専用で、導入用の荷物を作らない。


既定は `ARCH=x86 PLATFORM=pc98`。`build/arch/*.mk` がツールと機械旗、
`build/select.mk` と所有者別の mk が順序を保ったソース/include 集合を選ぶ。
両機種のコンパイル命令 `kernel_cc` と共通の旗は `build/config.mk` にある。
PC-98 の通常・R1 の規則は `build/kernel-objects.mk`、製品ごとの規則は `build/targets/` を参照。
[カーネルの構築規則](decisions/build/KERNEL_BUILD_RULES_DESIGN.md) に旗の置き場と IDE の確認方法をまとめた。
新しい選択 mk は通常の再構築依存であり、同じ出力先の target 変更は拒否する。
`FEATURE_*` の off は完全非搭載サービスが未実装のため `kernel-compile` 専用。
像の構成 (どの機能を入れるか) は arch・platform と独立の軸で、`sys/conf/images/<IMAGE>.mk` が決める
(x86-pc98 の既定は `pc98`、ppc-powermac の既定は `powermac`。設計は
[design/build/select.md](design/build/select.md))。

PowerPC の `make ARCH=ppc PLATFORM=powermac` は製品の `PPCKERN.ELF` を
`build/out/ppc-powermac/` に組む。試験像 link-sh の出力は `build/out/ppc-kboot/` 以下。
通常と link-sh は `build/targets/ppc-powermac.mk`、HDD 用の製品とローダは `build/ppc-install-boot.mk` で組む。
クロスツールは `PPC_CROSS_DIR=/home/hight/opt/cross-ppc` を使う。
共通のソースが機種のヘッダを読む辺は
`include_layers` が両方の像で数える。
週次の登録検査 `ppc_boot` は PowerPC の構成を QEMU で起動して確認する。
原始命令ヘッダだけを足して移植完了とはしない（[arch の手順](../arch/README.md)）。

観測口は `tools/build_profile.py`。`tools/build_compare.sh BASE HEAD` は fonts 不要の
kernel・R1・全 paired の `.o`/ELF/bin/mod/VK32 を同じ絶対パスで順にビルドして比較する。
`--all` は fonts を用意した PM 側で全製品を比較する。`.a` はメンバ名・順序・内容を照合し、
build ID と日時以外のデータや ELF メタデータも差として扱う。
ELF/module/配置/guard の能力は `sdk/target_profile.py` を正とし、PPC の未対応能力を
machine 値の変更だけで有効化しない。
