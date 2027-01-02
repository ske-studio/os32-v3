# OS32 v3 — PC-9801 / 9821 と PowerMac G4 のための 32 ビット OS

![OS32 スプラッシュ画面](docs/images/os32splash.png)
![シェルの起動画面 (開発途中の版)](docs/images/demo_0532.png)
![GUI のファイルマネージャと About (2026-10 の版)](docs/images/gshell_about.png)

**OS32** は、DOS や既存の OS を土台にせず、一から作っている 32 ビット OS です。NEC PC-9801 / 9821 シリーズ (x86) と、Apple PowerMac G4 (PowerPC) で動きます。
Unix 風のシェルとコマンド、窓を使う GUI、日本語入力、音、LAN、アプリを作るための SDK を持ちます。コマンドと操作は、2 つの機種でできるだけ同じにしています。

- **シングルタスク**です。動くのは前面の 1 本だけで、GUI で窓を移ると、前のアプリは止まって待ちます。1 本のアプリに機械の力を渡し切るための作りです ([目的と範囲](docs/decisions/V3_GOALS.md))。
- このリポジトリが現行の開発 (v3、`3.0-dev`) で、**まだリリースしていません**。カーネル・部品・アプリは、いつも同じビルドの物を揃えて使います。

## 動く環境

| 環境 | 確かめた範囲 |
|---|---|
| エミュレータ NP21/W (PC-98) | 日常の開発と確認に使っています。メモリ 64 MB の構成が基準です |
| 実機 PC-9821Ra266 (メモリ 64 MB) | HDD から起動し、シェル・GUI・LAN・USB・PCM の音が動いています |
| 実機 PowerMac3,3 (G4 400 MHz、メモリ 1.5 GB) | ネットワークから起動して HDD へ入れ、HDD からの起動・シェル・GUI・LAN・USB の鍵盤とマウス・音まで確かめました |
| QEMU (mac99) | PowerMac 版の自動の検査に使っています |

上に無い機種は確かめていません。PC-98 は i386 以上を対象に作っていますが、FPU の無い実機では未確認です。
最低条件は **8 MB の機械で GUI と 2 MB のアプリが動く**事を目標にしていて、判定は v3 の最後に行います ([メモリの説明](docs/02_memory.md))。
まだ確かめていない事の一覧は [持越し台帳](docs/tasks/DEFERRED_TESTS.md) にあります。

## クイックスタート

PC-98 版を NP21/W で動かす、いちばん短い道です。先に [開発環境](docs/08_build.md#8-5-開発環境の構築) (クロスコンパイラ、NASM、Rust、Python) を用意します。

```bash
git clone https://github.com/ske-studio/os32-v3.git
cd os32-v3
git submodule update --init os32-userland apps   # 公開のコマンド・アプリ
make all
```

1. NP21/W の FDD1 に `images/os32_boot.d88`、CD に `images/os32_install_pc98dev.iso` を入れて起動します。フロッピーだけでもシェルは動きます。
2. HDD に入れるなら `cdinst` を実行し、**2. Normal** を選びます (GUI とコマンドが入ります)。**HDD の OS32 の区画は作り直され、中のファイルは消えます**。確認画面をよく読んでください。
3. HDD から起動したら、`help` でコマンドの一覧、`man ls` で説明、`os32gui` で GUI に切り替わります。

HDD イメージの作り方と区画の分け方は [INSTALL.md](INSTALL.md)、`cdinst` の詳細は [cdinst の説明](docs/manpages/cdinst.1) を見てください。

PowerMac は、下の「ビルド」で作る両機種共通の CD (`images/os32_install.iso`) を、Open Firmware から `boot cd:,\PPC\LOADER.ELF` で起動する作りです。
ただし、実機で CD から導入まで通した記録はまだありません。ネットワークから起動して入れた手順と結果は [G4 の手順書](docs/tasks/ppc/G4_PROCEDURE.md) にあります。

`game/` は非公開で、通常のビルドには不要です。clone に `--recurse-submodules` を**付けない**でください。

## できること

特に書いていない物は、PC-98 と PowerMac の両方にあります。

### シェルとコマンド

- Tab 補完、履歴、環境変数、ワイルドカード、引用符、パイプとリダイレクト (`|` `>` `>>` `<` `2>` `2>>` `2>&1`)
- スクリプト (`source` / `if` / `goto` / `ask` / `return`)、起動時の `/etc/profile`、メッセージの日本語と英語の切り替え (`lang ja`)

| 分野 | 主なコマンド |
|---|---|
| ファイル | `ls` `cp` `mv` `rm` `mkdir` `cat` `less` `find` `du` `df` `stat` `touch` `tar` `gzip` `lz4` |
| 文字と比較 | `grep` `sort` `uniq` `cut` `tr` `wc` `head` `tail` `diff` `cmp` `nkf` `hexdump` `sha256sum` |
| ディスク | `lsblk` `fdisk` `format` `fsck` `mount` `umount` `losetup` `dd` `sync` |
| 導入と更新 | `install` `cdinst` `hsync` |
| システム | `ver` `mem` `date` `time` `lspci` `gfxmode` `lang` `ime` `cfg` `reboot` |
| ホストとの連携 | `sfs` `rshell` `wget` `lpr` `hclip` `hdate` `imgview` (Full) |
| 音 | `mucom` `mplay` `cdimg` |

全部の一覧と書式は [シェルの説明](docs/07_shell.md) にあります。

### GUI

- 重なる窓、スタートメニュー、タスクバー、設定、ファイルマネージャ、テキストエディタ、端末。`os32gui` と Start → CUI mode で文字の画面と行き来します
- マウスが無くてもキーボードだけで操作でき、解像度と色数は画面の装置に合わせて選べます (`gfxmode`)
- アプリは共有ライブラリ **libos32gui** で窓や部品を作ります。操作の一覧は [os32gui の説明](docs/manpages/os32gui.1)

### 日本語

- 文を続けて打って変換する連文節変換、候補の選び直し、単語の登録と学習。辞書は Mozc のデータから作っています
- 文字の画面では `ime on`、GUI では SHIFT + 空白で始めます。実機の鍵盤での操作は、まだ一部しか確かめていません

### ファイルとディスク

| 形式 | 読み書き |
|---|---|
| ext2 | 読み書き。起動に使います。4 GiB を超えるファイルも扱えます |
| FAT12 / 16 / 32 | 読み書き。HDD の区画と USB メモリでは長い名前と日本語の名前も使えます |
| ISO 9660 | 読み取り。CD と ISO イメージ |
| ディスクイメージ | `losetup` で D88・FDI・HDI・NHD・ISO などを装置として付けます |
| ホストのフォルダ | `/host` に見えます (NP21/W の共有フォルダ、LAN、PC-98 はシリアルも) |

- 区画の編集 (`fdisk`)、ext2 の検査と修復 (`fsck`)、起動用の区画とデータ用の区画を分ける導入ができます
- 起動の途中で止まった時は、次の起動で HDD に置いた救済用の小さい環境に切り替わります (自動の切り替えはエミュレータだけで確認)

### 音

- **PC-98**: FM 音源 (OPN / OPNA)、86 音源の PCM、CS4231 (WSS 系) の PCM。**PowerMac**: 内蔵の音声出力 (Screamer)。PCI の音源 ES1370 のドライバもありますが、まだ確かめの途中です
- PowerMac のブザーは、音声出力から約 2 kHz の音を鳴らします。曲などが音を出している間は鳴りません。実機での音の大きさは未確認です
- FM 音源の無い機械でも、ソフトウェアの OPNA で FM の曲を鳴らせます
- `mucom` は MUCOM88 の曲をコンパイルして再生します
- `mplay` は音楽と動画を再生します
  - 音: MP3・MP2・WAV・FLAC・Ogg Vorbis・AC-3、CD のイメージ (CUE・CCD・MDS・NRG など) と、`.cue` が指す別ファイルの曲。`cdimg` で曲の一覧と .iso への書き出しができ、`losetup` で中のデータも読めます。WAV・MP3・MP2・AC-3 と CD のイメージは、エミュレータと両方の実機で最後まで進む事を確かめました
  - 動画: MPEG-1・MPEG-2 (.mpg・.m1v・.m2v・暗号の無い .vob・.mp4・.mov・.mkv・.ts・.m2ts・.avi)。全画面で再生し、間に合わない時は音を優先して絵を飛ばします
  - AAC と H.264 は、`MEDIA_PATENT=1` で自分で組んだ版だけです (配布物には入りません)

  動画の速さは、画面の装置で変わります。DVD の大きさは 720×480 です。

  | 機械 | 確かめた事 |
  |---|---|
  | PowerMac G4 (Rage 128) | DVD の大きさの MPEG-2 を音なしで再生して、飛ばすのは 1 % 未満。音つきは未確認 |
  | Ra266 + GeForce 6200 | 正しい絵が時間どおりに出ます。前の版では、DVD の大きさの音つきで絵を多く飛ばしました。速くした今の版は未確認 |
  | Ra266 の内蔵の Trident | 352×240 の MPEG-1 は、音なしなら飛ばさず、音つきでは約 14 % を飛ばします。DVD の大きさは、絵が崩れる所を直した版が未確認 |
  | NP21/W の描画装置 hal-emu | DVD の大きさの MPEG-2 を音つきで飛ばさずに再生 |
  | NP21/W の標準の 256 色 (PEGC) | CPU だけで復号するので、絵を多く飛ばします |

  まだ確かめていない事: Ra266 の音を耳で聴く事と途切れの数、再生中のキー、別ファイルの曲と .mp4・.mov・.mkv・.ts・.avi の実機での再生、Ra266 での .vob と、実物の DVD の .vob、普通のソフトで作った MDS・NRG などのイメージ。PowerMac のエミュレータは音源なしの構成で試したので、音は未確認です

### ネットワークとホストの連携

OS32 自身は TCP/IP を話しません。LAN でつないだホスト (Linux か WSL) の上の [host_agent](tools/host_agent.py) が、仕事を代わりに引き受けます。

- `/host` でのファイルの読み書き、`hsync` による OS の更新、ホストからのシェルの操作 (`rshell`)
- URL の取得、印刷、クリップボード、時刻、画像の表示 (取得と印刷は、実機ではまだ確かめていません)

**通信は平文で、認証もありません**。OS32 はホストを無条件に信用します。
そのため、**ホストに普段の LAN とは別の口 (USB の LAN アダプタなど) を用意し、OS32 の機械とクロスケーブルで 1 対 1 につなぐ**ことを推奨します。
こうしておけば、OS32 に届く通信はそのホストからのものだけになり、セキュリティの問題はホスト側 (プログラムを動かす権限、公開するディレクトリ、書き込みの許可) の扱いに閉じます。

### 装置

| 種類 | PC-98 | PowerMac G4 |
|---|---|---|
| 画面 | 標準の 640×400 16 色、PEGC 640×480 256 色、Trident (Ra266 の内蔵)、GeForce 6200 (PCI)、Cirrus GD5430 (NP21/W だけで確認) | Rage 128 Pro (最大 1920×1200、8・16・32 ビット色)。使えない時は Open Firmware の画面 |
| LAN | Intel 82557、LGY-98 (NE2000 系、NP21/W だけで確認) | 内蔵の GMAC (1 Gbps にも対応。実機での 1 Gbps の接続は未確認) |
| ディスク | IDE HDD、ATAPI CD、フロッピー (2HD・1.44 MB) | ATA HDD、ATAPI CD |
| USB | 鍵盤・マウス・ゲームパッド・USB メモリ (USB 1.1 と 2.0) | 同じ。実機で確かめたのは鍵盤とマウス |
| そのほか | 鍵盤、マウス、RS-232C、時計、漢字 ROM | 時計 |

- 多くのドライバは `/boot/*.mod` の部品で、起動時に要る物だけを読みます。Rage 128 と GeForce には 3D 描画と動画の補助もあります (3D を実機で確かめたのは GeForce だけ)
- 1.44 MB のフロッピーは、実機では媒体を入れた確認がまだです。PC-98 の実機の記録は [実機の票の索引](docs/tasks/realhw/PLAN.md) にあります
- PC-98 の起動の絵は、標準の 16 色の画面で走査線ごとにパレットを書き換え、数百色を出します。途中で急に色が増えるのは演出です。`/boot/user.osri` を置くと自分の絵に替わります (変換は `python3 tools/img2osri.py 画像 -o user.osri`)

### アプリを作る

- アプリは **KernelAPI** という関数の表を通して OS を使います。版と一覧の正典は [sdk/kapi.json](sdk/kapi.json)、説明は [KernelAPI 仕様書](docs/KAPI_SPEC.md)
- SDK (C と Rust) には、2D 描画、3D、音、入力、GUI、CD のライブラリと見本があり、OS のソースが無くてもアプリを組めます ([SDK の説明](sdk/README.md))
- アプリはカーネルと分けたメモリで動き、終わると、開いたファイルやメモリを OS が回収します

## v2.1 からの主な変化

- PowerMac G4 への移植。カーネルの共通部分、シェル、コマンド、GUI のソースを両機種で共有します
- メモリの配置の作り直しと、ドライバを必要な時に読む部品の仕組み
- 実機の装置 (LAN、USB、PCM、GeForce、Trident) と、HDD から起動したままの LAN での更新
- 大きいファイル、長い名前の FAT、区画の編集と修復、USB メモリ、救済の起動
- 連文節の日本語入力、日本語と英語の表示、GUI の解像度と色数の選択
- 音楽と動画の再生 (`mplay`)

**これから**: アプリの中のスレッドは、設計だけで実装していません。残りの予定は [v3 の計画](docs/tasks/v3/V3_PLAN.md) にあります。

## ビルド

```bash
make all           # PC-98: カーネル、プログラム、SDK、起動フロッピー、開発用の CD
make ARCH=ppc PLATFORM=powermac all       # PowerMac: カーネル、部品、プログラム (build/out/ppc-powermac/)
make dist-iso      # 両機種共通のインストール CD (images/os32_install.iso)。両方のクロスコンパイラが要る
make sdk-dist      # アプリ用の SDK の配布物 (build/dist/)
make deploy        # NP21/W の共有フォルダ (C:\os32) へ配る。反映はゲストで hsync
make deploy-kernel # NP21/W の HDD イメージへ書く (先に NP21/W を止める)
make clean         # 掃除
python3 -B -m tests.infra.ci run --check docs_links  # 登録検査を 1 本実行する例
```

- `make deploy`・`make deploy-u3`・`make deploy-kernel`・`make deploy-nhd`・`make dist-iso` には `os32-userland` と `apps` が必須です。`make all` は未取得の木のプログラムと付属の説明書を省きます。
- フォントは配布元から取得します。IPAex フォントはホストでの画面の比較だけに使い、取得の時に IPA Font License v1.0 への同意を聞きます ([フォントの取得](docs/08_build.md#8-1-ビルド手順))。
- Full では `apps/` のエディタ、ビューア、見本と説明書も入ります。`game/` は[再開の条件](docs/tasks/v3/T2H_EXTERNAL_GATE.md#再開前に揃える-8-項目)が揃うまで CD に入れません。
- GitHub Actions で組み立てと検査を行います ([CI の説明](docs/08_build.md#8-6-github-actions-での本体ビルド))。

## ディレクトリ構成

正典は [docs/08_build.md §8-3](docs/08_build.md#8-3-ディレクトリ構造)。以下はその要約。

```text
os32-v3/
├── boot/          — PC-98 のブートローダー
├── sys/           — カーネル
│   ├── arch/      — CPU ごとの実装 (x86、ppc)
│   ├── platform/  — 機種ごとの実装 (pc98、powermac)
│   ├── kern/      — 起動、メモリ、プログラムの実行、コンソール、日本語入力
│   ├── dev/       — 装置のドライバ
│   ├── hal/       — 画面・音・入力などの共通の口
│   ├── fs/        — ファイルシステム
│   ├── net/       — ネットワークの共通層
│   ├── input/     — 入力の方針とキーマップ
│   ├── kapi/      — KernelAPI の実装
│   ├── include/   — 共通ヘッダ
│   └── conf/      — 機能とイメージの構成
├── userland/      — シェル、GUI シェル、本体のコマンド、ライブラリ
├── os32-userland/ — 外部コマンド・man ページ・GUI アプリ (公開 submodule)
├── apps/          — 標準アプリと見本 (公開 submodule、Full 用)
├── game/          — ゲーム (非公開 submodule)
├── lib/           — 共通ライブラリと第三者の部品
├── sdk/           — アプリ用の SDK と KernelAPI の定義
├── assets/        — 辞書、フォント、設定などの資材
├── build/         — ビルドの規則
├── tests/         — 登録検査
├── tools/         — ホストで使う道具
├── LICENSES/      — 第三者の部品の許諾文
└── docs/          — 仕様書・設計・開発の記録
```

## ドキュメント

- [ドキュメント索引](docs/INDEX.md) — 冒頭の「情報単位ごとの正典」表が更新先を決める
- [KernelAPI 仕様書](docs/KAPI_SPEC.md) / [開発ガイドライン](docs/DEVELOPMENT.md)
- [開発ポリシー](docs/POLICY_DEV.md) / [デバッグポリシー](docs/POLICY_DEBUG.md)
- [版数の対応](docs/decisions/VERSIONS.md) / [リリースロードマップ](docs/ROADMAP.md)
- [PowerMac の技術資料](docs/ppc/README.md)
- [開発の経緯](docs/HISTORY.md) / [ケーススタディ](docs/CASE_STUDIES.md)

## 制作経緯
昨今AIでのバイブコーディングの波にRide On!しており、昔高校生の頃に遊んでいた「PC98のプログラムとかバリバリかけるんじゃね？」という思いつきで開発を始めました。
最初はDOSで動くプログラムを作って遊び始めましたが、（グラフィックライブラリとか作らせて）だんだんDOSの制約を思い出してきて「面倒くせえ」となり、もっと面倒な思考に陥って「これ、386で動く32bitOSならだいたい解決じゃね？」みたいなとんでもない境地に至りました。
そして、当時より豊富な経験と知識？と先人たちの叡智を集めAIに奴隷労働をさせてとりあえず動く？32bitOSが完成しました。
なにぶんテストもろくに終えてないのでバグだらけですが、何処かの奇特な御仁が実機でテストなどしていただけることを夢見ております。
2026-04 の初期コミットから v2.1 までの半年の経緯は [docs/HISTORY.md](docs/HISTORY.md) にまとめてあります。

**fork 元**: os32 v2.1 (リポジトリ [os32](https://github.com/ske-studio/os32)、タグ `v2.1` = コミット `6ccc4049`) と、fork 時点の `feat/gui` (`dfa97f57`、2026-09-30) の作業ツリーです。
os32-v3 は新しい履歴 (初期コミット 1 つ) で始めていて、**v2.x までのコミット履歴・日次の記録は os32 にあります**。
os32 (v2.x、`main`) は戻り先で、新機能は入れず、文書の正典もこのリポジトリに移しました (os32 側の docs は更新しません)。

## ライセンス

OS32 本体は [MIT License](LICENSE)。取り込んでいる第三者の部品 (SQLite、zlib、FatFs、Mozc の辞書、フォントなど) と
その配布条件は [THIRD_PARTY.md](THIRD_PARTY.md)、外部コマンドの分は os32-userland の THIRD_PARTY.md。ホストの Python 依存は [requirements.txt](requirements.txt)。

次の 2 つは MIT ではなく、**商用の利用に条件が付きます**。

- **ソフトウェアの OPNA** は **fmgen** (Copyright (C) cisc 1998, 2003) を移植した物です。fmgen の条件 (出所と著作権の明記・フリーソフトとして配布・改変の明示・作者の `fmgen_readme.txt` を改変せず添付) に従い、**商用ソフトへの組み込みには作者の事前の合意が要ります** ([条件と改変の記録](lib/os32_opna/README.OS32))。
- **MUCOM88 の移植部分**には CC BY-NC-SA 4.0 (表示・非営利・継承) を採用しています ([移植の記録](lib/mucom88/README.OS32))。

Copyright (c) 2025-2026 すけさん
