# OS32 v4 草案

> 状態: **草案 (2026-09-07)** — 実装契約ではない。

v4 世代の長期設計に関する草案群を置く。

現時点では実装契約ではなく、v1〜v3 の開発を妨げずに将来の portability / multi-architecture / distributed device 構成を検討するための記録である。

- Portable Game OS / Multi-Architecture / OS32 Fabric 草案 (アーカイブ: `docs/archive/v4/V4_GAME_PLATFORM_DRAFT.md`)

主題:

- Source-level compatibility を中心とした multi-platform 化
- Portable API と platform-specific API の分離
- `arch/` と `platform/` の責務分離
- Native / Hosted / Game Runtime profile
- Game Engine Core / Module / Template の境界
- 上位層からの段階的 Rust 導入
- OS32 Fabric / OS32 Link
- TCP/IP 非依存の閉域 capability-only device network
- Raspberry Pi 外部 GPU を最初の Fabric PoC とする案

## v4 の案に回した物

- **ディスクの速さ** (ユーザー 2026-12-20「現状はv4の案に回すことにする」): BSD 系 (FreeBSD(98) stable/11・stable/8・releng/4.11) と OS32 のディスクのアクセスを比べた結果 (fable の調べ、main b6f1c6e)。転送の方式 (C バスの IDE・16bit PIO・READ/WRITE MULTIPLE・LBA28) はほぼ同じで、違いは上の層 — BSD はバッファキャッシュで書き込みを後回しにまとめ先読みもし、OS32 の ext2 は write() ごとにビットマップ・間接ブロック・inode を同期で書く (sys/fs/ext2/ext2_file_write_batch.inc)。書き込みが約 1MB/s で頭打ちの原因はここという見立て (推測、内訳は未測定)。候補 (効く順): 1 生のディスクと ext2 経由の速さの内訳を測る、2 メタデータの書き込みを close・sync まで後回し (電源断で失う範囲が広がるのでユーザー判断)、3 メタデータの小さなキャッシュ (16〜64 枠)、4 続けて送る上限を 32 → 128 ブロック、5 rep insw/outsw、6 PCI の UDMA (Ra266 の HighPoint のカード、HDD のつなぎ替えが要る、1 で PIO が上限と分かった時だけ)。要らない物: 要求の並べ替え・割込みで動かす PIO・再試行・32bit PIO・48bit LBA・SCSI。
