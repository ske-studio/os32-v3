# OS32 インストールガイド

## 1. 動作環境

### エミュレータ (推奨)

- **NP21/W** (NekoProject 21/W) — PC-9801エミュレータ
  - Windows版を推奨
  - HDD (NHD) イメージからのブートに対応

### 実機

- NEC PC-9801/9821 シリーズ (i386以上のCPU搭載機)
- IDE HDD または FDD

### メモリ要件

v3 の最低条件は **8MB 機で GUI + 私有 2MB のアプリ** (目標、[V3_GOALS §3](docs/decisions/V3_GOALS.md))。固定スタックとホットデプロイ窓は撤去済みで、旧 9.6MB 下限の理由は解消しています。

2026-09-09 に 8MB 構成 (NP21/W `ExMemory=7`) で実測した結果: 起動し、CUI は動き、
kselftest 43/0、klibc 49/0、定型回帰 6/6、v86 自己試験も OK。ただし `heap_test` の
`mem_alloc` が 0x7A1098 まで伸び、ホットデプロイ窓と PEGC バックバッファの予約
[0x775000, 0x7C0000) に重なりました。**当時の旧配置では下限を割っていたという記録です。** 現行構成の判定は v3 の最終段で行います。

8MB GUI の最低条件は上記の目標として維持し、搭載メモリ量ごとの確認は v3 の最終段にまとめます。それまでのゲスト受入は 64MB の 1 構成です。
設計対象と現行実装の区別は [メモリ方針](docs/02_memory.md) を参照してください。

## 2. ビルド環境の準備

WSL (Ubuntu) または Linux 環境で以下のツールが必要です。

### 必須ツール

| ツール | バージョン | 用途 |
|-------|-----------|------|
| `i386-elf-gcc` | 13.x 推奨 | i386クロスコンパイラ |
| `nasm` | 2.15+ | アセンブラ |
| `make` | GNU Make | ビルドシステム |
| `python3` | 3.8+ | ビルドツール・スクリプト |

### クロスコンパイラのインストール

`i386-elf-gcc` (13.2.0) + newlib (**nano構成必須**) をソースからビルドします。
正確な手順・configureオプションは **[docs/08_build.md §8-5](docs/08_build.md)** を参照してください。

```bash
sudo apt install build-essential nasm make python3 python3-lz4 python3-yaml \
  genisoimage xorriso libgmp-dev libmpfr-dev libmpc-dev texinfo bison flex
```

Rust プログラムのビルドには rustup も必要です (`rust-toolchain.toml` が nightly を自動解決)。

インストール後、リポジトリ直下に `.env` を作成してパスを設定します:

```env
CROSS_DIR=/home/<user>/opt/cross
NP21W_DIR=/mnt/c/<np21wの場所>
HOSTDRV_DIR=/mnt/c/os32
```

## 3. ビルド

```bash
make clean
make all
```

成功すると以下が生成されます:

| ファイル | 説明 |
|---------|------|
| `build/out/kernel.bin` | OS32カーネルバイナリ |
| `userland/**/*.bin` | 外部プログラム (OS32X形式) |
| `images/os32_boot.d88` | FDDブート用D88ディスクイメージ |
| `images/os32_boot.img` | FDDブート用RAWイメージ |

## 4. NP21/Wでの起動 (NHDイメージ)

### 4-1. NHDイメージの準備

`make deploy`・`make deploy-u3`・`make deploy-kernel`・`make deploy-nhd`・`make dist-iso` には外の木が必要です。先に `git submodule update --init os32-userland apps` を実行してください。

```bash
# 初回セットアップ: NHDイメージのコピー・フォーマット・マウント
make nhd-init

# カーネル・プログラム・データをNHDに書き込み (要NP21/W停止)
make deploy-nhd
make deploy-kernel
```

> ⚠️ NP21/W 実行中は NHD への書き戻しが反映されません。デプロイ前に NP21/W を
> 終了してください (詳細: [POLICY_DEBUG §4-8](docs/POLICY_DEBUG.md#4-8-nhd-の配備とロック))。

HostDrv (`C:\os32`) 経由の高速デプロイ (再起動不要) は `make deploy` を使用します。

### 4-2. NP21/Wの設定

1. NP21/Wを起動
2. メニューから **HardDisk** → **IDE #0** に生成されたNHDファイルを設定
3. **Emulate** → **Reset** でリセット
4. OS32が起動し、シェルプロンプトが表示される

### 4-3. 基本操作

```
A:> help              # コマンド一覧を表示
A:> ver               # バージョン情報を表示
A:> ls                # ファイル一覧
A:> edit memo.txt     # テキストエディタを起動
A:> cal               # カレンダーを表示
A:> man grep          # grepのマニュアルを表示
```

## 5. FDDブート (D88イメージ)

1. `make all` で生成された `images/os32_boot.d88` を使用
2. NP21/Wの **FDD1** に `images/os32_boot.d88` をセット
3. FDDからブート

※ FDDイメージは容量制約 (1,232KB) のため、
NHDに比べて搭載できるプログラムが限られます。

### 起動区画とデータ区画に分けて入れる (PC-98)

起動区画は `/`、後ろの OS32 区画は `/usr`・`/db`・`/home`・`/data`・`/test`・`/tmp` になる
([設計](docs/decisions/fs/ROOT_SPLIT_DESIGN.md))。

1. 起動 FD から起動し、`umount /hd0`。
2. `fdisk` で起動用 (os32、64 MiB)、fat、後ろの os32 の順に 3 つ作り、`w` で書く。
3. `install`。区画は残る (`ERASE` を求められたら中止して表を確かめる)。
4. HDD から起動し、`format hd0p3`、`mount --usr hd0p3`、`sfs lan on`。再起動する。
5. `hsync boot` → 再起動 → `hsync` → `hsync sys` → 再起動。

- `umount /hd0` を忘れると、`fdisk` の `w` が使用中として断る。
- 起動用の大きさは必ず打つ。Enter だけだと空き全部を使う。
- FAT の区画の初期化は未対応。ほかの OS で行う。
- `hsync` が `/sys` で替えるのは、コマンドが使う `libos32cmd.shlib` だけ。シェルとほかの共有ライブラリには `hsync sys` が要る。

### CD から両区画に入れる (PC-98・PowerMac)

1. 導入媒体から起動し、`fdisk` で起動用と後ろの OS32 区画の番号を確認する。
   後ろが新規で空の場合だけ `format DEV` で ext2 を作る。既存のデータを残す場合は初期化しない。
2. 同じ HDD の後ろを指定して `cdinst -u DEV` を実行し、Normal を選ぶ。
   PC-98 の上の例なら `cdinst -u hd0p3`。PowerMac は APM の 3 番が起動用なので、
   例えば hd0 の 4 番が後ろなら `cdinst -u hd0p4`。**起動区画の中身は消える**。
3. 完了後に HDD から起動し、`df` と `mount --usr` で確認する。
   起動区画だけ完了した場合は導入媒体から起動し直して同じ命令を打つ。
   詳しくは [cdinst](docs/manpages/cdinst.1) を参照。

### 分割した HDD の起動区画を入れ直した後

`-u` を使わずに入れ直し、後ろの ext2 区画が残っていれば、HDD 起動後に `mount --usr DEV`（DEV は残した装置名）で再登録する。
後ろをフォーマットしない。

## 6. トラブルシューティング

### ブートしない・プログラムが動かない

起動媒体と実行ファイルを [バイナリ反映の確認](docs/POLICY_DEBUG.md#2-バイナリ反映の確認-最優先) に従って照合します。
[配備 3 経路](docs/08_build.md#配備3経路) から対象に合う経路を選び、ユーザーランドは HostDrv 同期後に `hsync`、
カーネルやライブラリ・テストの最終検証は NP21/W 停止 → NHD 配備 → 再起動で確認します ([V1])。
`make deploy` の成功や Build 日時だけで、実行中のバイナリが更新されたとは判断しません。

### 文字化け

- NP21/Wのフォント設定でPC-98用フォントが選択されているか確認


### C ソース静的検査の clang 依存

手動の整列キャスト調査には libclang の Python バインディングを使う。

```bash
sudo apt-get install libclang-dev python3-clang
PYTHONPATH=tools python3 -c 'from clang_ast import cx; cx.Index.create()'
bash tools/audit_cast_align.sh --help
```

詳細は [docs/08_build.md](docs/08_build.md) §8-4。

クロスツールチェーンを使わずに解析するときは、`libnewlib-dev` の
`/usr/include/newlib` を解析用に使う。ローカルのクロス newlib があればそちらを優先する。
clang 本体・libclang・LLVM 開発ヘッダ・libLLVM・resource header は同じ版を使う。
