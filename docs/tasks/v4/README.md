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
- **SHARP Brain PW-SH4 への移植** (ユーザー 2026-12-23「Brainは移植対象です」)。ARM への移植 ([ROADMAP](../../ROADMAP.md)、v3 の後・32 ビット) の相手先。v3 では作らない。
  - 調べと実機の足場の正典は別リポジトリ `pw-sh4-research` ([INDEX](../../INDEX.md) の移植性の行)。機種の仕様・起動の順・OS32 の `arch/`・`platform/` の分け方の提案はそちらを読む。ここには写さない。
  - **USB は役が逆**: OS32 が USB の device 側 (CDC-NCM) になり、PC から LAN カードに見える形。今の `sys/dev/usb` (ホスト側) とは別に作る。
  - **最終の構想** (ユーザー 2026-12-23「最終的には内臓のWindows CEとかもなくなっても良いんですがね。テストは十分にやる必要はあるとしてOpenfirmwareのような簡易のOSを先にブートしてOS32がブートしたら嬉しいなと思ってたりします。」): 小さい起動プログラムが先に動き、画面・キー・起動先の選択・SD からの復旧を受け持って OS32 を読む。進め方の案は (1) WinCE から起動 (今の足場) → (2) SD の起動プログラムが先に動く (WinCE は残る) → (3) 内蔵の記憶に入れる。(3) は戻しに分解が要る不可逆な操作なので、メモリの初期化の値と復旧の手順を確かめた後に、別に承認を得る ([D2])。
- **DVD の読み取り** (ユーザー 2026-12-23「将来的にDVDの読み取りに対応しようと思うとどういうふうに改修が必要か？v4にもちこすが。」)。v3 では作らない。今の作り (main c7809e9ee と losetup の ISO 対応) から見た、要る物:
  1. **ドライブ**: DVD-ROM ドライブも ATAPI で、OS32 の READ(10) は番地が 32 bit なので 2 層 (約 8.5 GB) まで届く。`sys/dev/ata/atapi.c` は読みの命令を変えずに使える見込み。実物のドライブで、容量の取得と待ちの上限だけを確かめる。
  2. **2 GB の壁 (先に直す)**: `vfs_seek` と KAPI `sys_lseek` の位置が符号付き 32 bit、`st_size` と `vfs_get_size` が符号なし 32 bit。2 GB を超えるファイル (losetup で付ける DVD の ISO を含む) は後ろが読めない。64 bit の位置の口を KAPI の末尾に足し、VFS・各 FS・loop を通す。ドライブから直に読む時は、中の 1 本ずつのファイルが 2 GB 未満なら当たらない。
  3. **ISO9660 の側**: 今は 1 本のファイルが 1 つの続きである前提。4 GB 以上のファイルを分けて置く形 (ISO_FLAG_MULTIEXTENT) と、長い名前 (Joliet・Rock Ridge) が要る。
  4. **UDF**: DVD には ISO9660 と UDF の両方を持つ物と、UDF だけの物がある。前者は 3 までで読める。後者は UDF の読み手を新しく作る (読むだけ)。手本は FreeBSD `sys/fs/udf` と OpenBSD `sys/isofs/udf` (どちらも 2 条項 BSD、読むだけの作りで本体は約 2,300〜2,500 行)。部品 (udf.mod) にする。
  - **映像の再生** (ユーザー 2026-12-23「Gefroce6200にはデコード支援があるのでは？」): ある。Ra266 の GeForce 6200 (NV44A、10de:0221) は MPEG-2 の後段 (逆 DCT と動き補償) を持つ。根拠と手本 (Nouveau `nvkm/engine/mpeg/nv44.c`・Mesa `nouveau_video.c`、どちらも MIT) は [GFX_LIB2 詳細6](../../decisions/gui/GFX_LIB2_D6_DESIGN.md) §1。前段 (ビット列の解読と逆量子化) は CPU がする。再生に要る物: 詳細 4・5 (動画面・拡縮・表示)、詳細 6 の装置の経路 (今の設計はソフトの復元だけ)、MPEG-2 のビット列の解読、DVD の入れ物 (VOB・IFO)、音 (AC-3 か LPCM)、映像と音の同期。P-II 266 MHz では、GPU の支援があれば再生できた (ユーザーの経験、2026-12-23「GPUが支援したら行けたと思いますよ」)。それを前提に設計する。**PIO のままでは無理なので、UDMA66 以上と SATA の対応を再生の必須の条件にする** (ユーザー 2026-12-23「PIOでは。。。無理でしょうね。条件としてUIDE66以上とSATAの対応は必須でしょうね。」)。理由は CPU: DVD ビデオの流量は最大で約 1.3 MB/s だが、PIO は読む間じゅう CPU を使う。DMA (バスマスタ) なら CPU は展開に回せる。UDMA の入口は HighPoint HPT370 (UDMA5、DVD ドライブも計画の範囲) の票 `docs/tasks/realhw/TASK_HPT370.md`。SATA はカードを決める所から。Ra266 の PCI は 2 本で、今は GeForce と USB が使っている (HPT370 か SATA を挿すと USB か GeForce を抜く事になる)。
  - 対象外: 暗号化 (CSS) された市販の DVD ビデオ。技術的な保護を外す事になるため、装置の支援とは別の理由で扱わない。暗号化されていない DVD ビデオは上の範囲。書き込み。
  - 順の案: 1 の確かめ → 3 → 2 → 4。1 と 3 だけで、ISO9660 を持つデータの DVD は読める。
  - **USB 2.0 の DVD ドライブも条件に加える** (ユーザー 2026-12-23、PM の問い「DVD の再生の条件に「USB 2.0 の DVD ドライブ」も加えてよいですか？」に「良い。」): EHCI はバスマスタなので、読む間に CPU を使い続ける PIO の難点が無く、Ra266 では GeForce と USB のカードを抜かずに済む。速さは EHCI の段の後に実機で測ってから確定する。
  - データの DVD を読むだけなら PIO でもよい (遅いだけ)。映像の再生は、UDMA・SATA → 詳細 4・5 の動画面 → GeForce の MPEG-2 → 音と同期 の順。
