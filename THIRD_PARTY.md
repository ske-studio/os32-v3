# THIRD_PARTY — 第三者の部品とそのライセンス

OS32 本体は MIT ([LICENSE](LICENSE))。ここに挙げるのはリポジトリに取り込んでいる、
またはビルド時に取り込まれてリンク・配布物に含まれる第三者の部品と、その配布条件。
**原文 (ライセンス全文) は各行の「原文の所在」にある** — このファイルは一覧であって
原文の代わりではない。配布物 (ディスクイメージ・`os32-sdk`) を作るときはこのファイルと
各原文を同梱する。

| 部品 | 版 | ライセンス | 置き場 | 改変 | 原文の所在 |
|---|---|---|---|---|---|
| nouveau・xf86-video-nouveau ほか | nouveau c03c1a14507dfaf8b856c2608f9ac216021fc222、xf86-video-nouveau は不明 | MIT 系・XFree86 系 | `sys/dev/video/geforce/` | 描画・表示制御・診断を OS32 に移植 | `LICENSES/pc98-drivers.txt` |
| DRM drm_edid.c の DMT・CEA 数値表 | Linux v4.4 | MIT (移植元の注による) | `sys/dev/video/geforce/edid.c` | 独自の EDID 解析器に数値を転記 | `LICENSES/pc98-drivers.txt` |
| ATI Rage 128 CCE microcode | FreeBSD stable/12 r128_cce.c | MIT | `sys/dev/video/rage128/r128_microcode.h` | 表の名前と const 指定のみ変更 | `LICENSES/powermac-bsd.txt` |
| xf86-video-r128・NetBSD r128fb.c (参照だけ) | xf86-video-r128 524f48c4f7c8、r128fb.c 1.51 (a6460a59a9ea) | MIT/X11、BSD 2 条項 | `docs/decisions/ppc/rage128/` | 無改変。読むための写しで、ビルドにも配布物にも入らない。SHA-256 は同じ所の README | 各ファイルの頭書き、`docs/decisions/ppc/rage128/COPYING` |
| Trident・XFree86・vgaHW | Trident は不明、vgaHW の許諾は xorg-server 21.1.13 | XFree86 系・MIT 系 | `sys/dev/video/trident/`、`sys/platform/pc98/video/route_ra266.c` | 9682 の描画と Ra266 の表示切替に使用 | `LICENSES/pc98-drivers.txt` |
| FreeBSD umass.c・usb_msctest.c | f22d6599 | BSD-2-Clause | `sys/dev/usb/umass_bbb.c`・`sys/dev/usb/scsi_cmd.c` | BOT と SCSI の手順 | `LICENSES/pc98-drivers.txt`、PowerMac は `LICENSES/powermac-bsd.txt` |
| FreeBSD pci.c | releng/14.3 | BSD-2-Clause | `sys/dev/pci/pci_barsize.c` | BAR サイズの調査に限定 | `LICENSES/pc98-drivers.txt`、PowerMac は `LICENSES/powermac-bsd.txt` |
| [ubase df.c](https://raw.githubusercontent.com/michaelforney/ubase/master/df.c) | master (2026-12-23 取得) | MIT/X | `os32-userland/df.c` | OS32 のマウント列挙・単位換算・引数処理に変更 | [LICENSE](lib/ubase/LICENSE) |
| SDL_GameControllerDB | 7593c5fe37f730b9a0dba7f60e1cb2d22ee6e4de | zlib | `assets/padmap/` | 両機種の hidpad.mod に製品用の変換表を収録（現在 0 件）。試験用抜粋 10 行は除外。原文 /sys/licenses/padmap/LICENSE、改変記録 /sys/licenses/padmap/README.OS32（PowerMac の名前は同じ所の license と os32.txt） | [LICENSE](assets/padmap/LICENSE) |
| [coreJSON](https://github.com/FreeRTOS/coreJSON) | v3.3.1 (cffa492da18c890181d64462f8af63992a69d3b0) | MIT | `lib/corejson/` | 無改変 | [LICENSE](lib/corejson/LICENSE)、著作権表示を含む頭書きは `LICENSES/pc98-drivers.txt` と `LICENSES/powermac-bsd.txt` |
| SQLite | 3.53.0 | Public Domain (blessing) | `lib/sqlite3/sqlite3.{c,h}` (amalgamation) + OS32 の設定・VFS (`os32_sqlite_config.h`、`os32_sqlite_vfs.c`) | amalgamation 本体は無改変。設定と VFS は OS32 の自作 | `sqlite3.c` 冒頭の blessing |
| FreeBSD [fdisk_pc98](https://github.com/freebsd/freebsd-src/blob/stable/11/sbin/fdisk_pc98/fdisk.c)・[g_part_pc98](https://github.com/freebsd/freebsd-src/blob/stable/11/sys/geom/part/g_part_pc98.c) | stable/11 | CMU・BSD 2 条項 | `sys/fs/pc98pt_edit.c` | PC-98 の CHS・区画の境界・一覧の手本 | [許諾文](LICENSES/fdisk.txt) |
| [OpenBSD pdisk](https://github.com/openbsd/src/tree/3c04d8eee25a53e9799f866328a11d68012a6adf/sbin/pdisk) | 2026-12-24 取得 | Apple Computer | `lib/pdisk/` | 無改変 SHA-256 partition_map.c `783c76b307566bec84e5b96363a4bb0fd7bb21ddc929c32939f3bc106eb540e2`、partition_map.h `e1a08f661becf8286fe6cafebdad682552073ebb1a6ab030548ec4115a1a98ac` | [許諾文](LICENSES/fdisk.txt) |
| [NetBSD fsck_ext2fs](https://github.com/NetBSD/src/tree/trunk/sbin/fsck_ext2fs) | [版と SHA-256](lib/fsck_ext2fs/README.OS32) | BSD 2・3 条項 | `lib/fsck_ext2fs/` | P1 属性ブロック、P2 否定応答、P3 clean 判定、P4 32 バイトのグループ記述子、P5 孤立ディレクトリの元の親のリンク数補正、P19 最後の群の範囲を bitmap 参照前に確認、P20 主と控えの比較時に EXT_ATTR の印を揃える (OS32 独自) | [許諾文](lib/fsck_ext2fs/LICENSE)・[配布用](LICENSES/utils.txt) |
| [sbase](https://git.suckless.org/sbase) | `52f075d1fbaea818ae220cf90f800cde38d7fe44` | MIT/X、ISC、BSD | `os32-userland/lib/sbase/` | rev.c は 1 行変更 (UTF-8 の継続バイト判定)、cmp.c は 2 行追加 (読込みの緩衝域を 16 KiB に)、ほかは無改変。取り込みファイルを相対パス順に連結した SHA-256 `3e943555f030df683bc022fd3d03a3862a85c9073577663459e6ade9b34d2f18` | [許諾文](LICENSES/utils.txt) |
| [nkf](https://github.com/nurse/nkf) | 2.1.5 `96c33713fc32f160597eb792d97694cda082afc7` | zlib | `os32-userland/lib/nkf/` | 無改変。取り込みファイルを相対パス順に連結した SHA-256 `392be930a766652a0f74c0cfcd9defb4404d7c47b9f5e6cda7bfe0936c88b470` | [許諾文](LICENSES/utils.txt) |
| [zlib-1.2.11](https://github.com/madler/zlib) | `cacf7f1d4e3d44d871b605da3b647f07d718623f` | zlib | `lib/zlib/` (展開用)・`os32-userland/lib/zlib/` | 無改変。追加分のみ (既存分は GCC 13.2.0 同梱版、lib/zlib/README.OS32 参照)を相対パス順に連結した SHA-256 `2f09e7662ef88a1dfe4f4923c97a5f9f8dc3b5596d1f9d0f07d1993c5b30a9f8` | [許諾文](LICENSES/utils.txt) |
| [pl_mpeg](https://github.com/phoboslab/pl_mpeg) | `c871f2b` | MIT | `os32-userland/lib/media/pl_mpeg/` (mplay、md_mpv は表と復号の流れを利用) | 無改変。`os32-userland/lib/media/pl_mpeg/README.OS32`。原文 /sys/licenses/pl_mpeg.txt | [許諾文](LICENSES/pl_mpeg.txt) |
| [minimp3](https://github.com/lieff/minimp3) | `928adbc` | CC0 | `os32-userland/lib/media/minimp3/` (mplay) | 無改変。SHA-256 `fd0653dd2fc64a508013bf1069259a1d83dd225ebbebc2971295f1249603bd4e`。原文 /sys/licenses/minimp3.txt | [許諾文](LICENSES/minimp3.txt) |
| [oxideav-ac3](https://github.com/OxideAV/oxideav-ac3) | `c0e5a9593fcf358421dfa2bbf8b0503fb96eafa9` | MIT | `os32-userland/lib/media/ac3/` (mplay) | C に書き直し、復号の AC-3 の道だけ。`os32-userland/lib/media/ac3/README.OS32`。原文 /sys/licenses/oxideav-ac3.txt | [許諾文](LICENSES/oxideav-ac3.txt) |
| [aacdec](https://android.googlesource.com/platform/frameworks/av/+/android-4.1.2_r1/media/libstagefright/codecs/aacdec/) | android-4.1.2_r1 | Apache-2.0 | `os32-userland/lib/media/aacdec/` (mplay・既定の配布物には入らない) | 変更点と SHA-256 は `os32-userland/lib/media/aacdec/README.OS32`。原文 /sys/licenses/aacdec.txt | [許諾文](LICENSES/aacdec.txt) |
| [h264bsd](https://github.com/oneam/h264bsd) | 42bcb5d | Apache-2.0 + MIT | `os32-userland/lib/media/h264bsd/` (mplay・既定の配布物には入らない) | 変更点と SHA-256 は `os32-userland/lib/media/h264bsd/README.OS32`。原文 /sys/licenses/h264bsd.txt | [許諾文](LICENSES/h264bsd.txt) |
| [nestegg](https://github.com/mozilla/nestegg) | `767aab25013acefbdcc6d68a2a7a2c9081303e3f` | ISC | `os32-userland/lib/media/nestegg/` (mplay) | 変更点と SHA-256 は `os32-userland/lib/media/nestegg/README.OS32`。原文 /sys/licenses/nestegg.txt | [許諾文](LICENSES/nestegg.txt) |
| VZ Editor | 不明 | BSD-3-Clause | `os32-userland/userland/cmds/edit/` | Copyright (c) 2024 vcraftjp。C に移植。原文 /sys/licenses/vzeditor.txt | [許諾文](LICENSES/vzeditor.txt) |
| [tremor](https://gitlab.xiph.org/xiph/tremor) | `820fb3237ea81af44c9cc468c8b4e20128e3e5ad` | BSD-3-Clause | `os32-userland/lib/media/tremor/` (mplay) | 上流のファイルは無改変。SHA-256 は `os32-userland/lib/media/tremor/README.OS32`。原文 /sys/licenses/tremor.txt | [許諾文](LICENSES/tremor.txt) |
| [libogg](https://github.com/xiph/ogg) | `06a5e0262cdc28aa4ae6797627a783b5010440f0` | BSD-3-Clause | `os32-userland/lib/media/ogg/` (mplay) | 上流のファイルは無改変。SHA-256 は `os32-userland/lib/media/ogg/README.OS32`。原文 /sys/licenses/libogg.txt | [許諾文](LICENSES/libogg.txt) |
| [dr_flac](https://github.com/mackron/dr_libs) | `113db5ac2a9c63eaef3da104b42356fba636ff66` | パブリックドメインか MIT-0 (選択) | `lib/dr_flac/` (cdimg・mplay が libdrflac.a を共有。NO_STDIO・NO_OGG・NO_SIMD、CRC 有効) | 無改変。SHA-256 `63ad404f8ef7b46effd0ad467d3838252a5de5e777a823ecc6b779da11794183`。原文 /sys/licenses/dr_flac.txt | [許諾文](LICENSES/dr_flac.txt) |
| microtar (rxi) | 0.1.0 (master 27076e1、2017) | MIT | `os32-userland/lib/microtar/microtar.{c,h}` | `microtar.c` に 4 点 (`MTAR_NO_STDIO`、octal 読み、フィールド長の上限、512B 単位の書き込み)。`microtar.h` は無改変。詳細は `os32-userland/lib/microtar/README.OS32` | `lib/microtar/LICENSE` |
| NP21/W x87 エミュレータ | a535090400660e8b37350d91aa959a9a2442b7ba | BSD-2-Clause | `arch/x86/kernel/x87_emu_*.c` | C へ分割、CPU・メモリ・例外を OS32 に接続、対象命令を限定。関数ごとの由来は `x87_emu_vendor/UPSTREAM.json` | `sys/arch/x86/kernel/x87_emu_vendor/LICENSE-I386C-FPU.TXT`、各派生ファイル冒頭 |
| Berkeley SoftFloat (NP21/W 同梱) | Release 3e、同上の NP21/W HEAD | BSD-3-Clause | `lib/softfloat/` | NP21 の型・i16 拡張を保持、OS32 port と固定閉包。差分・原本 hash は `lib/softfloat/UPSTREAM.json` | `lib/softfloat/COPYING.txt`、各原本冒頭 |
| FatFs (ChaN) | R0.15 | FatFs License (BSD 風、1 条項) | `sys/fs/fat/fatfs/ff.{c,h}` `diskio.h` `ffunicode.c` | `ffunicode.c` は ff15.zip の source/ffunicode.c (LF 化のみ、SHA-256 6cd4dc4a664386ebd108e56d367582c35f005fc20381486366b5d77ac58119bd)。 `ff.c` `ff.h` `diskio.h` は**無改変** (改行コードを LF に揃えたのみ。2026-09-30 に上流 ff15.zip と照合)。`ffconf.h` は OS32 向け設定、`diskio.c` `diskio_os32.h` `string.h` は OS32 の自作 | `sys/fs/fat/fatfs/ff.h` 冒頭 |
| LZ4 ブロック展開 | — (仕様 lz4_Block_format.md 準拠) | MIT (本リポジトリ) | `lib/lz4.c`、`boot/lz4_mini.c`、`lib/os32_lz4/` (Rust) | **自作**。公式 LZ4 のコードは使っていない (ホスト側の圧縮は Python `lz4` パッケージ) | — |
| newlib (nano) | 4.4.0 | 各ファイルの BSD 系ライセンス (newlib の `COPYING.NEWLIB`)、[入力台帳](sdk/allocator/nano_inputs.json) / [nano 著作権表示](sdk/allocator/nano.LICENSE) | リポジトリには無い。クロスツールチェーン側 (`tools/ci/build_cross.sh` が sourceware から取得) — 外部プログラム・常駐シェルに**静的リンク**される | 無改変 | `LICENSES/newlib.txt` (COPYING.NEWLIB 全文。ほかの CPU への移植に備え、節を抜かない)。Linux 向けの LGPL の節は OS32 (i386-elf・powerpc-elf) では組んでいない。 |
| Rust 標準部品 (core・alloc・compiler_builtins) | nightly-2026-04-29 (rustc 1.97.0-nightly) | core・alloc: MIT OR Apache-2.0 (MIT を選択)、compiler_builtins: MIT AND Apache-2.0 WITH LLVM-exception AND (MIT OR Apache-2.0) | Rust toolchain から静的リンク | 無改変 | `LICENSES/rust.txt` |
| FreeBSD jp.pc98.kbd | releng/10.4 d869f4ade283 | 表自体に個別条項なし。kbdtables.h は BSD-3-Clause | `sys/input/keymaps/pc98_jp.c` | OS32 の制御文字などを上書きして表を生成 | 表の出所と許諾の注は `tools/keymap/pc98_s1p_sources.json`。kbdtables.h の条件を付ける (`LICENSES/pc98-drivers.txt`) |
| NetBSD の HID キーマップ (hidkbdmap.c の KB_US・KB_JP) | NetBSD src trunk 8a12c4d95f03 (2026-11-16 取得) | BSD 2 条項 (The NetBSD Foundation) | `sys/input/keymaps/hid_jp.c` (生成物。生成器 `tools/hid_keymap_import.py`、原本の固定は `tools/keymap/netbsd_wscons_sources.json`) | 表を OS32 の KmEntry の形に展開 (継承の解決・LANG1/2 の追加)。値は NetBSD のまま | 生成物の頭の許諾の文 (`sys/input/keymaps/hid_jp.c`) |
| NetBSD・FreeBSD・OpenBSD の PowerPC の起動・MMU・例外・Open Firmware・ESCC | 版は各ソースの頭書き | BSD 2・3・4 条項、ISC (OpenBSD のリンカスクリプト) | `sys/arch/ppc/`・`sys/platform/powermac/` の一部 | OS32 の起動とメモリの形に合わせて書き換え | 頭書きの原文を集めた [powermac-bsd.txt](LICENSES/powermac-bsd.txt)、PowerMac の配布では `/sys/licenses/powermac-bsd.lz4` |
| IPADIC (MeCab 版 CSV 13 本) | mecab-ipadic 2.7.0-20070801 | IPADIC の配布条件 (NAIST の表示 + ICOT Free Software の条件) | 東雲 16 の先読み一覧の順に使う (`tools/g16/gen_preload16.py`) | CSV は無改変 | `assets/ipadic/COPYING`・`assets/ipadic/README.OS32` |
| Mozc 連接表・id.def | 2026-12-23 取得 | BSD 3 条項 | `assets/mozc/connection_single_column.txt.xz` と `id.def` から `/db/kkc.con` と辞書の索引情報を生成 | 連接コストを量子化 | `/sys/licenses/mozc/license`・`os32.txt` |
| Mozc dictionary_oss | 2026-12-23 取得 | BSD 3 条項・IPAdic (NAIST + ICOT)・沖縄辞書 (Public Domain) | `assets/mozc/*.xz` から `/db/kkc.dic` を生成 | コストと旧辞書の収録語で抽出。連接表と `assets/mozc/id.def` もホストで使用 | `assets/mozc/LICENSE`・`assets/mozc/README.OS32`、ゲストは `/sys/licenses/mozc/` |
| IPAex フォント | Ver.004.01 | IPA Font License Agreement v1.0 | **リポジトリには含めない** — `ipaexg.ttf` `ipaexm.ttf` はビルド時に `tools/fetch_fonts.py` が IPA の公式配布 (`IPAexfont00401.zip`) から**同意つきで取得**する ([docs/08_build.md](docs/08_build.md) §8-1) → 生成物 `*.kcgfont` (派生プログラム)。**TTF そのものはゲストに配らない** (サブセット TTF は 2026-09-30 に廃止) | TTF は**無改変** (取得時に zip と各 ttf の sha256 を照合)。派生物は第 3 条の条件 — 名前に IPA を含めない (ホスト側の生成物名は要改名)、ライセンス同梱 | `assets/fonts/IPA_Font_License_Agreement_v1.0.txt` (原文、**同梱**)、条件の整理は `assets/fonts/README.OS32` |
| Inconsolata Regular | 3.000 | SIL OFL 1.1 | リポジトリには含めない。`tools/fetch_fonts.py --family inconsolata` で公式 release から取得。製品配布への追加は T7b-b3 | 無改変、zip・TTF・OFL の SHA-256 を固定 | 取得物と同じ `assets/fonts/Inconsolata-OFL.txt`、取得元・条件は `assets/fonts/README.OS32` |
| JF ドット東雲ゴシック16 (東雲フォント 0.9.11 由来) | jfdotfont-20150527 | 東雲フォントライセンス (Public Domain 宣言、JF は原版の条件を継承) | **TTF はリポジトリには含めない** — `JF-Dot-Shinonome16.ttf` は `tools/fetch_fonts.py --family jfdot-shinonome16` が配布 zip から取得 (zip・TTF の SHA-256 を固定)。GUI の標準和文 (ゲストの `/usr/share/fonts/`)。派生物 `JF-Dot-Shinonome16.g16` (描き済みの 16px 字形の束、TTF の EBDT 16px strike からホストで生成、`tools/gen_g16.py`、TASK_FONTPERF) も同じ場所に配る | TTF は**無改変**。束は EBDT の原ドットを 16×16 の枠に並べ直したもの | 取得物と同じ `assets/fonts/JF-Dot-Shinonome16-LICENSE.txt` (同梱)、取得元は `assets/fonts/README.OS32` |
| JF ドット出水16・東雲16 の字形 | jfdotfont-20150527 | 出水は Public Domain に準ずる (TTF の権利表示)、東雲は Public Domain | PowerMac の補完表 `assets/fonts/izumi16-ext.txt` と PC-98 の外字 `sys/platform/pc98/gaiji_glyphs.inc` を追跡 | 出水 359 字と 高 を加工した 髙、東雲から補完 13 字と外字 35 字 | `assets/fonts/README.OS32` と補完表の冒頭 |
| fmgen (cisc) | 008、NP21/W b49b96a8305b | 作者独自のフリーソフト配布条件。商用組込みは事前合意 | [移植台帳](lib/os32_opna/PORT.md)、PC-98 カーネル・PowerMac の opna.mod・ユーザー用音源に Rust 移植・整数表を静的リンク | 採録版から無改変 | [条件と改変記録](lib/os32_opna/README.OS32)、配布像の README.OS32 と原文 4 点は `/sys/licenses/fmgen/` |
| Python パッケージ (ホストの道具) | [requirements.txt](requirements.txt) | 各パッケージ (Pillow = HPND/MIT-CMU、PyYAML = MIT、lz4 = BSD-3、numpy = BSD-3、fontTools = MIT、zopfli = Apache-2.0、pyserial = BSD-3、pywin32 = PSF、pyautogui = BSD-3、pandas = BSD-3) | `tools/` の実行時に import。**配布物には入らない** | — | 各パッケージの配布物 |

## 配布物と著作権表示

sys・lib・userland・boot のソースの頭書きに Redistribution and use、
Permission to use, copy または Permission is hereby granted がある場合、
著作権者の行を収めた原文を PC-98 の core.yaml・userland/deploy.yaml または PowerMac の install_packages.py の配備対象にする。
PowerMac 固有のソースは `LICENSES/powermac-bsd.txt` に集め、PowerMac の MINIMAL.PKG に `/sys/licenses/powermac-bsd.lz4` として同梱する (CD と救済 FD の起動環境では `/sys/licenses/ppcbsd.lz4`)。

ドライバ・キーマップ・FatFs・coreJSON の頭書きは
PC-98 では `/sys/licenses/pc98-drivers.lz4` (起動 FD では `/sys/licenses/pc98drv.lz4`) に、
PowerMac ではドライバ・キーマップ・FatFs を `/sys/licenses/powermac-bsd.lz4` に置く。
両機種で coreJSON と microtar の LICENSE は `/sys/licenses/` の `corejson.txt` と
`microtar.txt` に置く。両機種で newlib・Rust・コマンドの許諾文は `newlib.lz4`・`rust.lz4`・`utils.lz4` に置く。両機種で SoftFloat は `/sys/sfloat.txt` に置く。

`/sys/licenses/` の LZ4 ファイルは、例えば `lz4 d /sys/licenses/newlib.lz4` で画面に表示し、
`lz4 d /sys/licenses/newlib.lz4 newlib.txt` でファイルに展開できる。
ファイルにした物は `less newlib.txt` で読む (パイプは 64 KiB までなので、newlib は `| less` につながない)。

microui (rxi、MIT) の移植版は userland/lib/ui とともに除去した。

ゲスト側 (ディスクイメージ) に**含まれるもの**は SQLite・zlib・sbase・nkf・microtar・FatFs・
newlib・Rust クレート 3 つ・Mozc 由来の辞書・IPAex 由来のフォント。ホストの Python パッケージと
ツールチェーン (GCC / binutils / NASM / Rust) は含まれない。

PC-98 のハードウェア資料 (PC-9800 Bible、UNDOCUMENTED 9801/9821) は**著作権物で、リポジトリに入れない**
(`docs/hw/` は gitignore、`tools/sync_hwdocs.sh` で手元に写す)。コードと文書にあるのは出典の §番号と要旨だけ。

Mozc の許諾全文と加工内容は辞書とともに `/sys/licenses/mozc/license` と `os32.txt` に配布する。

T2f f1b の単体接続は、上記 newlib nano の検証済み member 6 個をコピーし、
`objcopy --redefine-sym` で私有名に変換する。nano のソース・命令本体は無改変、
インストール済み libc.a は変更しない。変換入力と全 rename は
[`nano_inputs.json`](sdk/allocator/nano_inputs.json) の `sdk_build`、ライセンス原文は
[`nano.LICENSE`](sdk/allocator/nano.LICENSE) (変更なし)。
SDK adapter 自体は OS32 の MIT。公開 SDK のアプリへのリンク経路には結線済み
(`sdk/command.mk` で nano を `-lc -lgcc` の前に指定)。

SoftFloat と x87 の許諾全文は配布媒体・インストール先にも `/sys/sfloat.txt` と `/sys/x87emu.txt` として同梱する (`build/core.yaml`)。整数 ABI helper と命令 decoder・OS 接続は OS32 の自作部分。

MUCOM88 の作者・固定版・移植条件は [移植台帳](lib/mucom88/README.OS32)、
同梱原文は [LICENSES/mucom88](LICENSES/mucom88/) を参照。

OS32 合成リズム (MIT)

上流の録音は使用していない。OS32 の MIT 条件で配布する。再生成は
python3 tools/mucom_rhythm.py lib/mucom88/rhythm
を実行する。/sys/share/mucom88/rhythm/ の同名 WAV を置き換え、対応台帳を更新する。次回の play から反映する。SHA-256:
153051d0518abb2271c59483f8dd16525adfd14a1ae76306e5e5bea8f94123ce  2608_BD.WAV
af1a1a943430baa57dca398187b40f1438750c736d5d390eb131fc36deff150d  2608_HH.WAV
a29fd2a93bf94aed17a945d2d46d974b7359eadbb78a6d776517cbb414d2cfe7  2608_RIM.WAV
0364577aea38e535bf375088c3ba1997ebd00e5bc99c2dafa3541f4dcd39bf68  2608_SD.WAV
21017b7244870b9dbe374fde48fac7c0041f077d267fefe9ffc971f527277ee3  2608_TOM.WAV
d9b831b117f8102836b418f52937b98f3b92baddc30ae710129ea2a2fbb2ce5d  2608_TOP.WAV

段 H では K の ADPCM バンクを転送し、段 I では G の6音を同じソフト OPNA で演奏する。
mucompcm.bin は固定版 2c8adbed5b21a8876bc530925c8308048e254dfc の package/mucompcm.bin とバイト照合済み。
SHA-256  29e3a31a38388eaa7cf93fb00af85e806f393a9ea5e26342f6996c8ab4af0609  mucompcm.bin
上流 PCM の提供者は株式会社エインシャントの古代祐三氏。非営利での複製・再配布時は文書と license.txt を添付する。上流 PCM には同梱 license.txt・readme.txt の条件（移植での採用表示 CC BY-NC-SA 4.0）が適用される。
作者の合意のない商用配布では MUCOM88 の収録組から代用・差替え WAV と対応台帳も一緒に除く。
