# FEP 今後の改善・拡張タスク

> 上位: [FEP の索引](../../tasks/fep/00_INDEX.md)

FEP の残存タスクと将来拡張の計画。
実装状態の正典は [00_INDEX.md](../../tasks/fep/00_INDEX.md) の表 (2026-09-05 にこの一覧の完了印を同期)。
本タスク群の**実装レベル詳細設計**は [00_INDEX.md](../../tasks/fep/00_INDEX.md) を起点とする
フェーズ別設計書群にまとめている (データ構造変更・関数シグネチャ・アルゴリズム・
フェーズ計画・テスト項目)。

---

## 高優先度: UI 拡張

### 候補操作の拡充 — 実装済 (P1, 2026-08-07)

- [x] **↑/↓ キーによるリスト送り**
  - `KEY_UP` / `KEY_DOWN` スキャンコードの検出
  - 変換候補表示中に `candidate_idx` を増減
- [x] **数字キー (1-9) ダイレクト選択**
  - 候補ウィンドウに番号を表示
  - 対応する数字キーで即座に確定
- [x] **候補ページング**
  - 最大 `IME_MAX_RESULTS` (32、`sys/kern/ime/ime.h`) 件の候補をページ分割
  - RollDown/Right・RollUp/Left でページ切替 (`sys/kern/ime/ime.c`)。操作は `01_UI_CANDIDATE` §3 を参照

### GFX モード対応

現在の TVRAM ベースの UI はテキストモードアプリでのみ動作する。
グラフィックモードアプリ (gfx_demo 等) で FEP を利用するには:

- [ ] **GFX VRAM 退避・復元**
  - グラフィックVRAM 下部 (Y=384〜399, 16ライン) を 4 プレーン分退避
  - 退避先: `mem_alloc` (80B × 16lines × 4planes = 5,120B)
  - FEP 表示終了時に書き戻し
- [ ] **GDC テキスト/グラフィック混在制御**
  - `0x68` ポート (画面モード制御) でテキスト/グラフィック両方の表示を有効化
  - テキスト VRAM の表示 ON/OFF 切り替え関数 (`tvram_set_visible()`)
- [ ] **漢字 ROM ビットマップ直接描画**
  - グラフィックモード時はフレームバッファプレーンへの直描画
  - `kcg_read_kanji()` + 各プレーンへのビットマップ転送

### TVRAM スクロール保護 — 実装済 (P2、`tvram_set_scroll_reserve`)

- [x] **`tvram_scroll` を 24 行制限に変更**
  - FEP ON 時は最下行を保護し、候補リスト中は予約を拡大する (`02_SCROLL_GUARD` §4)

---

## 中優先度: KAPI 公開

外部プログラムから IME を制御する KAPI は公開済み。定義元は `sdk/kapi.json`。

- [x] **`ime_enable` / `ime_disable`** — FEP の有効/無効切り替え (ime_set_mode等で代替完了)
- [x] **`ime_get_mode`** — 現在のモード取得 (OFF/HIRAGANA/KATAKANA)
- [x] **`ime_set_mode`** — モード設定
- [x] `kapi.json` への追加 + `kapi_generated.c` 再生成

用途: VZ エディタ等がプログラム的に FEP を制御するケース。

---

## 中優先度: 辞書品質向上

- [ ] **IPADIC 以外の頻度データ取り込み**
  - Wiktionary 頻度表、青空文庫コーパス等
  - `fep_to_sqlite.py` のコスト計算ロジックに統合
- [ ] **PRAGMA 最適化**
  - `synchronous=OFF` / `journal_mode=MEMORY` で IME 確定時のラグ削減
  - トレードオフ: クラッシュ時の学習データ損失リスク
- [x] **辞書バリアント動的切り替え** (P4 のうちこれだけ実装済)
  - シェルコマンド `ime dict s|m|l` で辞書を切り替え
  - `ime_dict_open()` の再呼び出しで実現可能
- [ ] **学習辞書の永続化検証**
  - NP21/W 再起動後も `dict_user` のデータが保持されることの継続テスト

---

## 低優先度: 連文節変換 (将来構想)

現在は単文節の最長一致法。将来的に連文節変換を実装する場合の構想:

- [ ] **← → キーによる変換範囲変更**
  - かなバッファ内の「文節境界」をユーザーが手動調整
- [ ] **Viterbi / bi-gram ベースの最適分割**
  - コスト最小パスで自動文節分割
  - 2-gram 連接コストテーブルが必要 (辞書サイズ大幅増加)

> 実装コストが非常に高く、メモリ制約 (MEMSYS5 384KB、2026-08-18 拡大) との兼ね合いもあるため、
> 当面は単文節変換 + 学習辞書で十分な品質を目指す。

---

## 低優先度: その他

- [x] **ユーザー辞書管理コマンド** (P3 `ime user list/delete/export`)
  - `ime user list` — 学習辞書の閲覧
  - `ime user delete <yomi>` — エントリ削除
  - `ime user export` — CSV エクスポート
- [ ] **変換キー (XFER) 対応** (P6、候補操作のみ実装済み)
  - PC-98 専用キー `KEY_XFER` (0x35) への機能割り当て
  - 候補リスト展開・候補送りは実装済み (`sys/kern/ime/ime.c`)。入力中の変換開始は Space のみ (`sys/kern/ime/ime.c`) で、XFER は残件。`01_UI_CANDIDATE` §3 を参照
- [ ] **kprintf va_args 問題の調査**
  - `.sqlite_text` セクションからの `kprintf` 呼び出しで Page Fault
  - FEP 辞書のエラー出力に影響する可能性

---

*FEP Future Tasks — 2026-04-27 (完了印の同期 2026-09-05)*
