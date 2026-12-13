# TASK_ARCH_CTX — 実行文脈ごとの約束 (ARCH_COMPAT W4、AC-CTX) を全 arch にそろえる

> 状態: **実装中 (2026-12-13)** — W4a〜W4g は main (W4a 17e00fbc9・23b9924b8、W4b 16f6cb585、W4c・W4f・W4g と W4d の共通の注記 67f6367f0、W4e 2a7a0684c・c8b3982b4)。W4h は独立の段でなく、P3・IO_TIER・LAN の各段の接続の条件 (ARCH_CTX_DESIGN)。旧試験の期待の移し替えが全部済んだかは未確認。詳細設計は [ARCH_CTX_DESIGN](../../decisions/ARCH_CTX_DESIGN.md)。
> 関係: 互換契約 ARCH_COMPAT_CONTRACT の W4。PowerPC の P3 (LAN の SH) はこの票の受入まで止める。

## 0. ユーザー決定 (2026-11-14)
| 項目 | 決定 (原文) |
|---|---|
| 発端 | PPC の syscall だけ io_pump の窓で EE を開ける案 (b) に対して「b であとあと他のアーキテクチャの追加で揺れていきそうですが。今はそれでいいですが、トータルでの解決策は考えておくべきでは？」 |
| 順序 | 「powerpc を待たせることで解決できるのであれば待たせたほうが良いです」→ P3 の実装を止めて、先にこの約束を決めて入れる |

## 1. 詳細設計 (確定) の要約
- ユーザーから入った syscall の本体は、全 arch で割り込みを許して走る (AC-CTX-1)。許可は arch の入口が持ち、I/O・待ちの口では操作しない。IRQ の出口で仕事を回さない。x86 は今の形で適合。
- PowerPC は syscall の dispatch の直前で EE を立て、出口で先に落とす (kernel_trap.c・kernel_vectors.S・kernel_dec.c)。IO_TIER の N4 (io_pump の窓) と LAN_BULK の J の PPC の窓は不要になる。
- 新しい arch の適合表に「共通・ドライバ・platform の I/O と待ちの口が IF/EE を立てていない」を入れ、arch を足しても窓が増えないことを毎回確かめる。
- 段の表は設計の §6 (W4a1〜W4h)。

## 2. 段の状態
| 段 | 状態 |
|---|---|
| W4a1・W4a2 (文書) | 着手。着地は未確認。 |
| W4b・W4c・W4f・W4g | 試験の土台は `16f6cb585`、PowerPC の syscall と IRQ の変更は `67f6367f0`。 |
| W4e | ゲストでの検査は PowerPC `2a7a0684c`、x86 `c8b3982b4`。 |
| W4d・W4h | 着地は未確認。 |
