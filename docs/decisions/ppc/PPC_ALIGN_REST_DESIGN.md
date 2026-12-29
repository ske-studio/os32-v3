# ソースを揃える仕事: 起動のログの行の形と、棚上げの 1 件

> 状態: **現行 (2026-12-29)** — 段の一覧と担当は TASK_PPC_ALIGN_X86 §8 が持つ。残っていた 2 段 (USB の部品の読み込み、ログの行の形) は実装した。
> 出所: Fable 起草、Opus と sol の並列レビュー、別の Opus の採否、PM が確定 (2026-12-27)。

## 1. 起動のログの行の形

両機種とも `[tag] 文`、tag は小文字、行末は `\n`、色は `KLOG_ATTR`。直列にも `\n` のまま出す。PowerMac の行は次のとおり。

| 行 | 出す所 |
|---|---|
| `[boot] of-range …`・`[boot] fd …`・`[boot] root …`・`[boot] memory …` など | `ppc_kernel.c`・`root_boot.c` |
| `[via] kind=…` | `system.c` |
| `[fb] full_rc=…`・`[fb] off …`・`[fb] close rc=…` | `ppc_kernel.c`・`console_text.c` |
| `[lan] state=N link=N`・`[lan] off code=N`・`[lan] phy wait …`・`[link] heap used=N` | `lan_service.c` |
| `[gem] quiesce …`・`[gem] phy …`・`[gem] clock rc=N` | `lan_service.c` |
| `[usb] ohci bar0 …` | `usb_platform.c` |
| `[hostfs] init rc=N` | `hostfs_boot.c` |
| `[<部品>] module rc=N pair=…` | 共通の `module_part_log`。`rc=2` は部品のファイルが無い時 |

- `FATAL trap …` の語は変えない (止まる像の検査の契約)。OF の口へ直に書く行 (ローダ、引き継ぎの前) は `\r\n` のまま。
- 共通のソースが出す `MACHCFG …`・`USB DEV …`・`IME: …` は変えていない。

## 2. 棚上げ: 消さずに HDD の起動域だけを替える命令

PC-98 の `install --stage2 hd0 update|restore|write FILE` は、起動の 2 段目だけを替える。入口 (`userland/system/install.c`) は共通だが、PowerMac は中身が無く「使えない」と断る。**今は作らない (2026-12-28)**。

- 作れる: 流れ (検査 → 控え → 承認 → 書く → 読み戻し) を共通へ上げ、PowerMac は HFS の区画へ BOOT.HFS を書く中身だけを持つ。区画の表・ext2・NVRAM は触らない。
- 作らない理由: 共通が約 180 行、PowerMac が約 110 行、登録済みの変異の約 31 か所の書き直しが要る。得るのは、めったに替えないローダを消さずに替える事だけ。ローダの直しが G4 で効けば、入れ直し 1 回で済む。
- 再開する条件: ローダの直しが G4 で効かず、ローダを何度も替える事になった時。
- 使える事実: HFS の `PRODUCT.ELF` で上げても、同じビルドなら `/boot` の部品と組の値は合う。`hsync` は `boot` でも全体でも `/boot/vmkernel.elf` を置く。生の書き込みができるのは前景の `/sbin/install.bin` だけ。
