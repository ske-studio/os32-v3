# レスキューブート (起動の途中で止まった時・カーネルが壊れた時に、RAM の根で起動する)

> 状態: **確定・段 1〜3 と `reboot rescue` を実装済み** (2026-12-30、main d5161a4)。実機は Ra266 と PowerMac G4 で `reboot rescue` の往復だけ合格 (§9)。残りは §12。設計は fable の起草 → Opus と sol のレビュー → 別の Opus の採否 (U86)。ユーザーの決定は DECISIONS U174。

## 1. 何を作るか
- 両機種とも `/boot/rescue.img` を 1 本置く。中身は「カーネル + 圧縮した根」。起動ローダーが丸ごとメモリへ読み、カーネルは根を RAM (`rd0`、読み取り専用の ISO9660) に置いて起動する。PowerMac の CD・LAN 起動と同じ形。
- 救済に入るのは次の 2 つだけ。
  1. **印が残っている**: 前の起動が、印を書いてから (`/` を付け、機種の設定を読んだ直後) シェルの直前までの間で止まり、人が電源を入れ直した (リセットも同じ)。または `reboot rescue` を打った。
  2. **普段のカーネルが無い・検査で落ちた**。
- 作らない物 (ユーザーの決定): 自動の再起動、見張り、SHIFT・OF の `rescue`・bootargs、印を書く前に止まる場合の手当て、救済が起動しない時の手当て。救済が駄目なら今と同じエラー表示で止まる。
- 前提: 前景 1 本・協調切替。前の版との互換は考えない。救済による KAPI の追加は無い。新しい検査は足さない。

## 2. 起動の流れ
```
ローダー: 区画 → ext2 の SB を読む → 印は立っているか
  立っていない → 普段のカーネルを読む・検査 → 良ければ起動
                                         └ 駄目なら救済へ (1 回だけ)
  立っている   → 救済へ
救済: /boot/rescue.img を読む・検査 → 良ければ起動、駄目ならエラー表示で停止
```
| | PC-98 | PowerMac |
|---|---|---|
| 普段のカーネル | `/boot/vmkernel.lz4` | ext2 の `/boot/vmkernel.elf`、無ければ HFS の `PRODUCT.ELF` (**今の順のまま**) |
| 「駄目」とは | 無い・読めない・VK32 の検査 (全体 CRC を含む) で落ちた | ext2 の読取りの失敗、ELF の形の検査で落ちた、HFS でも開けない・落ちた。本体の CRC は今も見ていない |
| 救済の中身 | `vmkernel.lz4` そのまま + 記録 16 B + 圧縮した根 | 媒体用の `PPCKERN.ELF` そのまま |

PowerMac で `vmkernel.elf` が無いだけなら救済へ行かない。入れ直した直後の HDD はこの状態で、HFS から上がるのが普通だから。OF がディスク全体を開けない機械は今と同じく HFS から上がり、救済は使えない (of_loader.c)。

## 3. 段 1: 救済の一式
### 3-1 ファイルの形 (PC-98)
`[vmkernel.lz4 の全バイト][記録 16 B][LZ4 の根]`。記録は PowerMac の根の記録と同じ並び (リトルエンディアンの 4 語): 像の CRC (PC-98 では見ない)、展開後の CRC32、圧縮長、展開後の長さ。カーネルの部分が 1 バイトも変わらないので、部品 (.mod) との組はそのまま合う (sys/platform/pc98/module_pair.c)。全長は 1 MiB (`MEM_BOOT_STAGING_SIZE`、memmap.h) まで。超えたら道具が止める。

### 3-2 根の中身
| | PC-98 | PowerMac |
|---|---|---|
| 元 | 起動 FD の集合 (tools/mkpkg.py の `fd_plan`) | 今の CD の根 (build/targets/ppc-powermac.mk) |
| 引く | `/LOADER.BIN`・`/VMKRNL.LZ4`・`/sys/boot_hdd.bin`・`/sys/loader_h.bin`・`/etc/profile` | なし |
| 足す | `/sbin/fsck.bin`・`/sys/licenses/utils.lz4` | `/sbin/hsync.bin` |
| 替える | `/etc/netcd.cfg` → `SFS_LAN=1` の 1 行 (新しい assets/rescue-netcd.cfg) | なし (LAN は既定で有効、ppc_kernel.c) |
- できあがり (PC-98): `/sys/shell.bin`・`/sys/unicode.bin`、`/boot` の atapi・kcg・v86・e82557・lgy98・cirrus の各 .mod、`/sbin` の install・cdinst・hsync・fdisk・fsck、`/bin` の less・grep・hexdump・lz4・cfg、設定の初期値、許諾文。`/tmp` は空のディレクトリ。
- `/etc/system.cfg` は入れない (無ければ CUI で起動)。共有ライブラリも入れない (この集合は使わない)。
- LAN の設定を `system.cfg` に置かない。置くと、NIC が無い時にシリアルの `sfs run` まで断られる (sys/fs/serialfs/sfs_session_fg.c)。
- 名前は FD と同じ 8.3 (今の `fd.rename` を通った後の名前)。

### 3-3 PC-98 のローダー (boot/)
- `ext2_mini.c` の `ext2m_init`: 読んだ SB の 136 バイト目の 4 バイトを控える。読込みは増えない。
- `boot_main.c`: 「探す → 読む → `vk32_boot`」() を `load_kernel(道, 救済か)` にまとめ、普段 → 救済の順に最大 2 回呼ぶ。区画と ext2 が駄目な時は今のまま止まる。
- 救済の時だけ、`vk32_boot` に渡す長さをファイル長でなく VK32 の `image_size` 欄 (`VK32_OFF_IMAGE_SIZE(1)`、ファイル長以下である事を先に見る) にする。`vk32_boot` は変えない。
- 成功したら `bootinfo_set_image(crc, image_size)` の後に、起動情報の 0x3C (bootinfo_wire.h の予約欄) へ記録の番地 (集積域 + `image_size`) を書く。普段と FD は 0 のまま (域は実モードで 0 に埋まる)。写しの `boot_defs.h` に欄の名前を足す。
- 救済へ行く時に `Rescue boot` を 1 行出す。FD のローダーと IPL は変えない。
- 画面の行 (先頭が 0): 普段・救済の状態は 3・8、VK32 の検査の理由と `size`・`A20` は 5・10 なので、両方の理由が残る。4 は最後の戻り値、6 は超えた長さ (共通)、7 は `Rescue boot`。救済の像の長さの欄が合わない時だけは、理由の文が出ない。

### 3-4 PC-98 のカーネル
| ファイル | する事 |
|---|---|
| bootinfo_wire.h・bootinfo_native.h・bootinfo_check.c | 0x3C を `rescue_root` にする。`img_valid` で、値が集積域 + `img_size` と一致した時だけ採る |
| platform_memory_desc.h | `platform_boot_staging_in_use()` を「`rescue_root` が在る」にする。予約は今ある道が取る (sys/kern/mm/memory_boot.c) |
| boot_names.c | `{"rd", VFS_NAME_DIGIT_PREFIX, VFS_DEV_RAM, 0, 4}` を足す (PowerMac の root_boot.c と同じ) |
| boot.c の `pc98_boot_dev_fs` | `boot_root_fs_init()` を呼び、kernel.c の `platform_boot_root_ready` にある iso9660 の登録を消す (二重の登録は失敗する、vfs.c) |
| kernel.c の `platform_boot_devices` の最後 | `rescue_root` が在れば、根を展開 → `boot_root_start` → 集積域 256 ページを返す。無ければ今の `vfs_mount`。失敗は今の `root mount failed` で止まる |
- 展開は共通にする: `pm_root_image` (sys/platform/powermac/root_image.c) の「ページを上から取る → LZ4 → 長さと CRC」を sys/kern/init/boot_root.c の `boot_root_unpack(記録, 圧縮データ, 上限, out)` へ移す。PowerMac 側に残すのは番地を渡す所と `boot_common_set` だけ。PC-98 の `ver` は普段と同じカーネルの CRC を出す。
- `boot_root.c`・`ram_ro.c`・`ramfs.c` を build/platform/powermac.mk から build/sources/common.mk の両機種の組へ移す。
- 部品の読込み (根の後) と `/hdN` のマウント (kernel_mount_children.h) は今のコードのまま通る。`/hdN` が載らなくても起動は続く。

### 3-5 PowerMac のローダー (sys/platform/powermac/)
- `of_loader_ext2.c` の `ext2_load`: 引数にファイル名と「印を返す所」を足す。SB を読んだ後に 136 バイト目を見る。
- `of_loader.c` の `powermac_boot`: 「ext2 → 無ければ HFS → `load_image`」を 1 回分にまとめ、失敗したら確保 (`release_image`・`src`) を返して、救済を 1 回だけ試す。ディスク全体 (`:0`) は決まるまで開いておく。
- 救済は `load_image(&src, mmu, 0, &im)` (LOAD 2 本) で読み、CD と同じ引渡しなし (`handoff=0`、長さ 0) で跳ぶ。`OS32 HDD loader: rescue boot: <理由>` を 1 行出す。
- カーネルは変えない。媒体用の像は `PM_INSTALL_MEDIA` で必ず中の根から上がる (ide_tree.c、ppc_kernel.c)。

### 3-6 シェルの案内 (両機種で同じ)
`userland/shell/ui.c` の `if (startup_notice)` の所で、`vfs_devname("/")` が `rd0` なら 1 行出す。rshell にも同じ文が届く。PowerMac の CD・LAN 起動でも同じ文になる。
> `Rescue system: / is in memory, the hard disk is under /hdN. Type "reboot" to start from the hard disk.`

### 3-7 作る・配る
- `tools/mkroot_image.py`: 今ある `--plan --fd` の道に `--rescue` を足し、§3-2 の引く・足す・替えると空の `/tmp` を当てる。一覧は build/packages.yaml の新しい `rescue:` に書く。`tools/mkrescue.py` (新規、約 40 行): `vmkernel.lz4` と ISO から `build/out/rescue.img` を作る。LZ4 は HC 12。
- `build/core.yaml`: `/boot/rescue.img` を 1 行 (`tags: [core]`、pc98 は `build/out/rescue.img`、powermac は `{out}/PPCKERN.ELF`)。これで CD の MINIMAL・HostDrv・NHD に入る。`fd.exclude` に理由つきで足す。cdinst は変えない。
- make: `rescue.img` は `FDD_IMAGE_DEPS` と同じ物に依存させ、`all`・`packages`・deploy の各規則から引く。
- `userland/system/hsync.c`: `hsync rescue` = `/host/boot` のうち `rescue.img` だけを同期する。普通の `hsync`・`hsync boot` は `/boot/rescue.img` を飛ばす。見分けは名前 1 つの関数にし、一覧を取る `ls_cb` と空きの計算 `volume_room` の 2 か所で使う。書き方・検査・`--root /hdN` は今の道のまま。元に無ければエラーで終わる。

## 4. 段 2: 印
| 時点 | する事 | 場所 |
|---|---|---|
| 形 | SB の 136〜139 バイト目 (`s_last_mounted` の先頭)。立つ = 決めた 4 バイト (リトルエンディアンの 0x55435352、`RSCU`)、下りる = 0。値が完全に一致した時だけ「立っている」。定義は 1 つのヘッダに置き、両ローダーと共有する | ext2.h・boot_defs.h |
| 書き方 | `ext2_super_update` に種類を 1 つ足す (SB の 1 セクタを読み直し、1 欄を変えて書く) | sys/fs/ext2/ext2_super.c |
| **立てる** | 根が ext2 で、`/boot/rescue.img` が在る時だけ。書いた直後に、`platform_ide_flush` を 1 回 (IDENTIFY で FLUSH CACHE の対応を確かめてから送る口。失敗は無視)。対応の無い HDD に送ると BSY のまま戻らない (NP21/W で起動が止まった)。電源を切っても残すために要る: ext2 の同期は HDD に flush を送らない (vfs.c) | kernel_start.c の `machcfg_load_root()` の直後。新しい sys/kern/init/boot_mark.c の `boot_mark_set()` |
| **外す 1** | シェルの直前。CUI は ui.c の前 (`#ifndef SHELL_AS_APP` の中、`remote` の判定の外)。GUI は `composite_full` の後・`gserial::open` の前 (userland/gshell/src/lib.rs) | 内部の表の `boot_settled()` |
| **外す 2** | ext2 をマウントした時に立っていたら 0 にし、`[boot] the last start from the hard disk did not finish` をログに 1 行。理由は見分けないので、`reboot rescue` で入った時も出る | `ext2_mount` の最後 (ext2_super.c) |
| `reboot` | `boot_mark_set` が `sys_register_reboot` (sys/kern/sys.c) に登録した 1 本で外す。予約 fsck の後の再起動、profile の中の `reboot` もこれで済む | boot_mark.c |
| `reboot rescue` | 印を立て直して再起動する。`/boot/rescue.img` が無い・根が ext2 でない時は断る | boot_mark.c の `boot_rescue()` |
- **表**: sys/kern/exec/shell_service.h の `ShellService` の末尾に `void (*boot_settled)(void)` を足し、版 3→4・大きさ 36→40。公開の KAPI ではない。gshell は ffi.rs の構造体も合わせる。CUI は `__os32_aux` (sdk/crt/crt0_c.c) から印と版を見て呼ぶ。`shell --fsck` と `sh.bin` は呼ばない。
- 2 回目以降や、立てていない時の `boot_settled()` は何もしない。
- 内部の表の末尾の `int (*boot_rescue)(void)` で版 4→5・大きさ 40→44。ローダーは印を見るだけなので変えない。

| 場合 | 次の起動 |
|---|---|
| シェルまで上がった後の電源断・リセット・`reboot` | 普通 |
| 部品・表示・profile・GUI の準備の途中で止まり、電源を入れ直した | 救済 |
| 健全なのに起動の途中で電源を切った | 救済が 1 回余分。`reboot` で普通 |
| `reboot rescue` | 救済 |
| 救済・FD・CD で上がり、HDD が載った | 普通 |
| 救済で HDD が載らない | また救済。`fsck hdN` の後は、マウントするか、もう 1 回救済を通れば普通に戻る |
| 救済の像が起動しない | 印が残り、救済を試し続ける。起動フロッピーか CD から戻す |
| `rescue.img` が無い機械 | 印を立てないので今と同じ |

## 5. 段 3: `.old` をやめる
控えは廃止済み。前の版が残した `/boot/vmkernel.old` は手で消す。起動 CRC の記録は部品の照合と `ver` に要るので残す。

## 6. 大きさ
手元の int-1229i (572ff3b4d) の成果物から計算。ISO の管理部と LZ4 の道具の差があるので、決定値ではない。
| | 値 | 上限と余り |
|---|---|---|
| PC-98 `rescue.img` | カーネル 511,532 + 根 約 378,200 = **約 890 KB** | 1,048,576 B。余り約 159 KB |
| PC-98 展開後の根 | 約 750 KB | 救済の時だけの RAM。展開中は集積域 1 MiB も要る |
| PowerMac `rescue.img` | **約 1.74 MB** (今 1,704,756)。圧縮した根は 567,491 → 604,745 B | 根の枠 1,048,576 B |
| PC-98 第二段 | 今 6,996 B。足す分 約 250〜400 B (見積もり) | 8,192 B。余り 1,196 B |
| PowerMac ローダー | 今 メモリ上 22,768 B。足す分 約 0.5 KB (見積もり) | 64 KiB |
| PC-98 カーネル | 圧縮後 約 +3〜5 KB (見積もり、段 1)、+0.5 KB (段 2) | 2HD の空きは int-1229i で 134,144 B。main のまま作って足りなければ予備を使う (ユーザーの決定) |
| 書く量 (足す・直す) | 段 1 約 450 行、段 2 約 130 行、段 3 はほぼ削除 | |

カーネルが配布の上限 638 KiB まで育つと、根に残るのは約 386 KiB で今の根がぎりぎり。その時に根を絞る。

## 7. 救える・救えない
| 壊れた所 | 結果 |
|---|---|
| 普段のカーネルが無い・壊れている | ○ その回で救済 |
| 印を書いた後〜シェルの前で止まる | ○ 電源を入れ直すと救済 |
| 印を書く前に止まる (`/` を付ける・機種の設定を読む途中を含む)、ext2 が載らない | ✗ 手当てしない。起動 FD・CD を使う |
| シェルが上がった後の異常 | ✗ 対象外 |
| 起動ローダーの故障、`rescue.img` を読めない | ✗ 対象外 (物理破損) |

## 8. 利用者の操作 (両機種で同じ。docs/manpages/hsync.1 と 03_disk.md に書く)
- **救済の更新**: `hsync boot` → `reboot` → `hsync` → `hsync sys` → `reboot` → 使って確かめる → `hsync rescue`。救済は 1 本で閉じているので、HDD の版と揃っていなくてよい。初めて入れる時は `hsync rescue` を先に打つ。救済で上がっている時は `hsync --root /hdN rescue`。
- **救済で上がったら**: LAN の rshell がつながる (PC-98 で NIC が無ければシリアル)。
  - 普通に戻す: `reboot`
  - 入れ直す: `sfs run hsync --root /hdN --verify`。`/usr` が別区画なら先に `mount /hdN/usr DEV ext2`
  - 直す: `fsck /hdN` (載っていなければ `fsck hdN`、遠隔は `-p`)
  - 作り直す: `cdinst` (CD が要る)。`install` と `install --stage2` は救済からは使えない
- 救済の `/etc` には書けない。直すのは `/hdN/etc`、作業は `/tmp`。

## 9. 既にある機械
- PC-98: ローダーは `install --stage2 hd0 write` で 1 回入れ替える (HDD 起動・遠隔でできる。実機は個別承認)。段 1 の版が印も読むので、段 2 では入れ替えない。**順は、ローダー → `hsync rescue` → 段 2 のカーネル**。 Ra266 はこの順で済み、2026-12-30 (d5161a4) に `reboot rescue` → 救済 → `reboot` → 普段の起動を確かめた。起動の途中で切った回から救済に入る流れは、実機では未確認。
- PowerMac G4: ローダーは HFS にあり、`install --stage2 hdN write FILE` で HDD 起動のまま入れ替える (実機は個別承認。`update` は救済の媒体から使う)。2026-12-30 (51f64a2) に `reboot rescue` → 救済 (根は `rd0`、LAN の rshell) → `reboot` → 普段の起動を確かめた (docs/tasks/ppc/G4_PROCEDURE.md)。起動の途中で切った回から救済に入る流れは、実機では未確認。

## 10. 今ある検査で合わせる物
足す検査は無し。段 1: `hdd_staging`・`stage2` (第二段の大きさと分岐)、`ppc_of_loader` (変異の置換元も)、`ppc_install_media` の `CD_FILES` (hsync が増える)、memory_boot を代役で組む検査、媒体・配備の目録、`hsync_space`。段 2: `ShellService` の代役 (tests/support/fixtures/gfx2・input_policy・ppc_link)、`fsck_root_gate`。回す検査はスキル os32-touched-checks で引く。起動の途中でゲストを止める検査が同じディスクを使い回していれば、次が救済になるので像を戻す。

## 11. 見る項目
| 段 | NP21/W と QEMU (同じ手順) | 実機 |
|---|---|---|
| 1 | `hsync rescue` → 普段のカーネルを改名 → `reboot` → 救済・案内の 1 行・`/hdN`・LAN の rshell → 戻して `reboot` → 普通。普段のカーネルの 1 バイトを壊す (QEMU は ELF の頭)。普通の `hsync` が救済ファイルを触らない。NP21/W はメモリ 8 MB でも。QEMU は `vmkernel.elf` が無い時に HFS から上がる事 | Ra266: 第二段の入れ替え、BIOS で約 0.9 MB を読む時間、救済で 82557 の rshell |
| 2 | `/etc/profile` で止める → 電源の入れ直し → 救済 → `reboot` → 普通。予約 fsck の後と GUI=1 の後が普通に上がる | Ra266: 起動の途中で**電源を切って**印が残る事 |
| 3 | `hsync boot` が `.old` を作らずに置き換える | — |
| 両方の故障 | 普段の像と救済の像の両方を壊し、理由が 2 つとも画面に残る (PC-98。NP21/W で合格、2026-12-30) | — |

## 12. 未確認
- 実機で、起動の途中で電源が切れた回から救済に入る流れ。
- 8 MB の PC-98 で根の展開・シェル・fsck が足りるか。
- PC-98 の `cdinst` が根 `rd0` から最後まで通るか。
- e2fsprogs の修復と外部の Linux のマウントが 136 バイト目を変えるか (変わっても普通の起動になるだけ)。
- 実機の HDD が FLUSH CACHE を受けるか。
