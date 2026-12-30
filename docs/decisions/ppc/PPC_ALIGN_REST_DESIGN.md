# ソースを揃える仕事: 起動のログの行の形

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
| `[usb] ohci bar0 …`・`[usb] ehci bar0 …` | `usb_platform.c` |
| `[hostfs] init rc=N` | `hostfs_boot.c` |
| `[<部品>] module rc=N pair=…` | 共通の `module_part_log`。`rc=2` は部品のファイルが無い時 |

- `FATAL trap …` の語は変えない (止まる像の検査の契約)。OF の口へ直に書く行 (ローダ、引き継ぎの前) は `\r\n` のまま。
- 共通のソースが出す `MACHCFG …`・`USB DEV …`・`IME: …` は変えていない。
