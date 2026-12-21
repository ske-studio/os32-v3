# TASK_SYNTH_OPNA — PCM の合成器 (ソフト OPNA、fmgen の移植)

> 状態: **受入待ち (2026-12-20)** — コア A〜D、L1・L2・L3・L5・L6、LD1〜LD3 は main。ソフト OPNA の装置化の段4 (b94645d20・adda25314) で PC-98 の再生を chip HAL に集約した。L4 は [MIDI_HOST_DESIGN](../../decisions/sound/MIDI_HOST_DESIGN.md) の段 E3b まで main。IL は DOS の FM ゲームの受入待ち。

[86 PCM とドライバ内 ADPCM](../../decisions/sound/SND_86PCM_DESIGN.md) は main に入り、2026-12-21 のやり直し (R0〜R3) で起きない手当てを削った。NP21/W の観測と挙動は [FIFO の確定票](../../design/drivers/sound/pcm86.md) にある。

## 0. ユーザー決定 (原文)

- 合成器: 「fmgenは採用です」「fmgenは無理に手本でなく移植で大丈夫です」(2026-11-04)
- 設計を回す指示: 「実装はとりあえず良いですが、設計は回してください。」(2026-11-05)
- 設計の未決 3 件 (2026-11-05、原文):「7 件とも推奨どおり (推奨)」。中身: (a) リズム 6 音の素材は同梱しない (b) FM 音源が OPN だけの機械の既定はハードの OPN (c) V86 のタイマの割り込みは PCM のタイマで次の期限に起こす (実装前に資料で確かめ、だめなら PIT の one-shot、どちらも駄目なら 100Hz の上限を改めて諮る)。
- 着手と進め方 (2026-11-24):「着手」「完成までプッシュせず自前で通るところまで実装してください」「並列実装は？」。PM の解釈: 合成器の枝は完成 (鳴らす段まで) まで push せず手元でビルド・試験・レビューを通し、完成した時にまとめて報告してから push する。段 C は 3 本を並べて作る。
- 効果音 (FM 音源で鳴らす、PCM だけの機械では fmgen 由来の PCM をユーザーが任意で実行したときに作る) は 2026-11-04 のユーザー決定 (V3_PLAN の該当行)。起動時には作らない。
- 統合の枝の受入 (2026-11-25):「push して CI と pc98emu で受入 (推奨)」。手元で実装・検証する段を終え、統合の枝を受入に回す。
- 「ソフトウェアMIDIは実装しない」(2026-12-13)

手元ではコア A〜D が元の fmgen と全サンプル一致し、L1・L2・L3・L5・L6 とアプリからの読み込み (LD) は各段で sol が承認した。2026-11-24 に NP21/W で `sndl_test` (LD) が通り、PowerPC では QEMU のゲスト試験が通った。配布像の SOFT OPNA が出力した 1 秒の PCM は、元の fmgen と全フレーム一致した。

## 1. 詳細設計 (確定) の要約

| 段 | 統合の枝での状態 |
|---|---|
| A〜D | Rust の OPNA コア、表生成、内部 C ABI を実装済み。[合成器の設計](../../decisions/sound/SYNTH_OPNA_DESIGN.md) §2〜4 |
| L1・L2・L3・L5・L6 | ミキサー、chip HAL 経由の FM、PCM pump、共有像、chip 選択を実装済み。 |
| LD1〜LD3 | 音枠と依存印、共有像の初回読み込み、exec からの取得を実装済み。[読み込みの設計](../../decisions/sound/SNDL_LOAD_DESIGN.md) §3〜4 |
| L4 | PC-98 は段 D。PowerMac は製品 HDD 用の収録を ppc_sndl_product、7450 の偽音源での終了・再取得を ppc_sndl_host で確認。実音源は [SYNTH-L4](../DEFERRED_TESTS.md) に記録。 |
| IL | V 段を含む DOS の FM ゲームの受入が残る。[持越し台帳](../DEFERRED_TESTS.md) |

受入条件は [AV_HAL_DESIGN](../../decisions/sound/AV_HAL_DESIGN.md) §13。Ra266 の OPNA 判定は実機受入で確認する。
