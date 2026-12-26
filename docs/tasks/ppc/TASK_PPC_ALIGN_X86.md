# TASK_PPC_ALIGN_X86 — PowerPC の作りを x86 に寄せる (2 重の実装を取り除く)

> 状態: **実装中 (2026-12-23)** — U107「基本全部そろえる」で、残りの違いの段を §6 にまとめた。 洗い出しは 2026-11-20 の ARCH_DRIFT_AUDIT (A 物理の違い 13・B 揃えられる 2 重 15・C 片方にしか無い 15)。前提は [POLICY_DEV §10](../../POLICY_DEV.md)「x86 に揃える」。PPC KAPI の埋めは音の口を除いて済み。
> 完了の基準: 下の表の B の 15 行が全部「済み」(x86 の形に寄せた、または物理の理由つきで ARCH_COMPAT_CONTRACT §9 の「残す」に移した) になり、C の行は各々「x86 に足す / PowerPC に足す / 片方のままでよい理由」が決まっている。

## 0. ユーザー決定 (2026-11-20)
- 「x86 に揃えるは大前提です。動作実績は x86 しか無いためです」。
- 「とりあえず x86 前提でまず KAPI の機能を揃えましょう。そのうえで 2 重実装を取り除きます」。
- 「もし実装が間に合わなくて PPC が暇になったら、先般の x86 の実装に寄せる作業を重さの軽いものから処理していくことを文書化して進捗を管理してください」。

- 2026-11-20 夕: 「最初の PowerPC での動作確認に作った実装です。破棄して x86 に寄せてください。まだ前提が渡っていないようです」— 5d (シェルの切り替え) の前提として、**B03・B09・B15 (と要る分の B01) を KAPI の埋めの後でなく今** 進める (シェルを x86 のシェルに寄せてから 5d を公開する)。仮の作りに合わせた分岐を足す案 (5d の受入の (a)) は取り消し。

- 2026-11-20 夕: 「今から実装するものはよせて」— 新しく実装する段は x86 の形で作る (新しい 2 重を作らない)。段 7a の S1 (FEP を x86 は module・PowerPC は静的に分けるビルド) は止めた — PowerPC でも x86 と同じ module の読み込みで FEP を使う形（SQLite は静的を維持し、module 化は任意） (B08・C04) に設計し直す。

- U107 第 1 段（済み）— PowerMac の HDD に [命令 24 本と文書・設定 5 件](../../design/platform/powermac/README.md) を追加。

## 1. 進め方
- **空いた時の取り方**: PowerPC の PM の手が本線の段の待ちで空いた時は、下の表の **重さの軽い順** に、状態が「未着手」の行を 1 つ取る。取ったら状態を「設計中 (担当・日付)」に書き換えてから始める (同じ行を 2 人が取らない)。
- 1 行 = 1 段の目安 (重い行は設計で分ける)。設計は astra 起草・sol レビュー、実装は astra・sol レビュー (ROLES §0)。x86 の振る舞いは変えない — x86 の形に PowerPC を寄せる。共通を PowerPC に合わせて曲げない。
- 寄せた後に残る違いは ARCH_COMPAT_CONTRACT §9 の行を「残す (理由)」に直すか、行を消す。
- KAPI の埋めの段と同じファイルを触る行は、埋めの段が main に入ってから取る (衝突させない)。

- [B04 の LAN と前景での poll](../../decisions/ppc/PPC_ALIGN_B04_DESIGN.md)
- [B07 の製品・受入の起動媒体](../../decisions/ppc/PPC_ALIGN_B07_DESIGN.md)
- [B10 のログ経路と起動診断](../../decisions/ppc/PPC_ALIGN_B10_DESIGN.md)
- [B08・C04 の部品読み込み](../../decisions/ppc/PPC_MODULE_ALIGN_X86_DESIGN.md)
- [RAM root の LZ4 展開](../../decisions/ppc/PPC_ROOT_LZ4_DESIGN.md)
- [B05 の HDD root と /host の mount](../../decisions/ppc/PPC_ROOT_MOUNT_ALIGN_X86_DESIGN.md)

## 2. B — 揃えられる 2 重 (重さの軽い順)
| 順 | ID | 役目 | 重さ (調べの見込み) | 状態 |
|---|---|---|---|---|
| 1 | B15 | sys_switch_shell の提供の判定 (段 5d の門のマクロ) | 40–140 行、3–6 ファイル | 完了。EXEC 像の公開表に結線済みで、5d 専用旗の追加は不要 |
| 2 | B14 | KCG の提供者の接続 | 45–150 行、4–7 ファイル | 済み (2026-11-20、main 50691f607 — ANK・JIS の読み出しを sys/dev/video/kcg/kcg_read_provider.inc で x86 と PowerMac が共有、x86 の vmkernel.lz4・kcg.mod は一致、ARCH_COMPAT_CONTRACT §9 に行) |
| 3 | B13 | exec の回収とカーネルの親の形 | 85–220 行、5–9 ファイル | 後回し (シェルの寄せ B03・B09 の設計の後、exec_nest_level を含む) |
| 4 | B12 | SFS の scope の実行の包み | 90–240 行、4–8 ファイル | 後回し (シェルの寄せ B03・B09 の設計の後、rshell_lan.c の SHELL_REMOTE_SFS) |
| 5 | B11 | ver/sysinfo とメモリの内訳 | 110–270 行、5–9 ファイル | 済み (2026-11-20、main fe906b179 — 共通の ver_info・ver_format・ver_backend_contract、x86 の関数差は許容の 4 つ、QEMU 3 本・NP21/W の mem_stat と互換の受入 PASS) |
| 6 | B10 | ログの経路と起動の診断の出力 | 160–360 行、6–11 ファイル | 設計中 (os32powerpc、2026-11-21) |
| 7 | B09 | シェルの libc の接着・登録のコマンドと既定値 | 170–420 行、7–13 ファイル | 製品シェルの接続は main 未収録（§5） |
| 8 | B08 | SQLite の初期化とリンク (module か静的か) | 210–450 行、6–11 ファイル | [sqlite.mod にする (U106)](../../decisions/ppc/PPC_SQLITE_MODULE_DESIGN.md)。S2 済み。HDD と試験用 sh は部品を読み、製品 CD は MINIMAL で起動 |
| 9 | B07 | ビルド・配布・試験の像の作り方 | 240–520 行、8–15 ファイル | 目的地は PC-98 と同じく HDD に入れて HDD から起動 (U49)。その入口の [FD 基準の起動](../../decisions/ppc/PPC_FD_BOOT_DESIGN.md) の段 A・B・D・E を実装 (OF → 小さい第 1 段 → FD 相当の像 → 仮想 CD)。残りは網の第 2 段 (段 C) と、[仮想 CD から HDD に入れて HDD から起動する段](../../decisions/ppc/PPC_HDD_INSTALL_DESIGN.md)。 |
| 10 | B06 | 端末・入力の接続の方針 | 250–560 行、7–12 ファイル | 未着手 |
| 11 | B05 | root と /host・装置の名前と mount の手続き | 260–600 行、7–13 ファイル | 済み (HDD の ext2 root と共通の mount。導入の CD の root は RAM の像のまま) |
| 12 | B04 | LAN の運用・link の poll・rshell | 320–680 行、8–14 ファイル | 段 1 (製品の rshell の検査) と段 2 (起動中の LAN と poll) は main。3B〜4 は後続。rshell の往復はシェルまで上がったことの確認の道具で、起動の目的地 (HDD 起動、U49) の関門ではない |
| 13 | B03 | シェルの枠・再起動 (PowerPC の常駐シェルを ID 1 に) | 350–700 行、6–12 ファイル | 共通起動ループ D1〜D3 は main 844839af0。wt/int-ppc で製品接続・旧接着撤去済み。切替の受入は段 12 |
| 14 | B02 | 表示の選択・予約・描画の持ち主 | 400–850 行、8–15 ファイル | 未着手 |
| 15 | B01 | 起動の段取りと exec の初期化 | 450–950 行、9–18 ファイル | 未着手 |

## 3. C — 片方にしか無い (決めが先)

各行で「x86 に足す / PowerPC に足す / 片方のままでよい」をユーザーに確かめてから B と同じ形で表に足す。洗い出しは 2026-11-20 の物なので、取る前に今の main と照らす。

C01 GUI シェルと共有ライブラリ、C02 製品の記憶装置と ext2/FAT、C03 IME/FEP と字形、C04 部品の loader と kdebug/hwdev、C05 自己試験、C06 KAPI の未接続、C07 system.cfg、C08 汎用 IRQ の登録と統計、C09 常駐カーネル CLI (開発用は最後に外す)、C10 boot.log の保存、C11 音と buzzer、C12 シェルの特権と子の実行、C13 緊急回復と描画の復帰、C14 OF・実機の観測と診断像、C15 USER の診断バイナリ。

行き先 (U107、2026-12-23): C01 = G1・G2、C03 = N6・N7、C04 = U104・N8、C05・C13 = N8、C08 = N11、C10 = N3、C11 = PR の音の段。

## 4. 進み
| 日付 | 行 | 担当 | 結果 |
|---|---|---|---|
| 2026-11-20 | B14 | os32powerpc | 設計中 (astra 起草・sol レビュー、PowerPC の機械の ~/os32-tmp/run/ppc-align-b14/) |
| 2026-11-20 | B14 | os32powerpc | 実装済み、sol のレビュー中 |
| 2026-11-20 | B11 | os32powerpc | 設計中 (B13・B12 はシェルの寄せの後に回した) |

## 5. ユーザー決定 (2026-11-20、設計書の見直し)

- 表示の門のマクロ (段 5c) は入れたまま、B02 で後に取り除く。
- 辞書と学習のパスは x86 と同じ。書ける媒体が整うまで学習は公開しない。ramfs の `/db`・`/dbu` は使わない。
- 開発用の常駐 CLI と旧い kboot の像は、x86 に寄せる作業の最後に外す。

## 6. 揃える段 (U107、2026-12-23 の棚卸し)

G2 で GUI.PKG を両機種の Normal 以上に揃えた。G3 の [製品受入](../../design/tools/ppc_gui_accept.md) は HDD 起動で行う。G4 の実機は別段。


残してよい違いは [ARCH_COMPAT_CONTRACT §9](../../decisions/ARCH_COMPAT_CONTRACT.md#9-機種の作りの違いの一覧-x86-に揃える前提の例外) の「残す」の行だけ。大きさは見込み (小 = 半日、中 = 1〜3 日、大 = それ以上)。

| 順 | 段 | 揃える物 | 大きさ | 先に要る物 |
|---|---|---|---|---|
| 進行中 | U104・U106・音 | 装置の部品 ([gem.mod は G1](../../decisions/ppc/PPC_GEM_MODULE_DESIGN.md)・[atapi.mod は P1 済み](../../decisions/usb/USB_PARTS_DESIGN.md)・USB 4 本は P2、一般の HID パッドは [H7](../../decisions/usb/USB_HID2_DESIGN.md) 済み、Xbox のパッド xgip も同じ部品)、sqlite.mod、PCM と mucom | — | — |
| 1 | N1 | 済み (bdf4c0375、QEMU で合格 req423)。/bin の命令 24 本、許諾の文書、settings・filetypes の初期値 | 中 | — |
| 1b | N1b | 済み。/bin/sh.bin の内蔵命令と環境変数の既定値を PC-98 と共通化 | 小 | N1 |
| 2 | N3 | boot.log、`sfs lan off`・`peer` が効く事、シェルの載せ替えの画面消去と失敗の表示 | 小〜中 | — |
| 3 | N5 | 済み (bdf4c0375、QEMU で合格 req423)。起動ロゴを最長 8 秒見せ、キーで飛ばす (ユーザー 2026-12-23「PC-98 と同じ」) | 小 | — |
| 4 | [N2](../../decisions/APP_AND_PACKAGE_UNIFY_DESIGN.md) | C0・A3・A2・B1・B2・C1 は済み (HDD の荷物は PC-98 と同じ計画から、Normal・Full、/usr/bin)。残り: C3 救済 root → C2 導入命令の heap | 中 | — |
| 5 | G0〜G3・G5 | 済み。GUI の起動 (`GUI=1`)、gshell・filer・edit_gui・about・端末・フォント。libos32gui は shlib (ユーザー 2026-12-23「PC-98 と同じ共有」)。大きい画面 (1920x1200) は N9 で済み | 大 | — |
| 6 | N4 | 済み。hsync での更新 (`hsync boot` → 再起動 → `hsync`) | 中〜大 | — |
| 7 | N6 | 実装済み。USB の鍵盤での日本語入力 (ローマ字の FEP、PC-98 と同じ操作)。[設計](../../decisions/ppc/PPC_USB_IME_DESIGN.md) | 中 | G4 は PPC-IME-RH |
| 8 | N7 | 字形の部品 (kcg.mod)。USB の一般の HID パッドは H7 済み | 中 | — |
| 9 | N8 | 診断の部品 (peek・自己試験・監査) | 中〜大 | N2 |
| 10 | B06・B12・B13・B02 | 残りの 2 重 (実物の照合から) | 中〜大 | G1 |
| 11 | N9 | 16 MB を超えるメモリと、1920x1200 の GUI の面 | 大 | 済み ([RAM](../../decisions/ppc/PPC_HIGH_RAM_DESIGN.md)、[面](../../decisions/ppc/GFX_HIGH_SURFACE_DESIGN.md))。G4 の確かめ待ち |
| 12 | N12・ブザー | G4 の実パレットと画面モード、ブザー | 中〜大 | G4 の HDD 起動、音の出口 |
| 13 | N10 | [loop 用 FAT (X1c)](../../decisions/fs/FAT_MODULE_DESIGN.md) は実装済み。USB は usbstor 待ち | 中 | 装置の部品 |
| 13 | N11 | [装置の割り込みの配送](../../decisions/ppc/PPC_IRQ_DESIGN.md) は段 1〜3 済み (共通 IRQ と MPIC、OF の線番号採取、OHCI 登録)。次は GEM。音の DBDMA は、G4 で音が鳴った後の段 | 大 | 装置の部品 |
| 最後 | 片付け | 旧い kboot-* の像、起動の骨格の共通化 (2026-11-24「実装はしないでね」なので始める前にユーザーに確かめる) | 中〜大 | 全部 |
