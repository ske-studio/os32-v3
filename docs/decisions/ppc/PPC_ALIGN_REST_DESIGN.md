# ソースを揃える仕事の残り 2 段と、棚上げの 1 件

> 状態: **一部実装 (2026-12-28)** — 段の一覧と担当は TASK_PPC_ALIGN_X86 §8 が持つ。ここは、確定した設計のうち**まだ実装していない所**だけを書く。
> 出所: Fable 起草、Opus と sol の並列レビュー、別の Opus の採否、PM が確定 (2026-12-27)。前の段は枝にあり、実機 G4 の USB の鍵盤を確かめてから PR にする。

前の段 (USB の殻・ログの出口 1〜3・打鍵の橋・小物・暦と BE・TB・部品の読み込み A〜C) は実装とレビューが済んでいる。下の 2 段は、起動の流れ ([BOOT_FLOW_DESIGN](../BOOT_FLOW_DESIGN.md)) が main に入ってから始める約束で残した。**始める前に、起動の段 2〜5 の後のコードと照らして、行の一覧を取り直す。**

## 1. 部品の読み込みの定型 — 段 D (USB の 7 部品と検査 b04)

- 形は前の段で入れた物を使う。生成器が部品ごとに `<名>_request` (パス・名前・版・import の表) を出し、呼び口は `module_part_load` で読んで始め、`module_part_log` で行を出す。どちらも `sys/kern/module/module_part.c`。**これらはまだ main に無い。前の段 (A〜C) の PR が入った後にできる。**
- `sys/dev/usb/usb_load.c`: 手書きの要求の表をやめ、生成した 7 本を並べる。配列の名前 `requests` と個数の式は残す (変異 `skip_usbmouse` の目印)。順は usb・ohci・xgip・usbkbd・usbstor・usbmouse・hidpad。`usb_parts_load` の引数は変えない。
- `sys/dev/usb/usb_parts.c` の `part_load`: 行は `module_part_log(q.name, rc)` で出す。
- **起動の記録の USB の 7 行が変わる**: `[usb] xgip rc=2` → `[xgip] module rc=2`。`rc=2` は、その装置の線が無い時の正常な値。
- 直す所: 検査 `b04_boot_lifetime` の正規表現、[USB の節](../../05_drivers.md)、[G4_PROCEDURE](../../tasks/ppc/G4_PROCEDURE.md) の USB の行。新しい検査・変異は足さない。
- `sys/include/config.h` の USB の部品のパスの定数は、この段で消す。hwdev・kdebug・表示の行は残す。

## 2. ログの出口と輪 — 段 4 (行末と見出しを PC-98 と同じ形に)

| 違い | PC-98 | PowerMac | 揃えた後 |
|---|---|---|---|
| 行末 | `\n` | `\r\n` | `\n`。直列にもそのまま出す |
| 色 | `KLOG_ATTR`、警告は `ATTR_YELLOW` | 数字の 0x07 と `KBOOT_ATTR` | PC-98 と同じ |
| 見出し | `[tag] 文` | `[tag]` と大文字の語が混ざる | `[tag] 文` (tag は小文字) |

| 今 (PowerMac) | 揃えた後 |
|---|---|
| `VIA kind=…` | `[via] kind=…` |
| `FB text ready …`・`FB full_rc=…`・`FB close rc=…` | `[fb] …`。`text ready` は GUI から戻るたびに出るので消す |
| `LAN STATE state=N link=N`・`LAN OFF code=N`・`LAN PHY wait …` | `[lan] state=N link=N`・`[lan] off code=N`・`[lan] phy wait …` |
| `LINK HEAP used=N` | `[link] heap used=N` |
| `RH QUIESCE …`・`RH PHY …` | `[gem] quiesce …`・`[gem] phy …` |
| `USB OHCI BAR0 …`・`USB TAKEOVER quiet`・`USB HC …` | `[usb] …` |
| `KBOOT XXX k=v`・`HDD root …`・`TERMINAL WORK error …`・`IDE …`・`HOSTFS …` | `[boot] …`・`[ide] …`・`[hostfs] …` |
| `FATAL trap …` | 語は変えない (止まる像の検査の契約)。行末だけ |
| `FATAL kboot …` | この段では触らない。起動の流れの段 5 で `FATAL: <名>` に変わる |
| 共通のソースが出す行 (`MACHCFG …`・`USB DEV …`・`IME: …`) | 触らない |

- 読む側を同じコミットで直す。`tests/support/ppc_vm.py`・`ppc_hdd_install.py`、`tests/system/` の ppc_boot・ppc_link_session・ppc_fd_boot・ppc_ram_sizes・ppc_hwb_command・ppc_netcd・ppc_dma_pool・b04_boot_lifetime、`tools/ppc/link_sh_run.py`。
- **実機ノートの台本も `LAN STATE`・`RH PHY` を待っている。** この段が入る版を G4 に入れる時は、新しい語を先に伝える。

## 3. 棚上げ: 消さずに HDD の起動域だけを替える命令

PC-98 の `install --stage2 hd0 update|restore|write FILE` は、起動の 2 段目だけを替える。入口 (`userland/system/install.c`) は共通だが、PowerMac は中身が無く「使えない」と断る。**今は作らない (2026-12-28)**。

- 作れる: 流れ (検査 → 控え → 承認 → 書く → 読み戻し) を共通へ上げ、PowerMac は HFS の区画へ BOOT.HFS を書く中身だけを持つ。区画の表・ext2・NVRAM は触らない。
- 作らない理由: 共通が約 180 行、PowerMac が約 110 行、登録済みの変異の約 31 か所の書き直しが要る。得るのは、めったに替えないローダを消さずに替える事だけ。ローダの直しが G4 で効けば、入れ直し 1 回で済む。
- 再開する条件: ローダの直しが G4 で効かず、ローダを何度も替える事になった時。
- 使える事実: HFS の `PRODUCT.ELF` で上げても、同じビルドなら `/boot` の部品と組の値は合う。`hsync` は `boot` でも全体でも `/boot/vmkernel.elf` を置く。生の書き込みができるのは前景の `/sbin/install.bin` だけ。
