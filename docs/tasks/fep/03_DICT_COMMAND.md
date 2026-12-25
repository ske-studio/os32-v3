# [P3] 辞書管理シェルコマンド `ime`

> 上位: [`00_INDEX.md`](00_INDEX.md)
> 優先度: **中** ／ 依存: KAPI 公開済 (`ime_*`)

「ユーザー辞書管理コマンド」「辞書情報の表示」をまとめた
外部プログラム `userland/cmds/ime.c` (シェルコマンド) の実装済み設計記録。

---

## 1. コマンド体系

```
ime                      現在の FEP 状態を表示
ime on | off             FEP 有効/無効 (ime_set_mode 経由)
ime mode hira|kata       入力モード切替
ime dict [m]             辞書の情報を表示
ime user list [yomi]     学習辞書の閲覧 (全件 or 読み前方一致)
ime user delete <yomi> [kanji]   学習エントリ削除
ime user export [path]   CSV エクスポート (既定 /tmp/userdict.csv)
ime user clear           学習辞書全消去 (確認プロンプト)
```

### 1.1 モード操作の出力と終了値

| コマンド | 成功条件 | 標準出力 (1 行) |
|---|---|---|
| `ime on` | FEP が有効で、読み戻したモードがひらがな | `FEP enabled.` |
| `ime mode hira` | 読み戻したモードがひらがな | `Mode switched to Hiragana.` |
| `ime mode kata` | 読み戻したモードがカタカナ | `Mode switched to Katakana.` |
| `ime off` | OFF を要求。すでに OFF の場合も冪等に成功 | `FEP disabled.` |

成功時は標準エラー出力が空で終了値は 0。上記の有効化・モード切替の要求が成立しなければ、
標準出力は空で、標準エラー出力に診断を 1 行出して 1 を返す。成功判定は論理モードの到達に基づく。
辞書接続の健全性は検査しない。

引数なしの `ime` は状態を変更せず、`FEP: OFF` または `FEP: ON (Mode: <mode>)` を
標準出力に 1 行表示して 0 を返す。`<mode>` は Hiragana、Katakana、未知の値なら Unknown。

---

## 2. アーキテクチャの判断

ユーザー辞書 (`dict_user`) はカーネル空間の `FepStore` が握る SQLite ハンドルに属する。
外部プログラムから直接 SQLite を触らせる選択肢もあるが (KAPI `db_open`)、
**辞書ファイルの二重オープン (RW) はロック競合・学習データ破損のリスク**がある。

→ 方針: 辞書管理操作はカーネル側に新 KAPI を追加し、外部プログラムはそれを呼ぶ。
カーネルは自身が開いている同一ハンドル上で操作するため一貫性が保たれる。

---

## 3. 辞書の情報

`ime dict` と `ime info` は [M の情報](../../design/kernel/ime/ime_dict_info.md) を表示する。
互換用の `ime_switch_dict(1)` は 0、他の値は OS32_ERR_NOSYS。学習接続を変更しない。

## 4. 追加 KAPI (`kapi.json`)

定義元は `sdk/kapi.json`。公開済みの関数一覧は
[KAPI_SPEC.md の FEP 辞書管理](../../KAPI_SPEC.md#fep-辞書管理--ノンブロッキング入力-v35) を参照。
列挙の出力型 `IME_UserEntry` は `sdk/include/os32/os32_kapi_shared.h` で共有する。

---

## 5. KAPI 拡張手順

[KAPI_SPEC.md §3-1](../../KAPI_SPEC.md#3-1-kernelapi-関数の追加手順) に従う。生成物は手編集しない。

---

## 6. 影響範囲・テスト

| 対象 | 変更 |
|------|------|
| `sys/kern/ime/ime_dict.c` | `fep_store_user_*` 実装 |
| `sys/kern/ime/ime.c` / `ime.h` | `ime_switch_dict` ファサード、`IME_UserEntry` |
| `sys/kapi/kapi_generated.c` (生成物) | `__cdecl` ラッパー |
| `sys/kern/exec/exec_kapi_init.inc` (生成物) | KAPI 登録 (手編集しない) |
| `sdk/kapi.json` | KAPI 定義追記 |
| `sdk/include/os32/os32_kapi_shared.h` | 共有型定義 + `IME_UserEntry` |
| `userland/cmds/ime.c` | シェルコマンド本体 |

**テスト:**
1. `ime user list` で学習済みエントリが頻度順に表示される。
2. 何度か変換確定後、`ime user list <よみ>` に該当エントリが出る。
3. `ime dict` で M の語数を確認する。
4. `ime user export` で CSV が `/tmp` に生成され、`cat` で内容確認。
5. `ime user delete` 後に該当エントリが消える。
6. [ビルド・検証手順](../../08_build.md#ビルドターゲット) (§8-4) に従って確認する。

---

*前: `01_UI_CANDIDATE.md` ／ 次: `04_DICT_QUALITY.md` ／ 索引: [`00_INDEX.md`](00_INDEX.md)*
