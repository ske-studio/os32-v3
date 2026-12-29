# sys/kern/console/font_source.c — 設計
> 状態: **現行 (2026-12-28)** — 出所: TASK_T7_AND_FOLLOWUPS の契約を今のソースと照らして要約
ソース: `sys/kern/console/font_source.c`・`sys/kern/console/font_guard.c`・`sys/kern/exec/shell_service.c`

フォントファイルを、位置を指定して読むだけの貸し出し (lease) として渡す。公開の口は KAPI の `font_source_*` (`docs/KAPI_SPEC.md` §4-14)、常駐シェルの口は下の内部の表。

## 1. lease

- id は枠番号 5 bit と世代 27 bit。閉じると世代が進み、古い id は `OS32_ERR_STALE`。世代を使い切った枠は再び使わない。
- 種類は APP・SHELL・RESIDENT の 3 つで、ある種類の口に別の種類の id を渡しても断る。APP は app_id とアドレス空間の世代、SHELL はシェルの登録の世代も照合する。
- 上限は `sys/fs/vfs.h` の `VFS_FONT_FD_*` (アプリごと 3、アプリの合計 12、シェル 3、ほかの用途への予約 7)。3 は face 2 本と `.g16` 1 本。
- 開いている間、元のファイルの削除と置き換えは BUSY。通常の read・seek・close はこの FD を受けない。
- アプリの lease は終了・fault の回収で、シェルの lease は `shell_service_retire` で閉じる。

## 2. 常駐シェルの内部の表 (`ShellService`)

- 表は公開の KAPI に載せない。シェルの起動時だけ入口に渡し、アプリには 0 を渡す。シェルは magic・版・大きさを確かめて使う。
- フォントの 5 口はどれも 2 段で確かめる (起動の口 `boot_settled`・`boot_rescue` は照合なしで登録する。[救済の起動の設計](../../../decisions/RESCUE_BOOT_DESIGN.md) §4)。(A) 戻り番地が今のシェルの text の中。(B) 文脈: open・close はシェルの通常の実行中だけ、read・validate・guard はそれに加えて、同じ登録世代の WM の区間でもよい。断る時は `OS32_ERR_INVAL` と理由の計数だけで、誰も殺さない。
- (A) は誤用を見つける物で、悪意への守りではない。戻り番地を見るので、`shell_service.c` は末尾呼び出しの最適化を止めて組む。

## 3. guard (`font_guard_run`)

- シェルが字形を読んで塗る区間を囲む。入れ子・IRQ・例外の中からは `OS32_ERR_BUSY` (シェルはその回を KCG で描く)。浮動小数点の状態は退避しない — ラスタが整数だけだから。
- 区間の中の CPU 例外は、前景のアプリのせいにせず `font_guard_fault` で表示して停止する。
