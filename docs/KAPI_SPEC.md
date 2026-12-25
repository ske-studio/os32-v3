# KernelAPI v116 仕様書

外部プログラム (OS32X) がカーネル機能を利用するためのAPIテーブル仕様。

---

## §1 概要

| 項目 | 値 |
|------|------|
| バイナリ形式 | OS32X (ヘッダ v5 = 64 バイト + フラットバイナリ。§4-0) |
| ヘッダマジック | 0x4F533332 ('OS32') |
| KAPIテーブルアドレス | 動的算出 (KHEAP_BASE + KHEAP_SIZE) |
| KAPIマジック | 0x4B415049 ('KAPI') |
| プログラムロード先 | 0x80100000 (shlib 0x80000000、常駐 shell 0x400000) |
| 最大プログラムサイズ | 仮想配置で決まる: image・BSS・libc の初期域は 0x80100000 から、exec_heap の予約起点 0x88000000 の手前まで (配置と検査は [09_exec.md](09_exec.md)「Ring3 の USER 写像」) |
| プログラム専用ヒープ | exec_heap 0x88000000〜 (既定 64KB だけ map、`mem_map` で伸長) と libc の sbrk |
| プログラム専用スタック | 0x90000000 の直下に可変量 (既定 256KiB、OS32X ヘッダの `stack_size`)、その下に guard 1 ページ |
| 現在のバージョン | **116** |
| 合計エントリ数 | **388** (ヘッダ 2 + 関数表の容量 384 (うち定義済み 357 (うち予約 1)・空き 27) + データフィールド 2)。データ欄は **0x608 に固定** (§4-0) |

---

## §2 呼び出し規約

| 対象 | コンパイルフラグ | 規約 |
|------|--------|------|
| カーネル本体 | `gcc -m32` | System V i386 ABI (スタック渡し) |
| KernelAPIラッパー | `__attribute__((cdecl))` または通常 | cdecl/System V |
| 外部プログラム | `gcc -m32 -ffreestanding` | System V i386 ABI |

固定引数の内部表現は `sys/include/kapi_call.h` の values とし、x86 の引数位置・cdecl 呼出しは arch が扱う。公開の番号・配置・cdecl・int 0x80 と生成される `kapi_argsize` は不変。汎用経路の未 map 引数域は checked copy の失敗による FAULT kill となり、#PF ログを出さない。実行側の契約は [09_exec.md](09_exec.md) を参照。

外部プログラムの `main` は `void main(int argc, char **argv, KernelAPI *api)` のシグネチャを持ちます。crt0 が argc/argv と共に api ポインタを渡します。

---

## §3 ビルド手順

```bash
# 一括ビルド (Makefile利用)
make programs
```
外部プログラムは `userland/` 以下 (標準アプリなら `apps/`) に `.c` を置き、`make programs` / `make apps` を実行することで、`crt0.asm` や `libos32` (newlib-nanoラッパー) とともにリンクされ、`mkos32x.py` によってヘッダが付与された `.bin` が生成されます。

### §3-1 KernelAPI 関数の追加手順

**`sdk/kapi.json` が唯一の情報源 (SSOT)。** 構造体・ラッパー・初期化コード・Rust
バインディングはすべてここから生成されるので、生成物を直接編集してはならない。

> この節が手順の正典。CLAUDE.md / DEVELOPMENT.md / POLICY_DEV.md と
> スキル `.claude/skills/os32-kapi-add` はここを指すだけで、手順本文を持たない。
>
> 口の後ろの機能をカーネルに常駐させるか部品にするかは、追加の前に設計で判断する ([POLICY_DEV](POLICY_DEV.md) §1「KAPI の機能を足すときは、カーネルに常駐させるか部品にするかを設計で判断する」)。

1. `sdk/kapi.json` の `api` 配列の**末尾**にエントリを追加する。
   既存スロットの並べ替え・削除は**禁止** (ビルド済みバイナリの ABI が壊れる)。
   末尾追加規則の例外案は §3-4 の承認済み破断に限る。KAPI 版上げ・ABI 世代更新・コミット本文の理由行を同じ公開差分に結び付ける。この例外は CONSTRAINTS の [ABI] に明記した (ユーザー決定 2026-11-26「例外を書く」)。「承認」はその破断をユーザーが決めた事を指す。
   必要なヘッダは同ファイルの `includes` に、プロトタイプは `externs` に追加する。
   - `target` — 実体の関数名がエントリ名と異なる場合に指定
   - `body` — ラッパー本体をインラインで書く場合に指定
   - `out` — **非 const のポインタ引数があるときは必須** (書式は §3-3)。
     書き忘れは [生成器](../sdk/gen_kapi.py) が拒否する。[生成定義と仕様の同期](../tests/registry.toml) は `python3 -B -m tests.infra.ci run --check kapi_sync` で照合する。
2. `sdk/kapi.json` の `"version"` と `sdk/include/os32/os32_kapi_shared.h` の
   `KAPI_VERSION` を**両方**インクリメントする (一致必須)。関数を足さず、公開ヘッダに型・欄・定数だけを
   足す時も同じ。**足すのと同じコミットで上げる** (検査 `kapi_abi` は 1 コミットずつ比べる)。
3. 再生成して差分が意図した追加のみであることを確認する:
   ```bash
   python3 sdk/gen_kapi.py && python3 sdk/kapi_rust_gen.py
   python3 -B tests/tools/kapi_sync.py --write-table
   git diff --stat
   ```
   生成対象: `sdk/include/os32/os32_kapi_generated.h` / `sdk/include/os32/os32_kapi_slots.h`
   (`KAPI_SLOT_<NAME>` = `int 0x80` のスロット番号。型に依存しないので crt0 非依存の
   自己完結テストからも include できる) / `sys/kapi/kapi_generated.c` /
   `sys/kern/exec/exec_kapi_init.inc` / `sdk/rust/os32api/src/kapi_generated.rs`。
   登録検査 `kapi_sync` が生成物と kapi.json の一致を検査する。
4. カーネル側に実体を実装する。
5. §3-5 の生成差分と §1 の版・件数を確認し、新APIに依存するプログラムの
   `build/app.conf` の要求バージョンを引き上げる。
6. [ABI] に従い `make clean` → `make all` を実行する。変更した API の試験と
   `python3 -B -m tests.infra.ci lint` を行い、担当別の検査は
   [ROLES.md](tasks/agents/ROLES.md) §0「検査」に従う。外部 apps/game の再構築は
   H-7 の再開条件 (票 T2H_EXTERNAL_GATE) に従い、再開決定後に行う。

値を持つフィールド (関数ポインタでないもの) は `data_fields` に追加する。
ジェネレータは `kapi-><field> = 0;` を出力するだけなので、実際の値は
`sys/kern/exec/exec.c` の `exec_init()` (または `exec_run()`) で代入すること。

### §3-2 版番号の予約 (未実装の追加を先取りで調停)

KAPI は append-only で版番号は単調増加。複数の計画が独立に「次版」を想定すると
版番号だけが衝突する (関数スロットは末尾追記なので実体は衝突しない)。実装着手時に
迷わないよう、**予約を下表で一元管理する。ここが版番号割り当ての正典。**

表中のスロット番号とオフセットは各版の導入時点の記録。現行配置は §3-5 の関数表を参照する。

| 版 | 状態 | 追加内容 | 出典 |
|---|---|---|---|
| v40 | **実装済み** | GUI HAL 枠 `gfx_screen_info` / `gfx_hw_fill_rect` / `gfx_hw_blit` ほか | 本書 §4 |
| v42 | **実装済み (2026-09-06)** | GUI v1.1: `gui_call` / `gui_register` / `gfx_stats` / `gfx_lease_palette` / `sys_switch_shell` / `kbd_dropped_count` / `kbd_trygetrawkey` (レビュー ⑥) / `ime_feed_key` / `ime_set_render` (W2)。開発中は v41 と呼んでいたが、ime_* の追記を機に main マージ前に **v42 として確定** (2026-09-06 ユーザー承諾)。v41 の成果物は存在しない (main 未リリース) | archive/gui_v11/TASK_K1 (アーカイブ: `docs/archive/gui_v11/TASK_K1_gui_call.md`) |
| v43 | **欠番** (Host Services に予約していたが v44〜v50 が先に実装された。使わない) | — | `docs/archive/network/TASK_N0.md` §1 |
| v44 | **実装済み (2026-09-11、K5b-K)** | GUI v1.3 K5: アプリ 4 本の同時実行 (契約 T2a、GetMessage 方式) `exec_start` / `exec_resume` / `exec_park` / `exec_kill` / `exec_app_state` と、フォーカス追従の音の排他 `snd_focus`。owner 1 (シェル帯) 専用。カウンタはカーネルシンボル (KAPI にしない)。v43 はネットワークに予約済みなので**飛ばした** | archive/gui_v13/TASK_K5_multiapp.md §D8 (アーカイブ: `docs/archive/gui_v13/TASK_K5_multiapp.md`)、TASK_K5B_kernel (アーカイブ: `docs/archive/gui_v13/TASK_K5B_kernel.md`) |
| v45 | **実装済み (2026-09-11、K5c)** | GUI v1.3 K5: `exec_abort_clear` — CTRL+STOP の宛先を**フォーカス窓のアプリ**にする (契約 T6、決裁 A1)。IRQ1 は走っているアプリにしか要求を立てられないので、WM が本人の要求を降ろしてからフォーカス窓の ID を `exec_kill` する。owner 1 (シェル帯) 専用 | archive/gui_v13/TASK_K5B_gshell.md §決裁 (アーカイブ: `docs/archive/gui_v13/TASK_K5B_gshell.md`) |
| v46 | **実装済み (2026-09-12、K6C)** | GUI v1.3 K6C: console シンク `con_sink_read` / `con_sink_stat` — GUI モード中のカーネル出力をリングに溜め、端末アプリ (外部) が吸う。読み手は 1 本 (owner 回収)。同じ追記で `sys_ram_kb` (K6-RAM 決裁 (2): 起動時に登録した実 RAM の合計 KB) も足した | `docs/archive/gui_v13/TASK_K6C_console.md`、`docs/archive/gui_v13/TASK_K6_ram_ceiling.md` |
| v47 | **実装済み (2026-09-12、K7-K)** | GUI v1.3 K7 入力統合: `kbd_inject` (con_sink の読み手専用、UTF-8 を 256B の注入リングへ) / `kbd_inject_pending` (未読バイト数、誰でも可)。GUI 中の `kbd_getchar` / `kbd_getkey` は第 2 の park 点 (`APP_STATE_WAIT_KEY`) になり、`exec_resume` が注入リングから 1 バイトを EAX に入れる。同じ追記でエラー番号 -14 `OS32_ERR_AGAIN` を取った | `docs/archive/gui_v13/TASK_K7_input.md` |
| v48 | **実装済み (2026-09-12、T8-K)** | GUI v1.3 T8 full-screen GFX 復帰: `gfx_screen_owner` (画面の所有者 = `gfx_init` / `gfx_init_200` を呼んだ CPL=3 アプリ、回収で WM へ戻る)。同じ追記で「GUI 中に `OS32X_FLAG_GFX` の無い CPL=3 の `gfx_init` を断る」(D1a) と「`--cpl0` は GUI から起動させない」(D1) を入れた。WM の present を捨てる D2 は**落とした** (2026-09-12 ユーザー決裁) | `docs/archive/gui_v13/TASK_T8_fullscreen_gfx.md` |
| v49 | **実装済み (2026-09-12、T9-K)** | GUI v1.3 T9 shell script: 起動要求表 8 本 — `launch_req` / `launch_pending` / `launch_take` / `launch_report` / `launch_poll` / `launch_cancel` / `launch_child` と `sys_yield`。GUI 中の CPL=3 は入れ子 `exec_run` を使えないので、外部プログラムの起動と kill をカーネルの表に載せ owner 1 (WM) が仲介する。同じ追記で `exec_kill` を「id と子孫を末尾から回収」に固定した (D8) | `docs/archive/gui_v13/TASK_T9_sh.md` |
| v50 | **実装済み (2026-09-13、S0-K)** | 設定レジストリ: `db_open_existing` (RO / RW、CREATE 無し) / `db_prepare_only` / `db_bind_int` / `db_bind_text` / `db_bind_blob` / `db_bind_null` / `db_error_code` の 7 本 (slot 201〜207、data_fields は 0x348 / 0x34C へ)。既存 `db_*` 10 本は不変 | archive/settings/TASK_S0.md §1a (アーカイブ: `docs/archive/settings/TASK_S0.md`) |
| v51 | **実装済み (2026-09-14、N1)** | ネットワーク Host Services `host_open` / `host_status` / `host_read` / `host_write` / `host_close` の 5 本 (slot 208〜212 = 0x348〜0x358、data_fields は 0x35C / 0x360 へ)。非ブロッキング (プロトコルは前景の一巡の `link_dispatch_fg` が進める)、同時 2 ハンドル、ストリーム 1 本。実体は `sys/kapi/kapi_host.c` + `sys/net/link.c` | `docs/archive/network/TASK_N0.md` §1a |
| v52 | **実装済み (2026-09-15、H3)** | 更新日時の保存 `sys_set_mtime` 1 本 (slot 213 = 0x35C、data_fields は 0x360 / 0x364 へ)。`VfsOps` の**任意実装フック** `set_mtime` を通し、**ext2 のみ実装**。持たない FS は `OS32_ERR_NOSYS` (失敗ではなく「持っていない」)。実体は `sys/kapi/kapi_sysinfo.c` + `sys/fs/vfs.c` + `sys/fs/ext2/ext2_vfs.c` | `docs/archive/shell/TASK_H3.md` |
| v53 | **実装済み (2026-09-16、H2)** | 排他的作成 `KAPI_O_EXCL` (`0x0400`)。**スロットは 1 本も増えていない** — `sys_open` のフラグが 1 つ増え、その**意味が広がった**ので版数を上げた ([ABI])。`VfsOps` の**任意実装フック** `create_excl` を通し、**ext2 のみ実装**。持たない FS は `OS32_ERR_NOSYS`。実体は `sys/fs/vfs_fd.c` + `sys/fs/ext2/ext2_vfs.c`。同じ票で ext2 の置き換え rename の順序も変えた (宛先の名前を消さない) | `docs/archive/shell/TASK_H2.md` |
| v54 | **実装済み (2026-09-16、継承バグ)** | 覗くだけのキー取得 `kbd_peekkey` 1 本 (slot 214 = 0x360、data_fields は 0x364 / 0x368 へ)。キューを**1 バイトも動かさず**に 次のキーを返す (無ければ -1)。戻り値の形は `kbd_trygetkey` と同じ。`script_exec` の毎行の ESC 監視が `kbd_trygetkey` で打鍵を**取り出して捨てて**いたのを直す。実体は `sys/platform/pc98/input/kbd.c` (+ `sys/dev/char/serial.c` の `serial_peekchar` と `sys/kern/kbd_inject.c` の `kbd_inject_peek`) | 票 INHERITED_BUGS |
| v55 | **実装済み (2026-09-16、$?)** | 終了コードの配線 `exec_last_result` 1 本 (slot 215 = 0x364、data_fields は 0x368 / 0x36C へ)。直前の `exec_run` の結果を**種別 + 値**で返す。種別 (`EXEC_KIND_*`) は畳んだ側が渡すので `exit(-2)` / fault / CTRL+STOP を値ではなく種別で見分けられる。`exec_run` は**すべての return 点で**記録を書くので、起動しなかった場合に前回の記録が残らない。GUI 経路 (`exec_start` / `exec_resume`) の子は記録しない。実体は `sys/kern/exec/exec.c` | `docs/archive/shell/TASK_EXIT_STATUS.md` |
| v56 | **実装済み (2026-09-22、実機シリアル)** | V･FAST モード `serial_init_vfast` / `serial_get_status` の 2 本 (slot 216 = 0x368、217 = 0x36C、data_fields は 0x370 / 0x374 へ)。FIFO 搭載機 (`0136h` bit6 の反転で判定) で `013Ah` bit7 を立てて **8253 と無関係に** 115200bps まで出す。**起動時の既定 9600 は互換モードのまま** — V･FAST は `serial N` で明示的に入る。併せて `serial_putchar` の TxRDY 待ちを「10ms tick まで寝る」から「1 文字時間 × 2 の予算で `cpu_delay_us` を挟んで見る」へ。実体は `sys/dev/char/serial.c` / `sys/dev/char/serial_plan.c` | `docs/archive/realhw_v21/TASK_SERIAL_VFAST.md` |
| v57 | **実装済み (2026-09-22、実機シリアル往復 4)** | ローカル打鍵だけの読み口 `kbd_trygetchar_local` 1 本 (slot 218 = 0x370、data_fields は 0x374 / 0x378 へ)。cooked リングだけを見て**シリアルも注入リングも見ない**。rshell の速度切替の番犬が「この 1 バイトはシリアル由来か」を**1 回の読みで**確定できるようにする (2 度読みの窓を消す)。⚠ 番号は PM が着地時に振り直す (同日に L-A も v57 を取得) | `docs/archive/realhw_v21/TASK_SERIAL_VFAST.md` |
| v58 | **実装済み (2026-09-22、手元ビルドのみ)** | 実機の PCI 列挙 `pci_count` / `pci_get` / `pci_cfg_read32` の 3 本 (slot 219 = 0x374、220 = 0x378、221 = 0x37C、data_fields は 0x380 / 0x384 へ)。起動時に `pci_init()` が コンフィギュレーションメカニズム #1 (`0CF8h` DWORD / `0CFCh`) で bus 0 を走査し、vendor/device/class/BAR/Interrupt Line を静的表 (上限 32) に記録する。BAR は列挙時にデコードを止めて長さを測り、元の設定を復元する。シェルの `lspci` / `pcidump` がこの 3 本を使う。**NP21/W は PCI を実装していない**ので、エミュレータでは `[pci] mech#1 absent` と `lspci: no PCI` が正しい姿。実体は `sys/dev/pci/pci.c` / `sys/dev/pci/pci_decode.c` | 票 TASK_LAN_82557 |
| v59 | **実装済み (2026-09-23、手元ビルドのみ)** | µs 時計 `sys_time_now` 1 本 (slot 222 = 0x380、data_fields は 0x384 / 0x388 へ)。起動からの経過を µs で返す。**64 ビットは KAPI で返せない** (往復 1 の B14) ので、出力引数 2 本に**同じスナップショットの上下**を書く。時間源は `tick_count` (§1-0 の後はどちらのシステムクロックでもちょうど 10ms) と PIT ch0 のラッチ読みで、周期の境界はPIC1 の IRR bit0 をラッチの前後で挟んで判定する (最大 3 回やり直す)。戻り 0 = 成功 / `OS32_ERR_AGAIN` = 3 回とも判定できなかった / `OS32_ERR_NOSYS` = PIT 未初期化か mode 2 でない / `OS32_ERR_INVAL` = `lo` か `hi` が NULL・4 バイトが帯境界を跨ぐ・**2 本の範囲が交差する (差 0〜3)**。**負のときは 2 本とも書かない**。出力が読み取り専用の USER ページ (共有ライブラリの `.text`) なら `ring3_fault_kill` — OS32 は CR0.WP = 0 なのでハードウェアは止めない。実体は `sys/kern/time/ktime.c` / `sys/kern/time/time_math.c` と PC98 の `sys/platform/pc98/clock_source.c` / `pit_time.c`、検証は `sys/kapi/kapi_sys.c` の `kapi_sys_time_now` | 票 TASK_HAL_WIRING §1-5 |
| v60 | **実装済み (2026-09-23、手元ビルドのみ)** | PCI 結線の診断の取得口 `pci_bind_info` 1 本 (slot 223 = 0x384、data_fields は 0x388 / 0x38C へ)。`idx` 番目 (**`pci_get` と同じ列挙順**) の結線結果を呼び手のバッファへ**8 バイトちょうど**写す。並びは `sys/dev/pci/pci_bind.h` の `struct pci_bind_info`。`result` = NONE / BOUND / DECLINED / QUARANTINED、`reason` は上書き規則 1 つだけが正、`line_state` は**読む時点で合成**する (結線のときは正常だった線が後から隔離されても `result` は BOUND のまま `line_state` だけが QUARANTINED になる)。**既存 `pci_get` の 40 バイトは広げない** — 旧呼び手のバッファを踏むので別の口にした。戻り 0 = 成功 / `OS32_ERR_INVAL` = CPL=0 / WM で `out` が NULL (CPL=3 は wrap で kill)・8 バイトが帯境界を跨ぐ・`idx` が範囲外 (**負のときは 1 バイトも書かない**)。出力が読み取り専用の USER ページなら `ring3_fault_kill` (v59 と同じ規則)。シェルの `lspci` が注記を出す。実体は `sys/dev/pci/pci_bind.c`、検証は `sys/kapi/kapi_sys.c` の `kapi_pci_bind_info` | 票 TASK_HAL_WIRING §1-4 |
| v61 | **実装済み (2026-09-23、手元ビルドのみ)** | CS4231 (MATE-X PCM) の再生 `pcm_open` / `pcm_write` / `pcm_status` / `pcm_close` / `pcm_set_volume` の 5 本 (slot 224〜228 = 0x388〜0x398、data_fields は 0x39C / 0x3A0 へ)。16 ビット・ステレオ・44.1k / 22.05kHz の**再生だけ**で、単位は frame (左右 1 組 = 4 バイト)。カーネルが DMA リング 16KB (`dma_pool`) とステージング 16KB (`kmalloc`) を持ち、**アプリのバッファを IRQ から読むことはしない** — `pcm_write` はステージングへ写すだけで、リングを書くのは `pcm_advance` (IRQ / tick、IF=0) と停止中の `pcm_start` / RS_RESTART に限る。所有者は既存の資源 owner と同じアプリ ID で、異常終了は `exec_reclaim_owned` の `pcm_reclaim` が**待たずに**止めて返す。実体は `sys/dev/sound/cs4231/pcm_cs4231.c` / `sys/dev/sound/cs4231/pcm_cs4231_math.c` | 票 TASK_PCM_CS4231 |
| v63 | **実装済み (2026-09-24、手元ビルドのみ)** | **データ欄の固定配置** (票 TASK_KAPI_DATA_FIELDS)。関数は増えていない。関数表の容量を **R = 300** 予約し (予約スロット 230〜299)、`sbrk_heap_limit` / `shm_base` を **0x4B8 / 0x4BC に固定** — 以後の関数追加でデータ欄は動かない。OS32X ヘッダを **v3** (末尾に `kapi_data_off`) にし、exec / shlib ローダ / 常駐シェルの起動は値がカーネルと違えば断る。crt の `kapi` の実名を `os32_kapi_v63` に変えた。**旧バイナリは一度だけ全部断られる** — 移行は [08_build.md](08_build.md) §8-4 | `docs/archive/kernel_v21/TASK_KAPI_DATA_FIELDS.md` |
| v64 | **実装済み (2026-09-24、手元ビルドのみ)** | HDD の一時置き場 (票 TASK_HDD_INSTALL 段 1): `ext2_format_at` / `dev_mount_count` / `sys_umount_checked` / `hdd_geom_info` の 4 本 (slot 230〜233 = 0x3A0〜0x3AC。データ欄は v63 で固定済みなので動かない、crt の `kapi` の実名も `os32_kapi_v89` のまま)。`ext2_format_at` は区画表を読まずに範囲だけに作る (ディスク総数超過・LBA 0〜17・桁あふれは 1 バイトも書かずに断る)、`sys_umount_checked` は sync を先に呼んで失敗なら外さない、`hdd_geom_info` は BIOS 幾何 (INT 1Bh AH=84h) と IDENTIFY と I/O の方式を `HddGeom` (32 バイト) に写す。同じ版で ATA I/O を LBA28 (word 49 bit9) に、区画表を PC-98 標準配置に、ext2 の区画探索を「見つからなければ失敗」に変えた — **旧配置の NHD は `make nhd-migrate-pt` で移す** ([08_build.md](08_build.md) §8-4)。配備は**カーネルを先** | `docs/archive/realhw_v21/TASK_HDD_INSTALL.md` 段 1 |
| v62 | **実装済み (2026-09-23、手元ビルドのみ)** | キーボード 8251 の診断 `kbd_diag` 1 本 (slot 229 = 0x39C、data_fields は 0x3A0 / 0x3A4 へ)。`KbdDiag` (24 バイト、`os32_kapi_shared.h`) を呼び手のバッファへ写す — IRQ1 回数・空 IRQ (RxRDY = 0)・エラー (PE/FE)・オーバーラン (OE だけ、バイトは使う)・起動時に読み捨てたバイト数・`kbd_init` の前後の 0043h・直近の 0043h とスキャンコード・書いたコマンド語・呼んだ時点の 0043h。戻り 0 / `OS32_ERR_INVAL` (CPL=0 / WM で `out` が NULL。CPL=3 は wrap で kill)。出力は生成ラッパの `out` 検査 (読み取り専用の USER ページなら `ring3_fault_kill`)。シェルの `kbdstat` が 1 行で出す。同じ変更でカーネルが 0043h に書くコマンド語を **0x14 → 0x16** (DTR = 1 = RTY# HIGH、BIOS の定常値) に直した — 実機 PC-9821Ra266 で打鍵が一切届かなかった件。実体は `sys/platform/pc98/input/kbd.c` / `sys/dev/input/kbd_status.c` | [POLICY_DEBUG §4-57](POLICY_DEBUG.md#4-57-キーボード-8251-の信号線) |
| v65 | **実装済み (2026-09-24、手元ビルドのみ)** | 起動したイメージの識別 (票 TASK_SERIAL_HOSTFS 部品 A-4): `boot_image_info` 1 本 (slot 234 = 0x3B0)。`BootImageInfo` (40 バイト) に**ローダが検査して起動した** `vmkernel.lz4` のファイル全体の CRC32・長さ・記録の有無・どのローダか (FD / HDD) と、カーネルを組んだ git のコミット ID を写す。0 / `OS32_ERR_INVAL` (CPL=0 / WM で `out` が NULL。CPL=3 は wrap で kill)。同じ版で **VK32 を v2** (エントリごとの展開後 CRC32 + 完全長 + ファイル全体の CRC32、`boot/boot_defs.h`) に、**ブート情報域を v2** (0x30〜0x3F のイメージ欄、`sys/include/bootinfo.h`) にした — v1 のイメージはどちらのローダも `VK32: unknown version` で止まる。**ローダ (FD イメージ / HDD の LBA 2〜17) と `vmkernel.lz4` を同時に入れ替える** (旧ローダと新イメージ・新ローダと旧イメージはどちらも起動しない)。`ver` と起動画面に `Commit:` / `Image CRC:` | `docs/archive/realhw_v21/TASK_SERIAL_HOSTFS.md` 部品 A-4 |
| v66 | **実装済み (2026-09-25、手元ビルドとホスト試験のみ)** | シリアル越しの /host (票 TASK_SERIAL_HOSTFS 部品 B): `sfs_begin` / `sfs_end` / `serial_diag` の 3 本 (slot 235〜237 = 0x3B4〜0x3BC)。常駐シェルの `sfs run <コマンド行>` だけがセッションを開き (送受信のゲート → HELLO → `/host` に SerialFS)、子がどう終わっても BYE → アンマウント → 隔離 → 溜めた出力と終了コードを長さ付きのフレームで送る → ゲートを下ろす。`serial_diag` は受信の OE / FE / PE と受信リング溢れの数。同じ版で `vfs_mount` が同じ prefix の二重登録を断る | `docs/archive/realhw_v21/TASK_SERIAL_HOSTFS.md` 部品 B |
| v67 | **実装済み (2026-09-26、手元ビルドとホスト試験のみ)** | キーボードの受信記録 `kbd_diag_log` 1 本 (slot 238 = 0x3C0)。IRQ1 が 0041h から**使うバイトを読むたびに** `KbdDiagLogEnt` (8 バイト: seq / 生の code / 処理後の修飾 / 印) を 32 件の循環リングへ積み、`after_seq` より新しい分を古い順に写す。EMPTY / ERROR で捨てたバイトは積まない。上書きで失われた分は写した先頭の seq の飛びで分かる。シェルの `kbdstat -w` が使う — 実機のカナ / CAPS が「ロックで make、解除で break」か「押すたびに make だけ」かを見る準備。実体は `sys/dev/input/kbd_dlog.c` / `sys/platform/pc98/input/kbd.c` | 票 TASK_KBD_NAV §3 |
| v68 | **実装済み (2026-09-26、手元ビルドとホスト試験のみ)** | 実機の ROM の INT 18h の I/O 記録 `v86_gdc_capture` 1 本 (slot 239 = 0x3C4)。`mode = V86G_MODE_ROM` は V86 で実機の ROM の AH=31h を呼んで今のモードを読み、その bit の並び (NP21/W の bit2 / Bible 3-2 の bit3) から 640x480 の AH=30h を決めて呼び、同じ AH=30h で元のモードへ戻して (戻れなければ OS32 の表 `pegc_restore_text_sync`) CUI を作り直す。その間に捕まえた OUT を**畳まずに**最大 512 件、IN をポートごとの回数で `V86Gcap` (8460 バイト) へ写す。`V86G_MODE_SELFTEST` は決まった I/O 列の試験ゲストで記録器を確かめる (実機へ通さない)。`v86 -g [-t]` が使う。実体は `sys/platform/pc98/legacy/v86_gcap.c` / `sys/platform/pc98/kdebug/v86_gcap_math.c` | 票 TASK_PEGC480_REALHW §3 段 1 |
| v69 | **実装済み (2026-10-01、手元ビルド・ホスト試験)** | T2c: OS32X v4 / 4 世代の正典・高位配置・可変 stack。KAPI slot の追加・並べ替えなし | 票 TASK_T2_APPBAND §4-6・T2c-R |
| v70 | **受入済み (T2、2026-10-16 — 実装は 2026-10-07 の e11c1)** | surface query/lease/bundle/unlease・値返し ls・本人識別の 6 本 (slot 240〜245)。公開値型・ページ/SHM 定数、pipe の CPL3 制限。e11b2 で memory_layout 世代 2 (版70は不変、旧世代1は拒否) | §4-10 |
| v71 | **受入済み (2026-10-08、f12 ゲスト受入)** | USER 専用 `mem_map` / `mem_unmap` (slot 246・247)。f12 で memory_layout 世代 3 (KAPI 71・slot・データ欄は不変)。USER の最小初期量と mem_map による伸長へ切替。旧世代は拒否。 |
| v72 | **受入済み (2026-10-09、f13 ゲスト受入)** | `mem_stat` (slot 248)、サイズ引数つき MemStat。4 世代・データ欄は不変。 | 本書 §4-12 |
| v73 | **受入済み (T2、2026-10-16 — 実装は T2g g1)** | MemStat 末尾に圧力 epoch・保留 mask・app epoch を追記 (132B)。slot・4 世代は据置。 | 本書 §4-12 |
| v74 | **受入済み (T2、2026-10-16 — 実装は T2h h4a)** | MemStat 診断 17 欄を末尾追記 (200B)。slot・4 世代は据置。 | 本書 §4-12 |
| v75 | **受入済み (2026-10-15、DBGREF G1)** | MemStat 末尾に kdebug の 5 欄を追記 (220B)。slot・4 世代は据置 (OS32X_MIN_API は 75)。 | 本書 §4-12 |
| v76 | **受入済み (T3、2026-10-18 — 実装は T3d1b)** | `unicode_to_jis` (slot 249)、kernel 所有の組表を探索。4 世代・データ欄は不変。 | 本書 §4-13 |
| v77 | **受入済み (T7b S3b、2026-10-20 — 実装は T7b-b1 S2)** | app 用 font read lease `font_source_open` / `font_source_read_at` / `font_source_close` (slot 250〜252)。4 世代・データ欄は不変。 | 本書 §4-14 |
| v78 | **受入済み (TASK_KPEEK、2026-10-21 — 実装は T1)** | `kdebug_call` (slot 253)。kdebug 部品の ops slot 19 (`dbg_call`) へ渡す汎用の 1 本、部品が無ければ `OS32_ERR_NOSYS`。要求 `KdebugPeek` (1064B)。4 世代・データ欄は不変。 | 本書 §4-15 |
| v79 | **実装済み (2026-10-26、VER_INFO V9、ゲスト未確認)** | `sys_ver_info` (slot 254)。ver/About 共通の固定長行を返す | 本書 §4・[os32_ver_info.md](design/sdk/include/os32/README.md#os32_ver_info) |
| v80 | **実装済み (2026-11-05、main)** | `exec_stop_culprit` (slot 255)・`ime_dict_info` (slot 256)・`gfx_osri_show` (slot 257) の 3 本。4 世代・データ欄は不変 | 本書 §4-16・[ime_dict_info の設計](design/kernel/ime/ime_dict_info.md)・[OSRI_VIEWER_DESIGN](decisions/gui/OSRI_VIEWER_DESIGN.md) |
| v81 | **実装済み (2026-11-05、ホスト検証)** | `ime_dict_suspend(int on)` (slot 258 / 0x410): on=1 は辞書を閉じ、0 は閉じたときだけ再読込して元の mode に戻す。二重操作は 0、失敗は非ゼロ (再読込失敗は FEP OFF)。hsync --fep-off の停止中配備用 | 本書 §3-1 |
| v82 | **実装済み (2026-11-07、ホスト検証)** | `host_notice_read` / `host_notice_serial` (slot 259〜260) | 本書 §4-17 |
| v83 | **宣言追加 (2026-11-08、GFX_ACCEL_HAL H1)** | INDEX8 専用 `gfx_hw_submit` / `gfx_hw_get` (slot 261〜262)。H1 の入口は NOSYS、検査・実装は H2 | [確定設計 §3-2](decisions/gui/GFX_ACCEL_HAL_DESIGN.md#3-2-kapi-os32-kapi-addversion-8283) |
| v84 | **宣言・仮実体 (HAL v2 A0)** | `gfx2_adapter_count`〜`gfx2_present` 29 本 (slot 263〜291、offset 0x424〜0x494)。A0 はすべて NOSYS、実装と受入は C/G/Y/I 各段 | [確定設計 §11](decisions/gui/HAL_V2_DESIGN.md#11-今の版との関係と-a0-宣言だけを先に置く段) |
| v86 | **実装 (LAN 操作口 X9b)** | `boot_token_get` (slot 293、offset 0x49C)。起動中一定の識別子 16 バイトを写す | 本書 §4 |
| v85 | **宣言追加 (LAN 操作口 X9)** | `con_sink_capture` (slot 292、offset 0x498)。capture の開始・固定・終了を既存 owner 契約で行う | [設計 §3](decisions/network/LAN_OPERATOR_DESIGN.md) |
| v87 | **実装 (I/O の Tier C1・C2・L1)** | `io_policy_set` / `io_policy_get` / `io_policy_reset` / `io_pump` (slot 294〜297) | 票 TASK_IO_TIER |
| v89 | **実装** | 関数表容量 384、実装 298。ABI 世代 2、CRT 実名 os32_kapi_v89。全イメージを再構築する。 |
| v90 | **実装** | AV HAL の 39 口を slot 298〜336 に追加。関数表容量 384、使用 337、データ開始 0x608、ABI 世代 2。 |
| v91 | **宣言追加** | 導入管理の install_begin / install_rescan / install_end (slot 337〜339)。 | B05 §5 |
| v92 | **実装** | 鍵盤ポリシー・端末文脈・評価済み配送の `kbd_policy_*` 9 口 (slot 340〜348)。 | [入力 HAL 設計 §10](decisions/INPUT_HAL_DESIGN.md#10-a0z-追補案2026-11-28操作端末文脈の公開) |
| v98 | 実装 | gfx-lib2 K0a の 10 欄を末尾に追加。 | 描画 ABI A |
| v99 | 実装 | GUI wire 3 への切替で公開型を変更。ABI 世代 4、shlib protocol 3。関数表の変更なし。 | gfx-lib2 詳細8 M2a-2 |
| v100 | 実装 | PC-98 の第二段保守用に `ide_flush` を slot 364 に追加。ABI 世代 4。 | [第二段の保守](03_disk.md#既設-hdd-の第二段の保守) |
| v104 | 実装 | gfx2_display_enter の mode に GFX2_ENTER_BUILTIN を追加。スロットと署名は維持。 | [HAL_PLAN](tasks/v3/HAL_PLAN.md) |
| v106 | 実装 | ローカル時刻と RTC の設定 (slot 346)。 | §3-5 |
| v107 | 実装 | 単語登録 ime_user_add (slot 347)。 | §3-5 |
| v108 | 実装 | GFX2_ModeInfo の conn_mask と GFX2_ConnectorInfo のモニタ範囲・出所。予約領域を使用しサイズと関数数は維持。 | [M3](decisions/gui/GFX_MODESET_DESIGN.md) |
| v109 | 実装 | 容量とマウント一覧 sys_fs_info (slot 348)。 | §4 |
| v110 | 実装 | GUI のイベントに GuiEvtWheel と GUI_EV_WHEEL を追加 (int-1224h で型を入れた時の版上げの漏れを、ここで上げる)。GuiEvent の大きさと関数数は維持。 | [GUI_SCROLL](decisions/gui/GUI_SCROLL_DESIGN.md) §1-3 |
| v112 | 実装 | 64 ビットの位置と属性 (slot 352〜354)、KAPI_O_LARGEFILE、OS32_ERR_OVERFLOW、一覧の size_hi。 | [ファイルシステム](06_filesystem.md) §6-1 |
| v116 | 実装 | dev_info (slot 356)、MemStat 末尾 2 欄、KDEBUG_OP_HOST_EMU。 | §4 |
| v115 | 実装 | launch_poll の DONE に終了種別と値を載せる。スロット追加なし。 | §4 |
| v114 | 実装 | fat_format (slot 355) で番号付き HD の FAT16・FAT32 区画を初期化する。 | §4 |
| v113 | 実装 | mem_stat のシステム照会で低位の V86・VRAM・ROM と 15–16 MiB の予約を MEMSTAT_LEGACY_LOW (16) で示す。MemStat は 220 B、スロット追加なし。 | §4-12 |
| v111 | 実装 | fdisk 用に OS32_FsInfo の末尾へ HDD 区画の物理開始 LBA と長さを追加 (受ける大きさの下限は 288)。fsck 用に ext2_raw_open、ext2_raw_io、ext2_check_request (slot 349〜351) を追加。S2 の予約要求は OS32_ERR_NOSYS。 | [fsck](design/fs/ext2/fsck.md)、§4 |
| v105 | 実装 | system.cfg の JSON 取得と更新 (slot 344, 345)。 | §3-5 |
| v103 | 実装 | 旧描画23口を削除し、残る344口を分野順に再配置。ABI 世代 5。 | [gfx-lib2 R1-2](decisions/gui/GFX_LIB2_D8_DESIGN.md) |
| v102 | 実装 | 標準4面の専用表示 pc98_display を slot 366 に追加。ABI 世代 4。 | [PC-98 専用表示](decisions/gui/PC98_LEGACY_DESIGN.md) |
| v101 | 実装 | マウント中の hd0 ルートの開始 LBA を読む `hd0_root_lba` を slot 365 に追加。ABI 世代 4。 | [第二段の保守](03_disk.md#既設-hdd-の第二段の保守) |
| v97 | 実装 | snd2_chip_run はソフト音源をタイマの縁または出力の空き切れまで進める。正は縁のビット、0 は yield、負はエラー。 | U53 |
| v96 | 実装 | 診断が未提供のとき、kbd_diag・kbd_diag_log・gfx_stats は有効な照会に OS32_ERR_NOSYS を返す。スロットと配置は共通。 | [描画契約 G7](design/include/gfx_hal.md) |
| v95 | 実装 | V86 のソフト FM を標本クロックに接続。v86s_run は一要素の同期 I/O と IRQ 立上りを受け渡す。旧 FM drain の slot 329 は予約。ABI 世代 3。PC-98 の末尾 slot 352 に v86s_run_batch を追加。V86_BatchIn が合成後のバス状態を渡し、V86_Batch が同じ標本位置の書込み・副作用を持つ読込みを発生順に返す。 | ソフトウェア音源 U50 |
| v94 | 実装 | install_begin_replace (slot 351)。全体置換の確認後に予約する。 | HDD 導入 F2 |
| v93 | 実装 | sys_same_file (slot 350) で同一実体を比較。sys_unlink_target (slot 349)。転送失敗時にリンク先の新規ファイルを回収する。 | 入力 E-x3 |
| v88 | **実装 (段 6c の D2)** | slot の追加なし。`ext2_format` / `ext2_format_at` の `drv` に loop の `0x0600..0x0603` (`OS32_DRV_LOOP(slot)`) を足す。v87 の出荷版以前はこの範囲を拒否する | 本書 [ext2 の loop の drv](#ext2-loop-drv) |

調停 (2026-09-06、同日改訂): GUI (K1〜W2) を先に実装するので **v42 = GUI、v43 = ネットワーク Host Services**
に確定。実装順が入れ替わるときは、着手前にこの表を更新してから版番号を取ること。
先に実装した側が実際の版番号を確定し、後発は次版へずらす。

**エラー番号の予約** (`os32_kapi_shared.h`、現在 -1〜-10): GUI (K1) が **-11 `STALE` /
-12 `VERSION` / -13 `FULL`**、GUI v1.3 K7 (v47) が **-14 `AGAIN`** (「いまは無い / 後で
もう一度」— 注入リングが空のときの `exec_resume`) を取る。ネットワーク Host Services は
既存の -1〜-10 に写像し (送信失敗→`IO` -1、引数不正→`INVAL` -9、未対応→`NOSYS` -10 等)、
固有の番号が要るときだけ **-18 以降**を使う (GUI の -11〜-14 と FS の -15〜-17 を避ける)。
ネットワーク側はまだ 1 つも番号を使っていないので、K7 が -14 を取り開始点を 1 つ下げた
(2026-09-12)。票 B8 往復 5 (2026-09-15、ユーザー決裁 2) が **-15 `ROFS`** (「書き込みを
受け付けない」— ext2 がメタデータの I/O エラーでエラー状態に入った後の書き込み系操作) を取り、
開始点をさらに 1 つ下げた。**番号の追加だけで構造体・スロットは変えないので KAPI 版数は据え置き。**
票 TASK_VFS_FD_PATH (2026-09-24) が **-16 `NAMETOOLONG`** (パスが長すぎる / 深すぎる — VFS は
切り詰めずに断る) と **-17 `BUSY`** (使用中 — 開いている SQLite DB・ジャーナル・その祖先の rename、
使用中の loop イメージの unlink / 置き換え) を取り、ネットワークの開始点を **-18 以降**へ下げた。
同じ票で既存の **-11 `STALE`** を VFS の FD にも使う (unlink・置き換え rename・umount で失効した FD の
read / write / fstat / seek)。版数は据え置き。
Host Services (2026-11-05) は **-18 `HOSTDOWN`** (ホストに届かない・応答が無い・NIC 未 bind) と **-19 `TIMEOUT`** (SDK host_call の全体期限) を取り、番号の追加だけなので KAPI 版数は据え置く。

### 鍵盤ポリシー (v92)

PC-98 と PowerMac で IKM1 v2 (LE、最大 1024 行・16400 B) の設定・取得・復帰と端末文脈を公開する。
`KbdPolicyAction` (16 B) と `KbdPolicyKey` (48 B) はネイティブエンディアンで、各 read は最大 128 件。
`kbd_policy_get` は容量不足時に必要量だけを返す。端末通知は前景の ACTION モード、Key は GUI シェルの CPL0 呼び出しに限る。
引数の形、ユーザーページ権限、provider の状態と呼出権限の順で検査する。
失敗時の戻り値と各フィールドの配置は [入力 HAL 設計 §10.1](decisions/INPUT_HAL_DESIGN.md#101-公開表と実装の境界) を参照。

### 導入管理 (v91)

`install_begin(plan, handle)` は前景のディスク書込み認可を検査し、128 バイトの
`InstallPlanV1` をコピーする。成功時だけ owner 専用の handle を書く。
`install_rescan(handle)` は予約内で表を検読し、同じ世代の owner 限定 view を返り値 0 で利用可能にする。認可済みの owner の検読が失敗した場合は管理側で予約の復旧を引き受け、呼出側は handle を破棄する。
`install_end(handle, OS32_INSTALL_END_COMMIT)` は同期・再検査して公開し、
`OS32_INSTALL_END_ABORT` は原本を復元して全バイトを照合する。未知の outcome は
`OS32_ERR_INVAL` を返し、予約を維持する。PC-98 の V1 と PowerMac の段 3 接続前は
認可済みの begin が `OS32_ERR_NOSYS` を返す。配置・予約・回収の契約は
[B05 §5](decisions/ppc/PPC_ROOT_MOUNT_ALIGN_X86_DESIGN.md#5-共通-install-と排他) に従う。

### HDD の全体置換 (v94)

PowerMac の `install_begin_replace(plan, handle)` は、通常の begin と同じ型と認可を用いる。
install と cdinst は外来表・残存データを読取りで判別し、対象と書込み範囲を表示する。
y と ERASE の両方を受けてからこの入口を呼ぶ。取消では HDD 像の全バイトを保持する。
計画には raw unit・容量・512 バイト sector・serial CRC・元の LBA 0–3 の連結 CRC を含める。
予約下で fresh 配置と媒体を再照合し、その 4 sector を退避してから整形を許す。
PC-98 は有効な引数で `OS32_ERR_NOSYS` を返し、予約も媒体書込みも行わない。

COMMIT 失敗時は同じ owner と handle の予約が残っている場合に原本を復元する。
復旧に成功すると COMMIT 元来のエラー、復旧にも失敗すると復旧のエラーを返す。
処理中の I/O が残る場合は古い handle を失効させ、RECOVERING で新規予約を拒み、
I/O 解放後の再試行で原本を復元する。管理 sector 以外の旧データは復元の対象外。

`hd0_root_lba(out)`（v101）は PC-98 のルートが hd0 の ext2 の時だけ、
マウント時に確定した区画の開始 LBA（512 B 単位）を返す。成功は 0。
区画表の再読や書込みは行わない。未マウント・別のルートは `OS32_ERR_NOMOUNT`、
PowerMac は区画内の相対位置を使うため `OS32_ERR_NOSYS`。失敗時は出力を変更しない。

### 生ディスク書込みの授権 (KAPI-DISK-AUTH)

`ide_write_sector` / `ide_write_sectors` / `dev_blk_write` /
`ext2_format` / `ext2_format_at` / `fat_format` は、授権のない
呼出しを既存の失敗値 `-1` で拒否し、デバイスを呼ばない。公開の型・slot・版・
OS32X flag は変えない。読み取りの契約は変わらない。
`ext2_format` と `ext2_format_at` のドライブ指定は [v88 の drv](#ext2-loop-drv) を参照。
`fat_format(int drv)`（v114）は OS32_DRV_HDPART(unit, n) (n は 1〜63) 専用。
区画表の種類に従い fatx.mod が FAT16 または FAT32 を作る。成功 0、許可なし -1、
区画なし -3、部品の読込失敗 -4、メモリ不足 -5、範囲不正 -10、種類不明 -13、
使用中 -17、OS32 区画 -18、入出力失敗 -19、LOOP なし -21。区画表は変更しない。
wrap 内では授権をバッファ範囲検査より先に判定するため、無授権なら不正バッファでも kill せず `-1` を返す。
`ide_write_sectors(drv, lba, 0, NULL)` は授権なしで `-1`、ありで `0` を返す
問い合わせでもある。0 セクタ時は drv/lba によらずデバイスを呼ばない。
`ide_flush(drv)`（v100）も同じ授権を要し、無許可なら装置を呼ばず `-1` を返す。
PC-98 は指定した IDE ドライブを IDENTIFY し、対応表示があれば ATA FLUSH CACHE を発行する。
成功は 0。対応表示がなく発行を省いた場合だけ `IDE_ERR_NO_FLUSH`（-5）を返す。
IDENTIFY の読出し失敗（`IDE_ERR_IDENTIFY`、-6）を含む他の負値は失敗として扱う。
[第二段の保守](03_disk.md#既設-hdd-の第二段の保守)では未対応時も全域を照合する。
PowerMac はこの口を `OS32_ERR_NOSYS` で断り、従来のインストール管理経路で確定する。
両インストーラは共通の `inst_hdd_check` でこれを問い合わせ、拒否なら umount/sync・
消去・mkfs・ファイル書込みの前に CUI 前景で `/sbin/install` として起動する案内を出して終了する。

- 常駐 CPL0 シェルの直接呼出しは、CUI・実行中・資源 owner 一致で許可する。
- CPL3 は、ローダが実際に読むパスを `vfs_resolve_path` (cwd + 正規化) で絶対パスにした結果が `config.h` の
  `SYS_DISK_WRITE_PATHS` (`/sbin/install.bin`・`/sbin/cdinst.bin`、`deploy.yaml` と一致) に完全一致した
  起動だけを内部 AppSlot に記録する。各起動で上書きし、子へ継承しない。
- 呼出時は保存済み USER 識別 (AS・世代・CR3・slot・owner) が有効で、
  実行中の CUI 前景 (`gui == 0`、console sink 無効、WM scope 外) に限る。
  別の配置・同名・GUI・park・無効な識別は許可しない。相対表記・`./`・重複 `/` は
  同じ絶対パスへ正規化できれば許可する。起動後の cwd 変更は授権に影響しない。

名前だけの許可は別パスの同名を通し、ディレクトリ単位の許可は対象が広すぎる。
固定配置の完全一致なら公開 ABI を増やさず既存インストーラを識別できる。
これは配置に基づく授権であり、イメージ署名や VFS の書込み権限を新設するものではない。
`/sbin/install.bin` 等の差し替えや `sys_mount` による `/sbin` の覆いは可能だが、
同じアプリは `/boot/vmkernel.lz4` も差し替えられるため新しい昇格ではない。`sys_mount` の授権は e11 の行で扱う。
公開口の全件走査では対象は上記 5 口。通常のファイル操作・sync/umount、読み取り、
loop および loop 媒体へ書く V86 の口は今回の生ディスク授権の対象外。
`check-manifests` は許可リストと両インストーラの配置を照合する。
ホスト検証は `check-disk-auth-host` (実物の判定・生成 wrap・保存 caller、変異込み)。

ゲスト受入は PM が実施する。通常 NHD の区画表は書き換えない。

| 操作 | 期待 |
|---|---|
| `/sbin/install.bin` を CUI の `install` と同じ経路で起動し、書込み直前まで進めて中止 | 通常の検査・確認画面が従来どおり。実際の導入を確かめる場合は PM が別イメージを選ぶ |
| 常駐シェルの `hdprep` を書込み前の検査まで進める | 従来どおり。書込み許可そのものはホストでデバイス代役への到達を確認 |

上記ゲスト手順はホスト合格に含めない。配備したバイナリを確認してから実施する ([V1])。

### 他のアプリの資源 (KAPI-OWNER、2026-10-07)

SHM ブロック (`sys_shm_lock` / `sys_shm_free`)、パイプ (`sys_pipe_free` / `sys_pipe_clear` / `sys_pipe_get_buf`)、DB の接続 (`db_*` のハンドル) は、
呼び手のアプリ (`res_owner_get()`) が確保したものだけを操作できる。**他のアプリの資源を渡すと、不正な引数と同じ値**
(int の口は -1、`get_buf` は NULL、`column_int` は 0、`column_text` は `""`、void の口は何もしない) を返し、状態は変わらない。
常駐シェル・WM・終了時の回収 (信頼側の文脈) は今どおり操作できる。v70 では `pipe_get_buf` は CPL3 なら自分の資源でも NULL。`pipe_get_len` は CPL3 の別 owner なら 0、自分なら長さを返す。TRUSTED は従来どおり。

### 共有サービス12口の契約 (X-11 / T4b-5)

単一利用者・単一タスク・協調切替の共有サービスであり、本人別の FEP 状態・exec 結果や新しい権限表は作らない。
決定の表は [MEMMAP_V3 §12](decisions/MEMMAP_V3.md)、台帳の ID (X-11) の受け口は票 TASK_T4_T6_MODULES §1-2 が持つ。
下表の「呼び手」は現在の実行主体。WM はアプリの syscall 中にも動くので、その区間の FEP 呼出しは WM の配送として扱う。

| 分類 / 入口 | 主体・入力 | 返値 | 共有状態への変化・失敗時副作用 | 出力寿命・取消 |
|---|---|---|---|---|
| IME 入力 `ime_trygetchar()` | CUI 前景読取り。GUI 中は端末等の注入済み入力読取り | 確定 UTF-8 の1バイト / ASCII、なしは −1 (スキャンコードのみのキーも −1) | CUI は共有確定列を先に読み、なければ cooked 1件を変換。GUI は kbd の注入列だけを読み FEP に再投入しない | 値のコピー。CUI で実際にキー/確定列を消費した主体が終了すると未確定・候補・未読確定列を取消。空ポーリングは主体を奪わない |
| IME 入力 `ime_trygetkey()` | CUI 前景 / GUI 注入入力の読取り | 確定1バイト (scan=0)、透過キーは `(scan<<8)\|ascii`、なしは −1 | CUI のキューと確定列は trygetchar と共用、同じ入力を二度返さない。GUI は注入バイトをそのまま返す | trygetchar と同じ取消。GUI 読取りは WM の候補/未読確定列を消費しない。入力先の窓破棄/非表示・owner終了時は WM がその宛先の未確定・候補・未読確定列を取消す (別の窓/モーダルの入力は保つ) |
| IME 入力 `ime_feed_key(keydata)` | WM が raw make から作った `(scan<<8)\|ascii`。負値は確定列の続きだけ取得、STOP (`scan=0x60`) は入力先終了の取消 | 負値=消費、`>=0x100` または ESC=透過、`1..255` (ESC以外)=確定1バイト | cooked は読まない。STOP は未読確定列より先に全入力状態を取消し −1 (確定/学習/辞書アクセスなし、モード/辞書保持、X1可)。それ以外は未読確定列を優先するので WM は負値呼出しで引き切ってから次のキーを渡す。消費した make を Key として再配送しない | 値のコピー。確定列は1回だけ Text/端末注入へ配送。親子・park/resume単独では共有状態を保つ。通常の前景切替は元の窓へ確定して配送 (X1は宛先を予約)。窓破棄/非表示・owner終了・入力ダイアログ出入り・GUI/CUI切替では次の宛先へ持ち越さず取消 |
| IME モード `ime_toggle()` | CUI の Shift+Space / WM の切替操作 | void | OFF→HIRAGANA (初回辞書open、失敗ならOFFのまま)。ON→OFF は未確定かなを確定列へ加え、候補表示を閉じる | モード/辞書は共有。OFF の確定列は WM が直後に引き切り、フォーカス変更前に現在の宛先へ1回配送。本人別へ保存・復元しない |
| IME モード `ime_set_mode(mode)` | 共有モード設定。OFF=0 / HIRAGANA=1 / KATAKANA=2 | void | 範囲外は辞書open・表示・全状態の変更なし。有効ONは初回open後に入力状態へ戻す。OFFは表示を閉じる。toggle と違い、かなを確定しない | かな/未読確定列は保持。モード変更は全利用者に即時反映、owner 切替では戻さない |
| IME 辞書 `ime_switch_dict(variant)` | M=1 | M は 0、他は OS32_ERR_NOSYS | 接続は変化しない | 候補と確定列は不変 |
| IME 辞書 `ime_user_delete(yomi, kanji)` | 共通学習辞書を操作。非空 yomi、kanji は NULL/空なら同じ読みにある全語 | 0 / −1=入力・接続なし / −2=prepare失敗 / −3=実行失敗 | 削除は全利用者に反映、表示中の候補コピーは変更しない。I/O回復で接続を開き直すことがある | 文字列は呼出し中有効に保つ。呼出し後に保持しない。取消/owner終了で削除を巻き戻さない |
| IME 辞書 `ime_user_export(path)` | 共通学習辞書の CSV 出力。非空 path | 0 / −1=入力・接続なし / −2=open / −3=prepare / −4=読取 / −5=書込失敗 | 成功は全件出力。出力先を create/truncate した後の失敗は空/途中のファイルを残し得る。学習辞書と候補コピーを変更しない | path は呼出し中有効。出力ファイルは owner終了で削除しない。B2 の入力 staging/副作用前拒否は T5a-1 で接続 |
| IME 辞書 `ime_user_clear()` | 共通学習辞書を全消去 | 0 / −1=接続なし / −2=実行失敗 | 以後の検索へ全体に反映。表示済み候補/未読確定列はコピーとして残る。I/O回復による再openあり | owner終了やparkで消去を巻き戻さない。FEP常駐辞書はアプリのUSER勘定・回収対象と別 |
| 実行 `exec_last_result(kind, code)` | 全呼び手。出力は各々 NULL 可、有効な書込先 | 0=記録あり、INVAL=なし (kind=NONE/code=0) | 全体の直前の同期 exec の1件。読みは非消費。次の exec_run 入口でNONEにし、完了/起動失敗で更新。exec_start/resume の GUI 子は更新しない | 呼び手へのコピーは次のexec後も有効。親子間で本人別に保存しない。fault/STOPも種別を保持し、park/resume単独では更新しない |
| GUI `gui_call(op, arg)` | 現在の実ownerを WM に渡す。arg の形式/寿命は各opの契約 | WM の返値 / 未登録NOSYS / 内部 OWNER_EXIT はINVAL | 公開OWNER_EXITをWMへ転送しない。TRIM_DONE はcoreのepoch/owner検査へ。その他は実ownerのまま正規WMへ配送、WM文脈/WAIT印を対で管理 | 同期opのargは呼出し中有効。parkしたWAITは保存フレームの復帰値として戻る。owner終了時の内部通知が窓等を取消 (GUI契約 (決定 `docs/design/sdk/include/os32/os32_gui_shared.md`)) |
| console `con_sink_read(buf, cap)` | 最初の有効な読取り主体が単一reader。非NULL buf、cap≥CON_SINK_REC_MAX | 完全レコードのコピーbyte数 / 空=0 / 入力INVAL / 別reader=EXIST | 空でもreaderを獲得。INVAL/EXISTは出力/リング/reader不変。park・子終了・enable/disableでは所有を返さず、reader本人の終了時だけ返す | コピーは呼び手所有。所有返却時にリングを捨てない。enable/disableはリング内容を捨てる。あふれは古いレコード単位で破棄 |

IME の検索候補は SQL の最大32行から C 側で31 B に切る前の表記の重複を除き、学習語の先行順位を保つが、減った分は取り直さず32件未満を許す。

CUI の候補/かな/未読確定列は1組であり、子が実際に読めば同じ列を進め、最後の読取り主体の終了で取消す。
子が読まなければ親の候補と辞書を保つ。ブロッキング IME 口は待機開始時に読取り主体を記録し、STOP/終了で取消す。
GUI の物理入力は raw→WM/FEP→Text または端末注入の1経路であり、cookedへ重ねて積まない。
GUI 中の IME ブロッキング口も注入済みバイトを直接返す。CUI/WM の通常操作、無効値、親子・parkの対照は
`check-x11-shared-host` / `check-gshell-host`、子正常/fault/STOP後の ESP0/caller・次KAPI・USER別heap勘定は
`check-memory-host` 内の `test_exec_r1.py` で検査する。NP21/W の実配送受入は PM が別に実施する。

### §3-3 出力ポインタの宣言 `out` (票 TASK_KAPI_OUTPUT_GUARD)

OS32 は **CR0.WP = 0** で走る (`sys/kern/mm/shlib.c` がカーネルからの書き込みで共有ライブラリを
張るため。[02_memory.md §2-1](02_memory.md) のページングの節)。そのため CPL=0 の KAPI ラッパは、
CPL=3 が出力引数に渡した**読み取り専用の USER ページ** — 共有ライブラリの `.text` / `.rodata`、
全アプリで同じ物理 — にも #PF を起こさずに書ける。ディスパッチャの早期検査
(`kapi_argptr` → `ring3_ptr_ok`) は「帯の中か」しか見ないので素通りする。

そこで **各エントリは出力ポインタを `out` で申告する**。`sdk/gen_kapi.py` が
`sys/kapi/kapi_generated.c` のラッパ先頭 (target を呼ぶ**前**) に検査を出す:

| 書式 | 意味 |
|---|---|
| `"out": [{"arg": "buf", "len": "size"}]` | `size` バイトの出力バッファ |
| `"out": [{"arg": "buf", "len": "count", "unit": 512}]` | `count` × `unit` バイト (`unit` は整数か C の式) |
| `"out": [{"arg": "info", "size": "sizeof(IdeInfo)"}]` | 固定長 (整数か C の式。式は kapi.json の `includes` で見える型のみ) |
| `"out": "none"` | 非 const のポインタが**入力**か関数ポインタ (`mem_free` / `sys_shm_lock` / `sys_shm_free` / `sys_ls` / `gui_register` / `ime_set_render`) |
| `"out": "target"` | target / body 自身が呼び手の出力範囲を検査する (`dev_blk_read` / `sys_time_now` / `pci_bind_info`)。生成wrapでの二重検査は不要 |

1 本の KAPI に出力が複数あるときは**全部を並べる**。生成されるコードは
**全範囲を検査してから target を呼ぶ**ので、2 つ目が不可のときに 1 つ目だけ書かれることはない。

検査の中身 (`sys/kern/exec/exec.c` の `ring3_user_ranges_writable`) は保存 caller の B1
managed walk。CR3 を切り替えず、ページごとに IRQ を保存して USER/RW と所有権を確認する。
**CPL=0 の直呼びと WM は素通し** (`ring3_guard_active` で判定)。
不合格は `ring3_fault_kill()`。長さの扱いは:

- **非零長では NULL を拒否**。NULL で長さを 0 に置き換えてはいけない。
- **長さ 0 / 負はアクセスしない** (`int` の負値は既存 target の処理へ渡す)。NULL・長さ0も範囲検査を通るが、target 自身の引数エラーは従来どおり。
- target は長さ 0 の範囲を読み書きしない (NULL でも触らない)。
- 個数 × 単位があふれたら `0xFFFFFFFF` = 必ず拒否。

`in` は wrap の検査だけに使う注記で、ABI・slot・型・版を変更しない。
`out` と同じ `arg` / `len` / `unit` / `size` の配列を指定し、全域を
`ring3_user_range_ok` (B1 USER/read) で確認する。長さ0は読まない。
非 const の入力 (raster表、redirectバッファ) にも使える。
`target: true` は既存target/bodyがB1で全域検査する場合に使い、既存の失敗戻り値を保つ。
DB bind・Host入力・PCMは`len`も併記する。動的な長さは`{"arg":"buf","target":true}`とする。`dev_blk_read/write` は検索した `Device.sect_size` と count の
積を overflow 検査してから全域を確認する (512/1024/2048対応)。
範囲を申告した引数は `kapi_argptr` の早期1番地検査から外し、NULL・長さ0を wrap に届ける。
その他の文字列・opaque・関数ポインタは `ring3_ptr_ok` が NULL を通し、
NULL の意味は wrap/target が決める (`sys_ls` の ctx、`v86_boot2` の second、
`gui_register` の pump の NULL は早期検査を通る)。文字列のNULまでの走査、
callbackやopaque値の意味・権限は、この長さ付き範囲注記とは別契約。

CPL=3 の `gfx_present_raster(NULL)` は固定長入力の拒否で kill、
`sys_redirect_fd_buf` は size の書込範囲に加えて len の読取範囲も検査し、
不正な len による範囲越境・桁あふれは target の切り詰めより前に kill する。
`mem_free(NULL)` を早期検査で kill していた修正途中の回帰は撤回し、
従来どおり target の no-op に届く。CPL=0 / WM の直呼びは既存 target の扱いを維持する。


---

### ソフト OPNA の実行

PC-98 の仮想 FM は列挙時に SND2_DEV_SOFT_CPU を持つ。open 後の caps で、読み込めたパックに応じて RHYTHM を返す。snd2_chip_run は書込みで立った縁を先に返し、それ以外は次の縁か出力の空き切れまで進める。戻りは正が縁のビット、0 が yield、負がエラー。正常終了の close は残りを提出し、reset → close は未提出の音を捨てる。実 FM の run は NOSYS。

### §3-4 公開 ABI の比較基点と破断

CI が比較元を明示する。main 取り込み候補は直前の main の SHA の生成物、途中の push は枝の分岐点の版の生成物と比べる。指定 SHA または対応する公開 ABI を取得できなければ ERROR とし、別の基点で代用しない。

対象 CPU ごとに既存の関数スロットの番号・名前・戻り型・引数型と順序、関数表容量、データ欄の名前・型・順序・位置、CRT のリンク実名と世代、公開構造体のサイズ・整列・フィールド位置を比較する。既存部分の意味と配置を保つ末尾追加には KAPI の版を上げる。内部の target・body だけの変更は公開差分に数えない。

公開構造体の予約の欄 (`pad`・`reserved` と、その後ろに数字の付いた名前) は、KAPI の版を上げれば、同じ範囲の中で名前の付いた欄に替えてよい。構造体のサイズ・整列とほかの欄の位置は変えず、最初の新しい欄は予約の欄の先頭に置く。この時は破断に数えない (ユーザー決定 2026-12-23、DECISIONS U96)。読む側は、古いカーネルが 0 を返す事を「記載なし」として扱う。値を返していない予約に限り、既に意味のある値を返している要素は、その意味のまま名付ける。配列の一部だけを使う時は、残りを `reserved2` のような新しい予約の名前にする。

互換性を壊す差分を許すのは、その差分を承認した変更で KAPI 版と ABI 世代の双方を上げ、当該コミット本文の `KAPI-Break:` 行が対象の口・欄・配置と破断の理由を特定する場合だけ。比較区間の別変更にある理由行で他の差分を免除しない。診断には基点・対象 CPU・変わった公開項目と新旧値を示す。

### §3-5 公開定義と生成物の同期

候補版の通常ビルドで KAPI 定義から公開スロット、表、C・Rust の宣言、CRT 実名・最低版・世代と配置刻印を生成し、そのビルドで得た成果物を使って候補の配布内容と照合する。独立した清浄ビルドによる再生成比較は main への取り込み候補だけで行う。本書の公開版・署名・順序・オフセット表も同じ定義に一致すること。対象 CPU の C・Rust の型として公開構造体の幅・整列・欄位置を確認し、その CPU の契約値と比べる。別 CPU の配置を流用しない。公開項目を増減・変更して比較基点と同じ版なら失敗する。公開定義に変化がない内部実装の修正には版上げを求めない。README や索引に数字を手で転記することは合格条件に含めない。

`tests/tools/kapi_sync.py` の `build` は link-sh の再生成直後に、生成 C の
`wrap_sys_halt` が `arch_kapi_wait_once()` を呼び、`sys_halt()` を直接呼ばないことと、
`sys/include/ppc_kapi_adapter_generated.h` が空でないことを確認する。

リポジトリ直下で `python3 -B tests/tools/kapi_sync.py --write-table` を実行すると、次の関数表だけを更新する。先頭の magic と version は各 4 バイト、関数ポインタも両 CPU で 4 バイト。固定配置のデータ欄は §4 の「データフィールド」を参照。

<!-- KAPI functions begin -->

| Offset | フィールド | プロトタイプ |
|---|---|---|
| 0x08 | get_tick | `u32(void)` |
| 0x0C | kprintf | `void(u8 attr, const char *fmt, ...)` |
| 0x10 | rtc_read | `void(void *rtc_time)` |
| 0x14 | sys_reboot | `void(void)` |
| 0x18 | sys_halt | `void(void)` |
| 0x1C | sys_time | `os_time_t(void)` |
| 0x20 | sys_get_build_info | `void(char *buf, int size)` |
| 0x24 | sys_yield | `i32(void)` |
| 0x28 | sys_time_now | `int(u32 *lo, u32 *hi)` |
| 0x2C | caller_identity | `int(u32 *app, u32 *owner, u32 *generation)` |
| 0x30 | kdebug_call | `i32(u32 op, void *buf, u32 size)` |
| 0x34 | sys_ver_info | `int(void *out, u32 size)` |
| 0x38 | boot_token_get | `void(u8 *out)` |
| 0x3C | io_policy_set | `int(const void *bytes, unsigned int len)` |
| 0x40 | io_policy_get | `int(void *bytes, unsigned int cap, unsigned int *needed)` |
| 0x44 | io_policy_reset | `int(void)` |
| 0x48 | io_pump | `int(unsigned int budget_us)` |
| 0x4C | mem_alloc | `void *(u32 size)` |
| 0x50 | mem_free | `void(void *ptr)` |
| 0x54 | kmalloc_total | `u32(void)` |
| 0x58 | kmalloc_used | `u32(void)` |
| 0x5C | kmalloc_free | `u32(void)` |
| 0x60 | paging_enabled | `int(void)` |
| 0x64 | sys_get_mem_kb | `u32(void)` |
| 0x68 | sys_shm_alloc | `void *(int blocks)` |
| 0x6C | sys_shm_lock | `int(void *ptr)` |
| 0x70 | sys_shm_free | `int(void *ptr)` |
| 0x74 | paging_is_present | `int(u32 addr)` |
| 0x78 | sys_ram_kb | `u32(void)` |
| 0x7C | mem_map | `void *(u32 bytes, void *hint, u32 flags)` |
| 0x80 | mem_unmap | `int(void *base, u32 bytes)` |
| 0x84 | mem_stat | `i32(i32 app_id, void *out, u32 size)` |
| 0x88 | exec_run | `int(const char *path)` |
| 0x8C | sys_exit | `void(int status)` |
| 0x90 | sys_switch_shell | `int(const char *path)` |
| 0x94 | exec_start | `i32(const char *cmdline)` |
| 0x98 | exec_resume | `i32(i32 app_id, i32 wait_ret)` |
| 0x9C | exec_park | `i32(void)` |
| 0xA0 | exec_kill | `i32(i32 app_id)` |
| 0xA4 | exec_app_state | `i32(i32 app_id)` |
| 0xA8 | exec_abort_clear | `i32(void)` |
| 0xAC | launch_req | `i32(const char *cmdline)` |
| 0xB0 | launch_pending | `i32(void)` |
| 0xB4 | launch_take | `i32(char *buf, u32 cap, i32 *requester, i32 *kind, i32 *arg)` |
| 0xB8 | launch_report | `i32(i32 token, i32 rc)` |
| 0xBC | launch_poll | `i32(i32 token, i32 *status)` |
| 0xC0 | launch_cancel | `i32(i32 token)` |
| 0xC4 | launch_child | `i32(i32 id)` |
| 0xC8 | exec_last_result | `int(int *kind, int *code)` |
| 0xCC | exec_stop_culprit | `i32(void)` |
| 0xD0 | sys_unlink | `int(const char *path)` |
| 0xD4 | sys_rename | `int(const char *oldpath, const char *newpath)` |
| 0xD8 | sys_mkdir | `int(const char *path)` |
| 0xDC | sys_ls | `int(const char *path, void *cb, void *ctx)` |
| 0xE0 | sys_mount | `int(const char *prefix, const char *dev, const char *fs)` |
| 0xE4 | sys_umount | `void(const char *prefix)` |
| 0xE8 | sys_is_mounted | `int(const char *prefix)` |
| 0xEC | sys_chdir | `int(const char *path)` |
| 0xF0 | sys_getcwd | `const char *(void)` |
| 0xF4 | vfs_devname | `const char *(const char *prefix)` |
| 0xF8 | vfs_sync | `int(void)` |
| 0xFC | sys_rmdir | `int(const char *path)` |
| 0x100 | path_get_drive | `const char *(void)` |
| 0x104 | path_get_cwd | `const char *(void)` |
| 0x108 | path_set_drive | `int(const char *d)` |
| 0x10C | path_set_cwd | `void(const char *p)` |
| 0x110 | path_parse | `void(const char *input, void *result)` |
| 0x114 | sys_open | `int(const char *path, int mode)` |
| 0x118 | sys_close | `void(int fd)` |
| 0x11C | sys_read | `int(int fd, void *buf, u32 size)` |
| 0x120 | sys_write | `int(int fd, const void *buf, u32 size)` |
| 0x124 | sys_lseek | `int(int fd, int offset, int whence)` |
| 0x128 | sys_isatty | `int(int fd)` |
| 0x12C | sys_stat | `int(const char *path, OS32_Stat *buf)` |
| 0x130 | sys_fstat | `int(int fd, OS32_Stat *buf)` |
| 0x134 | sys_redirect_fd | `int(int fd, const char *path, int mode)` |
| 0x138 | sys_reset_redirect | `void(int fd)` |
| 0x13C | sys_is_redirected | `int(int fd)` |
| 0x140 | sys_pipe_alloc | `int(void)` |
| 0x144 | sys_pipe_free | `void(int id)` |
| 0x148 | sys_pipe_get_buf | `u8 *(int id)` |
| 0x14C | sys_pipe_get_len | `u32(int id)` |
| 0x150 | sys_pipe_clear | `void(int id)` |
| 0x154 | sys_redirect_fd_buf | `int(int fd, u8 *buf, u32 size, u32 len)` |
| 0x158 | sys_redirect_get_buf_len | `u32(int fd)` |
| 0x15C | sys_set_mtime | `int(const char *path, u32 mtime)` |
| 0x160 | sys_umount_checked | `int(const char *prefix)` |
| 0x164 | sys_ls_window | `int(const char *path, u32 skip, OS32_LsPacket *out)` |
| 0x168 | sys_unlink_target | `int(const char *path)` |
| 0x16C | sys_same_file | `int(const char *first, const char *second)` |
| 0x170 | dev_count | `int(void)` |
| 0x174 | dev_get_info | `int(int idx, char *name, int nm, int *type, u32 *sects)` |
| 0x178 | ide_init | `void(void)` |
| 0x17C | ide_drive_present | `int(int drv)` |
| 0x180 | ide_identify | `int(int drv, void *info)` |
| 0x184 | ide_read_sector | `int(int drv, u32 lba, void *buf)` |
| 0x188 | ext2_format | `int(int drv, u32 sectors)` |
| 0x18C | ide_write_sector | `int(int drv, u32 lba, const void *buf)` |
| 0x190 | ide_write_sectors | `int(int drv, u32 lba, u32 cnt, const void *buf)` |
| 0x194 | ide_get_info | `int(int drv, void *info)` |
| 0x198 | loop_attach | `int(const char *path, int slot)` |
| 0x19C | loop_detach | `void(int slot)` |
| 0x1A0 | loop_status | `int(int slot, u32 *total, int *bps)` |
| 0x1A4 | dev_blk_read | `int(const char *dev_name, u32 lba, int count, void *buf)` |
| 0x1A8 | dev_blk_write | `int(const char *dev_name, u32 lba, int count, const void *buf)` |
| 0x1AC | pci_count | `int(void)` |
| 0x1B0 | pci_get | `int(u32 idx, void *out)` |
| 0x1B4 | pci_cfg_read32 | `u32(u32 bus, u32 dev, u32 fn, u32 reg)` |
| 0x1B8 | pci_bind_info | `int(u32 idx, void *out)` |
| 0x1BC | ext2_format_at | `int(int drv, u32 start_lba, u32 length)` |
| 0x1C0 | dev_mount_count | `int(int drv)` |
| 0x1C4 | hdd_geom_info | `int(int drv, HddGeom *out)` |
| 0x1C8 | boot_image_info | `int(BootImageInfo *out)` |
| 0x1CC | sfs_begin | `int(void)` |
| 0x1D0 | sfs_end | `int(int exit_code)` |
| 0x1D4 | install_begin | `int(const InstallPlanV1 *plan, u32 *handle)` |
| 0x1D8 | install_rescan | `int(u32 handle)` |
| 0x1DC | install_end | `int(u32 handle, u32 outcome)` |
| 0x1E0 | install_begin_replace | `int(const InstallPlanV1 *plan, u32 *handle)` |
| 0x1E4 | ide_flush | `int(int drv)` |
| 0x1E8 | hd0_root_lba | `int(u32 *out)` |
| 0x1EC | db_open | `int(const char *path)` |
| 0x1F0 | db_close | `int(int handle)` |
| 0x1F4 | db_exec | `int(int handle, const char *sql)` |
| 0x1F8 | db_prepare | `int(int handle, const char *sql)` |
| 0x1FC | db_step | `int(int handle)` |
| 0x200 | db_column_int | `int(int handle, int col)` |
| 0x204 | db_column_text | `const char *(int handle, int col)` |
| 0x208 | db_finalize | `int(int handle)` |
| 0x20C | db_last_error | `const char *(int handle)` |
| 0x210 | db_mem_used | `u32(void)` |
| 0x214 | db_open_existing | `int(const char *path, int writable)` |
| 0x218 | db_prepare_only | `int(int handle, const char *sql)` |
| 0x21C | db_bind_int | `int(int handle, int index, int value)` |
| 0x220 | db_bind_text | `int(int handle, int index, const char *text, int length)` |
| 0x224 | db_bind_blob | `int(int handle, int index, const void *data, int length)` |
| 0x228 | db_bind_null | `int(int handle, int index)` |
| 0x22C | db_error_code | `int(int handle)` |
| 0x230 | serial_init | `void(u32 baud)` |
| 0x234 | serial_puts | `void(const char *s)` |
| 0x238 | serial_getchar | `int(void)` |
| 0x23C | serial_putchar | `int(u8 ch)` |
| 0x240 | serial_trygetchar | `int(void)` |
| 0x244 | serial_is_initialized | `int(void)` |
| 0x248 | np2_detect | `int(void)` |
| 0x24C | np2_get_version | `void(char *buf, int size)` |
| 0x250 | np2_get_cpu | `void(char *buf, int size)` |
| 0x254 | np2_get_clock | `void(char *buf, int size)` |
| 0x258 | np2_check_hostdrv | `int(char *buf, int size)` |
| 0x25C | rshell_set_active | `void(int active)` |
| 0x260 | host_open | `i32(const char *req, u32 len)` |
| 0x264 | host_status | `i32(i32 h, u32 *status, u32 *length)` |
| 0x268 | host_read | `i32(i32 h, void *buf, u32 cap)` |
| 0x26C | host_write | `i32(i32 h, const void *buf, u32 len)` |
| 0x270 | host_close | `i32(i32 h)` |
| 0x274 | serial_init_vfast | `int(u32 baud)` |
| 0x278 | serial_get_status | `int(u32 *mode, u32 *baud, u32 *fifo)` |
| 0x27C | serial_diag | `int(SerialDiag *out)` |
| 0x280 | host_notice_read | `int(u32 generation, u32 service, HostNotice *out)` |
| 0x284 | host_notice_serial | `u32(void)` |
| 0x288 | tvram_clear | `void(void)` |
| 0x28C | tvram_putchar_at | `void(int x, int y, char ch, u8 attr)` |
| 0x290 | tvram_putkanji_at | `void(int x, int y, u16 jis, u8 attr)` |
| 0x294 | tvram_scroll | `void(void)` |
| 0x298 | kcg_init | `void(void)` |
| 0x29C | kcg_set_scale | `void(int s)` |
| 0x2A0 | shell_putchar | `void(char ch, u8 attr)` |
| 0x2A4 | shell_print_utf8 | `void(const char *utf8_str, u8 color)` |
| 0x2A8 | console_get_cursor_x | `int(void)` |
| 0x2AC | console_get_cursor_y | `int(void)` |
| 0x2B0 | console_set_cursor | `void(int x, int y)` |
| 0x2B4 | console_get_size | `void(int *w, int *h)` |
| 0x2B8 | kcg_read_ank | `void(u8 ch, u8 *buf)` |
| 0x2BC | kcg_read_kanji | `void(u16 jis_code, u8 *buf)` |
| 0x2C0 | tvram_readchar_at | `void(int x, int y, u16 *code, u8 *attr)` |
| 0x2C4 | tvram_reverse_cell | `int(int x, int y)` |
| 0x2C8 | kcg_load_font | `int(const char *path)` |
| 0x2CC | con_sink_read | `i32(void *buf, u32 cap)` |
| 0x2D0 | con_sink_stat | `i32(u32 *pending, u32 *dropped)` |
| 0x2D4 | unicode_to_jis | `u16(u32 cp)` |
| 0x2D8 | font_source_open | `i32(const char *path, u32 *out_id, u32 *out_size)` |
| 0x2DC | font_source_read_at | `i32(u32 id, u32 offset, void *dst, u32 len)` |
| 0x2E0 | font_source_close | `i32(u32 id)` |
| 0x2E4 | con_sink_capture | `int(u32 op)` |
| 0x2E8 | kbd_trygetchar | `int(void)` |
| 0x2EC | kbd_getchar | `int(void)` |
| 0x2F0 | kbd_getkey | `int(void)` |
| 0x2F4 | kbd_trygetkey | `int(void)` |
| 0x2F8 | kbd_get_modifiers | `u32(void)` |
| 0x2FC | ime_getchar | `int(void)` |
| 0x300 | ime_trygetchar | `int(void)` |
| 0x304 | ime_toggle | `void(void)` |
| 0x308 | ime_is_active | `int(void)` |
| 0x30C | ime_set_mode | `void(int mode)` |
| 0x310 | ime_get_mode | `int(void)` |
| 0x314 | ime_getkey | `int(void)` |
| 0x318 | kbd_is_pressed | `int(int scancode)` |
| 0x31C | mouse_poll | `void(void *info)` |
| 0x320 | mouse_available | `int(void)` |
| 0x324 | mouse_set_bounds | `void(i16 x_min, i16 y_min, i16 x_max, i16 y_max)` |
| 0x328 | mouse_cursor_set_mode | `void(int mode)` |
| 0x32C | mouse_cursor_show | `void(void)` |
| 0x330 | mouse_cursor_hide | `void(void)` |
| 0x334 | ime_switch_dict | `int(int variant)` |
| 0x338 | ime_user_list | `int(const char *yomi_prefix, void *out, int max)` |
| 0x33C | ime_user_delete | `int(const char *yomi, const char *kanji)` |
| 0x340 | ime_user_export | `int(const char *path)` |
| 0x344 | ime_user_clear | `int(void)` |
| 0x348 | ime_trygetkey | `int(void)` |
| 0x34C | kbd_dropped_count | `u32(void)` |
| 0x350 | kbd_trygetrawkey | `int(void)` |
| 0x354 | ime_feed_key | `int(int keydata)` |
| 0x358 | ime_set_render | `void(void *table)` |
| 0x35C | kbd_inject | `i32(const u8 *utf8, u32 len)` |
| 0x360 | kbd_inject_pending | `u32(void)` |
| 0x364 | kbd_peekkey | `int(void)` |
| 0x368 | kbd_trygetchar_local | `int(void)` |
| 0x36C | kbd_diag | `int(KbdDiag *out)` |
| 0x370 | kbd_diag_log | `int(u32 after_seq, KbdDiagLogEnt *out, int max)` |
| 0x374 | ime_dict_info | `int(int key, int offset, char *out, int capacity)` |
| 0x378 | ime_dict_suspend | `int(int on)` |
| 0x37C | in2_pad_state | `int(u32 slot, IN2_PadState *o)` |
| 0x380 | in2_pad_caps | `int(u32 slot, IN2_PadCaps *o)` |
| 0x384 | in2_pad_vibrate | `int(u32 slot, const IN2_Vibration *v)` |
| 0x388 | in2_dev_count | `int(void)` |
| 0x38C | in2_dev_info | `int(u32 i, IN2_DevInfo *o)` |
| 0x390 | in2_read | `int(IN2_Event *out, u32 max)` |
| 0x394 | in2_key_state | `int(u8 *out)` |
| 0x398 | in2_mouse_state | `int(IN2_MouseState *o)` |
| 0x39C | in2_acquire | `int(u32 flags)` |
| 0x3A0 | in2_unacquire | `int(void)` |
| 0x3A4 | in2_status | `int(IN2_Status *o)` |
| 0x3A8 | in2_wm_state | `int(IN2_WmState *o)` |
| 0x3AC | kbd_policy_set | `int(const void *wire, u32 length)` |
| 0x3B0 | kbd_policy_get | `int(void *wire, u32 capacity, u32 *needed)` |
| 0x3B4 | kbd_policy_reset | `int(void)` |
| 0x3B8 | kbd_policy_context_set | `int(u32 context, u32 flags)` |
| 0x3BC | kbd_policy_command_begin | `int(void)` |
| 0x3C0 | kbd_policy_command_end | `int(void)` |
| 0x3C4 | kbd_policy_delivery_set | `int(u32 mode)` |
| 0x3C8 | kbd_policy_action_read | `int(KbdPolicyAction *out, u32 max)` |
| 0x3CC | kbd_policy_key_read | `int(KbdPolicyKey *out, u32 max)` |
| 0x3D0 | fm_startup_sound | `void(void)` |
| 0x3D4 | fm_play_mml | `void(const char *mml)` |
| 0x3D8 | buz_on | `void(void)` |
| 0x3DC | buz_off | `void(void)` |
| 0x3E0 | snd_bgm_play | `void(const char *mml)` |
| 0x3E4 | snd_bgm_stop | `void(void)` |
| 0x3E8 | snd_bgm_is_playing | `int(void)` |
| 0x3EC | snd_se_play | `void(int se_id)` |
| 0x3F0 | snd_se_play_raw | `void(int note, int duration_ticks, int tone)` |
| 0x3F4 | snd_set_master | `void(int enable)` |
| 0x3F8 | snd_bgm_set_persist | `void(int persist)` |
| 0x3FC | fm_note_on | `void(int ch, int note)` |
| 0x400 | fm_note_off | `void(int ch)` |
| 0x404 | fm_set_tone_num | `void(int ch, int tone_num)` |
| 0x408 | ssg_tone | `void(int ch, u16 period)` |
| 0x40C | ssg_volume | `void(int ch, u8 vol)` |
| 0x410 | ssg_all_off | `void(void)` |
| 0x414 | snd_focus | `i32(int app_id)` |
| 0x418 | pcm_open | `int(u32 rate)` |
| 0x41C | pcm_write | `int(const void *buf, u32 bytes)` |
| 0x420 | pcm_status | `int(u32 *free_bytes, u32 *counters)` |
| 0x424 | pcm_close | `int(void)` |
| 0x428 | pcm_set_volume | `int(u32 percent)` |
| 0x42C | snd2_dev_count | `int(void)` |
| 0x430 | snd2_dev_info | `int(u32 dev, SND2_DevInfo *o)` |
| 0x434 | snd2_caps | `int(u32 dev, SND2_Caps *o, u32 size)` |
| 0x438 | snd2_dsp_unit | `int(u32 dev, u32 unit, SND2_DspUnit *o)` |
| 0x43C | snd2_dsp_param | `int(u32 dev, u32 unit, u32 i, SND2_DspParam *o)` |
| 0x440 | snd2_dsp_insert | `int(u32 stream, u32 unit, const i32 *params, u32 n)` |
| 0x444 | snd2_dsp_process | `int(u32 dev, u32 unit, const i32 *params, u32 n, const void *in, void *out, u32 frames, u32 fmt_index)` |
| 0x448 | snd2_stream_open | `int(const SND2_StreamDesc *d, u32 *stream)` |
| 0x44C | snd2_stream_write | `int(u32 stream, const void *buf, u32 bytes)` |
| 0x450 | snd2_stream_start | `int(u32 stream)` |
| 0x454 | snd2_stream_pause | `int(u32 stream)` |
| 0x458 | snd2_stream_pos | `int(u32 stream, SND2_Pos *o)` |
| 0x45C | snd2_stream_wait | `int(u32 stream, u32 frame, u32 timeout_ms)` |
| 0x460 | snd2_stream_volume | `int(u32 stream, u32 left, u32 right)` |
| 0x464 | snd2_stream_close | `int(u32 stream, u32 how)` |
| 0x468 | av_focus_set | `int(int owner)` |
| 0x46C | av_focus_get | `int(void)` |
| 0x470 | snd2_chip_caps | `int(u32 dev, SND2_ChipCaps *o, u32 size)` |
| 0x474 | snd2_chip_open | `int(u32 dev, u32 *h)` |
| 0x478 | snd2_chip_write | `int(u32 h, const SND2_RegW *w, u32 n)` |
| 0x47C | snd2_chip_read | `int(u32 h, u32 bank, u32 what, u32 reg)` |
| 0x480 | snd2_chip_reset | `int(u32 h)` |
| 0x484 | snd2_chip_close | `int(u32 h)` |
| 0x488 | snd2_chip_run | `int(u32 h)` |
| 0x48C | gui_call | `int(u32 op, u32 arg)` |
| 0x490 | gui_register | `int(void *handler, void *pump)` |
| 0x494 | surface_query | `int(u32 role, OS32_SurfaceQueryResult *out)` |
| 0x498 | surface_lease | `int(u32 role, const OS32_SurfaceRef *ref, u32 access, OS32_LeaseView *out)` |
| 0x49C | surface_unlease | `int(u32 token)` |
| 0x4A0 | gfx2_adapter_count | `int(void)` |
| 0x4A4 | gfx2_adapter_info | `int(u32 a, GFX2_AdapterInfo *o)` |
| 0x4A8 | gfx2_adapter_gen | `int(u32 a, u32 *gen)` |
| 0x4AC | gfx2_caps | `int(u32 a, GFX2_Caps *o, u32 size)` |
| 0x4B0 | gfx2_check_op | `int(u32 a, const GFX2_Op *shape, u32 sfmt, u32 dfmt, u32 spool, u32 dpool, u32 *how)` |
| 0x4B4 | gfx2_surface_create | `int(u32 a, u16 w, u16 h, u8 fmt, u8 pool, u8 usage, u32 *sid)` |
| 0x4B8 | gfx2_surface_free | `int(u32 sid)` |
| 0x4BC | gfx2_surface_desc | `int(u32 sid, GFX2_SurfaceDesc *o)` |
| 0x4C0 | gfx2_screen_surface | `int(u32 a, u32 head, u32 role, u32 *sid)` |
| 0x4C4 | gfx2_lock | `int(u32 sid, u32 flags, void **va, u32 *pitch)` |
| 0x4C8 | gfx2_unlock | `int(u32 sid)` |
| 0x4CC | gfx2_submit | `int(u32 a, const GFX2_Op *ops, u32 n, u32 gen, u32 *done, u32 *fence)` |
| 0x4D0 | gfx2_fence_wait | `int(u32 a, u32 fence, u32 deadline_ms)` |
| 0x4D4 | gfx2_fence_query | `int(u32 a, u32 *completed, u32 *failed_upto)` |
| 0x4D8 | gfx2_head_info | `int(u32 a, u32 head, GFX2_HeadInfo *o)` |
| 0x4DC | gfx2_connector_info | `int(u32 a, u32 c, GFX2_ConnectorInfo *o)` |
| 0x4E0 | gfx2_connector_edid | `int(u32 a, u32 c, u32 block, u8 *out128)` |
| 0x4E4 | gfx2_mode_count | `int(u32 a, u32 head, u32 fmt)` |
| 0x4E8 | gfx2_mode_get | `int(u32 a, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *o)` |
| 0x4EC | gfx2_mode_set | `int(u32 a, u32 head, u32 conn_mask, u32 mode_id, u32 sid)` |
| 0x4F0 | gfx2_flip | `int(u32 a, u32 head, u32 sid, u32 flags, u32 deadline_ms)` |
| 0x4F4 | gfx2_vblank_wait | `int(u32 a, u32 head, u32 after, u32 deadline_ms, u32 *seen)` |
| 0x4F8 | gfx2_palette | `int(u32 a, u32 first, u32 count, const u32 *xrgb)` |
| 0x4FC | gfx2_gamma | `int(u32 a, u32 head, const u16 *rgb768)` |
| 0x500 | gfx2_cursor_image | `int(u32 a, u32 head, u32 sid)` |
| 0x504 | gfx2_cursor_move | `int(u32 a, u32 head, i32 x, i32 y)` |
| 0x508 | gfx2_cursor_show | `int(u32 a, u32 head, u32 show)` |
| 0x50C | gfx2_dpms | `int(u32 a, u32 head, u32 state)` |
| 0x510 | gfx2_present | `int(u32 a, u32 head, i16 x, i16 y, u16 w, u16 h)` |
| 0x514 | gfx2_display_enter | `int(u32 mode, u32 *adapter, u32 *gen)` |
| 0x518 | gfx2_display_leave | `int(u32 adapter)` |
| 0x51C | gfx2_palette_get | `int(u32 a, u32 first, u32 count, u32 *rgb)` |
| 0x520 | gfx2_session_info | `int(u32 a, GFX2_SessionInfo *out)` |
| 0x524 | osri_show | `int(const char *path, u32 duration_ms)` |
| 0x528 | gfx2_extended | `int(u32 a, u32 gen, const GFX2_ExtHeader *cmd)` |
| 0x52C | gfx2_ext_caps | `int(u32 a, u32 gen, u32 code, GFX2_ExtCaps *out)` |
| 0x530 | gfx2_check_actual | `int(u32 a, u32 gen, const GFX2_Op *op, u32 *how)` |
| 0x534 | gfx2_present_draw | `int(u32 a, u32 head, i16 x, i16 y, u16 w, u16 h)` |
| 0x538 | gfx2_surface_free_ref | `int(u32 a, u32 alloc_ag, u32 sid, u32 sg, u32 *gone)` |
| 0x53C | pc98_display | `int(u32 op, u32 sid, u32 addr, u32 bytes)` |
| 0x540 | v86_selftest | `int(void)` |
| 0x544 | v86_disktest | `int(const char *path)` |
| 0x548 | v86_boot | `int(const char *path)` |
| 0x54C | v86_boot2 | `int(const char *path, const char *second)` |
| 0x550 | v86_gdc_capture | `int(int mode, V86Gcap *out)` |
| 0x554 | v86s_begin | `int(const V86_Begin *b, u32 *sid)` |
| 0x558 | v86s_run | `int(u32 sid, const V86_RunIn *in, V86_Exit *ex)` |
| 0x55C | v86s_reserved_329 | `int(void)` |
| 0x560 | v86s_end | `int(u32 sid)` |
| 0x564 | v86s_run_batch | `int(u32 sid, const void *in, void *batch)` |
| 0x568 | bootcfg_get | `int(const char *key, char *out, u32 cap)` |
| 0x56C | bootcfg_update | `int(const char *key, const char *val, int only_existing)` |
| 0x570 | sys_time_set | `int(const char *text)` |
| 0x574 | ime_user_add | `int(const char *yomi, const char *kanji)` |
| 0x578 | sys_fs_info | `int(const char *path, u32 index, OS32_FsInfo *out, u32 size)` |
| 0x57C | ext2_raw_open | `int(const char *dev, int write, u32 *sectors)` |
| 0x580 | ext2_raw_io | `int(int write, u32 sector, u32 count, void *buf)` |
| 0x584 | ext2_check_request | `int(const char *dev, int mode)` |
| 0x588 | sys_lseek64 | `int(int fd, const OS32_Off64 *off, int whence, OS32_Off64 *out)` |
| 0x58C | sys_stat64 | `int(const char *path, OS32_Stat64 *buf, u32 size)` |
| 0x590 | sys_fstat64 | `int(int fd, OS32_Stat64 *buf, u32 size)` |
| 0x594 | fat_format | `int(int drv)` |
| 0x598 | dev_info | `int(int idx, OS32_DevInfo *out, u32 size)` |

<!-- KAPI functions end -->

v116 の dev_info は装置へ問い合わせず、登録済みの値を最大 52 バイト写して 0 を返す。
先頭の size は写したバイト数。続いて type、sect_size (不明なら 0)、総セクタ数の下位・上位 (以上各 u32)、name[32]。
NULL・4 バイト未満は INVAL、範囲外の idx は NOTFOUND。失敗時は書かない。
ただし CPL=3 で NULL と size > 0 を渡すと、生成ラッパーが呼び手を先に止める (dev_info・mem_stat・kdebug_call)。
MemStat は従来の 220 バイトに ram_kb、phys_top_kb (各 u32) を追加。
kdebug_call の KDEBUG_OP_HOST_EMU (21) は PC-98 で NP21/W なら 1 と終端付きの版、ほかは 0 と空文字列。
NULL・長さ 0 は INVAL。PowerMac は NOSYS。

- `gfx2_lock` は DRAW 結合中の走査面は READONLY・DISCARD も OS32_ERR_BUSY。
- `gfx2_submit` は DRAW 結合中の走査面への raw 読み書きは拡張 2D も OS32_ERR_BUSY。束全体を実行せず done は 0。
- `gfx2_present` は DRAW 結合中は OS32_ERR_BUSY。層の箱の中だけは present_draw 前の DRAW が表示されることがある。

v112 の `sys_lseek64` は `OS32_Off64` の lo、hi (各 u32) を 2 の補数の
相対量として受け、成功時だけ絶対位置を out に書いて 0 を返す。
fd 0 はファイルからの `<` の時だけ動き、端末とパイプは INVAL。fd 1・2 と、旧 `sys_lseek` の fd 0 も INVAL。
`sys_stat64` と `sys_fstat64` は `OS32_Stat64` (44 バイト) の先頭から
指定長と構造体長の小さい方までを書き、先頭の size に書いた長さを返す。
size 欄を収められないときは INVAL。st_size_lo と st_size_hi はバイト数の下位・上位各 32 ビット。
st_blocks は 512 バイト単位の u32。旧 OS32_Stat の配置は変わらない。
一覧の 264 バイトのうち末尾 3 バイトは size_hi (下位の桁から順)。
C では `OS32_LS_SIZE_HI(entry)` で上位を、Rust では `entry.size64()` で全体を読む。
open と seek の上限は [大きいファイルと FD](06_filesystem.md#大きいファイルと-fd) に従う。

`ext2_raw_open` は装置名 (hdU、hdUpN、loU) または / で始まるマウント先と
write (0 読み、1 修復) を受け、区画長をセクタ数で返す。
マウント先の末尾の / は umount と同様に扱う。HDD の装置名は同じ名前で付いた ext2 を選ぶ。
戻り値は 0 未マウント、1 マウント中、2 根。非 ext2 のマウントは OS32_EXT2_NOT_EXT2、
修復用に開く区画が別名でマウント中の HDD 区画と物理的に重なる場合や、
根以外のマウントを FD が使用中の場合は OS32_ERR_BUSY。失敗と ext2 の着脱で選択を捨てる。
`ext2_raw_io` は区画内の 512 バイト単位で転送し、成功は 0。書き込みには未マウント、
修復用 open と前景の書き込み許可が必要。S2 の `ext2_check_request` は OS32_ERR_NOSYS を返す。

`in2_mouse_state` を WM が呼ぶと dx = dy = 0、現在の 5 ボタン、WM 専用の wheel (正は奥へ) を返す。
WM の wheel だけを消し、前景アプリの dx・dy・wheel は残す。

`sys_read` が負を返した時、バッファの中身は不定。

### ファイルシステム容量 (v109)

常駐 VFS の表を読む。path が NULL なら導入中の非表示 HD を省いて表の順に
0 から列挙し、末尾は OS32_ERR_NOTFOUND。指定時は index を無視してパスを解決し、
最長一致のマウントを返す。存在確認はしない。解決エラーはそのまま、該当なしは OS32_ERR_NOMOUNT。
成功は 0。size が 288 未満または CPL0 で out が NULL なら OS32_ERR_INVAL。
CPL3 は通常の出力範囲検査を通す。書く長さは min(size, 296)。v109 の 288 バイトも受ける。
OS32_FsInfo は size (書いた長さ)、block_size (バイト)、total_blocks、free_blocks
の u32 が順に続き、オフセット 16 に dev[16]、32 に prefix[256]。
v111 から 288 に part_start、292 に part_sectors (各 u32、HDD の物理 LBA とセクタ数。HDD 以外は両方 0)。
total_blocks が 0 なら容量不明。ext2 は予約を引かず、FAT はマウント時の媒体の値を使う。

### 単語登録 (v107)

`int ime_user_add(const char *yomi, const char *kanji)` は FEP 部品の学習 DB に登録する。
両方とも NUL を除く 1〜31 バイトの UTF-8。読みは U+3041〜U+3096 と「ー」のみ (最大 10 字)、
表記は U+0020 未満と U+007F を除く。CP932 への変換可否は問わない。
成功は 0。NULL・コピー失敗・形式違反は OS32_ERR_INVAL、FEP または学習 DB が使えなければ
OS32_ERR_NOSYS、書き込み失敗は OS32_ERR_IO。

### 時刻の設定 (v106)

`sys_time_set(text)` は `YYYY-MM-DD HH:MM:SS` (2000〜2039 年) を検証し、時刻の基点と RTC を更新する。成功 0、誤った書式・暦は `OS32_ERR_INVAL`。文字列の上限は終端を含む 20 B。`rtc_read` の 7 バイトの ABI は維持する。

### 起動設定の取得と更新 (v105)

両機種で `/etc/system.cfg` は UTF-8 の JSON オブジェクト。BOM なし、ルート込み 32 段まで、空白を含め 1 以上 `SYS_CFG_PAGES * MEM_PAGE_SIZE` 未満のバイト数 (既定上限 4095)。ほかの設定ファイルは行形式のまま。旧設定は原文を退避し、ホストで `python3 tools/convert_system_cfg.py 原文 出力先` を使う。コメントは原文に残る。移せない値はエラーで出力を変更しない。

- `bootcfg_get` は直下の指定名の初出を引用符なしで返す。cap は正、cap−1 バイトまでと NUL。成功 1、ファイルやキーの欠落・個別不正 0、文書不正・過長・読取や確保の失敗 −1。成功以外は空文字列。
- `bootcfg_update` は検証後に初出の値だけを交換する。未知名・後続の重複・空白は維持する。不在なら追加し、ファイルがなければ作る。only_existing が非ゼロなら不在時は何もしない。成功 0、入力文書または更新結果の過長 +1023、その他の失敗は負。文書不正なら保存しない。切詰め後の短い書込みも失敗で、原状は保証しない。
- key と val はそれぞれ NUL 込み 256 バイトまで。GUI、UISND (GUI の操作音・起動音、既定 1)、KDEBUG、BOOTSERIAL、CONSOLE_DUAL、E82557、E82557_PHYVENDOR、USBDIAG、SFS_LAN は 0 または 1。GSERIAL_TIMEOUT は 0〜21474836 秒。SHELL_IDLE_REBOOT は 0〜21474836 分 (常駐シェルが読む、[07_shell](07_shell.md) §7-7)。整数は数字だけで、更新時に秒の先頭ゼロを除く。
- 文字列はエスケープなしの印字 ASCII。GFX と GFXDIAG は未知語も取得可。更新は順に auto/pc98/pegc/cirrus/geforce/trident と stripes/altwin/off に限る。SFS_LAN_PEER は空かコロン区切りの 16 進 2 桁 6 組。 [LANG](design/lib/os32_msg.md) は英小文字 2〜3 字。

## §4 KernelAPI 構造体レイアウト

### §4-0 データ欄の固定配置とヘッダ v3 (v63、票 TASK_KAPI_DATA_FIELDS)

v62 まではデータ欄 (`sbrk_heap_limit` / `shm_base`) を関数表の**直後**に置いていたので、
関数を 1 つ足すたびにオフセットが 4 バイト動き、旧バイナリが黙って別の値を読んでいた
(v61 のアプリを v62 で走らせると malloc が全部 ENOMEM)。v63 から:

| 項目 | 値 | 正典 |
|---|---|---|
| 関数表の容量 R | **384** スロット (`KAPI_FUNC_CAPACITY`) | `sdk/kapi.json` の `func_capacity` |
| データ欄の先頭 | **0x608** = 8 + 4 × R (`KAPI_DATA_FIELDS_OFF`) | `sdk/gen_kapi.py` が生成 |
| 予約スロット | `v86s_reserved_329` は旧口を予約したもので、実表の wrapper が `OS32_ERR_NOSYS` を返す。末尾の `kapi_reserved[]` は実表が 0。ユーザー表のスタブから入ると dispatch が `slot >= KAPI_FUNC_COUNT` で拒否する。 | [実表の初期化](../sys/kern/exec/exec_kapi_init.inc)・[wrapper](../sys/kapi/kapi_generated.c)・[dispatch](../sys/kern/exec/exec_syscall.inc) |
| ユーザー表の配置 | 第 1 頁に表 (0x000〜0x60f) と文字列 (0x610〜0x70f)。第 2 頁にスタブ (0x1000〜0x1bff) と sys_ls shim (0x1c00〜0x1cbf)。両頁とも USER/RO。 | `sys/kern/exec/ring3_str.h` |

関数を足すときは `kapi_reserved[]` が 1 本減るだけで、データ欄は動かない。**関数数が R を
超えたら `gen_kapi.py` が生成を拒否する** — そのときは次の R を決める票を起こす (目安は
VERSIONS §2)。

**OS32X ヘッダ v3** (48 バイト、`OS32Header`): v2 の末尾に `kapi_data_off` (0x2C) を足した。
値は包装時ではなく**コードが実際に使った配置**から取る — crt0 (`sdk/crt/crt0_c.c`) と
Rust の os32api が ELF の**非ロード**のセクション `.os32_kapi_layout` に
`KAPI_DATA_FIELDS_OFF` を 1 語置き (`OS32_KAPI_LAYOUT_STAMP()`)、`sdk/mkos32x.py` /
`tools/mkshlib.py` (共通モジュール `sdk/os32x_hdr.py`) がそれをヘッダへ写す。
刻印が無い・食い違う ELF は生成で断る。v3 の `min_api_ver` は 63 未満なら 63 に上げる
(v3 の照合を持たない旧カーネルが受け入れないように)。

照合する側 (`sys/kern/exec/os32x_hdr.c` の `os32x_layout_check`): 実読込長 ≥ 48・`version` ≥ 3・
`header_size` ≥ 48・`kapi_data_off` == `KAPI_DATA_FIELDS_OFF`。

| 誰が | 違ったら |
|---|---|
| exec (アプリ) | `Error: rebuild required (KAPI data layout)` で起動しない |
| 常駐シェル (`/sys/shell.bin`) | FDD の shell を試し、それも違えば `FATAL: shell.bin: rebuild required (KAPI data layout)` と作り直しの案内を出して停止 (走らせても malloc が壊れる) |
| gshell | CUI shell へ落ちる (`gshell: rebuild required (KAPI data layout) -> CUI shell`) |
| `sys/kern/mm/shlib.c` (`libos32gui.shlib`) | 載せない (GUI shlib 無効)。GUI を選んでいても CUI shell で起動する |
| `libos32gui.shlib` 自身 | `os32gui_shlib_init` は `api->version < 63` (旧カーネル) なら `os32_init` の**前に** `OS32_ERR_VERSION` で返し、以後の全エクスポートは初期化成功フラグの門で失敗を返す |

**作り直し忘れの検出**: crt の大域変数 `kapi` の実名は `os32_kapi_v89`
(生成ヘッダの `#define kapi OS32_KAPI_CRT_SYMBOL`、`__KERNEL_BUILD__` では無効)。
v62 以前にコンパイルしたオブジェクトは `kapi` を参照したままなので、新しい crt と
リンクすると未定義参照で落ちる。名前は `sdk/kapi.json` の `crt_kapi_symbol` で、
配置が変わるときにだけ変える。

### T2c: OS32X v4 と生成する世代 (KAPI v69)

v4 のヘッダは **60B**。v5 は 0x3c に code_size を加えた **64B**。v3 の先頭48Bを保ち、0x30 `kapi_abi_generation`、
0x34 `memory_layout_generation`、0x38 `shlib_protocol` を加えた。
上の v3 の緩い版照合は旧実装の説明で、現在は magic・version・header_size・
KAPI配置・ABI世代・メモリ世代が完全一致、読込長64B以上、既知flagだけを要求する。
shlibプロトコルは完全一致、非依存アプリだけ0。min_api_verは同じ世代内で機能版以下。
`stack_size=0` は256KiB、明示値はページ切上げ・最低16KiB。signed overflow、
帯の容量超過、argvフレームが収まらない要求を拒否する。

4世代の現在値は [`sdk/kapi.json`](../sdk/kapi.json) の `generations`、
KAPI の現在版は同ファイルの `version` を正典とする。shlib protocol は完全一致なので、
protocol 1 の app と 2 の shlib、2 の app と 1 の shlib は両方向で入口前に拒否する。
世代を変えるときも [ABI] の生成と [ABI] の `make clean` → `make all` を行う。
`sdk/gen_kapi.py` は C (`os32_generations.h` / `os32_unit_stamp.h`)、
Python (`os32_generations.py`)、NASM (`crt/generations.inc`)、リンカ契約、
Rust (`generations.rs`) を生成する。生成物を手で変更しない。
C はコンパイル時に `-include os32_unit_stamp.h`、asm は生成した note/ref、
Rust は `RUSTC_WRAPPER=.../rustc_stamp.py` で crate/hash を LTO 前に検査する。
`link_guard.py i386-elf-ld ...` は実際に選択された .o / archive member を照合し、
`.inputs.json` を作る。包装器はその hash と最終ELFのnoteを照合する。
世代非依存の newlib/libgcc は正確な toolchain パスを台帳に残す。
配布 SDK の hello の Makefile に、このコンパイル・リンク規則の使用例がある。
`make all` は `build/out/generations-manifest.json` に成果物群の build ID・4世代・
hash・リンク入力を記録する。空の apps/game は除外と明記し、外部も再ビルド済みとはしない。

### ヘッダ

| Offset | フィールド | 説明 |
|--------|-----------|------|
| 0x00 | magic | 0x4B415049 ("KAPI") |
| 0x04 | version | APIバージョン (現在値は [`sdk/kapi.json`](../sdk/kapi.json) の `version`) |

### 公開 NUL 入力・可変引数の担当表 (X-1)

`sdk/kapi.json` の全 `const char *` 入力と `...` を照合する。長さ付き 2 口は最下行に分け、出力専用 `char *` は含めない。`void *` の出力、callback/ctx、長さ付きバイト列も NUL 入力ではない。GUI の mailbox 内の文字列は GUI プロトコルの長さ・範囲契約で扱い、この表の直接 NUL 入力と区別する。ページ 0 の NP 化は T7。

| 公開入口 (括弧内は複数の NUL 引数) | 担当・接続先 | 扱い |
|---|---|---|
| `bootcfg_get` (key), `bootcfg_update` (key/val) | `sys/kapi/kapi_strings.c` → 起動設定 | 各 256 B、全入力を写してから wrapper へ |
| `kprintf` (fmt / `%s` / `...`) | T4b-8 表示群、`sys/kapi/kapi_print.c` → `kvprintf` | 今回 B1 接続。契約は [下記](#kprintf-の-cpl3-入力境界-t4b-8) |
| `sys_unlink`, `sys_unlink_target`, `sys_same_file` (first/second), `sys_rename` (oldpath/newpath), `sys_mkdir`, `sys_rmdir`, `sys_chdir`, `sys_open`, `sys_stat`, `sys_redirect_fd` | T4b-8 パス群、生成 wrapper → VFS/redirect | B1 接続済み。保存 USER caller で全入力を写してから wrapper へ |
| `sys_mount` (prefix/dev/fs), `sys_umount`, `sys_umount_checked`, `sys_is_mounted`, `vfs_devname` | T4b-8 マウント群、生成 wrapper → VFS | B1 接続済み。prefix/dev/fs の全入力を写してから副作用へ |
| `path_set_drive`, `path_set_cwd`, `path_parse` | T4b-8 パス群、`lib/path.c` | B1 接続済み。validator/共有 cwd 更新より前にコピー |
| `kcg_load_font`, `loop_attach`, `dev_blk_read`, `dev_blk_write`, `v86_disktest`, `v86_boot`, `v86_boot2` (path/second), `sys_switch_shell` | T4b-8 装置・起動パス群、各 target | B1 接続済み。`v86_boot2` の second=NULL の意味も維持 |
| `exec_run`, `exec_start`, `launch_req` | T4b-8 コマンド群、`sys/kern/exec/exec.c`, `sys/kern/exec/launch.c` | B1 接続済み。コマンド全体を写してから起動/要求登録へ |
| `serial_puts`, `shell_print_utf8`, `fm_play_mml`, `snd_bgm_play` | T4b-8 文字列出力・MML 群、各 target | B1 接続済み。出力/音源操作前にコピー、STOP/fault の所有者回収で staging を返す |
| `sys_ls`, `sys_ls_window` | T2e の私的 ls shim / `sys/kern/exec/ring3_ls.c` | USER の旧 callback 入口は拒否。window/旧 shim は B1 コピーで 256B 内の NUL を必須とし、上限で補わない |
| `sys_set_mtime`, `sys_stat64`, `sys_fs_info`, `ext2_raw_open`, `ext2_check_request` | `sys/kapi/kapi_strings.c` | 第 1 引数を終端まで写す。256B 上限、NULL は各 target が扱う。 |
| `db_open`, `db_open_existing`, `db_exec`, `db_prepare`, `db_prepare_only` | T4b-1 / `sys/kapi/kapi_db.c` | B1 コピー済み。DB path/SQL の既定上限・拒否時不変を維持 |
| `ime_user_list` (prefix) | T5a-1 / `sys/kern/ime/ime.c` → `sys/kern/ime/ime_dict.c` | B2 接続。256B NUL、NULL/空 prefix は全件、1〜64件。無効引数/copy=-1、SQL=-4、正常のみ件数。kernel staging→finalize/leave→B1 copyout |
| `ime_user_delete` (yomi/kanji) | T5a-1 / 同上 | B2 接続。各256Bを全コピー。yomi NULL/空=-1、kanji NULL/正常な空のみ同じ読みの全候補。copy失敗=-1、SQL=-2/-3、成功0 |
| `ime_user_export` (path) | T5a-1 / 同上 | B2 接続。256B NUL、NULL/空/copy失敗=-1、拒否時create/truncate=0。SQL/I/O=-2〜-5、成功0 |
| `font_source_open` (path) | T7b-b1 / `sys/kern/console/font_source.c` | B1 コピー済み。門 (CPL=3 の dispatch 中・caller owner 一致) の後に VFS_MAX_PATH の NUL を必須で写し、写せなければ kill + INVAL、拒否時 FD を開かない |
| `osri_show` (path) | KAPI v80 / `sys/kapi/kapi_osri.c` → `sys/kern/gfx/osri/gfx_osri_view.c` | B1 コピー済み。VFS_MAX_PATH の NUL を 1 byte ずつ copy_caller_bytes で写し、帯の外・写せない USER は kill + INVAL、非終端・空は INVAL、拒否時はファイルを開かない |
| `db_bind_text`, `host_open` | 長さ付き入力 (NUL 不要)、既存 DB/host facade | X-1 の NUL 群から除外。各 target の B1 range/copy 契約を維持 |

T4b-8 の上記各群は host の境界・副作用前拒否・生ポインタ変異を検査する。ゲスト受入は PM が行う。入力上限と staging 寿命は [下記](#残る公開文字列の-cpl3-入力境界-t4b-8b)。FEP / ページ 0 を含む X-1 全体の閉鎖を意味しない。

### kprintf の CPL3 入力境界 (T4b-8)

公開スロット・宣言・64B の引数窓は従来どおり。CPL3 の int80 入口で B1 の保存 caller を使い、固定 2 語、format、書式が消費する引数語、非 NULL の `%s` をカーネル staging へコピーし、全成功後に出力する。未使用の引数語や NUL の次ページは読まない。format は NUL 込み 1024B、各 `%s` は NUL 込み 4096B、可変引数は 14 語まで (`sys/include/kapi_print.h`、既存 64B 窓から固定 8B を引いた値とビルド時照合)。上限ちょうどの NUL は成功、上限内未終端・欠落ページ・範囲外・引数窓超過・staging 確保失敗は出力せず、確保済み staging を返してから caller を fault-kill する。

`%s` の NULL は従来どおり `(null)`。`%%` と末尾 `%` は引数を消費せず、未知指定子は従来どおり 1 語消費する。フラグ・幅・単一 `l` の解釈を renderer と共有し、通常の文字・UTF-8・属性変換を維持する。不完全な修飾子 (`%0` 等) は format の NUL で停止する。CPL0 の内部ログは直接 `kprintf` を呼び、USER コピーと割当を行わない。コピーした `%s` は出力完了後に全て解放する。全公開 NUL 入口の担当は[上の表](#公開-nul-入力可変引数の担当表-x-1)。

### 残る公開文字列の CPL3 入力境界 (T4b-8b)

[担当表](#公開-nul-入力可変引数の担当表-x-1) のパス・マウント・装置パス・起動コマンド・文字列出力/MML の各入口は、int80 → `sys/kapi/kapi_strings.c` で保存 USER caller の `copy_caller_bytes` / `copy_caller_cstr` を使う。固定引数の必要な語だけをコピーし、全 NUL 入力の staging が成功してから既存 wrapper を呼ぶ。複数入力の後方での失敗も、VFS の問い合わせ・validator・cwd/redirect/マウント表の更新・装置操作・起動・表示・音源操作より前に拒否する。CPL0 の内部呼出しは従来の直接 wrapper を使う。スロット・宣言・公開 ABI/配置世代は不変。

| 入力 | NUL 込みの上限 |
|---|---:|
| パス・装置名・マウントの prefix/dev/fs・`path_*` | `VFS_MAX_PATH` (256B) |
| `exec_run` / `exec_start` のコマンド | `KAPI_STRING_CAP` (4096B) |
| `launch_req` のコマンド | `LAUNCH_CMDLINE_MAX` (256B) |
| `serial_puts` / `shell_print_utf8` / `fm_play_mml` / `snd_bgm_play` | `KAPI_STRING_CAP` (4096B) |

ページの最後または上限の最後の NUL は成功し、その次を読まない。欠落ページ・範囲外・上限内未終端・確保失敗は全 staging を返してから fault-kill する。`sys_ls_window` と旧 ls shim のパスも 256B 内の NUL を必須にし、上限で NUL を補わない。旧 `sys_ls` の USER callback 入口は引き続き拒否する。FEP は T5a-1、ページ 0 の NP 化は T7。

VFS パスの NULL=cwd、`sys_redirect_fd` の NULL 拒否の戻り値、`sys_mount` の prefix/dev/fs と `sys_umount_checked` の prefix の NULL=`VFS_ERR_INVAL`、`dev_blk_write` の書込権限なしの `-1`、`loop_attach` / `sys_switch_shell` / `exec_start` / `launch_req` の NULL 拒否、V86 の NULL=ディスク無しと `v86_boot2` の second=NULL は、NULL をそのまま target に渡して保つ。NULL と非 NULL が混ざる場合も、非 NULL の全入力を写してから target を呼ぶ。通常の UTF-8・属性・MML・引数語は変更せず渡す。文字列のポインタを保持する target は既存の所有バッファへコピーする。staging は呼出し中だけ有効で、正常復帰・拒否で解放する。STOP/fault 等の非局所脱出では `exec_reclaim_resources` の先頭でその app ID の staging を回収する。親子の `exec_run` は別 ID の staging を使うため、子の回収で親のコマンドを返さない。1 呼出し最大 3 本、最大 4096B + allocator overhead (マウントは 3×256B)。

### API関数 (自動生成 — os32_kapi_generated.h 準拠)

> **`sys_getcwd` (0x7C) が返すポインタの寿命** (票 T9 §12 R1、2026-09-13):
> CPL=3 の呼び手には **KAPI トランポリンページ内の写し** が返る (カーネル帯の
> `sys/fs/vfs.c` の static `cwd` は USER ビットが無く、CPL=3 が読むと #PF → fault
> kill になるため)。写しは **呼ばれるたびに同じ 1 本を上書き**するので、
> 呼び手は **次の KAPI 呼び出しより前に読み切る** こと (保持したいなら自分の
> バッファへ写す)。CPL=0 の呼び手 (常駐シェル) には従来どおり static `cwd` が
> そのまま返る。スロット・引数・戻り型は不変で、KAPI の版も上げていない
> (`sdk/kapi.json` の target を `vfs_cwd` → `vfs_cwd_user` に差し替えただけ)。
>
> **`vfs_devname` (0x80) も同じ** (票 TASK_HDD_INSTALL 段 2、2026-09-24): 返す
> `dev_name` はカーネル帯のマウント表にあり、CPL=3 の cdinst が読んで fault kill
> された。target を `vfs_devname` → `vfs_devname_user` に差し替え、CPL=3 には
> **`sys_getcwd` と同じ 1 本の写し**を返す (どちらを呼んでももう一方の返り値は
> 上書きされる — 次の KAPI 呼び出しより前に読み切る)。スロット・引数・戻り型・版は不変。
>
> **`path_get_drive` / `path_get_cwd` も同じ** (同票のレビュー往復 2): `lib/path.c` の
> `cur_drive` / `cur_cwd` はカーネル帯の static。target を `path_get_drive_user` /
> `path_get_cwd_user` に差し替え、CPL=3 には**同じ 1 本の写し**を返す。これで
> `const char *` を返す KAPI 6 本はすべて CPL=3 が読める場所を返す (`sys_getcwd` /
> `vfs_devname` / `path_get_drive` / `path_get_cwd` = トランポリンの写し、`db_last_error` /
> `db_column_text` = 共有メモリ)。**4 本の写しは共用**なので、どれかを呼べば他の 3 本の
> 返り値は上書きされる。kselftest の
> `test_tramp_user_str` が実機で返り番地を見る。


PowerMac の `gfx_hardware_scroll(lines)` は最後に提示した INDEX8 像を論理行単位で循環表示する。正数で上、負数で下へ移り、端を越えた行は反対端に現れる。
物理先頭の保護帯は固定し、未提示の CLIENT の変更は表示しない。初期化前と提示権の失効後は画面も原点も保持する。
OF には vblank 同期がなく、転送中の画面が見えることがある。

`kprintf` の attr は PC-98 流の `ATTR_*` か、ログ行の `KLOG_ATTR` (0x07、PC/AT 流。入口で PC-98 の属性に読み替える)。

### DB API (v29-v31)

FEP の SQLite 予約は既定 99 KiB。settings の system scope の `fep_mem_reserve_kb` で指定でき、下限未満は診断して下限に丸める。
下限 `OS32_SQLITE_FEP_RESERVE_MIN` は T4a-4 (計測ログ `~/os32-tmp/run/t4a/fix1_budget*.log`) の実 IPADIC 最大 101,376 B・合成最大 99,328 B の大きい方を KiB に切り上げた 99 KiB とする (ユーザー決定 2026-10-18)。

SQLite 部品が無いとき、`db_*` は `OS32_ERR_NOSYS` を返し、`db_last_error` は診断文字列を返す。
Minimal だけを入れた HDD などで `kkc.dic` がない場合も (起動 FD は部品を載せないので `MINIMAL`)、FEP は段階 0 で起動し、`SERVICES_READY` で `db_*` と IME を公開する。学習・登録の語とひらがな・カタカナを候補にする。

**接続と FD の所有 (group / lease)**: SQLite がファイルを開く FD の所有は、接続ごとの group と FD の lease だけで決める (実体は `lib/sqlite3/os32_sqlite_vfs.c/.h`、FD 側は `sys/fs/vfs_fd.c` の `vfs_open_sqlite` / `vfs_close_sqlite` / `vfs_count_sqlite` / `vfs_quarantine_sqlite`)。

- group は固定の表で、EXEC が `DB_MAX_CONNECTIONS` (8)、RESIDENT が 1。状態は FREE → OPENING → LIVE → CLOSING → FREE。open に失敗した group も OPENING から CLOSING へ進めて同じ後始末をし、close と FD の回収が済めば FREE に戻る。QUARANTINED になるのは資源を回収できなかったときだけ (下)。各 group は専用の非 default VFS (`os32-g0`〜`g7`、`os32-resident`) を起動中ずっと持ち、cookie `{group_index, generation}` を値で渡す (generation は acquire ごとに進み、上限に達した group は使わない)。
- **1 group = 1 接続 = 1 回の open**。開くのは `os32_sqlite_group_open` だけで、URI (`SQLITE_OPEN_URI`・`file:`) による VFS の差し替えは SQLite に渡す前に断る。default VFS からの所属無しの file open は fail-closed (`SQLITE_CANTOPEN`)。main / journal / 一時ファイルなど、実際に開いた FD は全部その group に属し、open の途中 (OPENING) から所属する。
- SQLITE の FD は通常の `vfs_close`・`vfs_close_owned`・`vfs_fd_set_protect` では閉じない・外さない。閉じるのは xClose の lease 経由だけ。
- `db_*` (KAPI) は EXEC group を呼び手の owner で取り、`exec_reclaim_resources` (`db_cleanup_owned`) はその owner の EXEC group だけを閉じる。FEP・settings など常駐側は RESIDENT group を使い、アプリの終了で触られない。
- `os32_sqlite_group_finish` が FREE に戻すのは「`sqlite3_close` OK・その group の FD が 0・xClose / lease の sticky な失敗無し」のときだけで、どれかが外れたら QUARANTINED にして再起動まで残す。KAPI の `db_close` では未 commit の ROLLBACK の失敗も QUARANTINED にする。`sqlite3_finalize` が評価エラー (制約違反など) を返しても statement は消えているので、それだけでは隔離しない (エラーは `db_last_error` に残り、close と回収が済めば FREE、`sys/kapi/kapi_db.c`・`sys/kern/ime/ime_dict.c`)。RESIDENT が QUARANTINED の間は RESIDENT の新しい acquire を `SQLITE_BUSY` で断る。
- 起動時は settings が RESIDENT 1 本を acquire → open (RO) → close → finish で返してから FEP を始める。FEP は学習・登録用の DB (RW) にその 1 本を使う (学習無効時は 0 本)。変換辞書 `kkc.dic` は VFS から直接読む (`sys/kern/ime/ime_kkc.c`)。

`db_open`、`db_close`、`db_exec`、`db_prepare`、`db_step`、`db_column_int`、`db_column_text`、`db_finalize`、`db_last_error`、`db_mem_used`。

### フォント (v32)

`kcg_load_font`。

### デバイス / ループバック / システム情報 (v33)

`ide_get_info`、`sys_get_build_info`、`loop_attach`、`loop_detach`、`loop_status`、`dev_blk_read`、`dev_blk_write`。

### FEP 辞書管理 / ノンブロッキング入力 (v35)

`ime_switch_dict`、`ime_user_list`、`ime_user_delete`、`ime_user_export`、`ime_user_clear`、`ime_trygetkey`。

### V86 / VDM (v36-v39)

`v86_selftest`、`v86_disktest`、`v86_boot`、`v86_boot2`。

`v86_boot` は HDD イメージ (NHD/HDI) から、`v86_boot2` は 2 イメージ構成で
V86 ゲストを起動する。MS-DOS 5.00A の起動確認に使う。

### GUI HAL 枠 (v40)

`gfx_screen_info`、`gfx_hw_fill_rect`、`gfx_hw_blit`、`gui_call`、`gui_register`、`gfx_stats`、`gfx_lease_palette`、`sys_switch_shell`、`kbd_dropped_count`、`kbd_trygetrawkey`、`ime_feed_key`、`ime_set_render`。

### アプリ 4 本の同時実行 + 音の排他 (v44)

`exec_start`、`exec_resume`、`exec_park`、`exec_kill`、`exec_app_state`、`snd_focus`。

いずれも **owner 1 (シェル帯 = gshell / CUI シェル) からのみ**。判定は `gui_register` と同じ形で、
それ以外からは `OS32_ERR_INVAL`。設計の正典は
`docs/archive/gui_v13/TASK_K5_multiapp.md` の D0〜D11。

- `exec_start(cmdline)`: **塞がない起動**。>0 = app_id (2〜5) で OP_WAIT / キー待ち / poll・yield / STOP 完了安全点の
  いずれかで park した / 0 = park より前に終了した (回収済み・`gui_owner_exit` 配送済み) /
  <0 = 起動しなかった (`OS32_ERR_FULL` = ID の池が尽きた、`EXEC_ERR_NOMEM` = 物理が足りない、
  `EXEC_ERR_NOT_FOUND`、`EXEC_ERR_INVALID`)。従来の `exec_run` は残り、CUI の入れ子はそのまま。
- `exec_resume(app_id, wait_ret)`: park してあるアプリを 1 本だけ起こす。`wait_ret` は
  `OP_WAIT` の戻り値としてアプリに渡る。戻り値は app_id (また park した) / 0 (終了した) / <0。
  WAIT_KEY では注入キーを使い、WAIT_POLL (poll・yield・STOP 完了退避) では wait_ret を無視する。
  STOP は保存 EAX をそのまま使い、KAPI を再実行しない。
  起こせるのは **対応する park 由来の印があるフレームだけ**で、印が無ければ
  `OS32_ERR_STALE` を返し `ring3_resume_bad_frame_count` が増える (受入 G7)。
- `exec_park()`: 走っているアプリを `OP_WAIT` の中で止め WM へ戻す。成立すれば **戻らない**。
  呼べない文脈 (他の op / 走っているアプリが居ない / CUI の入れ子の子) では `OS32_ERR_INVAL` を
  返して普通に戻り、`ring3_park_reject_count` が増える。呼んでよいのは gshell の `op_wait` の
  ループ先頭 1 点だけ (park 規約)。
- `exec_kill(app_id)`: 止めてあるアプリを起こさずに畳む。走っている本人は `OS32_ERR_STALE`
  (そちらは CTRL+STOP の経路)。
- `exec_app_state(app_id)`: 0 = 空き / 1 = 走っている / 2 = park 中 /
  3 = WAIT_KEY (注入キー待ち) / 4 = WAIT_POLL (poll・yield・STOP 完了退避) /
  7 = WAIT_HELD (WAIT_POLL で音のストリーム・チップかホスト要求を保持中)。
  7 は問合せの戻り値だけで、内部状態は 4 のまま。閉じかけのストリームと FREE・STALE の要求は数えない。
- `snd_focus(app_id)`: 音の所有者をフォーカス窓の owner に合わせる。それまでの所有者の BGM を
  退避して止め、移った先に退避があれば復元する。**同時には鳴らさない**。フォーカスの無い
  所有者の `snd_bgm_play` は鳴らさず退避に積むだけ、SE は捨てる。

受入 G7 のカウンタ (`ring3_switch_count` / `ring3_transition_count` / `ring3_park_reject_count` /
`ring3_resume_bad_frame_count`) は **KAPI ではなくカーネルシンボル**で、`fault_kill_count` と
同じく `kernel.map` の番地を `emu_read_mem` で読む。

- `kbd_trygetrawkey`: 戻り値 `keycode | down<<8 | mods<<9` (mods = そのイベント時点の `SHIFT_*`、GUI モード中のみ記録)、無ければ -1。WM (gshell) が Key down/up を作る。
- `ime_feed_key(keydata)`: WM が打鍵 `(scancode<<8)|ascii` (bit 16 は SHIFT、bit 17 は Ctrl (打鍵時)、透過時は下位 16 bit だけ返す) を FEP に通す (GUI 中はカーネルが cooked に積まないため)。負 = 確定文字列の続きだけ。STOP (`scan=0x60`) は未確定/候補/未読確定列を取消し −1 (モード/辞書保持、X1可)。戻り値: <0 消費 / >=0x100 素通り / 0x1B ESC 素通り / 1..0xFF 確定 UTF-8 の 1 バイト (W2)。
- `ime_set_render(table)`: FEP の描画バックエンド (`IME_Render` 関数表) を差し替える。NULL で TVRAM 版へ戻す。gshell が GFX 版を渡す (W2)。**常駐側だけ** (2026-09-26): 実体は `sys/kern/gui.c` の `gui_ime_set_render` で、shell 帯 (owner 1) の CPL=0 の直呼びだけを通し、アプリ (CPL=3 の syscall 由来、`ring3_call_from_user()` が真) の呼び出しは NULL も含めて黙って無視する (戻りは void のまま、`gui_ime_render_rejected` が数える)。カーネルは表の関数を以後 CPL=0 で呼ぶため。gshell が終わると `gui_owner_exit(1)` が TVRAM 版へ戻す。描画先が変わると未確定/候補/未読確定列を確定せず取消す (GUI/CUI の入力寿命境界)。モード/辞書は保持し、同じ表の再設定では入力を消さず有効モードの表示を復元する。

`gfx_screen_info` の `out` は `GFX_ScreenInfo` (`os32_kapi_shared.h`): 画面サイズ・bpp・
画素形式 (`GFX_FMT_*`)・能力ビット (`GFX_CAP_*`)・パレットリース範囲。GUI とアプリは
これを信じて 400 ライン・16 色を決め打ちしない。`gfx_hw_fill_rect` / `gfx_hw_blit` は
アクセラレータ系バックエンド用の枠で、CPU バックエンド (9801 プレーン / PEGC) では
`OS32_ERR_NOSYS` (-10) を返す。呼ぶ側は `GFX_CAP_HW_FILL` / `GFX_CAP_HW_BLT` を見て
CPU 実装へフォールバックする。設計: `docs/design/sdk/include/os32/os32_kapi_shared.md` G5 / `docs/design/include/gfx_hal.md` §7。

`ime_user_list` の `out` は `IME_UserEntry`(`sdk/include/os32/os32_kapi_shared.h`) の配列。
`ime_trygetkey` は FEP を通したノンブロッキングのキー取得で、`kbd_trygetkey` の
FEP 対応版にあたる (エディタ等のメインループから使う)。

### CTRL+STOP の宛先切り替え (v45)

`exec_abort_clear`。

- `exec_abort_clear()`: IRQ1 が立てた CTRL+STOP の要求を降ろす。**owner 1 (シェル帯) からのみ**で、
  それ以外は `OS32_ERR_INVAL`。0 = 降ろした / 要求が無かった。
  IRQ1 の時点でカーネルが知っているのは「いま走っているアプリ」だけなので要求はそこに立つが、
  契約 T6 の宛先は**フォーカス窓のアプリ**。WM (gshell) はフォーカス窓の owner が走っている本人で
  なければ、これで本人の要求を降ろしてからフォーカス窓の ID を `exec_kill` で畳む。降ろさないと
  本人が次の syscall 境界 (`ring3_abort_check`) で畳まれ、**意図しない 1 本が死ぬ**。
  要求を負えるのは走っている 1 本だけなので対象は高々 1 本で、`abort_req` 以外
  (`state` / `in_op_wait` / `parked_from_wait`) と他の ID のスロットには触らない。
  WM が top-level (owner 1) に戻るのは park の後なので、対象のスロットは PARKED になっている
  ことがある — 状態では絞らない。

### console シンクと実 RAM 量 (v46)

`con_sink_read`、`con_sink_stat`、`sys_ram_kb`。

### 打鍵の注入 (v47)

`kbd_inject`、`kbd_inject_pending`。

GUI モード中 (gshell が全画面 GFX を握っている間) は IRQ1 が cooked リングに積まないので、
CUI プログラムが `kbd_getchar()` を呼ぶとカーネルの `hlt` ループに入って**戻らない** —
syscall の中なので `exec_park` も起きず、協調型の全体が止まる。v47 はこれを 2 つで解く。
票 `docs/archive/gui_v13/TASK_K7_input.md` §1 / §5。

- `kbd_inject(utf8, len)`: UTF-8 のバイト列をカーネルの**注入リング (256B、静的)** へ積み、
  積んだバイト数を返す。通常は **con_sink の読み手** (= 端末アプリ) だけが呼べる。
  e11a の内部例外: 全画面 owner がアプリで、呼び手が WM 本人 (slot 1 または明示的な WM pump)、
  全画面 owner が読み手本人・その子孫でない場合は、読み手未確立でも注入できる。
  WM例外の各バイトには注入時のownerを保持し、そのownerとslot/launch連鎖の子孫だけが
  take/peekできる。端末由来 (`dest=0`) は現在のcon_sink読み手とそのslot/launch連鎖の
  子孫だけが取得でき、無関係なWAIT_KEYとは共有しない。別宛先のバイトは飛ばし、
  宛先ごとのFIFOを維持する。旧K7で承認した複数WAIT_KEYの共有はv3で改めた
  (GUIRUNKEY-1、ユーザー決定 2026-10-18)。
  この例外にも通常権限にも該当しなければ `OS32_ERR_EXIST`、`utf8 == NULL` は `OS32_ERR_INVAL`。
  gshell は全画面 owner につながる起動元の窓だけに配送し、該当窓が無いときだけ直接注入する。
  端末の子への直接注入はカーネルでも拒否する。`WAIT_POLL` は従来の poll 起床後に 1 byte を取る。
  端末アプリはイベントループに入る前に `con_sink_read` を 1 回呼んで読み手権限を確立する
  規約 (票 §5 R2)。あふれは con_sink と逆で **新しい方を捨てる** — 打鍵は順序が意味を持ち、
  古い方を捨てると打った文字列の頭が欠ける。捨てた分は戻り値 (< `len`) で分かり、累計は
  カーネルシンボル `kbd_inject_drop_count` にも積む (KAPI にはしない)。
- `kbd_inject_pending()`: 現在のアプリが取得可能な未読バイト数。例外としてWM自身には
  端末由来の件数を起床候補のヒントとして見せるが、WMのtake/peekは許可しない。
  全画面宛てを隠れた端末のWAIT_KEYの起床理由にしない。公開シグネチャは不変。
  WMは直接注入の成功時にownerの起床候補を控え、owner/launch連鎖末尾のWAIT_KEYを
  再開候補にする。取得可否はカーネルが決め、AGAINで候補を消す (空振りを繰り返さない)。
  WAIT_POLLは従来のpoll起床を使い、owner退場時は候補も消す。
- GUI 中の `kbd_getchar` / `kbd_getkey` / `kbd_trygetchar` は**この注入リングだけ**を見る。
  `kbd_getchar` / `kbd_getkey` は空のとき **第 2 の park 点**として止まり
  (`APP_STATE_WAIT_KEY` + 印 `parked_from_kbd`)、`exec_resume` が注入リングの 1 バイトを
  保存フレームの EAX に入れて起こす (WM の `wait_ret` は使わない)。再開先が取得可能なバイトの無い
  `exec_resume` は `OS32_ERR_AGAIN` で、印も状態も残る。
  `kbd_getkey` の GUI 中の戻り値は下位 8bit だけが意味を持つ (スキャンコードは 0)。
  Run直起動で窓も入力先への接続も無いアプリのWAIT_KEYは、WMが理由を表示して
  終了・回収する ([09_exec.md](09_exec.md#実行方式))。
- **CUI モード (`kbd_gui_mode == 0`) は 1 行も変わらない** — rshell のタイムアウト経路を
  含めて従来どおり cooked リング + `hlt`。
- CUI復帰 (`console_text_gdc_start`) は注入リング全体を捨てる。退場時
  (`exec_reclaim_owned` → `kbd_inject_owner_exit`) は退場ID宛てのWM注入だけを捨て、
  con_sink読み手の退場なら端末由来も捨てる。端末の全画面子孫の終了で先行入力を消さない。

GUI モード中 (gshell が全画面 GFX を握っている間) は、カーネルと CUI コマンドが
`sys/kern/console/console.c` の入口へ書いた出力はテキスト VRAM に描かれて見えないまま消える。
v46 はそれを**カーネル内の 8KB のリング (シンク)** に溜め、端末アプリ (外部、K6C-A) が
吸って描けるようにする。有効化の API は無い — `console_text_gdc_stop()` (GUI 入場) で
空から溜め始め、`console_text_gdc_start()` (CUI 復帰) で捨てる。票
`docs/archive/gui_v13/TASK_K6C_console.md` §2。

- **レコード形式** (`os32_kapi_shared.h` の `CON_SINK_*` が正典)。先頭 1 バイトが型で、
  残りは型ごと。詰め物も整列も無い:

  | type | ワイヤ | 発生源 |
  |---|---|---|
  | `CON_SINK_REC_PRINT` (1) | `[1][color u8][len u8][UTF-8 len バイト]` | `shell_putchar` / `shell_print` / `shell_print_utf8` / `console_write` / `kprintf` |
  | `CON_SINK_REC_CLEAR` (2) | `[2]` | `tvram_clear()` |
  | `CON_SINK_REC_CURSOR` (3) | `[3][x u8][y u8]` | `console_set_cursor()` |

  改行 / CR / TAB は `PRINT` のバイトとして流れる (端末モデルが解釈する)。スクロールは
  レコードにしない。`PRINT` 1 本は `CON_SINK_PRINT_MAX` (200) バイトまでで、長い出力は
  **UTF-8 の切れ目で**分割される。レコード 1 本の最大は `CON_SINK_REC_MAX` = 203。

- `con_sink_read(buf, cap)`: 溜まっているレコードを**境界で切って** `buf` へ写し、
  書いたバイト数を返す (0 = 空)。`cap` は `CON_SINK_REC_MAX` 以上でなければならず、
  足りなければ `OS32_ERR_INVAL` (0 を返すと「空」と区別できず読み手が止まる)。
  **読み手は 1 本だけ**で、最初に読んだ所有者が持つ。別の所有者からは `OS32_ERR_EXIST`。
  所有は `exec_exit` / `exec_kill` の owner 回収 (`con_sink_owner_exit`) でだけ返る —
  CUI 往復では動かない。
- `con_sink_stat(pending, dropped)`: 溜まっているバイト数と、あふれで捨てたレコード数。
  常に 0 を返す。所有権は要らない (誰でも覗ける)。CPL=3 からは NULL を渡せない
  (ディスパッチャのポインタ検証で kill される)。
- あふれは**古い方をレコード単位で捨てる**。捨てた回数はカーネルシンボル
  `con_sink_drop_count` にも積む (KAPI にはしない)。
- `sys_ram_kb()`: 起動時に実際に登録した物理 RAM span の合計 (KB)。`sys_get_mem_kb()` は
  RAM 上端アドレス / 1024 なので PC-98 の 15-16MB システム空間を RAM として数えるが、
  こちらは数えない (15MB 機が 17408 KB を名乗る問題。K6-RAM 決裁 (2))。RAM が 15MB より
  下で止まる機械では両者が一致する。実体は `sys/kern/mm/memory_boot.c` の `memory_boot_ram_kb()`。

### 画面の所有者 (v48)

以下は v102 までの仕様。v103 で `gfx_screen_owner` を削除した。

全画面 GFX は「1 枚の画面を丸ごと持っていく」操作なので、**持ち主をカーネルが 1 つだけ覚える**。
票 `docs/archive/gui_v13/TASK_T8_fullscreen_gfx.md` §2 の D1 / D1a / D3。

- `gfx_screen_owner()`: いま画面を握っている ID。**1 = シェル帯 (WM)** / 2〜5 = アプリ。
  誰でも呼べる (所有権は要らない)。WM (gshell) は `exec_start` / `exec_resume` から戻った
  直後にこれを見て、1 以外なら全画面モードに入り (合成も present もしない)、1 に戻っていれば
  復帰の描き直しに入る。実体は `sys/kern/exec/appslot.c` の `g_gfx_owner`。
- **取る**のは `gfx_init` / `gfx_init_200` の KAPI ラッパだけ。CPL=3 の非シェルが呼ぶと、
  GUI / CUI とも所有者がその ID へ移る。CUI でも HAL v2 の画面の別名の取得・操作は
  この所有者と照合する (HAL_V2_DESIGN §6-5)。gshell 配下の GUI アプリは
  `libos32gfx_attach()` で取り付くだけで `gfx_init` を呼ばないので、所有者にはならない。
- **返す**のは回収 (`exec_reclaim_owned`) だけ。正常終了 / `exec_kill` / fault / CTRL+STOP の
  どの経路で畳まれても、所有者がその ID なら 1 (WM) へ戻る。FD / SHM / DB / GUI 窓と同じ並び。
- **宣言なしは断る (D1a)**: GUI 中に `OS32X_FLAG_GFX` (`mkos32x --gfx`) の立っていない CPL=3 が
  `gfx_init` / `gfx_init_200` を呼んだら、本体を呼ばずに拒否する。
  `gfx_init_reject_count` に加算して `appslot_abort_request()` で中断を要求し、
  syscall 出口の `ring3_abort_check()` でアプリを畳む (`sys/kern/exec/appslot.c`)。
  `gfx_init` は `void` なので戻り値では知らせられない。CUI 中は宣言を要求しない。
- 非シェルの外部プログラムは CPL=3 で動く。撤去済みの `OS32X_FLAG_FORCE_CPL0`
  は既知フラグに含まれず、入口で拒否される (`sys/kern/exec/os32x_hdr.c` の `os32x_layout_check()`)。
- 低位 VRAM は supervisor 写像で、CPL=3 からの直接書き込みは保護違反になる。
  描画は KAPI または授権された lease 経由で行う
  ([09_exec.md](09_exec.md)「Ring3 の USER 写像」)。


### 起動要求表 (v49)

`launch_req`、`launch_pending`、`launch_take`、`launch_report`、`launch_poll`、`launch_cancel`、`launch_child`、`sys_yield`。

### 設定レジストリの基盤 (v50)

既存 `db_*` 10 本 は 1 つも動かない ([ABI])。追加は末尾だけで、
新しい handle にも既存の `db_step` / `db_finalize` / `db_close` をそのまま使う
(反復は再 prepare。reset API は足さない)。票
`docs/archive/settings/TASK_S0.md` §1a、実体は `sys/kapi/kapi_db.c`。

`db_open_existing`、`db_prepare_only`、`db_bind_int`、`db_bind_text`、`db_bind_blob`、`db_bind_null`、`db_error_code`。

### Host Services (v51)

要求 1 本 = ハンドル 1 本。**どれも待たない** (呼び手は `OS32_ERR_AGAIN` を見て
`sys_yield` / `sys_halt` で再試行する)。プロトコルは前景の一巡の
`link_dispatch_fg()` が進める。open・write・close は TX も直ちに試す。契約の正典は票
`docs/archive/network/TASK_N0.md` §1a、実体は
`sys/kapi/kapi_host.c` (検証と写し) + `sys/net/link.c` (状態機械)。

`host_open`、`host_status`、`host_read`、`host_write`、`host_close`。

### 更新日時の保存 (v52)

`sys_set_mtime`。

- `mtime` は **UNIX Epoch 秒 (UTC)**。`0` は現行 ABI の「不明」の印なので `INVAL` で断る
  (`OS32_Stat` に時刻の有効性ビットが無いため。不明を書けると次の同期で「証拠が無い」状態を
  自分で作ることになる)。`path` は NUL 終端で `OS32_MAX_PATH` 未満 — 溢れたら**切り詰めずに**
  `INVAL` (切り詰めた別のパスの時刻を動かさない)。CPL=3 からはページごとに範囲を確かめながら
  カーネル側へ写す (`sys/kapi/kapi_strings.c`)。
- `VfsOps.set_mtime` は**任意実装**。埋めていない FS ドライバでは `OS32_ERR_NOSYS` が返る。
  これは失敗ではなく「この FS には無い」という答えで、呼び手は内容の同期を続けたまま
  「時刻の保存を省略した」と表示する。**実装済みは ext2 だけ** (FAT / HostDrv / iso9660 は NOSYS)。
- ext2 は inode の `mtime` を与えられた値に、`ctime` を**ゲスト側の現在時刻**にする
  (`ctime` は作成時刻ではなく inode の状態変更時刻)。`atime` は触らない。
  inode を書いたあと `ext2_sync()` まで通すので、成功は「媒体へ出した」を意味する。
- **データを書き終えてから呼ぶこと。** 通常の書き込みは `mtime` を現在時刻で上書きするので、
  先に設定すると消える (hsync は内容を書き終えて閉じた後に呼ぶ)。

### 覗くだけのキー取得 (v54)

`kbd_peekkey`。

- 戻り値は `kbd_trygetkey` と同じ形 (上位 = スキャンコード、下位 = ASCII。GUI 中は下位 8bit
  だけで、スキャンコードは 0)。キューが空なら `-1`。
- **キューを動かさない。** 同じキーを何度覗いても同じ値が返り、取り出すのは `kbd_trygetkey`
  (または `kbd_getkey` / `kbd_getchar`) を呼んだときだけ。「ESC かどうかだけ見て、ESC でなければ
  次の読み手に残す」という監視 (`source` 中の打ち切り) がこれで書ける。

- 入力源は `kbd_trygetkey` と同じ。GUI 中は注入リングだけを見て、
  CUI 中は rshell のシリアル → cooked リングの順に見る。
- **`exec_park_poll` を呼ばない** (= WM へ譲らない)。park は成立すると戻らず、起こされるときに
  `exec_resume` が注入リングの 1 バイトを取り出して EAX に入れてしまうため、「覗いただけ」に
  ならない。譲りたい呼び手は従来どおり `kbd_trygetchar` / `kbd_trygetkey` を使う。

### 直前の同期起動の結果 (v55)

`exec_last_result`。

- 直前の **`exec_run`** (塞ぐ同期起動) の結果を「種別 + 値」で返す。戻り値は
  `0` = 記録あり / `OS32_ERR_INVAL` = 記録なし。記録が無いときは `*kind = EXEC_KIND_NONE`、
  `*code = 0` に揃えるので、呼び手が前の値を読み続けることはない。
- **種別は値から作れない** — `exit(-2)` と fault はどちらも `exec_exit_status = -2` になる。
  だから種別は畳んだ側が渡す: `kapi_sys_exit` → `EXEC_KIND_EXITED`、`exec_fault_recover` →
  `EXEC_KIND_FAULT`、CTRL+STOP (`ring3_abort_check`) → `EXEC_KIND_ABORTED`。
- **`exec_run` はすべての return 点で記録を書く。** 起動そのものに失敗した経路
  (`exec_launch` の早期 return) は `exec_exit` を通らないので、`exec_run` が戻り値を
  `EXEC_KIND_NOT_FOUND` / `INVALID` / `NOMEM` / `GENERAL` へ写す。成功の直後に未知の
  コマンドを起動しても前回の記録は返らない。
- `appslot_start_admit` の `OS32_ERR_FULL` / `OS32_ERR_INVAL` は `EXEC_KIND_NOMEM` に寄せる
  (= 呼び手が「次の候補へ進まない」と読める側)。
- **GUI 経路 (`exec_start` / `exec_resume`) の子は記録しない** (`AppSlot.gui`)。
  読み口である `sh.bin` はカーネルの記録を読まないので、書くと同期起動の結果と紛れるだけ。


### 実機のシリアルを 115200bps へ (v56)

`serial_init_vfast`、`serial_get_status`。

- **既存の `serial_init` は意味も引数も変えていない。** 従来どおり互換モード
  (8251 + 8253 カウンタ#2) で初期化する。起動時の既定 9600 がこの経路を通る
  (票 TASK_SERIAL_VFAST の決裁「実機で通った経路を守る」)。
- `serial_init_vfast` は **V･FAST モード (`013Ah` bit7)** で初期化する。入れるのは
  **FIFO 搭載機 (`0136h` bit6 の反転で判定) かつ資料の表にある速度**
  (9600 / 14400 / 19200 / 28800 / 38400 / 57600 / 115200) のときだけ。
  戻り値は 3 つ:

  | 値 | 意味 |
  |---|---|
  | `0` | V･FAST に入った |
  | `-1` | 互換モード (8253) で初期化した。頼んだ速度がちょうど出ている |
  | `-2` | **8253 でもちょうど出せないので何もしなかった。** いまの設定がそのまま生きている |

- **`-2` は「拒否」であって「ずれたまま適用」ではない。** 以前はずれた実効値を
  そのまま入れていたが、FIFO 非搭載機で `serial 115200` を打つと 2.4576MHz 系では
  count=1 = 153600bps が入り、ホストが 115200 へ移ったきり**戻すための
  `serial 9600` も届かなくなる**。ハードウェアには 1 バイトも書かずに戻るので、
  呼び手は速度を変えていない前提で続けてよい。`serial_init` も同じ判断をする
  (戻り値が無いので結果は `serial_get_status` で見る)。
- **切替の全体は IRQ4 と IF を落として行う。** `ser_head`/`ser_tail`/`ser_count` の
  初期化とポート・ビットマスクの差し替えの途中で受信 IRQ が入ると、古いバイトが
  1 つ残ったり新しいポートを古いビット位置で読んだりする。
- V･FAST 中はデータが `0130h`、ステータス/コマンドが `0132h` になり、**ステータスの
  ビット位置が互換と違う** (`0032h` は bit0 TxRDY / bit1 RxRDY、`0132h` は
  bit1 TxRDY / bit2 RxRDY)。これはカーネル内で閉じているので、KAPI の呼び手からは
  `serial_putchar` / `serial_trygetchar` が従来どおり使える。
- 戻しは `serial_init(9600)`。`013Ah` bit7 = 0 と `0138h` = 0 を**8251 を触る前に**書く。
- `serial_get_status` は `mode` = `0` 互換 / `1` V･FAST、`baud` = **実効値** (要求値では
  ない)、`fifo` = `0136h` の判定を返す。CPL=0 / WM の `NULL` は飛ばすが、
  CPL=3 は生成 wrap で kill。戻り値 `0` = 初期化済み /
  `-1` = まだ `serial_init` を呼んでいない。**カーネルのポインタは返さない**
  ([kapi_db「落とし穴」](design/kapi/kapi_db.md#落とし穴) の `db_last_error` と同じ事故を繰り返さないため)。
- 資料は `docs/hw/undocumented/io_rs.md` (`0130h`〜`013Ah`)。**NP21/W は通信速度を
  模擬しない**ので、分周が合っているかはエミュレータでは確かめられない
  (`docs/archive/realhw_v21/TASK_SERIAL_VFAST.md`)。

### ローカル打鍵だけの読み口 (v57)

`kbd_trygetchar_local`。

- **cooked リングだけを見る。** `rshell_active` でもシリアルを見ず、GUI 中の
  注入リングも見ない (GUI 中の cooked リングは常に空なので `-1`)。
  取れたら 0..255、無ければ `-1` — 戻り値の形は `kbd_trygetchar` と同じ。
- **`exec_park_poll` を呼ばない** (WM へ譲らない)。由来を知るためだけの口で、
  待つ意図は呼び手の側にある。
- 何のためか: `kbd_trygetchar()` は rshell 中にシリアルも見るので、
  呼び手は「この 1 バイトがどこから来たか」を知れない。rshell の速度切替の
  番犬は**シリアル由来の行だけ**を往復の証拠に数えるので、
  「シリアルを 1 回読む → 空ならローカルを 1 回読む」と書ける口が要る。
  2 度読みのあいだに届いたバイトが由来の印を落とす窓が消える
  (`docs/archive/realhw_v21/TASK_SERIAL_VFAST.md` 往復 3 ④)。
- 同じ日に L-A (PCI 列挙) も版を取ったので、**着地時にそちらを v58 へ送った**。当時の `kbd_trygetchar_local` の位置 はそのまま。

**併せて `serial_putchar` の戻り値を `void` → `int` に広げた。**

| 値 | 意味 |
|---|---|
| `0` (`KAPI_SER_TX_OK`) | UART へ書けた |
| `-1` (`KAPI_SER_TX_DROPPED`) | TxRDY の予算を使い切って諦めた (相手が読んでいない) |

- **スロット番号も引数の並びも変えていない** ([ABI])。cdecl では戻り値は
  EAX で返り、呼び手が無視しても害が無いので、**古いバイナリを新しい
  カーネルで動かしても壊れない** (EAX は呼び手の scratch)。逆向き
  (新しいバイナリを古いカーネルで) は `build/app.conf` の要求版数が止める。
- 何のためか: rshell の速度切替の番犬は「応答の EOT を**送り終えた**」ことを
  往復の証拠にしている。送信を諦めたのに成功と数えると「応答したつもり」で
  解除してしまう (往復 3 ③)。既存の呼び手 (`userland/lib/rt/dbgserial.c` など)
  は戻り値を無視してよい。
### 実機の PCI 列挙 (v58)

`pci_count`、`pci_get`、`pci_cfg_read32`。

- 起動時に `pci_init()` (`kernel.c`、**`ide_init()` の直前**) が 1 回だけ走り、
  コンフィギュレーションメカニズム #1 で bus 0 を走査する。ブリッヂの配下は
  深さ 2 まで、しかも **secondary バス番号が現在のバスより大きいとき**だけ潜る。
- `pci_count` は記録したデバイス (= ファンクション) の数。**PCI が無い機械では 0**。
  PCI のある機械には必ずホストブリッヂが居る (`io_pci.md` 55 行) ので、
  呼び手は `0` を「PCI 無し」と読んでよい。
- `pci_get` は idx 番目の記録を **呼び手のバッファへ写す**。並びは
  `sys/dev/pci/pci.h` の `struct pci_dev` と同じで、i386 で **40 バイト固定**
  (両側の `STATIC_ASSERT` が見張る)。**カーネルのポインタは返さない**
  ([kapi_db「落とし穴」](design/kapi/kapi_db.md#落とし穴) の `db_last_error` と同じ事故を繰り返さないため)。

  | Offset | 型 | 名前 |
  |---|---|---|
  | 0 / 1 / 2 | `u8` | bus / dev / fn (3 の位置は padding) |
  | 4 / 6 | `u16` | vendor / device |
  | 8 / 9 / 10 / 11 | `u8` | class / subclass / progif / header (Header Type は bit7 込みの生値) |
  | 12〜35 | `u32 [6]` | BAR0〜5 の **生値** (復号しない) |
  | 36 / 37 | `u8` | irq_line (config 0x3C) / irq_pin (0x3D) |
  | 38 | `u16` | command (config 0x04) |

- `pci_cfg_read32` は config 空間の生読み (`pcidump` が 256 バイトを吸い出す)。
  `reg` の下位 2 ビットは落ちる。**書きは KAPI に出していない** — 構成空間の変更はカーネル内で管理し、
  起動時の BAR 測定も設定の保存・デコード停止・復元を一組として行う。
- **BAR の生値 `0x00000001` は「無い」ではない。** I/O BAR はあるが番地が
  割り当てられていない状態で、L-B (82557 ドライバ) が自分で割り当てるかを
  決める材料になる (票 §5-2 R1)。
- **NP21/W は `0CF8h` を実装していない。** `pci_init()` は読み戻しが一致しない
  ことを見て `[pci] mech#1 absent` を出し、その場で戻る。これは失敗ではなく
  正しい報告 ([V4])。
- 資料は `docs/hw/undocumented/io_pci.md` (図2 = アドレス語、446〜479 行 =
  `0CF8h` / `0CFCh`) と Intel 8255x SDM Table 1 (Type 0 ヘッダ)。

### µs 時計 (v59)

`sys_time_now`。

- `us = tick × period_us + (reload − count) × period_us ÷ reload`。積は **64 ビット**で
  組む (u32 だと 429496 tick = **71 分**で時刻が 0 に戻る)。`tick_count` の u32 周回
  (497 日) は扱わない (契約)。
- **スナップショットの採り方** (票 §1-5 R8、全体を `irq_save` の中で):
  ラッチ**前**の PIC1 IRR bit0 (`p1`) → カウンタ#0 をラッチして下位 → 上位 →
  ラッチ**後**の IRR bit0 (`p2`) → `tick_count`。判定は
  `p1 == 0 && p2 == 0` → `t` / `p1 == 1` → `t + 1` (再ロードはラッチより前。
  count は新しい周期のもの) / `p1 == 0 && p2 == 1` → **やり直し** (最大 3 回)。
- **正しいのは IRQ0 が失われない範囲** = システム全体で IF=0 の区間が 1 周期
  (10ms) 未満のとき。2 回以上の境界を IF=0 で跨ぐと tick が 1 つ落ち、この時計も
  `tick_count` も 10ms 遅れる — 検出はしない。呼び手は `tick_count × 10000` に
  落とせるが、その値は同じ tick の補間値より**小さい**ので、fallback は単調性の
  保証に含めない (呼び手が前回値と max を取る)。
- CPL=3 の出力番地は `"out": "target"` の指定により `kapi_sys_time_now` が検査する。
  NULL・折返し・**2 本の範囲の交差**は `OS32_ERR_INVAL` で断る。
  **書く前に** `ring3_user_output_words` が呼び手の AS と B1 台帳で、
  2 本が触れる各ページの present + RW + USER と書込み権を確かめる。
  どちらかの範囲を読めなければ `OS32_ERR_INVAL`、両方読めて書けない頁があれば kill。
  **OS32 は CR0.WP = 0 で走る** (`sys/kern/mm/shlib.c` がカーネルからの書き込みに依存)
  ので、読み取り専用の USER ページ = 共有ライブラリの `.text` へ CPL=0 から書いても
  #PF は起きない。帯の検証だけでは止まらない。
- 両方が触れるページは 1 回の書込み検査で足りる。検査から書込みまで前景は切り
  替わらず、割込みは呼び手の写像を変更しない。caller の検証契約は §3-3 を参照。

### PCI 結線の診断 (v60)

`pci_bind_info`。

- `idx` は **`pci_get` (v58) と同じ列挙順**。`pci_count()` 件まで。
- 写すのは **8 バイトちょうど** (`PCI_BIND_INFO_SIZE`)。既存の `pci_get` の
  40 バイトは**広げない** — 旧呼び手のバッファをはみ出すので別の口にした。

  | Offset | 型 | 名前 |
  |---|---|---|
  | 0 / 1 / 2 | `u8` | bus / dev / fn |
  | 3 | `u8` | result — NONE 0 / BOUND 1 / DECLINED 2 / QUARANTINED 3 |
  | 4 | `u8` | irq — 列挙時の `irq_line` (0xFF = 未割り当て) |
  | 5 | `u8` | reason — OK 0 / NO_DRIVER 1 / IRQ_UNSUPPORTED 2 / IRQ_QUARANTINED 3 / RESET_FAILED 4 / START_FAILED 5 / NOISY 6 / NOISY_UNMASKABLE 7 / DECLINED_UNSPECIFIED 8 |
  | 6 | `u8` | line_state — OK 0 / STORM_MASKED 1 / QUARANTINED 2 |
  | 7 | `u8` | pad (常に 0) |

- **`line_state` は保存値ではない。** `pci_bind_info_get()` が読む時点で
  `irq_line_quarantined` / `irq_storm_masked` から合成する (票 §1-4 往復 9 R1)。
  先に BOUND した装置の線が後から別の装置のせいで隔離されても `result` は
  BOUND のままで、`line_state` = QUARANTINED が「IRQ が来なくなった」を伝える。
  **両方立っていれば QUARANTINED** (ストームのマスクは再計算で外れ得るが、
  隔離は再起動まで戻らない。弱いほうを名乗ると復旧済みに見える)。
- CPL=3 の検証は v59 と同じ 2 段。(1) 生成される `kapi_argptr` → `ring3_ptr_ok`
  が先頭番地の帯を見る。(2) `kapi_pci_bind_info` が NULL と 8 バイトの帯境界跨ぎを
  `OS32_ERR_INVAL` で断り、**書く前に** `ring3_user_ranges_writable` で
  present + RW + USER を確かめる (落ちたら `ring3_fault_kill`)。
  **OS32 は CR0.WP = 0** なので、共有ライブラリの `.text` を渡されても
  ハードウェアは止めない。
- `idx` が範囲外なら `OS32_ERR_INVAL` で、**出力は 1 バイトも書かない**。
- シェルの `lspci` が 1 行の末尾に注記を足す: `bound (ok) irq=N` /
  `declined (<reason>)` / `quarantined (<reason>)` と、線の様子の
  `[irq N quarantined]` / `[irq N storm-masked]`。`result` が NONE で
  `line_state` が OK のとき (= 一致する driver が無いふつうの装置) は何も出さない。
- **NP21/W には PCI が無い**ので、エミュレータではこの口は常に 0 件
  (`lspci: no PCI`)。

### CS4231 (MATE-X PCM) の再生 (v61)

`pcm_open`、`pcm_write`、`pcm_status`、`pcm_close`、`pcm_set_volume`。

16 ビット・ステレオ・**44.1k と 22.05kHz だけ**の再生。単位は **frame**
(左右 1 組 = 4 バイト)。録音・ミキサ (出力減衰以外)・PIO・V86 への提供は無い。
設計は [pcm_cs4231 の設計書](design/drivers/sound/cs4231/pcm_cs4231.md) (受入完了 2026-11-08、まだ確かめていない項目は「未確認」)。

- **`pcm_open(rate)`** — `44100` / `22050` 以外は `OS32_ERR_INVAL`。
  戻り 0 / `OS32_ERR_NOSYS` (検出できない) / `OS32_ERR_FULL` (他の owner が
  open 中、または IRQ10 に結べない) / `OS32_ERR_NOSPC` (DMA プールか KHEAP) /
  `OS32_ERR_IO` (初期化の待ちが期限切れ。以後は再起動まで `OS32_ERR_IO`)。
  失敗は**逆順に巻き戻す** (IRQ を解除し、取れたメモリを返す)。
  経路レジスタ `0F40h` は `0x1A` (INT41 = IRQ10 + DMA #1) のまま残す —
  detach 状態で装置レジスタを書かないため。
- **`pcm_write(buf, bytes)`** — **frame の倍数だけ**受ける (端数は切り捨て)。
  戻りは**受け取ったバイト数**で、`0` は「ステージングが満杯」。呼び手は
  `sys_yield` して**もう一度**渡す (driver の中では待たない)。負は未 open・
  非 owner・範囲外。書き込むのはカーネルのステージング (16KB) で、
  **アプリのバッファを IRQ から読むことはしない**。
- **`pcm_status(free_bytes, counters)`** — `free_bytes` はステージングの空き
  (バイト)。`counters` = `(underruns << 24) | (repeats << 16) | resyncs`
  (8 / 8 / 16 ビット、255 / 255 / 65535 で飽和)。**出力 2 本**で、
  CPL=3 は生成 wrap が NULL を拒否し、書く前に present + RW + USER を確認する。CPL=0 / WM は既存 target の NULL 省略を維持する。
  drain の失敗はここには出ない — `pcm_close` の戻り値で受ける。
- **`pcm_close()`** — **drain、期限つき**。残りを鳴らし切り、最後のデータの
  半分と無音の半分を通してから止める。期限は
  `(ceil(staged / 2048) + 3) × 半周期 + 3 tick` (44.1k・staged 0 で 17 tick)。
  0 = 鳴らし切った / `OS32_ERR_IO` = 途中で止めた (番犬・連続性の喪失・期限)。
  **「PI が来ない」は止まった証拠にしない** — 見るのは PEN=0 と I24 の PI=0。
- **`pcm_set_volume(percent)`** — 1〜100 を I6/I7 の 6 ビット減衰へ線形に写す
  (100 = 0dB)。**0 は D7 のミュート**。101 以上は `OS32_ERR_INVAL`。
- **所有者**は既存の資源 owner と同じアプリ ID (`res_owner_get()`)。
  `pcm_write` / `pcm_status` / `pcm_close` / `pcm_set_volume` は一致を要求し、
  不一致は `OS32_ERR_INVAL`。異常終了 (fault / CTRL+STOP / kill) は
  `exec_reclaim_owned` の `pcm_reclaim` が**待たずに** PEN=0 → DMA マスク →
  解放まで進める (境界は問わない。捨てるストリームなので)。
- **装置が無い機械では `pcm_open` が `OS32_ERR_NOSYS`**。起動行は `[pcm] none`
  で、以後 tick は装置に 1 バイトも触らない。

### キーボード 8251 の診断 (v62)

`kbd_diag`。

`kbd_diag`・`kbd_diag_log`・`gfx_stats` は、製品像または kdebug が RUNNING でない時、有効な要求に
`OS32_ERR_NOSYS` を返し、出力を保持する。PowerMac の入力診断二口は常に未提供。
CPL=3 の出力範囲検査と PC-98 入力・共通表示の直接入口の引数検査は従来どおり。

実機で本体キーボードの打鍵が届かないときの切り分け用 (経緯と読み方は
[POLICY_DEBUG §4-57](POLICY_DEBUG.md#4-57-キーボード-8251-の信号線))。`KbdDiag` は
`sdk/include/os32/os32_kapi_shared.h` にあり、カーネルと外部プログラムで
同じ定義を使う (24 バイト、`sys/platform/pc98/input/kbd.c` の `STATIC_ASSERT` が見張る)。

| Offset | 型 | フィールド | 意味 |
|---|---|---|---|
| 0 | `u32` | `irq_count` | IRQ1 ハンドラに入った回数 (空・エラーも含む) |
| 4 | `u32` | `empty_count` | 0043h の RxRDY = 0 だった IRQ (0041h を読まずに返した) |
| 8 | `u32` | `err_count` | PE / FE のどれかが立っていた IRQ (0041h を読み捨て、ER 込みのコマンド語で解除。OE が重なってもこちら) |
| 12 | `u32` | `flushed` | `kbd_init` が起動時に読み捨てたバイト数 |
| 16 | `u8` | `init_st_before` | `kbd_init` がコマンド語を書く前の 0043h |
| 17 | `u8` | `init_st_after` | 書いた後の 0043h |
| 18 | `u8` | `last_st` | 直近の IRQ で読んだ 0043h |
| 19 | `u8` | `last_code` | 直近に受け取ったスキャンコード |
| 20 | `u8` | `cmd` | `kbd_init` が書いたコマンド語 (0x16) |
| 21 | `u8` | `now_st` | `kbd_diag` を呼んだ時点の 0043h |
| 22 | `u16` | `overrun_count` | OE だけが立っていた IRQ (0041h のバイトは正しいので使い、ER で解除)。0xFFFF で飽和。bda95fa では `reserved[2]` (= 0) だった場所で、大きさ・並びは変えていない |

- PC-98 の診断 RUNNING では 0 = 成功 / `OS32_ERR_INVAL` = CPL=0 / WM で `out` が NULL (CPL=3 は wrap で kill)。
- IRQ1 ハンドラが書く値 (u32 3 本・`last_st`・`last_code`) は割り込み禁止の
  間に一括で写すので、同じ瞬間の組になる。
- u32 のカウンタは飽和しない (折り返す)。`overrun_count` だけ u16 で飽和する。

### HDD の一時置き場 (v64)

`ext2_format_at`、`dev_mount_count`、`sys_umount_checked`、`hdd_geom_info`。

票 TASK_HDD_INSTALL (アーカイブ: `docs/archive/realhw_v21/TASK_HDD_INSTALL.md`) 段 1。シェルの `hdprep`
(空の hd0 に OS32 の一時置き場を作る) が使う。インストーラは段 2 でこれに乗る。

- **`ext2_format_at`** — loop の選択は [v88 の drv](#ext2-loop-drv) を参照。HD では区画表を**読まずに** `[start_lba, start_lba + length)` だけに
  ext2 を作る。長さ 0・`start_lba < 18` (IPL / 区画表 / ローダ)・IDENTIFY の総数が 0・
  開始 + 長さがディスクの外 (足し算の桁あふれも)・ATA の指定の方式で指せない範囲
  (LBA28 の上限 2^28・現在の CHS の容量、`ide_range_ok`) は **1 バイトも書かずに**
  `EXT2_ERR_INVAL` (-10)。ドライブが無ければ `EXT2_ERR_IO`。大きさは
  `sys/fs/ext2/ext2_layout.c` の固定点で決まる (最終グループに SB・GDT・bitmap 2・inode 表・
  グループ 0 のルートが収まる長さへ切り下げ、上限 16,384 グループ、超えれば
  `EXT2_ERR_NOSPC`)。既存の `ext2_format` は区画表の OS32 区画を探し (無ければ
  `EXT2_ERR_NOPART` = -13)、区画の長さと 16,384 グループ (268,435,458 セクタ) で頭打ちにする
  (断らない)。区画の位置を **BIOS 幾何で**決められなかった (IDENTIFY に落ちた)・旧配置・OS32 区画なしは
  書かずに `EXT2_ERR_NOPART`、OS32 区画の範囲が壊れていれば `EXT2_ERR_INVAL` (読むだけのマウントは IDENTIFY でも通る)。
  正規の HD 0〜3 が mount 中 (ルート・別名も数える) なら区画表を読む前に `EXT2_ERR_BUSY` (-17)。
  許可 (`exec_disk_write_allowed`) が無ければ従来どおり装置を呼ばず -1。両機種で同じ (EXT2_MEDIUM_RESOLVE_DESIGN §11)。
- **`dev_mount_count`** — `hd<drv>` を指す VFS のマウントの数 (どの prefix でも、
  ルートも数える)。`drv` が 0〜3 の外なら `OS32_ERR_INVAL`。ルートかどうかは
  `vfs_devname("/")` で見る。
- **`sys_umount_checked`** — FS の sync を**先に**呼び、失敗したら外さずにその負値。
  例外: loop の像の FD が失効済み (背後の mount が強制で外れた等) なら、端末に 1 行出して未書込みの変更を捨て、`OS32_OK` を返して外す。
  `"/"` は `OS32_ERR_BUSY`、未マウントは `OS32_ERR_NOTFOUND`、NULL は
  `OS32_ERR_INVAL`。既存の `sys_umount` (void、sync の失敗を捨てる) は変えない。
- **`hdd_geom_info`** — `HddGeom` (32 バイト、`os32_kapi_shared.h`、
  `sys/kern/init/bootinfo.c` の `STATIC_ASSERT` が見張る) を写す。0 / `OS32_ERR_INVAL`
  (`drv` が 0〜3 の外、または CPL=0 / WM で `out` が NULL)。
  CPL=3 の NULL は生成ラッパの `out` 検査で kill。

| Offset | 型 | フィールド | 意味 |
|---|---|---|---|
| 0 | `u8` | `bios_queried` | ローダが INT 1Bh AH=84h を問い合わせた (DA 80h = drive 0、81h = drive 1) |
| 1 | `u8` | `bios_valid` | カーネルの規則 (CF=0・BX=512・CX/DH/DL≠0) を満たす |
| 2 | `u8` | `bios_heads` | DH |
| 3 | `u8` | `bios_spt` | DL |
| 4 | `u16` | `bios_cyl` | CX |
| 6 | `u16` | `bios_seclen` | BX |
| 8〜18 | `u16` × 6 | `ata_def_cyl/heads/spt`, `ata_cur_cyl/heads/spt` | IDENTIFY word 1/3/6、54/55/56 |
| 20 | `u16` | `ata_w49` | word 49 (bit9 = LBA) |
| 22 | `u16` | `ata_w53` | word 53 (bit0 = 54-58 が有効) |
| 24 | `u32` | `ata_total` | word 60-61 |
| 28 | `u8` | `ata_present` | IDENTIFY に答えた |
| 29 | `u8` | `addr_mode` | I/O の方式 `HDD_AMODE_LBA28` (1) / `CHS_CUR` (2) / `CHS_DEF` (3) / `NONE` (0) |
| 30 | `u8` | `bios_da` | 対応する DA (0x80 / 0x81、無ければ 0) |

**同じ版で変わった振る舞い** (スロットではないが外から見える):
ATA の LBA I/O (`ide_read_sector` 系・`dev_blk_*` の hd0-3) は IDENTIFY word 49 bit9 なら
LBA28、無ければ word 53 bit0 の現在の CHS、それも無ければ既定の CHS。範囲外
(LBA28 の上限 2^28・総数・シリンダ 16 ビット・`lba + count` の桁あふれ) は 1 セクタも
出さずに `IDE_ERR_RANGE` (-4)。区画表 (LBA 1) は **PC-98 標準配置** (`sys/fs/pc98pt.h`)
で、ext2 の区画探索は見つからない・読めないときに失敗する (以前は LBA 1088 を仮定した)。

### 起動したイメージの識別 (v65)

`boot_image_info`。

票 TASK_SERIAL_HOSTFS (アーカイブ: `docs/archive/realhw_v21/TASK_SERIAL_HOSTFS.md`) 部品 A-4 (§1-v3「`.old` の識別は
カーネルイメージの CRC」)。シェルの `ver` と、部品 B の `hsync` (`/boot/vmkernel.lz4` を
置き換える前に「今動いている版か」を比べる) が使う。

- **`boot_image_info`** — `BootImageInfo` (40 バイト、`os32_kapi_shared.h`、
  `sys/kern/init/bootinfo.c` の `STATIC_ASSERT` が見張る) を写す。0 / `OS32_ERR_INVAL`
  (CPL=0 / WM で `out` が NULL)。CPL=3 の NULL は生成ラッパの `out` 検査で kill。
- 値の出どころ: ローダ (FD: `boot/loader_fat_new.asm`、HDD: `boot/boot_main.c`) が
  `vmkernel.lz4` を**全部検査し終えてから** (長さ・範囲・展開後の CRC32・ファイル全体の CRC32)
  ブート情報域 0x7E00 のイメージ欄 (0x30〜0x3B、自分のチェック語 `img_check` を最後に書く)
  に残し、`kernel_main` の最初の `bootinfo_capture` が写す。記録が無い (チェック語が合わない、
  主部が無効、大きさ 0) なら `crc_valid = 0`。
- PowerMac では組み込んだ RAM ルート ISO の全バイトを対象とする。起動時に長さと CRC32 が
  ビルド時の期待値に一致した場合に `crc_valid = 1` とし、CRC32 とバイト数を返す。
  照合できなければ 3 項目とも 0 を返す。Open Firmware 起動時の `source` は 0。
- `commit` はカーネルのリンク時に埋め込んだ文字列 (`tools/gen_build_id.py` の生成物
  `build/out/build_id.c`): `git rev-parse --short=7 HEAD`、追跡中のファイルに変更があれば
  `-dirty`、git が無ければ `unknown`。

| Offset | 型 | フィールド | 意味 |
|---|---|---|---|
| 0 | `u32` | `image_crc` | PC-98 は VK32 v2 ファイル全体の CRC32 (ヘッダの `image_crc` 欄を 0 として計算した値)。PowerMac は組み込んだ RAM ルート ISO 全体の CRC32。無効時は 0 |
| 4 | `u32` | `image_size` | PC-98 はローダが読んだ VK32 v2 ファイルのバイト数。PowerMac は組み込んだ RAM ルート ISO のバイト数。無効時は 0 |
| 8 | `u8` | `crc_valid` | PC-98 はローダが VK32 v2 の全検査を終えて記録し、カーネルが有効な主部・イメージ欄のチェック語・非ゼロの長さを確認できれば 1。PowerMac は RAM ルート ISO の長さと CRC32 がともにビルド時の期待値と一致すれば 1。それ以外は 0 |
| 9 | `u8` | `source` | 1 = FD ローダ、2 = HDD ローダ、0 = 不明 |
| 10 | `u16` | `reserved` | 0 |
| 12 | `char[24]` | `commit` | NUL 終端 |
| 36 | `u32` | `reserved2` | 0 |

### シリアル越しの /host (v66)

`sfs_begin`、`sfs_end`、`serial_diag`。

票 TASK_SERIAL_HOSTFS (アーカイブ: `docs/archive/realhw_v21/TASK_SERIAL_HOSTFS.md`) 部品 B (§1-v3)。呼ぶのは
常駐シェルの `sfs run <コマンド行>` だけ (owner 1 以外は `OS32_ERR_INVAL`)。
ホストは `tools/rshell_serial.py --serve-host <dir> cmd "sfs run ..."`、形式の正典は
`sys/fs/serialfs/sfs_proto.h` (ホスト側の写しは `tools/serialfs_host.py`)。

- **`sfs_begin`** — `/host` が空いていることを確かめ、送受信のゲート
  (`sys/dev/char/serial.c`) を上げ、HELLO でセッション ID を得て、`/host` に SerialFS を
  マウントする。0 / `OS32_ERR_INVAL` (owner 1 以外・シリアル未初期化・IF=0) /
  `OS32_ERR_BUSY` (セッション中・`/host` 使用中) / `OS32_ERR_IO` (HELLO に答えが無い。
  相手がセッションを始めている可能性を前提に隔離 (500ms 静まるまで、上限 5 秒) を
  済ませてからゲートを下ろし、溜めた文字を生で流して戻る) / `vfs_mount` の負値
  (BYE してゲートを下ろして戻る)。
  `vfs_mount` は cwd を `/` に戻すので、呼び手が元へ戻す。
- **`sfs_end`** — BYE → アンマウント (線が死んでいても手元は解放) → 隔離 (受信を捨てて
  500ms 静まるのを待つ。上限 5 秒で打ち切って警告、決裁 1B) → 溜めた出力と
  `sfs: exit=N` を LOG / EXIT フレームで送る (決裁 2A) → ゲートを下ろす (受信リングも
  空にする)。0 / `KAPI_SFS_END_NOT_QUIET` (1) / `OS32_ERR_INVAL` (セッションが無い)。
- セッション中は `serial_putchar` / `serial_puts` (console の複写・KAPI・ime_dict・ISR の
  kprintf) の出力は線へ出ずカーネルの保留リング (8KB、溢れたら古い方を捨てて数える) に
  溜まり、`serial_trygetchar` / `kbd.c` の読み口は「無い」(-1) を返し、
  **`serial_getchar` (ブロッキング) も待たずに -1 を返す** (待つと SerialFS の応答を
  盗む。セッションの外では従来どおり 1 バイト来るまで待つ)。
  `serial_init` / `serial_init_vfast` は断る。`serial_puts_polled` (パニック) は通る。
- **`serial_diag`** — `SerialDiag` (16 バイト: `oe` / `fe` / `pe` / `overflow`) を写す。
  受信の誤りは ISR (と SerialFS の受信器) がリセットする前に数える。V･FAST の 0132h は
  資料と NP21/W でビットの並びが食い違うので FE / PE は目安。0 / `OS32_ERR_INVAL`。
- 同じ版で `vfs_mount` が**同じ prefix の二重登録**を `OS32_ERR_EXIST` で断るようにした
  (末尾の `/` の有無は同じ場所として比べる)。

### キーボードの受信記録 (v67)

`kbd_diag_log`。

票 TASK_KBD_NAV §3 の準備。実機のカナ / CAPS が「ロックで make、
解除で break」か「押すたびに make だけ」かを、受信 1 バイトごとの記録で見る
(`kbd_diag` の `last_code` は最後の 1 件だけ、`irq_count` は EMPTY / ERROR も数えるので判定できない)。

- PC-98 の診断像で IRQ1 が 0041h から**使うバイトを読むたびに** 1 件積む (DATA / OVERRUN)。EMPTY (RxRDY = 0) と
  ERROR (PE / FE) のバイトは積まない — そちらは `KbdDiag` の `empty_count` / `err_count`。
  CUI でも GUI でも V86 中でも積む。リングは `KBD_DLOG_CAP` (32) 件の循環で、溢れたら古い方を上書き。
- **seq** は起動 (`kbd_init`) からの通し番号 (1 から)。`after_seq` より新しい分を**古い順**に
  最大 `max` 件 (32 で頭打ち) 写し、件数を返す。上書きで失われた分は飛ばすので、
  写した先頭の seq が `after_seq + 1` でなければその間は**取りこぼし**。初回は 0 を渡す。
- 有効な要求は製品像・診断停止時・PowerMac で `OS32_ERR_NOSYS`。PC-98 の診断 RUNNING では件数 (0 = 新しい分なし) / `OS32_ERR_INVAL` (`max <= 0`、または CPL=0 / WM で `out` が NULL。CPL=3 の NULL + `max > 0` は wrap で kill)。
  出力は生成ラッパの `out` 検査 (`max × 8` バイト。読み取り専用の USER ページなら `ring3_fault_kill`)。
- シェルの `kbdstat -w` が毎 tick 読んで 1 行ずつ出す ([POLICY_DEBUG §4-57](POLICY_DEBUG.md#4-57-キーボード-8251-の信号線))。

`KbdDiagLogEnt` (8 バイト、`os32_kapi_shared.h`):

| Offset | 型 | フィールド | 内容 |
|---|---|---|---|
| 0 | `u32` | `seq` | 通し番号 (1 から) |
| 4 | `u8` | `code` | 0041h の生の値。bit7 (`KBD_DLOG_BREAK`) = break、下位 7 ビット (`KBD_DLOG_KEY_MASK`) = キーコード |
| 5 | `u8` | `mods` | このバイトを処理した**後**の修飾 (`kbd_get_modifiers()` と同じ並び: `KBD_DLOG_MOD_SHIFT` 0x01 / `CAPS` 0x02 / `KANA` 0x04 / `GRPH` 0x08 / `CTRL` 0x10) |
| 6 | `u8` | `flags` | `KBD_DLOG_F_OVERRUN` 0x01 (0043h が OE だけ) / `KBD_DLOG_F_V86` 0x02 (V86 ゲストへ回した、`mods` は更新されない) / `KBD_DLOG_F_GUI` 0x04 (GUI モード中) |
| 7 | `u8` | `reserved` | 0 |

### 実機の ROM の INT 18h の I/O 記録 (v68)

`v86_gdc_capture`。

票 TASK_PEGC480_REALHW §3 段 1。実機 PC-9821Ra266 の PEGC 640x480 で
桁がずれる件で、`sys/platform/pc98/pegc.h` の 480 ラインの SYNC (NP21/W 由来) が実機の ROM と同じかを**数値で**決めるための
管理者用の診断 (`v86 -g`)。uPD7220 の SYNC は書き込み専用で読み戻せないので、ROM 自身に切り替えさせて OUT を記録する。

- `mode = V86G_MODE_ROM` (0): ① AH=31h (AL / BH に印 FFh) で今のモードを読む → ② その値の bit の並びを
  決める (bit2 並び = NP21/W `bios18.c`、bit3 並び = Bible 3-2。予約 bit が 0・30 行は 480 だけ・480 は 31kHz だけ、を
  満たす並びが**ちょうど 1 つのときだけ**決め、両方の候補は試さない。解像度 400 は決め手にしない — NP21/W は 0597h が
  未設定だと 200 LOWER を返す) → ③ AH=30h で 640x480 / 31kHz / 30 行
  (bit2: `AL=0Ch BH=32h`、bit3: `AL=08h BH=16h`) → ④ AH=30h で ① のモードへ (③ が 05h を返したか途中で終わったとき
  だけ。③ が最後まで走って断られたら無変化なので呼ばず `restore = NONE`・`V86G_ST_REJECTED`。④ が 05h で戻らなければ
  `pegc_restore_text_sync` で ① の周波数の 400 ラインへ — 戻すのは 09A8h・SYNC・SCROLL・6Ah・グラフィック GDC の STOP
  だけで、テキスト CRTC と PITCH / CSRFORM は戻さない) → ⑤ CUI の作り直し
  (グラフィック GDC 停止・表示可・テキスト GDC 開始・テキスト VRAM 30 行を採取前へ・カーソル形状)。
  通常の V86 の開始・終了 (画面を 200 ライン・8 色へ / 400 ライン・16 色へ決め打ち) は通らない。
- 採取中は 09A8h・09A0h・60h〜7Ah の偶数・A0h / A2h / A4h / A6h を**捕まえて記録してから実機へ幅どおりに**通す
  (16 ビットの IN/OUT は 16 ビットで)。それ以外で捕まえたポートは通常の仮想化のまま記録だけする (`pass = emu`)。
  INS/OUTS と 66h 付きの IN/OUT EAX は打ち切る (`V86G_ST_ABORT`)。ゲストの PIC は全部塞いで始める。
  通常の V86 で素通しのポート (GRCG 7Ch・7Eh、EGC 4A0h〜、5Fh、パレット A8h〜AEh、FM など) は捕まえないので記録に出ない。
- ROM の 1 呼び出しは 3 秒で見切る。ROM の呼び出しは IF を立てて始め、ゲストの INT n でも IF を落とさない
  (`v86_gcap_keep_if`) ので、タイマの見切りと脱出ホットキーが効く (ROM が自分で CLI して回るときだけは #GP の番犬頼み)。
- `mode = V86G_MODE_SELFTEST` (1): 決まった I/O 列を出す試験ゲスト (`sys/platform/pc98/kdebug/v86_test16_gcap.asm`) で、
  列・順序・幅・IN の表・溢れ・打ち切り・時間の見切り (IF を立てて INT で入り回り続けるゲスト) をゲスト内から確かめる。捕まえたポートは実機へ通さない (模型の口)。
- 戻り: `status` (`V86G_ST_*`、0 以上) / `OS32_ERR_INVAL` (GUI 中・`mode` 不正・`out` が NULL) /
  `OS32_ERR_BUSY` (V86 使用中・480 ライン表示中) / `OS32_ERR_NOSPC` (記録の領域)。負のときは `out` を書かない。
  ROM の採取が `V86G_ST_OK` 以外なら OUT 列と IN の表は出さない (`n_out = n_in = 0`、回数と理由は残す)。
  出力は生成ラッパの `out` 検査 (8460 バイト)。

`V86Gcap` (8460 バイト、`os32_kapi_shared.h`、並びは `sys/platform/pc98/legacy/v86_gcap.c` の STATIC_ASSERT):

| フィールド | 内容 |
|---|---|
| `status` / `mode` / `layout` / `restore` | 結果 (`V86G_ST_*`)・呼んだ mode・判定した並び (`V86G_LAYOUT_*`)・戻し方 (`V86G_RST_NONE` / `ROM` / `FALLBACK`) |
| `exit_reason` / `abort_kind` / `abort_cs:ip` | 最後の V86 の終了理由・打ち切りの種類 (`V86G_ABORT_*`) と場所 |
| `r31_ax/bx`, `set_ax/bx`, `set_ret_ax/bx`, `rst_ax/bx`, `rst_ret_ax/bx` | AH=31h の後の AX / BX、AH=30h (480・戻し) に渡した値と戻り |
| `n_out` / `overflow` / `in_total` / `in_other` / `n_in` / `seq_next` / `selftest_fail` | 件数・溢れ・IN の総数・表に入らなかった IN・表の件数・捕まえた I/O の総数・自己試験で落ちた項目 |
| `in[16]` (`V86GcapIn` 12 バイト) | ポート・見た幅の OR・`V86G_F_PASSED`・回数・最初と最後の値 |
| `out[512]` (`V86GcapOut` 16 バイト) | `seq` (IN も数えた通し番号 — 飛び = その間の IN の数)・ポート・値 (幅 1 は下位 8 ビット)・CS:IP・幅・`flags` (bit0 = 実機へ通した、bit7-4 = フェーズ `V86G_PH_*`) |

### 排他的作成 (v53)

**スロットは増えていない。** `sys_open` に渡せるフラグが 1 つ増え、その意味が
広がっただけだが、**同じバイナリが古いカーネルで別の意味になる**ので版数を上げる
([ABI])。定数は `sdk/include/os32/os32_kapi_shared.h` の手書き側にある
(`sdk/kapi.json` の構造体は変わらない)。

| 定数 | 値 |
|---|---|
| `KAPI_O_EXCL` | `0x0400` (`O_RDONLY` 0x00 / `O_WRONLY` 0x01 / `O_RDWR` 0x02 / `O_CREAT` 0x0100 / `O_TRUNC` 0x0200 と重ならない) |

- **`O_CREAT` と組でだけ有効。** 単独で渡すと `OS32_ERR_INVAL`。
- 名前が既に在れば**種別を問わず** `OS32_ERR_EXIST` — ディレクトリでも `ISDIR` ではない。
  呼び手は「予約名が在る」と「別の何かが在る」を区別する必要が無い。
- 在るかどうかを**判定できなかった**ときは、`NOTFOUND` 以外の負値を**そのまま返す**
  (票 B8 の「読めなかったを無いと読み替えない」)。
- `VfsOps.create_excl` は**任意実装**。埋めていない FS では `OS32_ERR_NOSYS`。
  「できなかった」ではなく「持っていない」という答えで、呼び手は**黙って通常の作成へ
  落ちてはいけない**。**実装済みは ext2 だけ** (HostDrv / FAT / ISO9660 は NOSYS)。
- **非対応 FS の判定は種別検査 (`vfs_path_kind`) と作成処理より先**に行う
  (`sys/fs/vfs_fd.c`)。後ろに置くと `EXIST` / `ISDIR` / I/O エラーが `NOSYS` より先に返る。
- 排他性の根拠は **VFS が非再入で、ゲストが協調型**であること。
  **ホスト側が同時に書ける FS では成り立たない**ので HostDrv には実装しない。
- `O_TRUNC` を併せて渡しても何も起きない (作りたての長さ 0 に切り詰めるものが無い)。
- 契約と rename の置き換えの詳細は [06_filesystem.md](06_filesystem.md) §6-1。

- `host_open`: 要求行 1〜1400B (超過 / 0 → `INVAL`) をカーネル領域へ写し REQUEST を
  積む。HELLO 未確立 / 再同期中 → `STALE`、空き無し → `FULL`、直前のハンドルの
  RELEASE が未 ACK → `AGAIN`、NIC 無し / 未初期化 → `NOSYS`。戻り値は h (0 / 1)。
- `host_status`: 業務 RESPONSE 未着 → `AGAIN`。Agent が墓標を返したハンドル → `STALE`。
  CPL=3 の固定長出力ポインタは NULL 不可 (wrap で kill)。CPL=0 / WM の
  直呼びは NULL 可 (その出力を省略)。**全部を先に検証してから書く** (失敗時は書かない)。
- `host_read`: 1 回に写す量は min(cap, リングの連続可用, 1400)。最後のバイトを写した
  呼び出しは正の長さを返し、**その次**の呼び出しが 0。リングの所有者は最初に読んだ
  ハンドルで、他方は `AGAIN`。
- `host_write`: 宣言長のある要求だけ (`ECHO <len>` / `CLIP PUT <len>` /
  `PRINT DATA <id> <len>` / `PUT ... <len>`)。`len > 残り宣言長` → `INVAL`
  (部分受付はしない)。REQUEST の転送 ACK 前と未 ACK の WDATA がある間は `AGAIN`。
- `host_close`: 任意の状態から解放し RELEASE を送る (bit0 の ACK まで再送)。
  **STALE のハンドルからは送らない**。二重 close → `INVAL`。回収は
  `exec_reclaim_owned` の `host_owner_exit`。

- `db_open_existing`: `writable` は 0 = `SQLITE_OPEN_READONLY` / 1 = `SQLITE_OPEN_READWRITE`。
  それ以外は拒否。**CREATE も URI も付けない** ので、無い DB は作られない。空 path /
  `:memory:` / `file:` 接頭 / `OS32_MAX_PATH` 超も拒否。open の**前**に `vfs_stat` で
  (1) 本体が存在し size > 0、(2) `<path>-journal` が**無い**ことを確かめ、反すれば
  **SQLite を呼ばずに**失敗する (RO でも hot journal の後始末が走るのを防ぐ)。
  診断は欠損 (stat が **NOTFOUND**) = `SQLITE_CANTOPEN`、0 バイト = `SQLITE_NOTADB`、
  journal あり = `SQLITE_BUSY_RECOVERY`。stat が NOTFOUND 以外で落ちたときは
  「journal の有無が分からない」ので `SQLITE_IOERR` で断る (不存在と同じ扱いにしない)。
  path は先に `vfs_resolve_path` で**絶対名へ解決**し、stat も open もその名前で行う
  (相対名を SQLite に渡さないので、transaction 中に cwd が動いても journal の削除先が
  変わらない)。`vfs_resolve_path` は長さ・成分数の超過を切り詰めず
  `VFS_ERR_NAMETOOLONG` で拒否する (詳細は [06_filesystem.md](06_filesystem.md) §6-1)。
  DB 側は解決前にも `db_resolve_fits` で長さと成分数を保守的に検査し、
  超過や解決失敗は `SQLITE_CANTOPEN` で断る (`sys/kapi/kapi_db.c`)。
  また `<絶対名>-journal` が下位層の path 容量 (`VFS_MAX_PATH` = 256B、SQLite の
  `mxPathname` も 256) に収まることを別に検査し、超過は open 前に
  `SQLITE_CANTOPEN` で断る。RW は `PRAGMA journal_mode` が `delete` で
  あることを照会だけで確かめ、**照会の失敗** (`SQLITE_NOTADB` / `IOERR` / `NOMEM` 等 —
  拡張コードを finalize の前に控える) と **照会は通ったが DELETE でない**
  (`SQLITE_CANTOPEN`) を区別して close し失敗する。失敗コードは **owner 別**の
  「直前 open 失敗」欄に残り `db_error_code(-1)` で読める。戻り値は handle / -1。
- `db_prepare_only`: SQL は NUL 込み `DB_SQL_MAX_BYTES` (1024B) 以内。超過は
  **切り捨てず拒否**する。単一の非空 statement のみ (末尾の空白 / コメント / `;` は可、
  次の statement があるかは `sqlite3_prepare_v2` の `pzTail` を**もう一度 prepare** して
  見る — stmt が返らなければ末尾は空白 / コメントだけ。空白やコメントの規則を自前で
  持たないので、判定は SQLite と 1 対 1 になる)。**step しない**ので、SELECT の先頭行も
  DML も進まない。同じ handle の旧 stmt は **入力を受け付けたときだけ** finalize して
  置換し、入力拒否時は stmt・slot・transaction・SHM 結果を変えない
  ([MEMMAP_V3 §12 の決定](decisions/MEMMAP_V3.md#12-t4t6b-で決めた争点-2026-10-1619))。
  拒否の戻り値を見ずに step すると前の文の続きが返る。
  `db_exec` / `db_prepare` も同じコピー拒否時不変契約を持つ。
  コピー拒否では診断欄も変更せず、戻り値 -1 で拒否を通知する。
- `db_bind_*`: prepare_only の後・**最初の step の前**だけ。`index` は 1-based。
  `text` は 0〜`DB_BIND_TEXT_MAX` (255) B、`blob` は 0〜`DB_BIND_BLOB_MAX` (4096) B。
  負・超過・NULL ポインタは拒否 (NULL 値は `db_bind_null`)。0B でも非 NULL の空値。
  カーネル側のスクラッチへ**検証付きでコピー**してから `SQLITE_TRANSIENT` で渡すので、
  SQLite が呼び手のポインタを保持することはない。
- `db_error_code`: slot の「最後の失敗」(SQLite 拡張 result code)。データ操作
  (`db_open_existing` / `db_prepare_only` / `db_bind_*` / `db_step` / `db_exec`) は
  成功で 0 に、失敗でそのコードに更新する。**`db_finalize` / `db_close` は失敗した
  ときだけ**更新する (後片付けが原因診断を消さない)。close 後も slot が再利用される
  までは同じ値を返す (**再利用後は新しい接続の値** — handle に世代が無いので旧利用者を
  区別しない)。範囲外 handle / 一度も開かれていない slot は `SQLITE_MISUSE`。
  close が失敗した (未 finalize の stmt が残るなど) 接続は group と残存 FD ごと隔離し、
  同じ handle/group を再利用しない。終了時の回収もその接続へ再試行しない。
  `handle = -1` は呼び手 owner の直前 open 失敗。取得しても消えない。
- CPL=3 の呼び手が渡すポインタは、ディスパッチャの早期検証 (先頭番地だけ) に加えて
  wrap 側が**範囲まで**検査する: `[p, p+len)` の各ページが許可帯にあること
  (`ring3_user_range_ok`)。**PTE (present / USER) は見ない** — 許可帯の中の
  非 present なページをカーネルが写すと #PF になるが、それは既存のフォールト
  ガードが呼び手を kill する扱いで、`kprintf` の可変長 `%s` など他の KAPI と
  同じ。表を歩く実装は 2026-09-13 の実機で誤判定した (PD / アプリ PT が
  pgalloc = アプリ帯から出るので、syscall 中に物理 = 仮想で辿ると
  アプリ自身のデータを読む)。CPL=0 の直呼び (常駐シェル /
  gshell) は帯も PTE も見ない。`db_step` / `db_prepare` の 1 行が 16KB の結果ブロック
  (header + 全列 descriptor + payload) に収まらないときは、範囲外書き込みも部分 ROW も
  返さず `-1` で失敗し、`db_error_code` に `SQLITE_TOOBIG` が残る。列値の**実体化**が
  失敗した (accessor が値を返せない / `SQLITE_NOMEM`) ときも同じく `-1` で、部分 ROW を
  SHM に公開しない。

GUI 中の CPL=3 アプリは入れ子 `exec_run` を使えない (子が park できず、協調型の全体が止まる)。
そこで「外部プログラムを起動したい」と「この子を畳みたい」を**カーネルの表**に載せ、
owner 1 (WM) が top-level で取りに来て `exec_start` / `exec_kill` を実行し、結果を表へ返す。
票 `docs/archive/gui_v13/TASK_T9_sh.md` §1 D3 / §1a。実体は `sys/kern/exec/launch.c`。

表は **要求者 ID ごとに 1 本** (ID 2〜5 の 4 本)。欄は「配送状態」(`phase` / `kind`) と
「子の所有」(`child`) を分けてあり、取消や要求者の退場の途中でも `child` は消えない。
照合は要求者 ID ではなく **`token`** (32bit の全体単調増加、0 と負は使わない) で行う
— ID は再利用されるので、古い要求の poll / cancel が新しい住人の表に当たってしまう。

共通の規則: CPL=3 の非零長出力ポインタは NULL 不可 (生成 wrap で kill)。
CPL=0 / WM の直呼びは NULL 可 (その出力を省略)。失敗時は出力を 1 つも書かない。
CPL=3 は生成 wrap が全出力範囲を検査してから target を呼ぶ。

| 名前 | 権限 | 規則 |
|---|---|---|
| `launch_req` | 宣言 `OS32X_FLAG_LAUNCHER` を持つ CPL=3 | 要求者は `res_owner_get()` で記録。cmdline は NUL 終端 1〜255B (空 / 超過 → `OS32_ERR_INVAL`)。GUI 外 (`con_sink` 無効) / 入れ子 `exec_run` の子 (`gui == 0` の非シェル) → `OS32_ERR_INVAL`。自分の表が IDLE でない (孤児回収中を含む) → `OS32_ERR_FULL`。戻り値 = token (> 0) |
| `launch_pending` | 誰でも | `PENDING` の要求数。WM は `should_park` の材料にする (0 なら何もしない) |
| `launch_take` | owner 1 | CPL=0 / WM の直呼びでは `buf` も **NULL 可** (cmdline のコピーだけ飛ばす)。`cap` を見るのは `buf` が非 NULL のときだけで、そのとき `cap < 256` → `OS32_ERR_INVAL`。要求者 ID 昇順に `PENDING` を 1 本 `TAKEN` にして token を返す (無ければ 0)。`kind` = 1 LAUNCH (buf に cmdline) / 2 KILL (`arg` = 畳む ID)。`requester` は孤児回収の表なら -1 |
| `launch_report` | owner 1 | `TAKEN` 以外 → `OS32_ERR_STALE`。LAUNCH: `rc > 0` は生きている非シェル ID でなければ `OS32_ERR_INVAL` → `child = rc`, `RUNNING`; `rc == 0` → `DONE`; `rc < 0` → `FAILED(rc)`。KILL: `rc` は無視。**取得済みの印を消して `RUNNING` に戻すだけ**で `child` は落とさない (落とすと生きている子の所有が表から消え、以後の退場でも回収されない)。`DONE` を付けるのは常に `child` の回収通知なので、正常な順序では先に付いていて `STALE` が返る — WM は再試行せず正常として扱う |
| `launch_poll` | 要求者 | `status`: `0` PENDING / `1` TAKEN / `0x100 + child` RUNNING / DONE は `0x200 + (EXEC_KIND << 16) + (code & 255)` (v115、通常終了以外の code は 0。状態は 0xFF00 で判定) / `0x300 + (-rc)` FAILED。`DONE` / `FAILED` を渡した時点で表は IDLE に戻る (再 poll は `OS32_ERR_STALE`) |
| `launch_cancel` | 要求者 | `RUNNING` では子の連鎖の最深の受け手に中断を通知し、注入待ちを捨て、鍵待ちなら ESC で起こす (状態維持、0)。受け手は GUI の子のうち `kbd_policy_action_read` を max > 0 で呼んだ物で、次の読出しで INTERRUPT を 1 件受け取る。受け手なしなら従来どおり 0 で `kind = KILL(child)`, `PENDING` (child は保持); `PENDING` / `TAKEN` → `OS32_ERR_AGAIN` (**これだけが「次のタイマで再試行」の合図**); `DONE` / `FAILED` / 要求者の不一致 (別 ID からの cancel、孤児回収中の表を再利用 ID が指した旧 token) → `OS32_ERR_STALE` |
| `launch_child` | 誰でも | その ID の表が所有する子 (phase を問わず)。不正 ID → 0。WM が CTRL+STOP の宛先を連鎖の末尾へ解決するのに使う |
| `sys_yield` | CPL=3 | CUI では描画確認と保守処理を 1 回呼び、次の割り込みを待たず 0 を返す。GUI 中は `WAIT_POLL` に park する (tick の間引きなし)。印は専用の `parked_from_yield` で、resume は**注入リングを読まず** EAX = 0 — 読むと、譲っている側が子宛の 1 バイトを吸って捨てる。GUI で park できない場合 (CPL=0 / syscall の外 / 入れ子の子) は、割り込み許可中で直近の受信がなければ `hlt` 1 回を行い、0 を返す。 |

**回収通知**: `exec_reclaim_owned(x)` の中 (`con_sink_owner_exit` と同じ位置) で、`child == x` の表を
`DONE` + `child = 0` に、`requester == x` の表を孤児回収 (`KILL(child)` の `PENDING`、`requester` は -1)
にする。子を持たない要求者の退場は表をそのまま解放する。孤児の表は誰も poll しないので、完了したら
`DONE` ではなく **IDLE** に落とす (落とさないと同じ ID の次の住人が永久に `OS32_ERR_FULL` を食う)。
通知が使うのは **ID だけ** — 正常終了は AppSlot を解放した後、`exec_kill` は前にここへ来るため。

**`exec_kill` の連鎖 (D8)**: `exec_kill(id)` は「**id とその子孫** (表の `child` を末尾まで辿ったもの) を
**末尾から** 回収」に固定した。途中の 1 本だけを畳むと残りが孤児になり、WM の `forget` と
`launch_cancel` の `DONE` も壊れる。CTRL+STOP のように 1 本だけ止めたいときは、WM が
`launch_child()` で末尾を解決してその ID を渡す (末尾は子孫を持たないので 1 本だけ畳まれる)。

### §4-10 v70: surface 値 ABI・列挙 window・本人識別 (e11c1)

`surface_query`、`surface_lease`、`gfx_surface_lease`、`surface_unlease`、`sys_ls_window`、`caller_identity`。

公開型は `os32_surface.h` / `os32_ls.h` (`os32_kapi_shared.h` からも include)。
`OS32_SurfaceRef` は sid/generation の 8B、`OS32_SurfaceDesc` は 60B、`OS32_SurfaceQueryResult` は 244B、
`OS32_LeaseView` は token/base/bytes/planes[4] の **28B**、`OS32_LeaseResult` は count + 4 view の **116B**。
物理番地・kernel ポインタ・cache 指定は公開しない。base/planes は呼び手の lease VA。
公開 role/backend/access/format の `OS32_SURFACE_*` 定数は kernel と静的照合する。
backend は PC98=1、PEGC=2、CIRRUS=3、GEFORCE=4、TRIDENT=5 (`OS32_SURFACE_TRIDENT`)。
OF_FB=6 (`OS32_SURFACE_OF_FB`) を末尾に追加する。
TRIDENT・OF_FB は番号だけの追加で構造体・スロットを変えないため、§3-2 の番号追加と同じく版数を据え置く。
`OS32_PAGE_SIZE=4096`、`OS32_SHM_BLOCK_SIZE=16384` も kernel と静的照合する。

- `surface_query`: 初期化済みの選択 backend の値 snapshot を返す。lease は増やさない。
- `surface_lease`: query の単一 ref を B1 で取り込み、授権・世代・最大 access を再検証して貸す。PEGC・Trident・Cirrus・GeForce の DISPLAY はそれぞれ 1 件を取得する (台帳の gfx_pegc_display ほか、診断 gfx2_i3)。表示面の属性は PEGC・Trident・Cirrus が UC、GeForce が WC。PC98 planar DISPLAY の単面取得は不可。
- `gfx_surface_lease`: 提供者が選ぶ束の全 ref を query と同順で渡す。PC98 planar は DISPLAY の 4 件、PowerMac の公開配線後は OF_FB CLIENT の 1 件。全件を一括取得し、公開に失敗したら巻き戻す。件数違い・欠落・重複・順序違い・別束は INVAL、世代だけが古ければ STALE。
- `surface_unlease`: 保存 USER caller の AS が持つ token のみ返却する。他人・無効・互換 token は INVAL。再 init/終了による revoke は内部処理。

PowerMac の EXEC 像では、初期化済み OF FB の RAM 上の CLIENT 1 面に対して
`surface_query` / `surface_lease` / `surface_unlease` を提供する。

query/lease はどちらも次の授権表で判定する。U は保存した USER caller と**現在実行中**の slot/AS/owner/generation の一致、
G は kernel が読んだ `hdr_flags & OS32X_FLAG_GFX`、F は GUI の `appslot_gfx_owner()==caller.app_id`。
親や park 中の AS に代理で貸さない。user 引数の owner や sid を権限にしない。どの role も desc の最大 access 以内。

| モード | CLIENT | DISPLAY | TVRAM |
|---|---|---|---|
| GUI (`gui_mode=1`) | U、選択 backend。通常 GUI は G 不要、全画面 GFX なら G かつ F | U かつ G かつ F | 拒否 |
| CUI (GUI→CUI を含む、`gui_mode=0`) | U、選択 backend の初期化済み面。G 不要 (`libos32gfx_init`→BB→`gfx_present` を許す) | U かつ G、CUI 前景の実行者だけ | U、CUI 前景の実行者だけ。G 不要 |
| gshell 不在の boot (`gui_mode=0`) | 通常 AS の開始前の USER 要求は不可。開始後は U かつ boot 所有の初期化済み面 (CUI と同条件) | 通常 AS の開始後 U かつ G | 通常 AS の開始後 U、G 不要 |

Unicode 表 (role 4) はどのモードでも貸さない (query は `OS32_ERR_INVAL`、変換は §4-13 の `unicode_to_jis`)。
TRUSTED (boot/kernel/WM) は lease の授権を迂回して USER へ貸さず、内部の backing 口を使う。IRQ/例外からの貸与は不可。
caller の由来は CPL や現在の CR3 から推測しない。CUI で `g_gfx_owner` が WM のままでも U を直接照合する。
GUI→CUI では旧 lease を revoke・TLB 同期してモード世代を更新してから前景 CUI へ貸す。CUI→GUI でも貸与を切り替え、
park 中の GUI の古い view は再 attach まで使えない。CLIENT の backing の台帳 owner が gshell (や gshell 不在の boot owner) のままでも、
物理の所有と利用の授権を分けてこの表で貸す。
戻り値は 0 / `OS32_ERR_INVAL` (-9) / `OS32_ERR_STALE` (-11) / `OS32_ERR_FULL` (-13、lease slot 不足) /
`OS32_ERR_NOSPC` (-4、ページ不足)。失敗時の out は不変。

**E11-7 の寿命契約**: STALE/INVAL の区別から世代や状態は推測可能であり、秘密の識別子ではない。
query→lease の間に callback/scheduling を挟まない。VA は first-fit で再利用され得るため、
生 pointer を保存して再 init をまたぐのは契約違反。**CLIENT regen では互換 token も失効する (案 A)**。
query/lease と互換 framebuffer を取り直す。再利用された同じ数値の VA を旧 view の有効性の証拠にしない。

`sys_ls_window(path, skip, out)` は保存 USER caller 専用で、callback を kernel から呼ばず最大 14 件を値で返す。
`OS32_LsPacket` は 3708B (count/result/done + 264B の OS32_LsEntry ×14)。名前は 256B の NUL 終端、size は u32、type は u8、残り3Bはゼロ。
WM/TRUSTED または保存 USER の識別が無効なら INVAL (kill しない)。path=NULL は cwd。skip は列挙の先頭から飛ばす件数。戻り 0 は packet のコピー成功であり、FS の結果は `out->result` に返す。
`done==0` なら次は skip+count、`done==1` は末尾。FS エラーは result の負値で伝える。バッチ間の snapshot は保証しない。
従来の `sys_ls` は CPL3 shim と私的 int80 `0x8000000c` 経由で同じ列挙本体を使い、callback は USER 側で実行する。

C の `ls.h` / `userland/lib/rt/ls.c` の `os32_ls(path, cb, ctx)` は CRT の
`kapi` を使い、窓の件数だけ skip を進めて USER 空間で `DirCallback` を呼ぶ。
Rust は `os32api::os32_ls`。callback は従来同様 void で早期中断の戻り値はなく、
各窓のエントリを渡し、done で result を返す (負の FS result でも done==0 なら
残りの窓を渡す、旧 CPL3 slot と同じ)。syscall 自体の負 rc は直ちに返す。
最初の窓が INVAL の場合は TRUSTED 呼び手向けに旧 slot へ戻す。
packet は呼出しごとのスタック上に持ち、callback 内の再帰列挙でも共有しない。
保存 cursor は無いのでバックエンド走査は窓ごとにやり直す (総走査は O(n²))。
301 件で 22 syscall (C/Rust helper のホスト試験)。callback 間のディレクトリ変更で skip がずれ重複・欠落し得る;
旧 CPL3 shim と同じ窓分割で snapshot は保証しない。CPL0 は旧 slot の単一走査を維持する。


`caller_identity(app, owner, generation)` は `caller_identity_get()` と同じ保存 USER の値を 3 本の u32 に写して 0。
WM/TRUSTED または保存 USER が無効なら INVAL (kill せず出力は不変)。出力は別々の u32 を渡す。
全新規出力は `kapi.json` の sizeof 宣言で生成 wrap が全域を先に検査する。CPL3 の NULL/範囲外/RO は kill し、本体を呼ばない。
surface の ref 入力は本体の B1 で検査する。ls の不正入力・出力も従来どおり kill。

c2 は v70 の SDK CLIENT/Unicode port と USER framebuffer 橋を結線する。CPL0 直呼びは kernel alias を維持。
描画プリミティブは ready フラグだけを読む。present と明示の待ち帰路で query 世代を照合し、不一致なら再取得する。
C の `libos32gfx_getchar` / `libos32gfx_trygetchar` / `libos32gfx_yield` / `libos32gfx_halt` は入力結果を保ったまま帰路で check する
(空 poll は除く)。**生 KAPI で待った場合は描画前に `libos32gfx_check()` を呼ぶ**。Rust の入力帰路も同契約。
全画面所有中の CLIENT regen は自分の init/shutdown の中だけであり、V86 帰路の regen は DISPLAY だけ。
明示 mode 変更後も再 attach し、失敗時は描画しない。static/shlib 混用時は両実体を check し、片方の失敗で両方 detach。
shlib の末尾119番 `os32gui_gfx_detach` を追加 (120本、protocol世代は不変)。Unicode 表は取得しない
(変換は §4-13 の `unicode_to_jis` を KAPI 経由で呼ぶ)。残る consumer は c3、旧 USER 撤去は b2。

### T2g g2: shlib TRIM と allocator の再試行

ジャンプ表の既存 0..119 を保ち、末尾に次を追記 (計121本、shlib protocol 2)。

| 表番号 | エントリ | 型と契約 |
|---|---|---|
| 120 | `os32gui_trim_hook_set` (`E_TRIM_HOOK_SET`) | `extern "C" fn(Option<extern "C" fn() -> u32>)`。アプリ側の TRIM trampoline を登録 |

`EV_TRIM` は dispatch 前で消費し、アプリ handler / `on_raw` に渡さない。
`commit`・`after_commit` 後、wait 前で hook → `GUI_OP_TRIM_DONE(epoch)` をバッチごと1回。
同じ周の複数 TRIM は最後の epoch を使い、quit 周も DONE を送ってから戻る。
Rust stub は OP_INIT 成功後に再試行を有効化し trampoline を登録する。
アプリの任意 hook は `libos32gui_stub::set_trim_hook(f: fn() -> u32)`。
hook の戻り値は観測用の page hint であり、DONE の引数は epoch のみ。

C USER CRT には in-tree の C (fixture) 向けの SDK 内部口 `void os32_gui_retry_enable(void)` と
`uint32_t os32_gui_trim_serve(uint32_t epoch, uint32_t (*hook)(void))` がある (`sdk/allocator/nano_adapter.h`、`build/sdk` に入らない — 公開 API ではない)。
raw C ループは OP_INIT 成功後に有効化し、TRIM 周に serve を1回呼ぶ。
serve は nano trim → 任意 hook → DONE、戻り値は nano の返却 page 数。
busy / in_trim では0を返し、hook・DONE を呼ばない。
C/Rust は GUI flag 下の確保失敗だけ、`sys_yield` 1回 → 操作全体1回。
flag 無し・hook 中・入口拒否・size 0・calloc 積 overflow は再試行しない。
realloc は失敗時に旧内容を保ち、成功した再試行で copy と旧解放を行う。
resident C CRT にはこの欄を組み込まず、gshell の Rust flag も偽のまま。
詳細なアプリ契約は 決定 `docs/design/sdk/README.md#trim-contract` T5a。

### sys_ver_info (v79)

ver / About 用に、実行中カーネルの版・装置の保存値・識別情報・診断の行を返す。
公開型は `sdk/include/os32/os32_ver_info.h` (`os32_kapi_shared.h` から include)。

- `int sys_ver_info(void *out, u32 size)`。
- `out` は `OS32_VerInfo`、`size` は正確に `sizeof(OS32_VerInfo)` (1364 バイト)。
  NULL またはサイズ不一致は `OS32_ERR_INVAL`、書込みなし。成功は 0。
  生成ラッパーの既存 out 範囲検査を適用する。
- `OS32_VerLine` は kind (u32) + text[64] の 68 バイト。
  `OS32_VerInfo` は count (u32) + lines[20]。全体をゼロ初期化し、
  count 件だけが有効。各 text は NUL 終端、改行・字下げなし、52 桁以内。
- kind の低 8 bit は HEAD=0 / DEVICE=1 / IDENTITY=2 / DEBUG=3。
  `OS32_VER_INDENT` (bit 8) は CUI の先頭 2 空白を指示する独立 bit。
- 行順は見出し、CPU/PIC/PIT/KBD/SER/SND/GFX、API、Build、Commit、Image CRC、
  kdebug (必要時は詳細の継続 1 行)、sqlite stack、services。
  boot 情報の取得失敗時だけ Commit/CRC を省略する。
- 版の正典は `sys/include/config.h` の SYS_VERSION (`3.0-dev`)。
  Build は旧 `sys_get_build_info` と同じコンパイル日時。
  保存値の取得と整形だけを行い、再検出・待ち・割当・印字は行わない。
  旧 `sys_get_build_info` の sqlite stack / services の印字副作用は維持する。
- 新ユーザーランドは新カーネル専用。生成済み OS32X_MIN_API により要求版が
  v79 に上がるため、この移行で app.conf は変更しない。旧ユーザーランドは
  新カーネルで動く。更新は boot を先に行う。

### §4-16 v80 の 3 本 (exec_stop_culprit / ime_dict_info / gfx_osri_show)

- `exec_stop_culprit` (`i32(void)`): GUI の KAPI-loop の STOP で
  `parked_from_stop` の WAIT_POLL に退避した張本人の ID (2〜5) を返す。居なければ 0、owner 1 (WM)
  以外は `OS32_ERR_INVAL`。状態は動かさない。WM は CTRL+STOP の宛先を決める前にこれを引き、
  0 でなければその ID を `exec_kill` する ([09_exec.md](09_exec.md)「GUI の KAPI-loop の STOP」)。
  `exec_app_state` は STOP 由来の退避と通常の WAIT_POLL を同じ値 (通常 4、保持中は 7) で返すので区別に使えない。
- `ime_dict_info`: M 辞書の情報 (`IME_DICT_INFO_*`) を
  UTF-8 の文字列で `offset` から最大 `capacity - 1` byte 写す (NUL 込み、`IME_DICT_INFO_CAP` = 256 を
  超える capacity は 256 として扱う)。戻り = 写した byte 数 (0 = 終わり) / `NOSYS` (FEP なし) /
  `AGAIN` (辞書なし) / `INVAL` / `NOTFOUND` (未収録) / `IO`。FEP 部品の ops slot 21 (`dict_info`、
  `FEP_MODULE_OPS_VERSION` 4) へ渡す。正典は [ime_dict_info の設計](design/kernel/ime/ime_dict_info.md)。
  STATUS は辞書ありで `meta`、なしで `unloaded`。FORMAT_VERSION、DICT_ID、VARIANT、ENTRY_COUNT を返し、他の未収録キーは NOTFOUND。
  形式 1 の必須キーが読めない・欠けた場合は IO、接続隔離中は BUSY。STATUS も STALE を返し、開き直さない。
- `gfx_osri_show`（v102 まで。v103 では `osri_show` を使う）: `.osri` をカーネルが全画面で再生する同期の口。`gfx_init` の後に呼ぶ。
  `duration_ms` は 1〜`GFX_OSRI_SHOW_MAX_MS` (動的画像の初期枠、Esc 以外のキーで締切を
  max(今の締切, 今 + `GFX_OSRI_SHOW_EXTEND_MS`) へ延長、固定の画像は Esc まで)。戻り = 0 (枠の終わり) /
  1 (Esc・CTRL+STOP) / `INVAL` / `NOTFOUND` / `IO` / `NOSPC` / `NOSYS` (非対応の表示経路) / `BUSY` / `AGAIN`。
  PowerMac の 製品像 powermac と互換像 kboot-link-shは v1/v2 の共通検証後、保護行直下に 640×400 の画像を表示する。
  行ごとのパレット更新を適用し、RGB444 を各成分 17 倍した RGB8 と論理パレット (`gfx2_pal`) 全 256 色の
  RGB 二乗距離が最小の索引を選ぶ。同距離は小さい索引を優先する。
  PC-98 は行のラスタ出力予算超過で NOSYS を返す。OF は同じ行を描画できる。
  OF の有効域不足・CLUT 不在は NOSYS、ロード中または表示中の再 bind は IO。常駐 /host と表示は併用できる。
  アプリの受入は [OSRI_VIEWER_DESIGN](decisions/gui/OSRI_VIEWER_DESIGN.md) §5。

### §4-17 Host Services 通知 (v82)

`HostNotice` は公開 C89 型 (`os32_host_notice.h`)、256 バイト。
`host_notice_read` は一致する最古の通知を1件写し、成功時だけ消費する。
`service=65535` は全サービス、`generation=0` は全サービス取得時のみ現世代を指す。
戻りは 0 / `AGAIN` (-14、空) / `INVAL` (-9、引数・出力範囲不正・copyout失敗) /
`NOSYS` (-10、mailbox 未確保) / `STALE` (-11、指定世代が古い)。空でも `HOSTDOWN` は返さない。
呼び手の書込み範囲を検査し、カーネルの一時 `HostNotice` へ stage、copyout が成功した後、
同じ世代・serial だけ commit する。不正な CPL3 ポインタと copyout 失敗は通知を消費しない。
`host_notice_serial` は最新の投入通番を非消費で返す (初期値 0)。
契約の正典は [net/host_mailbox](design/net/host_mailbox.md)「取り出す」。
B5 (gshell) と SDK の利用側は別段。今回、新 API を呼ぶ既存アプリはないため、
`build/app.conf` の要求版は据え置く。利用側を接続する段で v82 以上へ上げる。

### 予約スロット (v63〜)

関数表の未使用部分は `kapi_reserved[]`。関数を足すと先頭から使う。実表の初期値とユーザー表の扱いは §4-0 を参照する。

### データフィールド (構造体末尾、v89 から 0x608 に固定)

関数ポインタではなく値を持つフィールド。ジェネレータは `kapi-><field> = 0;` を
出力するだけなので、**実際の値は `exec_init()` / `exec_run()` で代入する**。
オフセットは関数表の容量 (R = 384) の後ろに**固定**で、関数を足しても動かない (§4-0)。

| Offset | フィールド | 型 | 説明 |
|--------|-----------|------|------|
| 0x608 | sbrk_heap_limit | `u32` | newlib _sbrk用ヒープ上限アドレス (exec_runでセットされる) |
| 0x60C | shm_base | `u32` | 共有メモリ (MEM_SHM_BASE) の先頭アドレス。DB結果受け渡しに使用 (exec_initでセット)。`MEM_SHM_BASE` は `__bss_end` 由来で可変なため、ユーザ空間はアドレスをハードコードしてはならない |

### §4-1 グラフィックスAPI に関する補足

v103 で旧描画23口と libos32gfx を撤去した。全画面描画には
`libos32gfx2.a` をリンクし、[SDK の描画例](../sdk/README.md) に従って
画面を取得し、描画後に `gfx2_draw_present` で確定する。
`gfx2_flip` と `gfx2_palette` はレガシー API として残る。

### §4-2 ラスタパレット (gfx_present_raster)

v24で追加し、v103 で削除した。以下は v102 までの仕様。VSYNC後のアクティブ表示期間中に、走査線ごとにパレットレジスタを書き換えることで、16色パレットの制約を超えた擬似多色表示を実現します。

- **引数**: `GFX_RasterPalTable *table` — ラスタパレットテーブルへのポインタ
- **構造体**: `GFX_RasterPalEntry` (line, pal_idx, r, g, b) × 最大200エントリ
- **動作**: PC98 標準 16 色・400 可視行の表を共通再生器で再生する。dirty は初回も継続も先に一括転送し、ページフリップがあれば完了してから次の新しい VSYNC に同期する。dirty が無ければ VRAM に書かない。
- **行と予算**: `line=0` は初期色、以後はその可視行の開始直前 HBLANK を絶対目標とする。行は 0〜399 の昇順、段 0 は各行 1 件・異なる行の間隔 2 行以上。既定の採用予算は 4 行 1 件で、最大 200 件は格納上限。24/31kHz の周期と位相は `gfx_init` / `gfx_init_200` ごとに失効し、最初の利用で判定して保持する。
- **割り込みと遅れ**: 入口 IF を維持する。IF=1 なら目標の 1 行前からパレットの 4 OUT までだけ保護し、各保護区間の後は 1 行以上 IF=1 を確保する。遅れは次の HBLANK へ順序を保って繰り越し、可視区間内に収まらない分は捨てて次フレームの初期色で回復する。
- **静止提示**: 入口 IF=0・動的判定不可・同期失敗・予算違反では転送済み像を提示して `void` で戻る。同期待ちは有限 (VSYNC は 100ms、時計停止時もポーリング上限あり)。表が NULL、count が 1〜200 外なら転送しない。packed 系は通常の dirty present へ委譲する。`gfx_shutdown` でも共通再生状態を失効させる。
- **libos32gfx ラッパー**: `gfx_raster_clear()`, `gfx_raster_add()`, `gfx_present_raster_only()`, `gfx_present_with_raster()`
- **fallback の歩調**: 静止の fallback は VSYNC で歩調を取らない。必要な待ちは呼び手が時計で行う。

### §4-3 FDリダイレクト・パイプAPI

v25で追加。外部プログラム（シェル）がFD単位の入出力リダイレクトとパイプラインを構築するためのAPI群。

**FDリダイレクト**:
- `sys_redirect_fd(fd, path, mode)` — 指定FDの出力先をファイルにリダイレクト
- `sys_reset_redirect(fd)` — リダイレクトを解除しコンソールに復帰
- `sys_is_redirected(fd)` — FDがリダイレクト中か判定
- `sys_redirect_fd_buf(fd, buf, size, len)` — FDの出力先をメモリバッファにリダイレクト
- `sys_redirect_get_buf_len(fd)` — バッファリダイレクト時の書き込み済みバイト数取得

**パイプバッファ**:
- `sys_pipe_alloc()` — パイプバッファを1個確保 (IDを返す)
- `sys_pipe_free(id)` — パイプバッファを解放
- `sys_pipe_get_buf(id)` — TRUSTED のパイプバッファのデータポインタ取得 (v70: CPL3 は常に NULL)
- `sys_pipe_get_len(id)` — パイプバッファの書き込み済みバイト数取得 (v70: CPL3 の別 owner は 0)
- `sys_pipe_clear(id)` — パイプバッファをクリア

**典型的なパイプ実行フロー** (`cmd1 | cmd2`):
1. `sys_pipe_alloc()` でパイプ確保
2. `sys_redirect_fd_buf(1, pipe_buf, size, 0)` でcmd1のstdoutをパイプに接続
3. cmd1を実行
4. `sys_reset_redirect(1)` でstdout復帰
5. `sys_redirect_fd_buf(0, pipe_buf, len, len)` でcmd2のstdinをパイプに接続
6. cmd2を実行
7. `sys_reset_redirect(0)` → `sys_pipe_free(id)` でクリーンアップ

### §4-4 ページング問い合わせAPI

v26で追加。指定アドレスのページテーブルエントリが存在するか (Present ビット) を確認する。

- `paging_is_present(addr)` — 指定アドレスが有効にマッピングされているか判定 (1=有効, 0=Not-Present)
- **用途**: メモリダンプツール等がガードページや未マッピング領域への不正アクセスを事前に回避するために使用

### §4-5 キー押下状態ポーリングAPI

v27で追加。指定スキャンコードのキーが現在押下中かをリアルタイムに問い合わせる。
ゲームエンジン (libpyxel) のフレーム単位入力に使用。

- `kbd_is_pressed(scancode)` — 指定スキャンコードのキーが押されていれば1、離されていれば0
- IRQハンドラで128キー分のビットマップを常時更新しているため、イベントキューを消費しない

### §4-6 FM/SSG個別チャンネル制御API

v27で追加。FM音源(YM2203)の3チャンネルおよびSSG(PSG)の3チャンネルを個別に制御する低レベルAPI。
ゲームエンジンのサウンドシーケンサ実装に使用。

- `fm_note_on(ch, note)` — FMチャンネル(0-2)でノート発音
- `fm_note_off(ch)` — FMチャンネル消音
- `fm_set_tone_num(ch, tone_num)` — FMチャンネルのプリセット音色設定
- `ssg_tone(ch, period)` — SSGチャンネル(0-2)のトーン周期設定
- `ssg_volume(ch, vol)` — SSGチャンネルの音量設定(0-15)
- `ssg_all_off()` — SSG全チャンネル消音

### §4-7 マウスAPI

v28で追加。PC-98バスマウスおよびNP21/Wシームレスマウスに対応するポーリングベースのマウスAPI。

- `mouse_poll(info)` — `MouseInfo` 構造体に現在の座標・差分・ボタン状態を取得
- `mouse_available()` — マウスが使用可能か判定 (1=バスマウス, 2=シームレス, 0=なし)
- `mouse_set_bounds(x_min, y_min, x_max, y_max)` — マウス座標のクランプ範囲を設定

**MouseInfo 構造体**:
- `x`, `y` — 現在の画面座標
- `dx`, `dy` — 前回poll以降の差分
- `buttons` — ボタンビットマスク (`MOUSE_BTN_LEFT`=0x01, `MOUSE_BTN_RIGHT`=0x02, `MOUSE_BTN_MIDDLE`=0x04)
- `mode` — 動作モード (0=なし, 1=相対 (バス・USB), 2=シームレス)

### §4-8 TVRAM読取・反転API

v28で追加。テキストVRAMの読み取りと属性操作を行う。マウスカーソル (テキストモード) の実装に使用。

- `tvram_readchar_at(x, y, *code, *attr)` — TVRAM 1セルの文字コード＋属性を読み取る
  - 読めるのは CUI の前景の呼び手だけ (常駐シェルの直呼び、CPL=3 の前景アプリ)。WM の中・コンソールの写し (con_sink) 中・GUI アプリの呼び出しは断り、`*code`・`*attr` を 0 で埋める (wire は不変、e11b1)
- `tvram_reverse_cell(x, y)` — 属性反転トグル (PC-98属性ビット2 (0x04) のXOR)。漢字2セル自動対応。戻り値=セル幅 (ANK=1, 漢字=2)

### §4-9 マウスカーソル制御API

v28で追加。カーネル管理のマウスカーソル表示を制御する。アプリケーションはカーソル描画を自前で行う必要がなくなる。

- `mouse_cursor_set_mode(mode)` — カーソルモード設定
  - `MOUSE_CURSOR_NONE` (0): カーソル非表示 (生ポーリング専用)
  - `MOUSE_CURSOR_TEXT` (1): TVRAM属性反転カーソル
  - `MOUSE_CURSOR_GFX` (2): GFXスプライトカーソル (将来用)
- `mouse_cursor_show()` — カーソル表示
- `mouse_cursor_hide()` — カーソル非表示 (画面更新前にhide→更新→showのパターンで使用)

---

*Last Updated: 2026-10-07*


### §4-10 mem_map (v71)

`mem_map`。

保存された呼出元が USER の場合だけ、その AS に ANON の private USER/RW ページを確保する。
追加授権 flag は不要。WM・TRUSTED・本人照合失敗は kill せず NULL を返す。
成功は先頭 VA、失敗は NULL。bytes は非ゼロでページ単位へ切り上げ、加算 overflow は拒否する。
hint は NULL (希望なし) またはページ整列した利用可能なアプリ帯の VA。
image/BSS・shlib・lease・stack/guard・現在の exec_heap に重なる hint は拒否する。
`OS32_MEM_MAP_EXACT` は hint のみを使い衝突を拒否し、EXACT+NULL も拒否する。
`OS32_MEM_MAP_TOPDOWN` は guard 直下から exec_heap 現在端へ向かって穴を探す。
flags=0 は image 端から exec_heap 予約起点までの穴を上端から下向きに探す。
両 flag の組合せは EXACT 優先、未知 flag は拒否。有効で空いた hint を先に採用する。
引数・呼出元、穴、併合後の表容量、PT、ゼロ化した data page の順に検査・確保し、最後に公開する。
VA・固定表・物理/PT不足は全て NULL で、内部の原因分類は保持する。

### §4-11 mem_unmap (v71)

`mem_unmap`。

保存された USER 呼出元自身の AS にのみ作用し、追加授権 flag は不要。
WM・TRUSTED・本人照合失敗は kill せず `OS32_ERR_INVAL`。
base はページ整列、bytes は非ゼロのページ倍数、加算 overflow は拒否。
全範囲を ANON または LIBC_INITIAL が連続被覆することが必要。
EXEC_INITIAL / EXEC_ARENA / EXEC_LARGE、image/BSS端ページ、stack/guard、shlib、lease、穴を含めば
全拒否し、metadata を変えない。中抜きは残片の表容量と全 PTE/PFN owner を先に検査する。
成功は 0。不正・帯外・被覆/owner 不一致は `OS32_ERR_INVAL`、残片の表不足は `OS32_ERR_FULL`。
内部 EINVAL/ENOVA は INVAL、EFULL は FULL に翻訳し、ENOSPC は公開返却経路では使わない。
全対象 NP、active TLB 同期、owner 付き PFN 返却、空 PT 返却、extent 確定の順。
検査後の返却失敗は AS を毒化し USER 復帰前に kill する。
hint/base はアドレス値の入力 (`out: none` と `in: [{arg: hint/base, target: true}]`) で、
ラッパーから直接参照しない。`kapi_argptr` の早期検査から外し、body の帯・extent 検査で
帯外や stack/guard・lease を NULL / `OS32_ERR_INVAL` として拒否する (kill しない)。

### §4-12 mem_stat (v72、v73/v74/v75 末尾追記)

`mem_stat`。

`out` は `len=size` の生成ラッパで先に書込み範囲を検査する。
ラッパの検査を通った後、`out == NULL` または `size < MEMSTAT_MIN` (0 を含む) は `OS32_ERR_INVAL` で出力不変。
それ以外は `min(size, sizeof(MemStat))` バイトだけ写し、その長さを戻り値と先頭 `size` に返す。
構造体の拡張は末尾追記だけ。現行 ILP32 では `MEMSTAT_MIN=44`、`sizeof(MemStat)=228`。
不正な USER 出力 (NULL、NP/RO/supervisor、overflow) は既存規約どおり kill。

WM と CPL0 常駐 shell (ID 1、syscall 外、CPL3 でない) は ID 0 / -1 でシステム欄、
ID 2..5 で live AS を読む。FREE / AS 無し / PD 無しは `OS32_ERR_NOTFOUND`。
有効 USER は ID 0 でシステム欄、-1 / 自己 ID で自分の AS を読む。
他 ID は live / FREE / AS 無しを問わず対象検索より前に `OS32_ERR_INVAL`。
ID 1、-2 以下、6 以上も `OS32_ERR_INVAL`。権限・対象のエラーは全出力バイト不変。
無効 USER の公開呼出しは size > 0 ならラッパで kill、size == 0 は本体で INVAL。
本体を直接呼んでも無効 USER は INVAL であり、TRUSTED へ昇格しない。

FREE 以外の state (PARKED / WAIT_KEY / WAIT_POLL / ABORT_PENDING / FAULT_PENDING)
は AS / PD があれば読める。毒 AS は回収せず POISONED flag を写す。
IRQ 保存中に kernel stack へ 32 本の表と計数を snapshot し、IRQ 復元後に copyout する。
同じ関数内の snapshot と copyout の間に yield / callback / AS 切替はない。
USER の exec_heap 使用量は常駐ヒープではなく AS 側から採る。~0U は無効値として
HEAP_INVALID を立て、出力の使用量を 0 にする。CPL3 の可変引数の窓は
`kprintf` の呼出し側の制限であり、固定引数と出力バッファを使う `mem_stat` には関係しない。

以下は全欄 4B、app_id だけ i32、他は u32。システム対象では AS / slot 欄と state は 0、flags は LEGACY_LOW だけ。
範囲の端は特記しない限り exclusive、VA は仮想アドレス。

| offset | 欄 | 単位・意味 |
|---|---|---|
| 0 | size | B、実際に写した長さ |
| 4 | app_id | 対象 ID (システム=0) |
| 8 | state | AppSlot の状態値 |
| 12 | flags | HAS_AS=1、POISONED=2、HEAP_INVALID=4、TRIM_PENDING=8、LEGACY_LOW=16 (システム対象だけ。低位に V86 窓・VRAM・15〜16MB の system space が在る機種) |
| 16 | kheap_total | B、kernel heap 総量 |
| 20 | kheap_used | B、kernel heap 使用量 |
| 24 | kheap_free | B、kernel heap 空き |
| 28 | phys_total_pages | page、物理ページ総数 |
| 32 | phys_free_pages | page、物理ページ空き |
| 36 | resident_heap_total | B、resident exec_heap 総量 |
| 40 | resident_heap_used | B、resident exec_heap 使用量 |
| 44 | extents_total | 本、全 extent 数 (この欄の直前までが MEMSTAT_MIN) |
| 48,52,56,60,64 | extents[5] | 本、LIBC_INITIAL / EXEC_INITIAL / ANON / EXEC_ARENA / EXEC_LARGE 順 |
| 68 | extents_free | 本、32 − extents_total |
| 72 | arenas | 本、ANON + EXEC_ARENA |
| 76 | exec_heap_used | B、AS 側の使用量。~0U は HEAP_INVALID を立て値を 0 にする |
| 80 | img_end | VA、image/BSS 末尾 |
| 84 | primary_mapped_end | VA、主領域末尾 (image 末尾のページ切上げ、libc 初期域は別 extent) |
| 88 | exec_heap_cur_end | VA、現在の exec_heap 末尾 |
| 92 | guard_b | VA、stack 下の guard 起点 |
| 96 | load_addr | VA、slot のロード起点 |
| 100 | sbrk_heap_limit | VA、slot の libc 初期末尾 |
| 104 | exec_heap_base | VA、slot の exec_heap 初期起点 |
| 108 | exec_heap_size | B、slot の exec_heap 初期量 (現在量とは別) |
| 112 | stack_top | VA、slot の stack 上端 |
| 116 | stack_size | B、slot の stack サイズ |
| 120 | pressure_epoch | 全体部、巻戻し ENOSPC の epoch (u32 飽和)。ID 0 でも入る |
| 124 | trim_pending_mask | 全体部、bit k = ID k の trim_pending。ID 0 でも入る |
| 128 | trim_epoch | app 部、保留を立てたときの epoch。システム対象では 0 |

#### v74 診断欄 (末尾追記)

旧 132B 呼び手は従来の prefix のみ受け取る。全体欄は ID 0 でも埋め、owner_pages は選択した AS の ledger_owner_pages (ID 0 は 0)。

| offset | 欄 |
|---|---|
| 132 | kstack_high_water (下位16bit: 固定 kstack の B、上位16bit: shell stack の B)。MEM_APP_STACK 上の syscall (GUI から起動した USER) は非対象。 |
| 136 | kheap_peak |
| 140 | resident_heap_peak |
| 144 | resident_heap_fail |
| 148 | leftover_pages |
| 152 | ledger_irq_ops |
| 156 | ledger_exc_ops |
| 160 | ledger_bad_free |
| 164 | fault_kill_count |
| 168 | reclaim_count |
| 172 | stop_park_count |
| 176 | lease_active |
| 180 | audit_runs |
| 184 | audit_fail |
| 188 | kselftest_pass |
| 192 | kselftest_fail |
| 196 | owner_pages |

#### v75 kdebug 欄 (末尾追記、票 TASK_DBGREF §3-7)

旧 200B 呼び手は従来の prefix のみ受け取る。値は起動時に部品 `/boot/kdebug.bin` を読んだ結果で、再起動まで変わらない。

| offset | 欄 |
|---|---|
| 200 | kdebug_state (0 OFF / 1 RUNNING / 2 NOT_FOUND / 3 BAD_HEADER / 4 PAIR_MISMATCH / 5 NO_IMAGE_CRC / 6 ABI_MISMATCH / 7 NO_PAGES / 8 SHORT_READ / 9 BAD_CRC / 10 INIT_FAILED / 11 RELOC_INVALID / 12 IMPORT_INVALID) |
| 204 | kdebug_pair_crc (部品のヘッダから読めた対の Image CRC、読めなければ 0) |
| 208 | kdebug_pages (部品の body のページ数) |
| 212 | kdebug_owner_pages (RUNNING のときだけ台帳の owner のページ数、それ以外は 0) |
| 216 | kdebug_open_count (起動時に部品を開こうとした回数) |

kheap_peak / resident_heap_peak は B、resident_heap_fail は常駐確保の失敗回数、leftover_pages は回収で発見した残 page の累計。lease_active は live slot の token 数、audit_runs / audit_fail は memmap・AS・V86 の各計数の和。固定 kstack (`MEM_KSTACK_BASE`〜`MEM_KSTACK_TOP`) と shell stack (`MEM_SHELL_STACK_TOP - MEM_SHELL_STACK_SIZE`〜`MEM_SHELL_STACK_TOP`) は boot で未使用部を印付けし、200B 拡張部の要求時だけ走査する (132B の trim 配送では走査しない)。両領域の観測済み high-water をそれぞれ保持する。shell から起動した USER の syscall は shell stack 側で測る。`mem` は `kstack=` / `shell_stack=` の 2 値に展開する。peak / fail は起動から保持し、heap reset では戻さない。

固定シリアル診断は通常文脈のみ。commit で `OS32: owner-start id=<n> owner=<o> gen=<g>`、teardown の前後差で `OS32: owner-exit id=<n> owner=<o> gen=<g> pages=<p> leftover=<l> irq=<d> exc=<d>` を出す。pages は回収前、leftover は回収後の増分、深さは出力時の観測値。起動中止は start 無しで exit を出す。

gshell の CTRL+GRPH+f･10 は全 app slot (2〜5) の id/state/owner_pages/exec_heap_used/trim_pending をシリアルへ出す。X4 では入力を退避し X3 で採取する。


### §4-13 unicode_to_jis (v76)

`unicode_to_jis`。

ひらがな U+3041..3093 とカタカナ U+30A1..30F6 は算術変換し、
他は起動時に `/sys/unicode.bin` から kernel 所有の7頁へ読んだ7,063組を二分探索する。
未収録・BMP外・表が無い場合は0（かな算術は表が無くても有効）。表ポインタは公開しない。
予約済み surface role 4 の query は `OS32_ERR_INVAL`。ファイル形式・読込・失敗・媒体の契約は下記
(T3d1 で確定、RAM の勘定は [02 §2-1](02_memory.md) の Unicode-JIS の段落)。

**ファイル形式**: `/sys/unicode.bin` は **7,063 組 × 4 B = 28,252 B**。各組は `u16 Unicode, u16 JIS`
の順の LE、Unicode の厳密な昇順、ヘッダなし。読み取りは `le16_rd`。生成は `tools/gen_unicode.c` で、
生成器・原表の更新は依存関係で再生成して `deploy-kernel` にも届ける。原表ヘッダは生成器・対照試験だけに
使い、製品の kernel/SDK/shlib にはリンクしない。旧 128KiB 直引き形式 (65,536 語) の互換読込は無い
(一式の再生成・配備で更新する)。

**置き場所**: KHEAP ではなく `pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, 7)` の連続 **7 頁 = 28,672 B**
を `P2V` で読む (SLACK を含む一般割当域から探す)。低位 scratch は使わず、専用 owner・SURFACE・
恒久予約は増やさない。成功時は起動中保持し、失敗時は `pgalloc_free_n_owner` で 7 頁を返す。
`kaudit_boot` の分類は領域の総数なので、7 頁は PFN に応じ slack または pool の内数のまま
(kernel owner の使用頁 +7、空き −7、`other` へ重複加算しない)。

**読込順序と失敗** (`sys/kern/console/unicode_file.c` の `unicode_file_load`):
- PC-98 の呼出しは `sys/platform/pc98/kernel.c` の初期自己試験の終了直後。PowerMac は `sys/platform/powermac/ppc_kernel.c` で RAM の root の mount と KCG1 の読み込みが成功した後に呼ぶ。以下の順序は PC-98 の説明。root mount・paging・memory_boot_init・初期試験に
  よる再初期化が済み、`kaudit_boot_pages`・KAPI 構築 `exec_init`・IME より前。ここまでの起動表示は
  ASCII とし、日本語の最初の描画・外部 KAPI 呼出しの前に成否を確定する。
- `vfs_stat` で長さ 28,252 B を確認し、確保した頁へ `vfs_read`、返却長も一致することを確認する。
  全組を一巡して厳密昇順 (従って重複なし) を検証し、成功時だけ内部ポインタを設定する。これが検証の
  唯一の時点 (ready の三状態・4 点照合・公開 setter・初回呼出し時の検証は無い)。
- 無い・stat/read 失敗・長さ不一致・逆順・重複・確保失敗はすべて起動継続。部分表を公開せず内部ポインタ
  NULL、確保済み頁は返す。診断は起動時 **1 行** `[unicode] unavailable reason=<missing|io|size|order|nomem>; kana-only`
  (逆順・重複は order)。正常時は `[unicode] loaded pairs=7063 pages=7 pfn=<先頭PFN>`。呼出しごとの
  ログ・再読込・HostDrv への自動退避はしない。
- 変換は最初にかな算術を行い、ひらがな U+3041..3093 とカタカナ U+30A1..30F6 は表がなくても維持する。
  他は有効表の二分探索、未収録・BMP 外・無効表なら 0。NULL は内部の有無だけを表し、公開の ready API は無い。
- 起動の close (scratch 失効 → planar BB 全域/mailbox 初期化 → 通常 AS・USER lease 公開) の順は変えない。
  表は低位から独立し、close 後も同じ頁を引く。`kcg_load_font` の boot 後 NOSYS は維持する。

**媒体**:

| 媒体 | 起動時の扱いと配備 |
|---|---|
| HDD/ext2 | root hd0 の `/sys/unicode.bin` を上記 VFS 経路で読む。 |
| FD/FAT | root fd0、同じパス・同じ処理。unicode は core tag (`build/core.yaml`)、MINIMAL かつ起動 FD に含まれる (`build/packages.yaml`)。名前は 8.3 に収まる。 |
| CD/iso9660 | `/cdN` サブマウント、ISO はインストール用 PKG。直接 CD root 起動ではない。MINIMAL をインストール後、HDD/FD root の同じ経路になる。 |
| HostDrv | `/host`。配備・hsync の供給元であり、`/host/sys/unicode.bin` があるだけでは root の欠損を救わない。root へコピー後、次回起動で読む。 |

FS に依存しない stat/read・検証・探索を共通化する。CD/HostDrv を root 候補にはしない。配備の長さ・CRC
照合は既存の deploy-set を使う。新しい検出器・世代管理・混在拒否は無く、混在時もかなだけで起動を続ける。

### §4-14 font_source_open / font_source_read_at / font_source_close (v77)

`font_source_open`、`font_source_read_at`、`font_source_close`。

app (CPL=3) の font の read lease (T7b-b1、実体 `sys/kern/console/font_source.c`)。
呼べるのはユーザーアプリからの syscall の処理中だけで、caller の app_id が資源 owner と一致すること
(x86 では CPL=3 の dispatch 中。WM 中・カーネルからの直呼び・常駐 shell は `OS32_ERR_INVAL`。shell は KAPI でなく内部入口を使う)。
open は O_RDONLY で開き、実体の unlink・置き換え rename を `OS32_ERR_BUSY` にする (pinned)。
戻りの id は不透明な値 (FD 番号ではない)、size は開いた時点の長さ。read_at は位置を持たず
明示 offset で 1 回読み、実読込長 (短読はそのまま) を返す。`offset > size`・`len > size - offset`
は `OS32_ERR_INVAL`。close 済みの id (再 close を含む) と、同じ owner 番号の別の app から
来た id は `OS32_ERR_STALE`、他 owner の id は `OS32_ERR_INVAL`。owner あたり・app 全体の
上限 (`VFS_FONT_FD_MAX_APP` / `_TOTAL`、owner ごとに 3、合計 12 — 1 アプリにつき face 2 本と描き済みの字形の束 `.g16` 1 本、
TASK_FONTPERF F3。常駐 shell の内部入口の上限 `VFS_FONT_FD_MAX_SHELL` も 3) と FD 枯渇は `OS32_ERR_NOSPC`。
open は FPU の有無を見ない (字形のラスタは整数だけ。T7b-b3 S2 の「x87 の無い機械では
`OS32_ERR_NOSYS`」は TASK_FONTPERF F6 で撤去、常駐 shell の内部入口の open も同じ)。
公開の `sys_read` / `sys_lseek` / `sys_close` は font の FD を扱わない。
app の終了・fault で残った lease は回収で閉じる (結線は T7b-b2 S3b)。

### §4-15 kdebug_call (v78)

HW-BASIC は公開 KAPI を追加せず、この口の private `HW_OP` を使う。
private import 表は `sys/kern/module/kdebug_imports.def` が正で、317 件
(末尾 314: `pci_hwb_read`、315: `pci_hwb_write`、316: `exec_hwb_abort_take`)。
生成器で契約と ABI 指紋を再生成する。


- `gfx2_check_op` と `gfx2_submit` は同じ規則に従う (照会が可と答えた操作は実行も通る)。**INDEX8 宛ての ALPHA は照会で 0/NOSUPPORT、実行で `OS32_ERR_NOSYS` (何も描かない)** — 以前は照会が SW で可・実行で NOSYS の不一致が x86 (PEGC) にもあった (GFX2-ALPHA-INDEX8-1、PowerPC の調べで見つけた、直しは 39d87fb53、NP21/W 依頼 47 で x86 の回帰なし、2026-11-24)。

kdebug 部品 (`/boot/kdebug.bin`、`KDEBUG=1` のときだけ読む) の ops slot 19
`dbg_call` へそのまま渡す受け口 (`sys/kern/module/kdebug_call.c`)。部品が動いていない・slot 19 が
空なら `OS32_ERR_NOSYS`。`buf` は `size` バイトの入出力 (生成ラッパの出力検査)。
op は `KDEBUG_OP_*` (`os32_kapi_shared.h`)、peek の要求は `KdebugPeek` (1064 バイト、
LAN の欄 flags / tag / dst を含む最終形)。以後の kdebug コマンドはこの 1 本に載せる。
peek のゲスト側の構文は [07_shell.md](07_shell.md)、ホスト側の採取と照合は [rshell_peek.py](../tools/rshell_peek.py) 冒頭(設計の記録は `docs/archive/v3/TASK_KPEEK.md`)。

### I/O policy と pump (v87)

設定は IOT1 の LE byte 列で、公開構造体への cast はしない。
`io_policy_get` は必要長を返し、容量不足は FULL、部分コピーなし。
4 口とも FG1 限定、IRQ・例外・排他中は BUSY。pump は予算 0 で INVAL、
上限 500µs に丸めて 1 巡回し callback 数を返す。時計未提供は NOSYS。
owner は資源 owner のアプリ ID。通常アプリは AS 生存世代、常駐シェルは
shell 登録世代を既存の寿命 token として使い、AS 破棄前の共通回収で復元する。
公開引数は既存 C89 基本型、エラーは既存 OS32_ERR_* を共用する。

<a id="ext2-loop-drv"></a>

### ext2 の loop ドライブ指定 (v88)

`ext2_format` と `ext2_format_at` の `drv` に `OS32_DRV_LOOP(slot)` を指定すると、
`0x0600..0x0603` の完全一致で lo0〜lo3 を選ぶ。v87 の出荷版以前はこの範囲を拒否する。
ほかの値はそのまま HD の提供者に渡し、従来の HD 番号を受け付け、無効な番号を拒否する。
