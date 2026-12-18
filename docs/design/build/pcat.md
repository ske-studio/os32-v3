# x86 の第 2 機種を使う共通 C の調査

## 登録と合否

`x86_pcat_common_compile` は検査専用の空の機種を使う。
`make -f build/targets/x86-pcat.mk ARCH=x86 PLATFORM=pcat common-compile` で観測し、
登録検査の verify で入力と結果を照合する。製品の選択器に pcat は渡さない。

- `tests/infra/x86_pcat_common_compile.py` の `plan` では pc98 の写しで
  `build/sources/order.mk`、`build/sources/common.mk`、`build/arch/x86-sources.mk` だけを
  x86・pcat として読み、機種と機能の入力、PC-98 の本体・末尾・ASM・モジュールの順表が空であることを確かめる。
  C は `C_COMMON_CORE` に `C_ARCH` を続けた順、ASM は `ASM_ARCH` の順で、両 CPU 群は空にしない。
  追加オブジェクトを含む入力に platform 配下、探索先に pc98 を含めない。
  `sys/platform/pc98/time/cpu_calibrate.c` と `sys/platform/pc98/sysclk.c` は
  PC-98 の `C_PLATFORM` と `C_KERNEL` に各 1 回、`C_ARCH` と空機種には 0 回とする。
  `sysclk.c` を CPU 群へ戻す変異で確かめる。この照会ではコンパイルもリンクもしない。
- pc98、powermac、kboot-core、kboot-link、kboot-link-sh 別の清浄な写しで
  共通群と所有・構成の登録を展開する。powermac の追加検査用途も区別する。
  x86 の個別目標と直接コンパイルする親目標の展開結果を使い、代用は明記する。
- 別の写しには機種の宣言として platform_hwb_addr.h だけを置く。
  x86 の CPU 契約とその依存、共有 KAPI ヘッダと初期化片、FEP 常駐ヘッダを使う。
  製品用の KAPI 実装は生成待ちとする。探索順、変更した引数と理由を残す。
- EXEC に gfx、surface、gui、font_lease、shlib、FEP に ime、SQLITE に kapi_db を連動し、
  他は 0。EXEC 有効時だけ 0 の各フックの欠落時実装を選ぶ。核の USERSHELL と LOOP、
  IDE および USB 時の legacy_ring と legacy_keymap の INPUT_COOKED_MODS を実引数で確かめる。
- 各入力の初回診断を保存する。io.h が platform_io.h で止まった時だけ、
  別の写しでポート宣言と機種 include を除いて一度再試行する。
  割り込み操作、ポート呼び出し、台帳への到達を対照とする。再試行は成功数に加えない。
- 空集合、未分類の入力、記録の過不足、処理系や生成の異常、禁止経路、
  成功時の ELF32 little-endian i386 再配置可能物の欠落は検査失敗。
  初回の移植診断は件数で止めず、解消した分類を以後の退行検査にする。
  保存した禁止引数、成功物の欠落、失敗記録の欠落を変異で確認する。

作業木の build/out/x86-pcat に照会結果、引数、全診断、依存と物を置く。
成功時も変異の前に normal 以下へ一覧と比較用 JSON を回収する。
比較前に index.json の分割一覧、ハッシュ、件数と manifest.json の切り詰めを確認する。
像・用途・相対パス・機能・旗ごとに入力の増減と原因の新規・継続・解消・初到達を分ける。
欠損や未到達から解消を判定しない。

## コンパイルで判定できない項目

監査対象には画面寸法、キー値、後端、区画、CPU 側の IRQ 配線・TVRAM・PIC、
起動順と生成器の二択がある。固定値を通過できても互換性は未確認。
提供者の実装、リンク、起動、媒体はこの検査の対象外。
起動順の契約は `sys/kern/init/kernel_start.h` の `kernel_start` にある。三局面の最初の入口 `platform_boot_machine` は
PC-98 では `sys/platform/pc98/kernel.c`、PowerMac では `sys/platform/powermac/ppc_kernel.c` が実装する。
PC-98 の IRQ 番号とスタブの対応は `sys/platform/pc98/platform_irq_gates.h` の `PLATFORM_IRQ_GATES` が定める。
例外画面の寸法と属性は `sys/platform/pc98/platform_fault_screen.h` の `FAULT_COLS`・`FAULT_ROWS`・`FAULT_LEGACY_ATTR` と色定数が定める。
