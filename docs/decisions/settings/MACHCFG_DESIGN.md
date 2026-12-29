# 機種の固有の設定ファイル (/etc/machine.cfg) — 確定設計

> 状態: **現行 (2026-12-29)** — 確定設計 (2026-11-18)。段の状態は票 TASK_MACHCFG が持つ。今のコードに合わせて 2026-12-29 に畳んだ。畳む前の版は `git show cfcf7e759:docs/decisions/settings/MACHCFG_DESIGN.md`。

ユーザー決定は 2 つ。2026-11-17 の原文は票 TASK_MACHCFG §0。**ユーザー決定 (2026-11-18)**: G4 の埋め込み RAM root の設定切替は「当面は ELF の再生成でよい」。/host から後で読む形は今回の外。

要点:
- 既定は機種ごとのビルド時の表。root の mount の後に `/etc/machine.cfg` で上書きし、1 回だけ確定する。
- ファイルが無い・大きすぎる・書式が誤りの時は既定で、起動は止めない。
- 読みは `sys/kern/init/sysconfig.c` を使う (新しいパーサは作らない)。最初の利用者は PowerPC 7450 の NAP (既定 0)。

| 何をする時 | 読む節 |
|---|---|
| 何を machine.cfg に移すかを決める | §1 |
| キーを足す | §2 (読み方)・§3 (契約・診断の行) |
| 診断の行 `MACHCFG` を読む | §3 |
| 7450 の NAP を扱う | §4 |
| 段の記号 (A〜N1) を引く | §6 |
| 受入 | §7 |

§5 (像の予算の見積もり) と §9 (未決、2026-11-18 に決着) は欠番。

## 1. 移行先

|置き場（リポジトリ相対）|読む主体・時点・内容|扱いと理由|
|---|---|---|
|sys/arch/ppc/kernel_cpu.c|CPU 初期化で PVR 上位を調べ、7450 と 7455 の HID0 を操作|この設計に移す。7450 の休止選択は運用で替える必要がある。|
|sys/platform/pc98/kernel_gfx_config.inc|起動時の VRAM 予約前に system.cfg の GFX・CONSOLE_DUAL・GFXDIAG を消費|改修項目。バックエンド指定と表示・診断の利用者設定を分ける。旧キーを今回消さない。|
|sys/kern/init/sysconfig.h、sys/kern/init/sysconfig.c|system.cfg (JSON、lib/bootjson.c) と KEY=VALUE の設定 (netcd.cfg・machine.cfg) を整数・文字列として取得|既存の読取・解析を共用する。|
|sys/platform/pc98/kernel.c、sys/kern/init/shell_loop.c、sys/dev/net/e82557/e82557_module.c、sys/kern/kdebug/kdebug_module.c|BOOTSERIAL、GUI、E82557/E82557_PHYVENDOR、KDEBUG を各利用者が読む|表示・診断・装置設定として維持。|
|sys/fs/serialfs/sfs_lan_config.c、sys/fs/serialfs/sfs_session_fg.c、sys/platform/pc98/kernel.c|SFS_LAN は system.cfg と netcd.cfg の双方、SFS_LAN_PEER は netcd.cfg|接続設定の既存経路を保持。|
|sys/include/config.h、tools/gen_deploy_set.py、sys/kern/io_policy.c|設定パス、配布セット、I/O 方針（AC-IO-2）|パスと配布は既存経路を拡張し、I/O 方針は既存所有者に残す。|
|assets/gfx/sync.cfg|同期層の設定選択時に PCI ID・機種で照合し、転送単位、待ち ns などを選ぶ|改修項目。装置単位の表はすでに独立。機種値との所有境界だけ点検する（TASK_HAL_V2.md）。|
|sys/platform/pc98/kernel.c、sys/platform/powermac/hostfs_boot.c|ホスト FS の起動準備で netcd.cfg を読む|改修項目。接続先と起動媒体の設定を保持し、機種による既定だけを抽出できるか調査。|
|sys/platform/pc98/boot_token_pc98.c、sys/platform/powermac/root_boot.c|起動識別トークンの作成・渡された root 像の起動|移さない。起動ごとの情報。指定範囲で共通 cmdline の機種設定読取口は見当たらない。|
|sys/kern/module/debug_probe.c、sys/include/remote_control.h|実行中の probe 登録世代、遠隔サービス識別子の上限|移さない。registry の検索で見える登録管理には設定ファイルを格納しない。|
|sys/dev/hwdev/generated/hwdev_layout.txt、sys/dev/hwdev/generated/hwdev_contract.h|生成時・コンパイル時に VRAM 管理構造の配置を照合|移さない。装置 ABI の定義。|
|sys/include/memmap.h、sys/platform/pc98/platform_boot_layout.h|ビルド時にカーネル・ローダの番地を決定|移さない。docs/02_memory.md 以下の配置表と番地の正典を維持。|
|build/select.mk、build/platform/pc98.mk、build/platform/powermac.mk|make が対象とソース群を選択|移さない。機種既定の実装をリンクする箇所として使う。|
|build/app.conf|ビルド時のアプリ別サイズ指定|移さない。配布像の生成条件。|

追跡対象の ini/cfg/conf は assets/gfx/sync.cfg、assets/netcd.cfg、build/app.conf の 3 本 (設計時。今は assets の `ppc-fd-netcd.cfg`・`ppc-fd-system.cfg`・`ppc-gui-system.cfg` と `tools/systemd/midi.conf` も追跡している)。配布先とソース名は区別する。NP21/W の ini はエミュレータ側が所有する。

POLICY_DEV §1 の統合判断:

1. KEY=VALUE は sys/kern/init/sysconfig.c を再利用する。PowerMac の NAP は起動ごとの方針選択。
2. 構文・優先順位・確定処理を共用。PVR、HID0 書込みは各所有者が扱う。両機種で同じ欠損・不正値試験を回す。
3. root の既存経路と bind 時の段決定を維持。内部契約は AC-BOOT-3 (ARCH_COMPAT_CONTRACT、両 arch で同じ設定解決結果)。公開 KAPI と hwdev の ABI は変更不要。

## 2. 像とファイルの選択

|案|利点|代償・FS のない時点|
|---|---|---|
|a 設定からヘッダ生成|初回 CPU 初期化から使える|変更のたびに像を再生成。配布済みの像を共用しにくい。|
|b root のファイルのみ|媒体の交換で選べる|root 成立前には読めず、休止を保留する制御が必要。|
|c ビルド時の既定表＋root のファイル（推奨）|単一の像で安全に起動し、root 開通後に上書き可能|初期値と確定値の二段階。読み直し時点を一か所に限定する。|

### 置き場

- ゲストの /etc/machine.cfg を選ぶ。読むのは起動 root の物: PC-98 は起動媒体 (FD を含む)、PowerMac は RAM root か HDD の root。/host やネットワークの成立を待たない。
- PowerMac の RAM root への収録は任意。`build/targets/ppc-powermac.mk` の `ROOT_MANIFEST` を `build/ram-root.mk` が `tools/mkroot_image.py --manifest` に渡し、`tools/ppc/root_pair.py` が ELF に埋め込み、`sys/platform/powermac/root_image.c` が展開する。替えるには ELF を再生成する。
- 選んだ設定はスタンプ `root-shell.config` (中身が変わった時だけ更新) を `ROOT_ISO` の依存にする。`ram-root.mk` は mtime で依存を見るので、これが無いと設定入りから無しに戻しても ISO が作り直されず `/etc/machine.cfg` が残る。
- PC-98 の配布は `tools/gen_deploy_set.py --machine-cfg` を指定した時だけ `/etc/machine.cfg` を足す。

### パス・上限・キー

- [C4] 文字列の正典は `sys/include/config.h` の `SYS_MACHINE_CFG`。
- 読取幅は `sys/kern/init/sysconfig.c` の `SYSCONFIG_MAX` (1024)。ファイルの上限は `sys/include/machcfg_contract.h` の `MACHCFG_FILE_MAX` = 1023 (`SYSCONFIG_MAX - 1`。ヘッダは `(1024 - 1)` と書くので、`SYSCONFIG_MAX` の値は変えない)。`sc_buf` は `SYSCONFIG_MAX + 1`。行の上限は `MACHCFG_LINE_MAX` (改行を除き 95)。
- ファイルはその root を使う機体への差分。共用媒体でも効く範囲をキーで限定する。例:

```ini
ppc7450.nap=0
```

- `machcfg_load_root` はほかに `snd.fm` (`hw`・`soft`・`none`) を読み `snd_flags` に足す (意味は AV_HAL_DESIGN)。

### 既定の解決

- PowerMac は PVR version 一致 → platform 既定の順 (`sys/platform/powermac/machcfg.c` の `pm_machcfg_seed`)。表の行は 7450 (NAP 指定が有効) と 7455 (対象外) で、どちらも `nap7450` の既定は 0。
- PC-98 は機種 ID を持たず既定 1 行 (NAP は対象外)。

### 読み方と検査

- 解析は空白・タブ、`#` と `;` のコメントを扱い、同じキーは最初の一致を返す。欠損・空・読取失敗は既定。通常の行形式の読取は先頭 1023 B まで、整数は先頭の `+`・`-` と十進数字が途切れるまでで、数字なしは 0、あふれ検査はない。
- **厳しい検査は一時読取 (`sysconfig_temp_begin`〜`sysconfig_temp_end`、machine.cfg を読む間) だけ効く。それ以外の読取は変えない。** system.cfg は JSON で別の道を通る。
- 一時読取の間は、95 B を超える行を飛ばし、整数は数字なし・末尾の空白以外の文字・あふれで指定の既定を返す。
- `ppc7450.nap` は既定の印 -1 (値域外) を渡して読み、0・1 だけ採る。無い・書式誤り・値域外は機種の既定のまま。これで「既定の 0」と「明示した 0」を見分ける。

## 3. 契約、所有者、確定点

### 契約

宣言の正は `sys/include/machcfg_contract.h` (カーネル内部だけ。KAPI・hwdev は変えない)。名前だけでは分からない約束:

- `kernel_start` (`sys/kern/init/kernel_start.c`、両機種共通) が最初に `machcfg_begin(platform_machcfg_seed())` を 1 回呼ぶ。
- `platform_machcfg_seed` は機種の既定の表の入口の固定名で、`sys/platform/pc98/machcfg.c` と `sys/platform/powermac/machcfg.c` が同じ名前で実装する (PM 決定 2026-11-21。機種名の付いた名前にしないのは層の決まりの固定名のため)。既定の行を返すだけで `machcfg_*` は呼ばない。
- `sys/kern/machcfg.c` の静的領域が既定・能力・現在値・確定フラグ・ファイル結果・採ったキー・出した印を所有する。begin は結果 = `MACHCFG_FILE_NOFS`・キー = 0・出した印 = 0 に戻す。
- begin の後は確定前でも `machcfg_get` 可 (既定が返る)。割込みから更新しない。
- `machcfg_finish(values)` は一括公開し、NULL は既定で確定。確定後の再呼出しは値を保つ。**対象外の CPU (`accepts_nap7450 == 0`) では `nap7450` を既定に戻す** — 7455・PC-98 で `ppc7450.nap=1` を読んでも適用しない。CPU レジスタへの反映は arch の責任。
- `machcfg_note_file(result, keys)` は finish の前に呼ぶ。

### 読む流れと時機

`machcfg_load_root` (`sys/kern/machcfg_root.c`):

1. `sysconfig_temp_begin(SYS_MACHINE_CFG)` が `vfs_read` を 1 回呼ぶ (`SYSCONFIG_MAX` まで)。以後、同じパスの取得はこのバッファを使う。
2. 0 以下なら `MACHCFG_FILE_NONE`、1023 B を超えた (戻り値 -1) なら `MACHCFG_FILE_BIG`。どちらも全体を捨てて `machcfg_finish(0)`。
3. それ以外は `MACHCFG_FILE_OK` (有効なキーが 0 個でも)。既定のコピーに検査済みの値を入れ、`sysconfig_temp_end`、`machcfg_note_file`、`machcfg_finish`。

戻り値 `MACHCFG_FILE_*` は結果の区分で、どの値でも起動は止めない。呼び手は使わなくてよい。

- 呼ぶ所は `kernel_start` の `platform_boot_devices` (root の mount) が成功した直後。/host や LAN の起動より前。
- FS の無い時は load を呼ばず `machcfg_finish(0)` で確定し、結果は `nofs`、という約束。今の像は全部 FS を持ち、root の mount に失敗すると `boot_stop` で止まるので、`nofs` を出す道は今は無い。

### 診断の行

出すのは `sys/kern/machcfg.c` の `machcfg_report` (共通の書式、行末は `\n`、79 桁以内):

```
MACHCFG <機種> cpu=0x<16進> seed=<cpu|plat> file=<nofs|none|big|ok> nap=<0|1>/<元>
```

| 欄 | 中身 |
|---|---|
| 機種 | 機種が渡す文字列。`pc98`・`powermac` |
| cpu | 機種が渡す u32 を `0x%x`。PowerMac は PVR の生の値、PC-98 は 0 |
| seed | 既定の行の出所。`cpu` = PVR が一致した行、`plat` = 機種の既定。PowerMac の 7450・7455 は `cpu`、7400・7410 と PC-98 は `plat` |
| file | `machcfg_note_file` の結果。呼ばれていなければ `nofs` |
| 元 | `def` = 既定の表、`file` = ファイルで明示、`n-a` = この CPU は対象外 (ファイルに在っても) |

例:

```
MACHCFG pc98 cpu=0x0 seed=plat file=none nap=0/n-a
MACHCFG pc98 cpu=0x0 seed=plat file=ok nap=0/n-a
MACHCFG powermac cpu=0x80000201 seed=cpu file=ok nap=1/file
MACHCFG powermac cpu=0x80010201 seed=cpu file=ok nap=0/n-a
MACHCFG powermac cpu=0x80000201 seed=cpu file=nofs nap=0/def
```

- 両機種で同じ書式・同じ関数。違うのは機種が渡す 3 つの引数だけ。**キーを足す時は行の末尾に足す** (`snd.fm` の結果は出していない)。
- 出すのは 1 回で、2 回目以降は黙って戻る。確定前に呼ぶと出さず、印も立てない。
- 呼ぶ所はどちらも `platform_boot_root_ready` の初め。PC-98 は `sys/platform/pc98/kernel.c`。PowerMac は `sys/platform/powermac/ppc_kernel.c` の `apply_machine_config` で、`ppc_cpu_power_apply` → `machcfg_report` → HID0 の行、の順 (`seed` は `pm_machcfg_seed` の戻り値。PVR は `ppc_read_pvr` で読み直す)。
- 属性は `KLOG_ATTR`。`kprintf` は両機種とも `console_printf` の別名で、行は起動のログに入り `bootlog_save` で /var/log/boot.log に残る。
- 未知のキー・行番号は出さない。

PowerMac は適用後の HID0 を別の行に記録する:

```
MACHCFG HID0 pvr=0x80000201 hid0=0x8040c0a4 nap=0
```

- 書式は `"MACHCFG HID0 pvr=0x%x hid0=0x%x nap=%u\n"`。値は適用後に `ppc_read_pvr`・`ppc_read_hid0` を読み直した物。置き場は `ppc_kernel.c` で、`sys/arch/ppc/kernel_cpu.c` には置かない。
- 7455 は `nap=0/n-a` と `HID0 ... nap=1` が並ぶ。前の行は設定の値、後の行はレジスタの実際で、これが行を分ける理由。

## 4. 最初の利用者: PowerPC 7450 の NAP

- `ppc_cpu_power_init` (`sys/arch/ppc/kernel_cpu.c`) は 7450・7455 の SLEEP を解除して DPM を立て、7455 は NAP を立て、**7450 は NAP を明示クリア**する (Firmware が立てていた場合も含む)。設定に依らず早期に下ろすので、確定前に idle に入っても安全。HIGH_BAT_EN (7455 の bit 8) は保つ。7400・7410 の起動は PPC_7400_DESIGN。
- 確定後の適用は `void ppc_cpu_power_apply(u32 pvr, u8 nap7450)` (同じファイル)。7450 だけ、1 の時に NAP を立てる。7455 と他の PVR には書かない。中で `machcfg_get` を呼ばず、値は呼び手の platform が渡す (P-R3)。
- idle (`arch_cpu_idle`・`ppc_cpu_nap` の MSR[POW]) は変えない (P-R1)。7450 で NAP=0 の時は POW を立てても休止に入らない想定。
- 手本は NetBSD `sys/arch/powerpc/oea/cpu_subr.c` の 7450 の分岐 (「XXX my quicksilver hangs if nap is enabled」)。NetBSD は 7450 で NAP も DPM も立てず、powersave も 0 (POW も立てない)。OS32 が DPM を残すのは、NAP だけを外した見分けの像 4c0f7ef4 と同じ形にするため (P-R4)。
- 実機で固まる時に試す順: (1) NAP=0 の像で /host が通るか、(2) 通らなければ DPM と POW も外す (NetBSD と同じ形、`kernel_dec.c` の変更が要る)、(3) それでも止まれば NAP 以外の原因として調べ直す。結果: (1) で固まりが無くなり、2 手目は要らなかった (票 TASK_PPC_REALHW §2、TASK_MACHCFG §2)。
- 内部契約 AC-SYNC-2 の PowerPC の列には、7450 の既定 NAP=0 の例外がある (P-R6)。
- 識別は PVR だけ (7450 = 0x8000、7455 = 0x8001。QuickSilver はどちらも OF の model が PowerMac3,5)。キーは `ppc7450.nap` だけで、7455 の NAP を切る口は今回の外 (P-R7)。
- 持越し台帳 PPC-LINK-G4 の「NAP 復帰 (SRR1[POW] が残らない)」は、7450 では nap7450=1 の像だけの項目 (P-R8)。

## 6. 段の記号とファイル

| 段 | ファイル |
|---|---|
| A | `docs/decisions/ARCH_COMPAT_CONTRACT.md` |
| B | `sys/include/machcfg_contract.h` |
| B1 | `sys/include/config.h` |
| B2 | `sys/dev/video/geforce/gf_production_cfg.c` |
| B3 | `sys/kern/init/sysconfig.h` |
| B4 | `sys/kern/init/sysconfig.c` |
| C | `sys/kern/machcfg.c` |
| D-i | `sys/kern/machcfg_root.c`、`machcfg_contract.h` |
| D-ii | `machcfg_contract.h`、`sys/kern/machcfg.c` |
| E | `sys/platform/pc98/machcfg.c` |
| F | `sys/platform/powermac/machcfg.c` |
| G-a・G-b | `sys/arch/ppc/kernel_cpu.c` (早期の NAP クリア・確定後の適用) |
| H | `sys/platform/pc98/kernel.c` (begin・load は今は `sys/kern/init/kernel_start.c`) |
| I | `sys/platform/powermac/ppc_kernel.c` |
| J | `build/sources/common.mk` |
| K | `build/platform/pc98.mk` |
| L | `build/platform/powermac.mk` |
| N | `tools/gen_deploy_set.py` |
| N1 | `build/targets/ppc-powermac.mk` |
| B2t・G1・M・M1 | 段の時の host 試験 (今は無い。検査の正は `tests/registry.toml`) |

ビルドの区分:
- `machcfg.c` は `C_COMMON_CORE`。`machcfg_root.c` と `sysconfig.c` は `vfs_read` を呼ぶので `C_COMMON_EXEC` (FS を持たない組に入れない)。
- GF の本番設定は `sysconfig.c` に戻さず `gf_production_cfg.c` に分ける (今は geforce の部品、`sys/conf/features/geforce.mk`)。

## 7. 受入と変異

変異の正は `tests/registry.toml`。「照合待ち」は、その条件を見る登録検査か実施の記録が確かめられない項目。票は段 M・M1・D を済とするが、当時の host の検査 machcfg-host は今の registry に無い。

| 項目 | 入力 → 観測 | 検査・状況 |
|---|---|---|
| host: 両機種一致 | 同じ入力の表 (無い・空・1023 B・1024 B・`ppc7450.nap=1`・値域外・重複・`ppc7450.nap=x`・巨大整数) を pc98・7450・7455 の seed で回し、行が機種・cpu・seed・nap の欄を除いて一致 | 照合待ち |
| host: 既定選択 | PVR の一致・unknown、PC-98 の既定 1 行 → PVR の一致が platform 既定より優先 | 照合待ち |
| host: 文法・値域 | CRLF、重複の先頭、未知キー、巨大整数、長行直後の有効行 → 不正な行で解析を打ち切らない。`ppc7450.nap=2`・`=x` は `def` (明示の 0 にならない) | 照合待ち |
| host: 全体の確定 | 不在・読取失敗、全キーで `vfs_read` が計 1 回。1023 B は解析、1024 B は `file=big` で全キー既定 (読めた先頭だけを公開しない)。2 回目の finish は値を保つ | 照合待ち |
| host: 一時読取の終了 | load の後の `sysconfig_get_int(SYS_MACHINE_CFG, "ppc7450.nap", -1)` で `vfs_read` が 1 回増える | 照合待ち |
| host: 1 回・対象外 | report を 2 回で 1 本、finish の前は 0 本。7455・PC-98 で `nap=1` を読んで `nap=<既定>/n-a` | 照合待ち |
| host: HID0 | 7450・7455 の HID0 の初期値を全 0・全 1 にし、読戻しと無関係ビットを照合。7450 の明示クリアが無いと落ちる | 照合待ち (`ppc_cpu` は別の初期値で SPR の列を照合) |
| NP21/W | machine.cfg なしと `ppc7450.nap=1` の 2 回、どちらもシェル到達。boot.log に `MACHCFG pc98` の行がちょうど 1 本で §3 の例の 1・2 本目と一致 (root を読む前に確定すると 2 本目にならない)。設定の配備は [D1]・[D2] の範囲を確かめる | 照合待ち |
| QEMU 明示 1 | 同じ `ppc7450.nap=1` の ELF (root の manifest に収録) → 7450 は `1/file` と HID0 の nap=1、7400・7410 は `0/n-a` と DOZE | `ppc_configured_nap` |
| QEMU 7400・7410 の既定 | 設定なし → tick が進みシェルに到達、`seed=plat ... nap=0/n-a`、HID0 は DOZE・DPM | `ppc_boot_74xx` |
| QEMU 7450・7455 の既定と明示 0 | 7450 の設定なし・`ppc7450.nap=0` → HID0 の nap が 0・0。7455 は 1。`seed=cpu` | 照合待ち |
| QEMU FS の無い像 | `file=nofs` で既定 | 照合待ち (今は対象の像が無い) |
| 層・容量 | common-compile、check_layers の違反 0、両 arch のビルド、起動像のサイズ検査 | 票の完了の基準 |
| 実機 7450 Quicksilver | 物理操作の承認の後、既定 0 の HID0 読戻し、RSH の後の /host 連続読取の完走。明示 1 の停止の有無は別記 (明示 0・1 も記録) | 照合待ち。持越し台帳に専用の行は無い。台帳 PPC-745X-NAP-ERRATA は 7450 の PowerMac3,5 を故障中とする |
