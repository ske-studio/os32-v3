# HAL の整理

> 出所: ~/os32-tmp/run/kapi-inv/ (fable の起草 HAL.r1 と HAL_SMELL、Opus と sol のレビュー、別の Opus の採否 HAL.adopt、PM の確定)。ユーザー決定は 2026-12-25・26。
> 状態: **実装中 (2026-12-26)** — H1 から。§5 の段はユーザーが承認済み (DECISIONS U142)。

読んだ木: main b416d6ea7。静的に読んだ結果で、ビルドも試験もまだしていない。行数は約。

## 0. 結論

- 消すのは約 780 行。HAL の段 H1 で約 450 行、KAPI の整理の S7 と一緒に約 330 行。
- 決まった段は **1 つ (H1)** だけ。もう 1 回は [KAPI_TRIM_DESIGN](KAPI_TRIM_DESIGN.md) の S7 に足す (新しい段は作らない)。
- 使っていない関数は今もリンクで捨てられている (a0_weak は kernel.map で確認)。得る物は大きさでなく、読む人の誤解が減る事。
- 直接描く道・入力の古い入口・DSP・画面の旧い表は消さない。
- 前方互換で今直す物は 2 つ (書き込みの範囲の検査、文脈のコメント)。ほかは、装置や機種を足す時でよい。
- HAL の考え方に反する 10 件は、承認の後の 3 段 (P1〜P3) に 8 件。残り 2 件は、しない事を勧める。

ユーザー決定 (2026-12-25):「25個のやつは削除。割り振りも前に詰めて。HALに接続されているものは維持するが構造的にHALの思想に反するものは提示する。DSPは内容による使うもしれない。」

「つながっている」の読み: 表の欄に実体が結ばれている、装置を操作する、または呼び手が在る。どれでもない物だけを消す。

前提: 前景 1 本・協調切替。両機種で同じ。新しい抽象を足さない。

## 1. 消す物

### 1-1 段 H1 で消す (KAPI に依らない)

「呼び手 0」は、refs-pc98.tsv・refs-ppc.tsv と `rg -w` (sys・lib・tests) の両方で見た。

| # | 物 | 場所 | 根拠 | 一緒に直す所 | 行 |
|---|---|---|---|---|---:|
| 1 | 本体の無い宣言 28 本 (下の一覧) | `sys/hal/gfx/gfx.h` | sys・lib に定義が無い | 無し。検査 `gfx2_r1_retired` の名前の表は残す | 60 |
| 2 | `gfx_get_framebuffer`・`gfx_framebuffer_bridge`・`gfx_bridge_*` の変数 3 つ・`AS_LEASE_GFX_COMPAT` | `gfx_core_framebuffer.inc`、`gfx_core_bridge.inc` の全部 (80)、`gfx_core.c`、`paging.h`、`lease.c`、`surface_query.c` | KAPI は v103 で消えた。カーネルに呼び手 0。印を立てるのは橋だけ | §1-2 | 105 |
| 3 | `gfx_bb_phys_range` | `gfx_core_surface.inc`、`gfx_hal.h` | 呼び手 0 (注記 5 か所だけ) | 注記の名前を直す | 17 |
| 4 | `display_provider_prepare_failed` | `gfx_selector_lifecycle.inc`、powermac `display_provider.c`、`display_provider.h` | 両機種で呼び手 0 | 無し | 11 |
| 5 | `input_buttons`・`pointer_get_bounds`・宣言だけの `pointer_legacy_buttons` | `pointer_state.c`、`in2_int.h` | 呼び手 0 | 無し | 17 |
| 6 | `cursor_prev_width` と、空の `MOUSE_CURSOR_GFX` の枝 2 つ | `mouse_pointer.c` | 書くだけ・中身なし。公開の定数は残す | 無し | 8 |
| 7 | `input_ime_action_dropped`・`input_ime_cancel_coalesced_count`・`_replaced_count` と、その変数 | `input_ime_gate.c`、`input_context.h` | 呼び手 0 | 変異 3 本の目印は別の行なので動かない | 27 |
| 8 | `sys/dev/block/disk.h` (26)・`sys/platform/pc98/scsi.h` (98) | — | include する物が無い | `build/kdebug.mk`、`ownership.mk`、`tests/support/registry.py`。`registry.config_sources.toml` は生成し直す | 124 |
| 9 | `platform_ide_range_ok`・`platform_disk_geometry_get` | `device_ide.c`、`platform_device.h` | 呼び手 0。使う所は ioctl を直に呼ぶ | 試験の偽の関数 2 つ (`hdprep_pc98.c`、`fdc_device/media.c`) を消す。構造体は残す | 12 |
| 10 | `Device` の `chr_read`・`chr_write` | `dev.h`、`loop_dev.c` | 0 を入れるだけで、読む者が無い | 無し | 5 |
| 11 | `loop_dev_get_media` | `loop_dev.c`、`loop_dev.h` | 呼び手 0 | 無し | 27 |
| 12 | `net_rx_batch_begin` | `nic.c`、`nic.h` | 製品は `_begin_slice` だけを使う | `lan_fg_limits.c` を `_begin_slice` に替える (`io_slice` を 1 つ用意) | 5 |
| 13 | `serial_puts_kapi` | `d2_bind.c`、`serial.h` | 呼び手 0 | 無し | 2 |
| 14 | `*_module_abort` 6 本 (cirrus・geforce・trident・kcg・v86・pcm) | 各 `*_module.c` と `.h` | 呼び手 0。`fep_module_abort` は使うので残す | 無し | 26 |
| 15 | 画面の仮の実体 2 本を、製品のリンクの一覧から外す (**ファイルは残す**) | `order.mk`、`common.mk`、`ownership.mk` | 今の像では全部捨てられている (kernel.map) | ownership で「検査用」に分ける。host の検査の sources は変えない。`sys/kern/v86/a0_weak.c` は触らない | 0 |

1 の 28 本: gfx_blit、gfx_blit_colorkey、gfx_clear、gfx_clear_rect、gfx_create_sprite、gfx_create_surface、gfx_draw_font、gfx_draw_sprite、gfx_fill_rect、gfx_free_sprite、gfx_free_surface、gfx_get_pixel、gfx_hline、gfx_hw_blit、gfx_hw_fill_rect、gfx_init_200、gfx_kapi_init_200、gfx_line、gfx_load_vdp、gfx_pixel、gfx_rect、gfx_screenshot、gfx_set_default_palette、gfx_set_palette、gfx_set_palette_all、gfx_surface_clear、gfx_surface_pixel、gfx_vline。

15 は、消し過ぎがリンクの失敗で見えるようにする物。機能を外した構成で 1 つでもリンクが落ちたら、15 だけ戻す。

### 1-2 橋 (2) の試験の直し

| 試験 | 直し |
|---|---|
| `gfx2_gf_route.c` | `struct gfx_kernel_fb` と `gfx_kernel_framebuffer` に替える |
| `gfx2_pc98_bind.c` | アプリから旧い口を呼ぶ段を消す |
| `gfx2_planar_reserve.c` | 橋の呼び出しを消す。期待の数は sources 7 → 6、maps 6 → 5 の見込み (実装の時に数え直す) |
| `tests/registry.toml` の sources 約 30 か所 | `gfx_core_bridge.inc` を抜く。`config_sources` は生成し直す |

### 1-3 KAPI_TRIM_DESIGN の S7 に足す物 (この表が詳しい方の正)

S7 は「fm の旧い 6 口のうち中で使わない物」「np2 の 3 関数」「`path_*_user`」を既に消す。np2 と path はそちらの記述のまま。次を同じ段で行う。

| 物 | 場所 | 残す物・一緒に直す所 | 行 |
|---|---|---|---:|
| FM の包み 11 本 (`opn_write`・`opn_init`・`fm_set_tone`・`fm_set_tone_num`・`fm_note_on`・`fm_note_off`・`ssg_tone`・`ssg_volume`・`ssg_noise`・`ssg_mixer`・`ssg_all_off`) と `legacy_ready` | `fm_module.c` | **残す**: `fm_all_off`・`ssg_v86_all_off` (`v86_io.c`) | 50 |
| `FmModuleApi` の 10 欄 (1〜6・8〜11 番目) | `fm_module.h`、`fm_body.c` | 欄 7 `fm_all_off`・12 `ssg_all_off` と 13 番目以降は残す。19 → 9 欄、ops の版 6 → 7。`fm_probe/probe.c` の固定も直す | 25 |
| 部品の中身 (音符・音色の表、`opn_init`、`fm_quiet`、note_on、set_tone など) | `fm.c` | **残す**: `opn_write_checked`・`legacy_write`・`volume_checked`・`ssg_mixer`・`ssg_all_off`・`fm_all_off` と Key-OFF | 185 |
| `snd2_chip_implicit` と、その取り込み | `snd2_chip.c`、`snd2_int.h`、`fm_imports.def` | `fm_probe/probe.c` の偽の関数 | 20 |
| `fm_module_abort`・`pcm_reclaim` | `fm_module.c`、`snd2_v1.c` | `pcm_route/open.c` は `snd2_reclaim(1)` | 12 |
| 時計の退役の口 `time_test_feed*` | `ktime.h`、`ktime.c`、`kdebug_imports.def` の 4 行 (番号 127・173・174・180) | 下の「注意」 | 38 |

注意:
- **kdebug の取り込みは番号と数が固定**。`path_*_user` の 2 行と `time_test_feed` の 4 行を 1 回で抜き、番号を詰め、`tools/gen_kdebug_imports.py` の `STAGE_KINDS` を同じ数だけ減らす (S2 は FUNC −1・GETTER/SETTER の組 −1・PTR −1、S6 は FUNC −2)。使い手の無い `pcm_open` (番号 107) も同時に抜く (S2 の FUNC をもう 1 つ減らす)。`docs/design/kernel/module/kdebug_imports.md` の「番号を維持する」も直す。
- 変異 `v86_native_acquire` (`registry.toml`) は、消える `ssg_all_off()` を呼ぶ形。V86 の消音が効かない形の変異に作り直す。
- `snd2_v1.c` の残りと `pcm_*` は残す (S7 と同じ)。
- 音の部品 fm.mod のバイトが変わる。S7 を 2 人で分ける時は、この表の FM と PCM の行を音の担当が持つ。

## 2. 維持する物

| 物 | 理由 |
|---|---|
| 直接描く道 (`gfx_hw_submit.c`・`gfx_hw_mono_cpu.*`、`GfxBackend` の描く欄、GeForce・Trident・Cirrus の描く関数) | 表と装置につながる。`direct_ok` と `policy` は今の本線 (`draw_bind.c`)。触ると実機のカード 3 枚が要る |
| 入力の古い入口 (`input_merge_key` ほか) | 配列の登録が失敗した時の道 (`kbd_hal.c`) |
| DSP の口 4 本と `snd2_dsp.c` | ユーザーの決定。能力で問える任意の口 |
| `gfx_set_palette_hal`・`gfx_lease_palette`・`gfx_present_rect`・`gfx_kapi_init`・`gfx_hardware_scroll` | 後端の表を通る。試験 10 ファイルの入口で、直す量に見合わない |
| `InputOps` の `.getchar`・`.has_key`、`KmAccent`、`ide_read_sectors`、`net_link_free_slots` | 表の欄、または試験の観測口 |
| `serial_set_div4`・`serial_get_ext_ctrl`・`fdc_get_known_cyl`・GeForce の `video_*` 3 本 | 装置の操作 |
| `km_source_unbind` | 使っている (`keymap_registry.c`) |
| `GfxBackend`・`gfx2_v1_shim`・`v1_bridge.c`・`legacy_ring.c`・`kbd_merge.c`、`Device` の 3 系統 | 名前は旧いが本線 |
| `kcg`・`trident` の取り込みの表の余り 1 行ずつ | その部品に次に触る時に消す |

## 3. 前方互換

HAL の口を使うのは木の中の物だけで、部品はカーネルの像と 1 対 1 で照合する (`module_image.c`)。よって版や大きさの欄は HAL に足さない。この照合を弱めない。

| 観点 | 今の形 | 直す時 |
|---|---|---|
| 書き込みの LBA を int に縮める前の検査 | 読みは在る (`dev.c`)。書きは無い (`dev.c`) | **今 (H1)**。読みと同じ条件で `OS32_ERR_INVAL` |
| 音の口の割り込みの文脈 | 書いてある口と無い口が在る | **今 (H1、コメントだけ)**。`hw_start`・`hw_volume` は IF=0、`hw_release` は錠の外で呼び手の IF のまま |
| 表に欄を足す | 位置で初期化する表が 3 つ在る (標準・PEGC・Cirrus) | 決まりだけ: **欄は末尾に足し、名前で初期化する**。途中に入れる時は 3 つを直す |
| 音の既定の装置 | 名前 "cs4231" で選ぶ | 承認の後 (P1) |
| ブロックの ioctl の番号 | ATA の 11・12 を共通が避けている | 承認の後 (P3) |
| 画面の種別 `LEDGER_SF_*` | 共通が装置の名前で分岐。値はアプリにも見える (`surface_query.c`) | 画面の装置を足す時。新しい線形 FB を OF_FB と偽って出さない |
| 入力の方針の機種 | PC98 と MAC の 2 択 (`input_policy.c`) | 3 つ目の機種の時。8042 を HID に直すだけでは通らない |
| NIC の順位 | 表の添字を兼ね、上限 4 (`nic.c`) | 4 種類目の NIC の時 |
| 2 枚目の HID 配列 | 同じ id の登録は断る | 配列を足す時 |
| キーの番号 | 全機種で PC-98 の番号 | 変えない。決まりとして KAPI_SPEC に書く (S7 の文書) |
| tick | 全機種で 100 Hz | 変えない |
| LBA の幅 | u32 (512 B で 2 TiB)。ATA は LBA28 | 大きい HDD の装置を足す時 |
| 音の `Snd2Render` のバイト順 | PowerMac で入れ替わる疑い (推測) | PowerMac で使う時 |
| 装置の数・名前の長さ | 実数より大きい | 変えない |

## 4. 段

共通の完了条件: 両機種の `make all` (PowerMac は `make ARCH=ppc PLATFORM=powermac all`)、触った検査 (os32-touched-checks)、変異は 2 本まで。

### H1 呼び手の無い物を消す (1 日、1 人、コミット 2 つ)
- 始める条件: PowerMac の IME の枝 (wt/ppc-ime-keys) が main に入っている。KAPI の S1 より**先**に入れる (S1 も `dev.[ch]` に触る)。
- 始める前に、今の木で組んだ物で refs.py を回し直し、§1-1 の「呼び手 0」を確かめる。
- コミット 1 (画面): §1-1 の 1〜4・15 と §1-2。コミット 2 (ほか): 5〜14 と §3 の「今」の 2 つ。
- 文書: `docs/design/gfx/gfx_core_bridge.md` を消し、索引を直す。消した名前が残る現行の設計書 (`docs/design/`・`docs/01_system.md`・`docs/DEVELOPMENT.md`) を直す。`docs/decisions/` は履歴なので触らない。
- 検査: `include_layers`・`link_layers`・`gfx2_r1_retired`・`hal_contracts`・`gfx2_planar_reserve`・`gfx2_pc98_*`・`gfx2_gf_*`・`hdprep_pc98`・`fdc_device`・`lan_fg_limits`・`x86_pcat_common_compile`。
- 変異 1 本: `dev.c` の書き込みの範囲の検査を外す (検査 `hdprep_pc98` の `raw_disk/pc98.c` に、`blk_write` だけの装置へ範囲外を書く題材を足す)。
- 実機は不要。部品の命令は変わらない見込み (推測。照合の値は変わる)。

### S7 への追加 (§1-3)
- KAPI_TRIM_DESIGN の S7 の中で行う。段は増えない。検査に `fm_probe`・`irq12_delivery`・`pcm_route`・kdebug の生成の検査を足す。TICK_PROBE の像も 1 回組む (`pcm_open` を使う診断のため)。

## 5. 承認の後の段 (反する作りの一覧の 10 件)

承認済み (ユーザー 2026-12-26、DECISIONS U142)。H1・KAPI の整理とは混ぜない。P1〜P3 は互いに独立で、KAPI の S8 の後に行う。

| 段 | 件 | 中身 | 大きさ | 実機 |
|---|---|---|---|---|
| P1 音の登録の口 | H2・H11・H12 | `SndBackend` に既定の順位の欄を 1 つ足し、cs4231 を一番上にする。同じ順位は先に登録した方。呼ばれない `hw_ack` と空の `hw_timer_arm`・`hw_timer_ack` を消し、「IRQ の後始末は装置の仕事」と書く。`SND_HAL2_ABI` を 3 にする。順位は公開の `SND2_DevInfo` に置かない。`fm_adpcm.c` は選ぶ順が逆 (pcm86 が先) なので触らない | 小 | **要** (★ Ra266 で既定が cs4231 のまま、PowerMac で音) |
| P2 エミュレータの判別 | E2・E3 | E3: `gfx_selector.c` の答えに NP21/W の判別を含め、名前を「探してよいか」に変える。Cirrus の部品から `np2_detect` の取り込みが消える。E2: `lgy98_boot` に「FCS を数えない」の旗を機種の層 (`boot.c`) から渡す | 小 | 不要 (次の更新で、Cirrus を探さない事を `ver` で見る) |
| P3 小さい直し | H5・H14・H17 | H5: `gf_production_cfg.c` を GeForce の置き場へ移し、`memory_boot.c` の余分な include を消す。H14: ATA だけの番号を 0x100 からにし、共通の 13・14 を 11・12 へ詰める (`ide_device.c` の検査も)。H17: 互換のバイトの 28 組を 1 つの表にする | 小 | 不要 |
| しない | H6 | `pc98_display.c` は PowerMac の像にも入り、共通の画面の層が使う状態を持つ。移すと口が増えるだけ | 中 | — |
| しない | H20 | 仕分けだけでは動きも作りも変わらない。H1 で 2 本、H5 で 1 本減る。残りは、PowerMac に要る時に 1 本ずつ移す (`common.mk` の注記のとおり) | 中 | — |

反する作りの一覧の「直す」のほかの 4 件: M2 は枝で済み。K1 は KAPI の S1・S2・S6 が行う。K4 は KAPI_TRIM_DESIGN が残すと決めた (番号で入場を判定している)。H9 はしない — `pcm_diag_wss_irq` は部品の受け手の内側の状態を使い、計測の像だけに入る。

## 6. 受入 (両機種で同じ手順、利用者の入口から)

H1 の後 (NP21/W と QEMU):
1. 起動 → 文字のシェル → `ver`・`mount`・`ls` (hd・cd・fd・lo)。
2. GUI を開く → 窓を動かす → 端末 → 別の窓 → 閉じる。PC-98 は標準・PEGC・Cirrus。
3. キー (日本語入力を含む)・マウス・LAN の `/host`。全画面のプログラムと戻り。

S7 の後 (KAPI の S8 に足す):
4. `mucom play` (FM の実物の模擬と soft_opna)、GUI の操作音、V86 の曲を鳴らして抜けた後に音が残らない事、その後の FM の再生。
5. 前の版の fm.mod を 1 つ置いて起動する。断りの行が出て、起動が続く事。理由の番号は問わない (ABI の照合が像の照合より先)。

実機: H1 だけのための入れ替えはしない。S7 は KAPI の整理の 1 回の入れ替え (KAPI_TRIM_DESIGN §7) で一緒に見る。Ra266 で V86 の出入りの消音を足す。

## 7. ユーザーに聞く事

残っていない。「反する作りを直すか」は、P1〜P3 の 8 件は直す、H6 と H20 はしない、で決まった (2026-12-26、DECISIONS U142)。
