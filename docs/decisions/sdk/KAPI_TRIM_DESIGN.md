# KAPI の一度限りの整理

> 出所: ~/os32-tmp/run/kapi-inv/ (fable の起草 KAPI.r1、Opus と sol のレビュー、別の Opus の採否 KAPI.adopt、PM の確定)。ユーザー決定は 2026-12-25・26。
> 状態: **実装中 (2026-12-26)** — S1 から。消す 52 本はユーザー決定で確定 (§8)。

読んだ木: main b416d6ea7 (KAPI v115、356 関数、容量 384、kapi_abi 5)。静的に読んだ結果で、ビルドも試験もまだしていない。

## 0. 結論

- 表は **356 → 305 本**。消す 52 本、足す 1 本 (dev_info)。
- 番号は前へ詰める。並びの順は変えない。
- 破断は **1 回だけ**: **KAPI v117・kapi_abi 6**。その前に、破断しない追加を v116 で入れ、呼び手を先に移す。
- 名前の変更はしない。古い版の口を消し、新しい版の口は今の名前のまま残す。
- データ欄を表の頭へ移す。これで、関数の容量を増やしても古いプログラムが動く。
- 段は 8 つ (S1〜S8)。S1〜S5 は破断なし、S6 が破断、S7 が内側の掃除、S8 が受入。

ユーザー決定 (2026-12-25):「25個のやつは削除。割り振りも前に詰めて。HALに接続されているものは維持するが構造的にHALの思想に反するものは提示する。DSPは内容による使うもしれない。エミュの判別をkdebugに移動できない？無理にはしなくても良い」

前提: 前景 1 本・協調切替。両機種で同じ。浮動小数点は足さない。

## 1. 確定の表

### 1-1 消す — ユーザー決定 (25 本)

| 名前 | 理由 | 残る使い手と直し |
|---|---|---|
| fm_startup_sound fm_play_mml snd_bgm_play snd_bgm_stop snd_bgm_is_playing snd_se_play snd_se_play_raw snd_set_master snd_bgm_set_persist snd_focus (10) | 引退済み。何もしない | 診断 audit_test.c、x86/kstr_boundary.c の該当の段を消す |
| v86s_reserved_329 (1) | 予約の欄 | 無し |
| pcm_open pcm_write pcm_status pcm_close pcm_set_volume (5) | 古い PCM の口。今は snd2_stream_* | 無し。カーネルの中の関数 (snd2_v1.c) と、その試験は残す |
| fm_note_on fm_note_off fm_set_tone_num ssg_tone ssg_volume ssg_all_off (6) | 音源の直叩き。今は snd2_chip_* | 診断 audit_test.c の段を消す |
| io_policy_set io_policy_get io_policy_reset (3) | 設定する命令が無い | 無し。試験 input_policy/work.c は中の関数を直に呼ぶ |

### 1-2 消す — ユーザー決定 (27 本、§8)

どれも装置の HAL の口ではない。カーネルの中の同名の関数は、使い手が在れば残す。

| 名前 | 理由 | 直す呼び手 |
|---|---|---|
| kmalloc_total kmalloc_used kmalloc_free paging_enabled (4) | mem_stat が同じ値を持つ。paging_enabled は常に真 | cmd_sys.c、sdk/rust/os32api/src/lib.rs |
| sys_get_mem_kb sys_ram_kb (2) | mem_stat の末尾の新しい 2 欄に移す | cmd_sys.c |
| sys_stat sys_fstat (2) | 大きさが 32 ビットで、欄も足せない。sys_stat64・sys_fstat64 と二重 | §4 の S3・S4 |
| sys_umount (1) | 失敗が分からない。sys_umount_checked と二重 | 無し |
| v86_boot (1) | v86_boot2 の 2 つ目を空にした物と同じ | 無し |
| dev_get_info (1) | セクタ長が無く、欄も足せない。dev_info に替える | cmd_sys.c (cmd_mnt.c は注記だけ) |
| np2_detect np2_get_version np2_get_cpu np2_get_clock np2_check_hostdrv (5) | エミュレータ専用。命令 np2 は kdebug_call の新しい op で同じ表示を出す | cmd_base.c、診断 kout_test.c |
| path_get_drive path_get_cwd path_set_drive path_set_cwd path_parse (5) | 製品に使い手が無い | ppc/pathprob.c を消す |
| sys_get_build_info (1) | ver は sys_ver_info を使う | ppc/infoprob.c の段だけ消す (時刻の段は残す) |
| sys_is_redirected sys_pipe_clear (2) | 使い手が無い | 無し |
| ime_getchar ime_trygetchar ime_switch_dict (3) | 製品は ime_getkey・ime_trygetkey。辞書は 1 本になった | 診断 x86/raw_wait_test.c、fep_meta_test.c、tests/infra/diag_wait.py |

### 1-3 足す・広げる (v116、末尾の追加だけ)

| 物 | 形 |
|---|---|
| `int dev_info(int idx, OS32_DevInfo *out, u32 size)` | 欄: size、type、sect_size、total_sects_lo、total_sects_hi、name[32]。短い方だけ写す。**今持っている値を返すだけ**で、装置へは聞かない。sect_size 0 は「まだ分からない」 |
| MemStat の末尾に ram_kb、phys_top_kb | 口は増えない |
| kdebug_call の op KDEBUG_OP_HOST_EMU | 本体が答える (部品の有無に依らない)。1 = NP21/W で版の文字列を buf に写す、0 = 違う。PowerMac は NOSYS。番号は今の op (1〜4、11、12、15、18、20 と 4 文字の値) と重ねない |

### 1-4 中身だけ直す (口の形は同じ)

| 口 | 直す事 |
|---|---|
| dev_blk_read・dev_blk_write | count > 0 でセクタ長が 0 の時だけ、範囲検査の前に dev_media_check を呼ぶ。count が 0 の時は装置に任せる。まだ mount していない USB メモリでも `dd ud0` が動く。失敗は -1 でなく OS32_ERR_NOTFOUND・INVAL などを返す |
| sys_open | 知らない mode のビットは INVAL |
| snd2_stream_open | SND2_StreamDesc の flags と reserved が 0 でなければ INVAL |

### 1-5 残す

- 上の 52 本以外の 304 本は、名前も引数も変えない。
- 使い手が無くても HAL につながる口は残す: snd2_dsp_* 4 本、surface_* 3 本、v86s_* 4 本、in2 のパッド、gfx2_flip など。
- 似た口が 2 本でも残す物: sys_ls と sys_ls_window (常駐シェルと WM が使う)、pci_get と pci_bind_info (中身が違う)、sys_lseek と sys_lseek64、sys_pipe_get_len (持ち主ごとの id で引く唯一の口)、kbd_*・mouse_* と in2_*。
- v86_gdc_capture は残す。入場の判定とページ表の切替を番号で拾っているため (v86_call.c)。
- HAL の考え方に合わない口の一覧は、HAL の整理の設計で扱う。今回は見せるだけで直さない。これから足すブロックの装置は dev_* だけに出す。

## 2. 番号と配置

### 2-1 規則

- 消した口の行を kapi.json から抜くだけ。並べ替えない。dev_info は最後のまま。
- 新しい番号 = 今の番号 − それより前で消えた本数。例: kdebug_call 10→9、sys_open 67→51、sys_fs_info 348→296、fat_format 355→303、dev_info 356→304。
- 表の形: `magic, version, sbrk_heap_limit, shm_base` (16 B)、関数 305 本、空き `kapi_reserved[79]`。
- データ欄の位置は 0x608 から 0x08 に変わり、以後は動かない。表の大きさは今と同じ 1552 B なので、文字の写し場とスタブの位置は動かない。
- 容量 384 はカーネルの中の数になる。1 頁に収まる間 (スタブは 2 頁目に 8 B ずつ、約 500 本まで) は、ABI を変えずに増やせる。
- データ欄はこれ以上足さない。新しい値は関数で返す。

### 2-2 作り直せば付いて来る所

kapi_generated.c、exec_kapi_init.inc、os32_kapi_generated.h、os32_kapi_slots.h、os32_kapi_shared.h の版の行、kapi_call_generated.h、kapi_generated.rs、sdk/os32_generations.py、sys/dev/hwdev/generated/*、KAPI_SPEC の関数表 (`kapi_sync.py --write-table`)。

### 2-3 手で直す所 (全部)

配置 (S5 で生成の値を見る形にし、S6 では触らない):

| 所 | 今 |
|---|---|
| sys/kern/exec/ring3_str.h | KAPI_FN_TABLE_FIRST 2 の直書き。生成ヘッダへ移す |
| tests/tools/kapi_sync.py | `8 + 4 * index` |
| tools/hostdrv_deploy.py | `8 + 4 * func_capacity`。sdk/os32_generations.py の値を使う |
| tests/gfx/gfx2_draw_abi.py | `slot + 2` |
| tests/support/fixtures/gfx2_draw_abi/slots.c | `8 + 4 * slot` |
| tests/support/fixtures/input_policy/wrapper.c | `(2 + number) * 4` |
| userland/ppc/v89probe.c | `table[2 + …]`、0x608・0x60c |
| tests/system/df_space.py | 番号 348 と 0x578 の照合を消す |
| sys/platform/pc98/legacy/guest.c | 番号の範囲の比較。名前を 1 つずつ比べる |

破断と同じコミット (S6) で直す:

| 所 | 直し |
|---|---|
| sdk/kapi.json | 52 本と、externs の kapi_sys_get_build_info を抜く。version 117、kapi_abi 6、crt_kapi_symbol を os32_kapi_v117 |
| sdk/gen_kapi.py | データ欄を関数の前に出す。位置は 8 |
| sdk/kapi_rust_gen.py | 同じ。idx の注記と OS32_Stat の対応も |
| sys/kapi/kapi_strings.c | SYS_UMOUNT、SYS_STAT、PATH_* の行を消す |
| sys/platform/pc98/legacy/v86_call.c | V86_BOOT の行を消し、V86_DISKTEST の `paths = 1` を保つ |
| sys/kern/exec/legacy_guest_absent.c | V86_BOOT の行を消す |
| sdk/kapi_target_ppc.py | 消した名前と sys_get_build_info の宣言を外す |
| sdk/include/os32/os32_kapi_shared.h | OS32_Stat をカーネルのヘッダ (sys/fs/vfs.h) へ移す。中では sqlite・fep・部品が使い続ける |
| userland/rust/libos32gui/src/cfgro.rs、sdk/crt/crt0_c.c | crt の実名 |
| tools/hwdev_layout.json | 消した名前を一覧から抜く (52 行と OS32_Stat)、dev_info を足す |
| tests/registry.toml | 変異の 0x608・0x60c を 0x8・0xc に |
| tests/tools/kapi_abi.py | 規則を 1 つ足す: データ欄が関数の前に在る時、func_capacity と KernelAPI の大きさが**増える**のは破断と数えない。同じファイルの check_reserve_rule に、減る時は落ちる例を足す |
| docs/KAPI_SPEC.md | 現在の版、§3-4 に上の規則、§4 の表とデータ欄の位置 |

直さない所: 版の数の比較 (cmd_sys.c、hsync.c、*_KAPI_MIN など)。詰めた後も真のままで害が無い。
消した名前が残ってもビルドが落ちない所は kapi_target_ppc.py と hwdev_layout.json。S5 で、名前が kapi.json に在るかを生成器が確かめるようにする。

### 2-4 古い物が断られる道

| 物 | 断る所 | 見える文 |
|---|---|---|
| アプリ | exec_launch.inc → os32x_hdr.c | KAPI ABI generation mismatch |
| 共有ライブラリ | sys/kern/mm/shlib.c | GUI は文字の画面へ落ちる |
| 常駐シェル | kernel_shell_fdd.inc | FATAL: shell.bin: rebuild required。ここで止まる |
| 部品 (.mod・kdebug.bin) | module_image.c、kdebug_module.c | 版の完全一致と、カーネルの像との対 |
| 古い .o・.a | sdk/link_guard.py、crt の実名 | リンクで落ちる |
| 古い hsync | hsync.c | kapi_abi_mismatch、0 files written |

今の os32x_hdr.c はデータ欄の位置を先に見るので、古い物は「KAPI data layout mismatch」と出る。S5 で**世代の比較を先にする**。世代を上げ忘れるとずれた番号で動く事が在るが、検査 kapi_abi が止める。

## 3. 前方互換の表

「整理の後に作ったプログラムが、後から物が足されても作り直さずに動くか」。

| 対象 | 整理の後 | 直す段 |
|---|---|---|
| 口を末尾に足す | 動く。容量を越えて増やしても動く | S6 |
| 新しい口を使うプログラムを古いカーネルに置く | min_api で断る (os32x_hdr.c) | 変えない |
| 大きさを持つ構造体 (MemStat、OS32_FsInfo、OS32_Stat64、OS32_DevInfo、GFX2_Caps など) | 末尾に欄を足せる。短い方だけ写す | 型として KAPI_SPEC に書く |
| 固定の大きさの出力 (MouseInfo、PCI の 40 B、IME_UserEntry、BootImageInfo、HddGeom、KbdDiag、OS32_VerInfo など) | 欄を足さない。要る時は size 付きの新しい口を足す | 文書だけ |
| 一覧 (OS32_LsPacket) | 欄を足さない。日時などが要る時は新しい口を足す | 文書だけ |
| SND2_StreamDesc | 予約の 2 欄を使える。古いプログラムは必ず 0 を渡している | S7 |
| 入力の旗 | 知らないビットは INVAL。gfx2_lock・gfx2_flip・mem_map・in2_acquire・kbd_policy_context_set は検査済み。sys_open だけ足す | S7 |
| 出力の種類 (IN2_Event.type、GUI_EV_*、EXEC_KIND_* など) | プログラムは知らない値を飛ばす | sdk/README に書く |
| 新しい機種 | 無い口は NOSYS か 0。名前でなく能力で聞く | 変えない。機種を聞く口は、使い手が出た時に末尾へ足す |
| 装置の大きさ | dev_info は 64 ビット。dev_blk_* の lba は 32 ビットのまま (512 B で 2 TiB) | S1 |
| 整数の幅 | 32 ビットの CPU だけ、と書く | 文書だけ |
| バイト順 | 公開の構造体は機種の順。OS32X のヘッダは LE | 変えない |

これから足す人の決まり (KAPI_SPEC §3): 出力の構造体は頭に size を置き、呼び手も size を渡す。入力の旗と予約は 0 でなければ断る。世代を上げるのは全部の作り直しと同じ。

## 4. 段

共通の完了条件: 両機種で `make clean` → `make all` (PowerMac は `make ARCH=ppc PLATFORM=powermac all`) が通る。触った検査は os32-touched-checks で引く。KAPI に触る段は kapi_abi と kapi_sync も回す。変異は段ごとに 2 本まで。変異を足したら tests/infra/collection_contract.py の一覧も直す。
S1〜S5 は破断しないので、できた順に main へ入れてよい。1 段は 1 人で 1 日以内。

### S1 足す (v116)
- 触る: sdk/kapi.json、sys/hal/block/dev.[ch] (dev_info の本体、媒体の確かめ)、sys/kapi/kapi_sysinfo.c (MemStat)、sys/kern/module/kdebug_call.c と機種のヘッダ (op)、os32_kapi_shared.h。
- **sys/kapi/kapi_strings.c に SYS_STAT64 を足す。** 今は sys_stat だけが載っていて、sys_stat64 はパスの終端の検査を通らない。同じ形の sys_fs_info・sys_set_mtime・ext2_raw_open・ext2_check_request も足す。S3・S4 はこれが済んでから始める。
- 装置の表は割込みを止めて写し、媒体の確かめはその外で行う。USB の「セクタ長が変わった時は STALE」(usb_blkdev.c) は保つ。
- 変異: dev_info が size を見ずに写す、SYS_STAT64 の行を抜く。

### S2 本体の小さい呼び手を移す
- mem (cmd_sys.c): mem_stat が失敗した時は値を出さず、理由を出す。lib.rs も同じ。
- lsblk (cmd_sys.c) を dev_info へ。
- dd (cmd_mnt.c): ud の断りを外す。dev_info を名前で探し、セクタ長が 0 の時だけ `dev_blk_read(名前, 0, 0, 0)` で媒体を確かめ (STALE は 1 回再試行)、長さを取り直してから確保する。lo は今の loop_status のまま。長さ 0 は断る。
- np2 (cmd_base.c): 「戻り値が 1」の時だけ検出とする。NOSYS は今と同じ「Not NP21/W.」。
- kout_test.c の題材を、新しい op の可変長の出力に替える。
- 変異: dd が長さ 0 のまま進む、np2 が NOSYS を検出と見る。

### S3 stat を移す (導入と更新の道具)
- hsync.c (約 25 か所)、hsync_inventory.inc、hsync_protect.inc、cdinst.c、install.c、install_recover.inc、sys/platform/pc98/install_target.c。
- 試験の偽の表: fixtures/hsync_samesize、fixtures/install_replace、fixtures/stage2.c。
- 大きさを比べる所は、上の語が 0 でない事を先に見て、今の上限 (4 GiB − 1) をそのまま使う。4 GiB を越える物を新しく扱えるようにする作業はしない。
- 変異: 上の語を無視して「同じ大きさ」とする。

### S4 stat を移す (そのほか)
- C: sdk/crt/syscalls.c、userland/lib の asset_loader.c・cfg (cfg_internal.h の関数ポインタ、cfg_backend.c、cfg_init.c、libos32cfg.c)・save_meta.c、cmds の cfg・df・tar・touch、shell の cmd_filer.c・cmd_mnt.c、lz4.c、診断の stat_t・db_v50_test・e2test・fep_meta_test、ppc/dbprob.c。
- Rust: edit_gui/src/lib.rs と doc.rs。
- 試験の偽の表: fixtures/df.c、fixtures/gfx2/editor_close.rs、tests/tools/lz4_command.py。
- 狭い戻り値 (newlib の st_size など) は、上の語が 0 でないか 0x7fffffff を越えたら OVERFLOW。
- 外の apps: edit/sys_file.c を sys_fstat64 に。枝 ext-fix に入れて、本体が指す版を進める。
- 変異: crt の範囲の検査を外す。

### S5 破断の準備 (公開の形は変えない)
- §2-3 の上の表の 9 行。os32x_hdr.c の比較の順。生成器に「名前の一覧が kapi.json に在るか」の検査。
- 消える口だけを試す診断を消す: audit_test.c の音の段、x86/kstr_boundary.c の音の段、x86/raw_wait_test.c の imechar と辞書、fep_meta_test.c、ppc/pathprob.c の全部、infoprob.c の段。
- 登録も一緒に直す: build/ppc-user.mk (pathprob)、tools/guest_acceptance.yaml (audit_test の fmch と mml)、tests/infra/diag_wait.py。kcallback_test は sys_ls を残すので消さない。
- 文字列の境界の試験 (kstr_boundary) は、残る口に題材を替えて続ける。
- 終わりの条件: 消す 52 本の名前を grep して、残りが §2-3 の下の表と生成物と、カーネルの中の同名の関数だけになる事。
- 変異: 世代の比較を外す (世代だけ 5 の像を受け入れて落ちる)。

### S6 破断 (v117・kapi_abi 6) — 1 つのコミット
- §2-3 の下の表の全部。
- コミットの本文に `KAPI-Break:` の行を置く。検査は、動いた口・消えた口・型の欄を 1 つずつ名前で求める。新旧の kapi.json と tests/support/kapi_layout.py の結果から機械で作る。形は `KAPI-Break: KernelAPI.sys_open 番号を前に詰めた`。func_capacity は変えないので書かない。crt_kapi_symbol と OS32_Stat の全欄は書く。
- 検査は**コミットしてから**回す (コミット前の差分には理由の行が無く、必ず落ちる)。
- 直しが要る時は、後ろに直しのコミットを積まず、このコミットを作り直す。検査は 1 コミットずつ比べる。
- 変異: 既に在る `changed_data_offset` を新しい値へ直す。足すのは「容量が減っても通す」の 1 本。

### S7 内側の掃除と、断りを足す (公開の形は変えない)
2 人で分けてよい。音・入出力の方針と、そのほか。
- 消す: io_policy の公開口と設定の検証 (既定の表と io_kapi の残りは使用中)。fm.c・fm_module.c の旧い 6 口のうち中で使われない物。np2sysp.c の 3 関数と機種の口。path_*_user の 2 本と、その自己試験・import (selftest_exec.c、kdebug_imports.def、tramp_user_str.inc)。
- 残す: snd2_v1.c (診断と試験が使う)、path_set_drive (PowerMac の root_boot.c が使う)、IME の部品の表 (fep_body.c)、pipe・redirect の中の関数、vfs_stat。
- 足す: sys_open と SND2_StreamDesc の断り (§1-4)。先に、渡している値を全部の呼び手で確かめる。
- FM・PCM・時計の退役の口と、kdebug の取り込みの番号と数の直し (tools/gen_kdebug_imports.py の STAGE_KINDS) は [HAL_TRIM_DESIGN](HAL_TRIM_DESIGN.md) §1-3 の表が正。
- 消えた行を指す変異を registry.toml から外す。
- 文書: KAPI_SPEC の古い番号の表と版ごとの節を今の形に畳む。os32-kapi-add のスキル、sdk/README、T2H_EXTERNAL_GATE の 4 番の世代 [5,6,4,3]、V3_PLAN の P7、DECISIONS。gui_fallback.c と世代違いの案内の文、tests/support/gui_fallback_host.c。
- 変異: sys_open の知らないビットを通す、SND2 の予約を見ない。

### S8 受入 — §6

## 5. 外のリポジトリ

| 物 | する事 |
|---|---|
| apps (10 本)・game (16 本) | S4 で edit だけ直す。ほかの 25 本は、消す口を使っていない (grep で確認)。S6 の後に `make clean-external` → `make external`。26 本の刻印が [5,6,4,3] である事を見る。T2H_EXTERNAL_GATE の 8 項目は別に残る |
| apps/raster | 配備の対象外。旧い gfx の型は公開ヘッダに残すので、今回は影響しない |
| zsnes | 別のリポジトリ (GPL)。v103 で消えた gfx_init・gfx_present_dirty などを今も使い (os32/screen.c)、今の SDK でも組めない。受入から外す。渡す一覧: os32/files.c (sys_stat)、tests/jit/host.c、tests/video/test_bars.c、screen.c の gfx2 への移行 |

受入の後に、サブモジュールへ出せる候補を PM が示す。基準は「KAPI と SDK だけに依り、sys/ のヘッダとソースを使わない」。

## 6. 受入

PC-98 (NP21/W) と PowerMac で同じ手順を、利用者の入口から行う。途中の版は実機に入れない。

1. **基本**: 起動、`ver` で v117。文字のシェルで ls・cp・mv・df・stat・mem・lsblk・mount・umount・fsck -n・`ls | more`・`> ファイル`・ime・np2・tar・touch。
2. **USB と dd**: 起動してから 1 度も mount していない USB メモリに `dd ud0 lba=0 count=1`。媒体なしの時は断る。hd0・cd0・lo0 も。
3. **GUI**: 起動、ファイラ、エディタ (開く・保存)、端末、Settings、About、mucom play、全画面と戻り。
4. **導入と更新**: FD (PC-98)・HDD・CD からの起動。hdprep、cdinst、cdinst -u。LAN で hsync を 2 回 (2 回目は copied=0)。hsync の中断と再開。
5. **混ざった時の断り**: 前の版のアプリ、世代だけ 5 に書き換えたアプリ、前の版の共有ライブラリ・部品・kdebug.bin・常駐シェルを、1 つずつ混ぜる。それぞれ §2-4 の文で断られ、ほかは動く事。前の版の .o は、リンクで断られる事。
6. **前方互換 (この整理の中心)**: 試しの枝で、末尾に 1 本足して容量を 400 にしたカーネルと部品だけを作る (main に入れない)。v117 のシェル・GUI・共有ライブラリ・アプリを**作り直さずに**載せ、1 と 3 が動く事。逆に、足した口を使うアプリを v117 のカーネルに置くと「required KAPI version is newer than kernel」で断られる事。検査 kapi_abi がこの枝を破断と言わない事。
7. **機種だけの物**: PC-98 は v86 -t・v86 の曲・v86 -g の両方・kbdstat、KDEBUG が 0 と 1 の両方で np2。PowerMac は np2 が「Not NP21/W.」。
8. **外**: 26 本の起動と終了。

## 7. 実機 (Ra266) と PowerMac の HDD

全部の受入が通った後に、1 回だけ入れ替える。実機に書く前に、PM が手順をユーザーに示す (ROLES §6)。

**してはいけない事**: `hsync boot` だけ、または /boot だけを写して再起動する。新しいカーネルが古いシェルを断り、起動が止まる。

手順は docs/REALHW_FORMAT_UPDATE.md §2 のまま。要点:
1. 戻す物を揃える: 今の版の一式と、起動を確かめた救済の媒体 (PC-98 は FD、PowerMac は CD)。
2. 古い OS のまま `hsync -n boot` が kapi_abi_mismatch で断る事を見る (何も書かない)。
3. 古い**シェルの cp** で、/boot の全部、/sys/shell.bin、/sys/lib/libos32gui.shlib を写す。1 本でも失敗したら再起動しない。全部済んだら sync して再起動。
4. `ver` を見てから、**/host の新しい hsync** で全体、続けて sys。ディスクの hsync はまだ古いので使わない。
5. もう 1 回、ディスクの新しい hsync で copied=0 を見て、再起動。

機種の違い:
- PC-98 は `sfs run cp …`・`sfs run /host/sbin/hsync.bin …`。PowerMac は LAN の /host が起動の時から見えるので `sfs run` を付けない。カーネルは /boot/vmkernel.elf。
- PowerMac の古い hsync は「CD 起動 → cdinst (HDD を作り直す)」と案内する (hsync.c)。この案内に従わず、上の手順を使う。CD からの `hsync --root` は無いので、失敗した時の戻しは CD の cdinst になり、**起動区画の中身は消える**。先に /home と /data を LAN へ写す。
- PowerMac でこの手順が通るかは未確認。Ra266 も「kapi_abi だけが変わる更新」の予行の記録が無い。**両機種ともエミュレータで、前の版の HDD から通しで予行する**。3 の途中で止めた時の戻しも試す。予行が通らない機種には入れない。

## 8. ユーザーの確認

§1-2 の 27 本も、§1-1 の 25 本と一緒に消す (ユーザー 2026-12-26「OK」)。画面に見える変化は `mem` の「Paging」の行が無くなる事だけ。

## 9. 世代と版

| | 今 | S1 の後 | S6 の後 |
|---|---|---|---|
| KAPI の版 | 115 | 116 | **117** |
| kapi_abi | 5 | 5 | **6** |
| os32x_format・memory_layout・shlib_protocol | 5・4・3 | 同じ | 同じ |
| crt の実名 | os32_kapi_v89 | 同じ | os32_kapi_v117 |
| 関数の数 | 356 | 357 | **305** |

整理の途中で別の作業が口を足した時は、版の数をその分ずらす。破断が 1 回である事は変えない。
