# drivers/README — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_A_DESIGN (D1 で移した)
ソース: `drivers/README`

- PcmModuleApi/FmModuleApi 自体は kernel の既存ヘッダに残す。同じ OPS_VERSION 内でスロット数・順序・サイズ・オフセットを固定する。PCM の版 2 は state・present・tick・quiet の順に4欄を持つ。常駐側は版1の pcm.mod を初期化前に拒否する。公開 PCM の5口は snd2 の v1 shim が受ける。LAN の部品は共通の `struct NicDriver` (sys/include/nic_driver_contract.h) を返す。

- DMA pool状態/割当/leaseはkernel、8237実行状態とPCM ringはdrivers、module_handle/candidateは常駐facade。新登録はない。

## 索引

- [ata/README.md](ata/README.md)
- [block/README.md](block/README.md)
- [block/fdc.md](block/fdc.md)
- [block/netcd.md](block/netcd.md)
- [char/README.md](char/README.md)
- [char/serial.md](char/serial.md)
- [input/README.md](input/README.md)
- [input/kbd.md](input/kbd.md)
- [net/e82557/README.md](net/e82557/README.md)
- [net/ne2000/README.md](net/ne2000/README.md)
- [pci/README.md](pci/README.md)
- [pci/pci_locate.md](pci/pci_locate.md)
- [PowerMac Screamer (awacs)](../../decisions/ppc/PPC_SOUND_DESIGN.md) — S2 は本体と host 模型。
- [sound/cs4231/pcm_cs4231.md](sound/cs4231/pcm_cs4231.md)
- [sound/cs4231/pcm_module.md](sound/cs4231/pcm_module.md)
- [sound/fm/README.md](sound/fm/README.md)
- [video/cirrus/README.md](video/cirrus/README.md)
- [video/cirrus/backend_cirrus.md](video/cirrus/backend_cirrus.md)
- [video/cirrus/wab_cirrus.md](video/cirrus/wab_cirrus.md)
- [video/cirrus/wab_glue.md](video/cirrus/wab_glue.md)
- [video/cirrus/wab_glue_xe10.md](video/cirrus/wab_glue_xe10.md)
- [video/kcg/README.md](video/kcg/README.md)
- [video/pc98/backend_pc98.md](video/pc98/backend_pc98.md)
- [video/pc98/README.md](video/pc98/README.md)
- [video/pc98/backend_pegc.md](video/pc98/backend_pegc.md)
