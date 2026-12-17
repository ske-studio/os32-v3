# HAL の実装に戻るための作業プラン — fable reviewer (2026-12-03)

> 状態: **現行 (2026-12-17)** — HAL 分離の作業順と残件。**HAL の分離は完了し、HAL 中心期は終了** (ユーザー 2026-12-17「推奨Aで」: 下の 3 条件を満たし、gfx-lib2 の R1 が main に入った時点 003a0dcbb で完了とする。受入・実機の確認は[持越し台帳](../DEFERRED_TESTS.md)で並行し、HAL に乗せる装置 (パッド P3〜P5・Trident の GE など) は HAL の口の実装として続ける)。

ユーザーの依頼 (2026-12-02、fable reviewer のセッション): 「現在の状態からHALの実装に戻ろうと思いますが、HALとデバイスの関係が分離しているところしていないところがあると思います。分離が終わっているところは並列で実装できると思いますので作業プランを作成してください。また、CIなどはHALのレベル（サウンド、グラフィックなど）で実装しきってからCI回すことを考えています。」
案を見せた後のユーザーの答え: 「OK。」「PM に送って」 (当初の 3 つの問いに、私の勧めの形で OK と受け取った。PM が実施の前に読み違いが無いか確かめてよい)。

出所: main 1b5dbd513 を、読み取りだけの調査 3 本 (音・時計 / 表示 / 入力・記憶装置・網) で調べた結果。**個々のファイル:行は調査の報告の物で、fable reviewer 自身は読み直していない。** ビルド・実行なし。票にする時は、段ごとに実物で確かめ直す事。

「分離が終わっている」の定義 (3 つとも): (a) HAL に登録の口があり装置がその実装として登録している、(b) HAL のファイルが装置・機種の固有の物を知らない、(c) 上の層 (kern・KAPI・FS・シェル・GUI) が装置の関数を直に呼ばない。

## 1. 分離の現状 (2026-12-18、main d952d336b)

| 領域 | 登録・移行した経路 | 残っている直結と受入 |
|---|---|---|
| 時計 | 両機種の RTC は ClockOps に登録 | 対象経路は分離済み (ver_collect.c は platform_ver_backend と clock_cpu_measured 経由、31abc6102)。 |
| 入力 A | IME の入力取得と機種別 keymap 登録を移行 | 対象経路は分離済み。E-p/L は main (50f643e、req176)。G/R・S4/G4 の受入は未確認。 |
| 音 B | PC-98 の CS4231・FM・仮想 OPNA が登録され、段 4 の MUCOM は chip 経由 | 旧 FM/SSG の 6 口は [AV_HAL 設計](../../decisions/sound/AV_HAL_DESIGN.md) の決めで残し、所有は snd2_chip_implicit で HAL を通る (済)。ブザーは機種の口 platform_buzzer_on/off (済)。v1 の PCM は snd2 の上の shim 1 本 (snd2_v1.c、5e28946) で、pcm_cs4231.c の別経路は無い (済)。欠音の観測は閉鎖 ([持越し台帳](../DEFERRED_TESTS.md))。PowerMac PCM は別票。 |
| シリアル C | SerialFS と IME 辞書は PortOps 経由 | 対象経路は分離済み。 |
| 網 C | SerialFS は net_rx_state を使い、GEM は独立枠。NIC の ID は名前の登録 | PC-98 の SerialFS の LAN 後端 (sfs_session_fg.c) が lan.mod の口を契約ヘッダ経由で呼ぶのは §4 の扱い。LAN の表示は Ra266 で受入済み (33533f4、台帳の SFS-LAN-NIC-LABEL を 2026-12-17 に閉鎖)。 |
| 表示 D/E1〜E3 | 登録と選択は機種側、kern の前景処理は HAL 経由 | 旧文字 ROM の KAPI kcg_read_ank/kanji は sys/dev/video/kcg/kcg.c の包みから、登録された KCG 部品 (kcg_read_provider.inc の public_api) を通る。残るのは包みの置き場が sys/dev にあることだけ。Cirrus の CUI↔GUI は受入済み (req181、GFX-HAL-CIRRUS を閉鎖)。S1 は閉鎖 ([PLANAR4 設計の結論](../../decisions/gui/GFX_S1_PLANAR_DESIGN.md#結論-2026-12-04))。GFX-VER-TARGET は閉鎖 (12-04)。GeForce の熱停止の GUI への引き渡しは HAL の gfx_display_failed 経由に移した (50b5ac1da、gf4_service_failed から呼ぶ)。熱停止の実機の確認はしていない。 |
| 第2世代描画 | [TASK_GFX_LIB2](../gui/TASK_GFX_LIB2.md) の段0・境目・詳細1〜8、R1-0〜R1-4 は main (KAPI v103・kapi_abi 5、旧描画 23 口と raw 親の退避・復帰を撤去) | 受入と実機の行は持越し台帳。 |
| 記憶装置 1〜3 | FDC/IDE 登録、FAT・ISO の媒体世代、loop、旧 IDE と PowerMac 導入は Device 経由 | CD 交換直後の初回 mount (edeee60、req172・173) と HDPREP 4b の明示番号 (9450feb、req186・187) は main。 |

## 2. 第一波の結果

A は IME と keymap、C は SerialFS・辞書と GEM の分離を完了。B は PC-98 の装置化の段 4 まで main。表示と記憶装置の設計 E は確定し、D の予備表示は機種ごとに 1 件に限定した。

## 3. 第二波と共有ファイル

- [表示の確定設計](../../decisions/gui/GFX_HAL_SEPARATION_DESIGN.md) の E1〜E3 と [記憶装置の確定設計](../../decisions/fs/BLOCK_HAL_SEPARATION_DESIGN.md) の取り込み 1〜3 は main。
- 旧 FM・IDE・KCG 等の公開名・ABI は維持する。sdk/kapi.json に及ぶ変更は各流れの最後に 1 本ずつ取り込む (U59)。12-04 の照合: 旧 IDE の KAPI は記憶装置の取り込み 3 で物理 Device 経由、旧 FM/SSG とブザーは上の音 B の行のとおりで、KCG は包みの置き場だけが残り、§4 で手を入れない (ユーザー 2026-12-04) ので、KAPI の束は閉じた。
- 共有のビルド一覧と d2_bind.c の取り込みは PM が担当する。次の順序は [引き継ぎ](../agents/HANDOVER_2026-10-25.md) §2。

## 4. 直結を解いた所と残す所 (ユーザー OK)

2026-12-17 に決めた 4 件の分担は次のとおり。

- 入力 HAL の `input_stop_check` が PC-98 本体の Ctrl+STOP と、PC-98・PowerMac の USB の Ctrl+Pause (HID 0x48) を判定する。押下の初回だけを対象とし、GUI の抑止中は中止しない。本体側は V86 への配送と音源の STOP 消費を優先する。
- OSRI は両機種とも `gfx_osri_key` で GUI の raw と CUI の cooked を選ぶ。Esc で中止し、キーを離しても表示時間を延ばさない。PC-98 の CUI は従来どおり先に peek する。
- 再起動前の後始末は起動中に装置が `sys_register_reboot` で登録する。GeForce はモジュールを固定してから登録し、カーネルは登録された処理を呼んでからリセットする。
- 82557 は起動の印と連番を廃止した。PC-98 の PCI 照合側が system.cfg の E82557 と E82557_PHYVENDOR を読み、起動段階の記録は kdebug が担当する。

以下は手を入れない所。

- V86 からソフト OPNA への直接の呼び出し (v86_call.c・v86_sound_opna.c): ゲストの I/O 1 回ごとの費用を増やさないため。
- リンク時に名前で結ぶ口 (µs の時計 clock_source.h、USB のホスト usb_platform.h、PCI、コンソール con_backend_*): 機種に実体が 1 つしか無く、登録の表に変えても仕組みが増えるだけ (U50・POLICY_DEV §10)。
- PowerMac の音: 装置が無い。
- KCG の KAPI の包み (sys/dev/video/kcg/kcg.c): KAPI は登録された KCG 部品を通り、分離の 3 条件は満たしている。置き場を移しても持ち主の表とビルドの一覧が変わるだけ (ユーザー 2026-12-04「手を入れない」)。
- PC-98 の SerialFS の LAN 後端 (sys/fs/serialfs/sfs_session_fg.c が lan.mod の lan_module_session_acquire/release と sfs_lan_* の包みを契約ヘッダ経由で呼ぶ): PC-98 だけの像に入る後端で、LAN の装置は機種に 1 つ。KCG の包みと同じ置き場だけの扱い (ユーザー 2026-12-17「推奨Aで」)。
- 協調切替の安全点を装置が直に呼ぶ所 (sys/dev/char/serial.c の ring3_wait_pending・ring3_abort_check、soft_opna_run.c の exec_sys_yield。HAL の snd2_stream.c・snd2_pos.c も同じ形): 前景 1 本・協調切替で、待ちの中で中止と譲りを見る所は 1 つしかない。
- ソフト装置が資源のファイルを読む所 (soft_opna.c・soft_opna_chip.c の rhythm.pak): 装置の実体がソフトで、資源はファイルにしか無い。
- V86 の KAPI 実装 (sys/platform/pc98/legacy/v86.c の appslot_abort_request・shell_print): V86 からソフト OPNA と同じく、ゲストの扱いは機種の中で閉じる。
- PC-98 の OSRI 表示の使用中の照会 (kern/gfx/osri/gfx_osri_view_internal.h → platform_osri.h のマクロ → pcm_state・serialfs_is_mounted): PC-98 の像を同一に保つため式を残している。
- 登録の口を使う物 (vfs_register_fs・net_adapter_register_named)、loop の裏付けファイル、lan.mod に同梱した FS (sfs_lan・sfs_block・netcd)、sys/dev に置いた KAPI の本体 (device_ide・device_loop・device_pci・device_kcg、fm_module の res_owner_get)、装置から機種への横向きの呼び出し (pc98_route_*・platform_display_kcg_code・pc98_tsc_read_us・sysclk_*): 上の層を直に呼んでいないか、置き場だけの扱い。
出所: Opus の洗い出し (2026-12-17、main 003a0dcbb、`~/os32-tmp/run/hal-bypass-opus/REVIEW.md`)。

## 5. CI の回し方 (今の決まりの範囲)

1. 流れの途中の段は wip/<流れ> に push (CI は起動しない)。
2. 実装者は段ごとに、触った像のビルド・触った検査・層の検査 (include_layers・link_layers) を手元で回す。
3. 領域を実装しきったら wt/int-* に 1 回 push し、CI と受入を通して main へ。
4. 表示と記憶装置は、main との離れを抑えるため、領域の中を 2〜3 回の取り込みに分ける (ユーザー OK)。
5. レビュー: 口のヘッダを変える段は段ごと、ほかは領域の終わりにまとめて 1 回 (fable reviewer の勧め。体制の決まりと合わなければ PM の判断で)。

## 6. 照合の範囲

現状表はソースと取り込み履歴の照合による。PowerMac 像の最終リンクは未確認。層の検査は契約ヘッダ経由の装置呼出しを許すため、共通 HAL の装置依存と上位からの直呼びはソースでも確認する。

## 組み込みの表示装置で開始する

KAPI v104 から `gfx2_display_enter` と `gfx2_draw_enter` の mode に
`GFX2_ENTER_BUILTIN` を OR すると、その開始時だけ起動時の表示装置を選ぶ。
0・1 は標準 400 行、2 は 200 行で、packed は native 解像度を使う。
ほかの値は INVAL。GFX= の希望は変更せず、GUI の親の復帰や次の通常開始には元の希望を使う。

機種は `platform_display_fallback.h` で `DISPLAY_BUILTIN_PREF` に
既存の選択関数へ渡す希望値を定義する。PC-98 はスプラッシュと同じ標準 4 面、
PowerMac は起動時に描画用 OF framebuffer を確保できた場合だけ 0 を返す。
機種は所有取得前に利用可否を判定し、開始時の `display_provider_select` が
同じ希望値を受け取って組み込み装置を選ぶようにする。
装置がない場合は未定義または負値とし、所有取得前に NOSYS を返す。
`gfxdiag legacy` は 200 行で一度入り、同じセッションで 400 行へ切り替える。
PowerMac では標準 4 面の操作が使えないため NOSYS を表示する。
