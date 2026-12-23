# OS32 v3 — PC-9801 / 9821 32ビット ベアメタルOS (現行の開発リポジトリ)

![OS32 スプラッシュ画面](docs/images/os32splash.png)
![OS32 デモ画面](docs/images/demo_0532.png)
![OS32 GUI シェル (ファイルマネージャと About)](docs/images/gshell_about.png)

**OS32** は、NEC PC-9801 / 9821 シリーズ向けに開発している、32 ビットプロテクトモードで動作するベアメタル OS です。
このリポジトリ **os32-v3** が現行の開発 (v3) です。v3 の目的は
*「PC-9821 の実機で、1 本のアプリケーションに機械の資源を渡し切れる入れ物を作り直す。入れ物とは、カーネル帯の切り方 (再配置)、
ドライバの置き場 (動的読み込み)、装置窓の資源割当、実機の装置ドライバ、そしてその上の HAL の口である。時代依存の仕事は Host Service に任せ、
OS32 側の契約は小さく保つ」* ([docs/decisions/V3_GOALS.md §1](docs/decisions/V3_GOALS.md))。機能を足す前に入れ物を作り直す版で、
柱と順序は [docs/tasks/v3/V3_PLAN.md](docs/tasks/v3/V3_PLAN.md)、
設計の決定は [MEMMAP_V3.md](docs/decisions/MEMMAP_V3.md) にあります。

**fork 元**: os32 v2.1 (リポジトリ [os32](https://github.com/ske-studio/os32)、タグ `v2.1` = コミット `6ccc4049`) と、fork 時点の `feat/gui` (`dfa97f57`、2026-09-30) の作業ツリーです。
os32-v3 は新しい履歴 (初期コミット 1 つ) で始めていて、**v2.x までのコミット履歴・日次の記録は os32 にあります**。
開発の経緯と版の推移は [docs/HISTORY.md](docs/HISTORY.md)、得た教訓は [docs/CASE_STUDIES.md](docs/CASE_STUDIES.md)。
os32 (v2.x、`main`) は戻り先で、新機能は入れず、文書の正典もこのリポジトリに移しました (os32 側の docs は更新しません)。

**submodule `apps/` `game/` は private です**。標準アプリと盤上ゲーム RPG は別リポジトリ (`ske-studio/os32-apps`、`ske-studio/os32-game`) で、
公開していません。clone は `--recurse-submodules` を**付けずに**行ってください — apps / game が無くてもカーネル・シェル・コマンド・SDK・ディスクイメージ
(core) はすべて組めます (`make all`)。apps / game のビルドは H-7 で持越し中です。取得権限に加え、[再開条件](docs/tasks/v3/T2H_EXTERNAL_GATE.md#再開前に揃える-8-項目) を満たして再開を決定してから組みます。

NP21/W エミュレータと実機で動作します (実機は PC-9821Ra266 で FD 起動・CD からの HDD インストール・HDD 起動を確認 —
[v2.1 のリリースノート](docs/RELEASE_v2.1.md))。「主な機能」の一覧と数字は fork 時点 (v2.1) のもので、v3 で入ったものは次の「v3 の進み具合」にまとめています。

v3 の最低条件は **8MB 機で GUI + 私有 2MB のアプリ** (目標、[V3_GOALS §3](docs/decisions/V3_GOALS.md))。判定は v3 の最終段に構成別で行い、それまでのゲスト受入は 64MB の 1 構成です。番地・設計対象・現行実装は [メモリ方針](docs/02_memory.md) を参照してください。

## 制作経緯
昨今AIでのバイブコーディングの波にRide On!しており、昔高校生の頃に遊んでいた「PC98のプログラムとかバリバリかけるんじゃね？」という思いつきで開発を始めました。
最初はDOSで動くプログラムを作って遊び始めましたが、（グラフィックライブラリとか作らせて）だんだんDOSの制約を思い出してきて「面倒くせえ」となり、もっと面倒な思考に陥って「これ、386で動く32bitOSならだいたい解決じゃね？」みたいなとんでもない境地に至りました。
そして、当時より豊富な経験と知識？と先人たちの叡智を集めAIに奴隷労働をさせてとりあえず動く？32bitOSが完成しました。
なにぶんテストもろくに終えてないのでバグだらけですが、何処かの奇特な御仁が実機でテストなどしていただけることを夢見ております。
2026-04 の初期コミットから v2.1 までの半年の経緯は [docs/HISTORY.md](docs/HISTORY.md) にまとめてあります。

## v3 の進み具合 (2026-10-23)

段の状態の正典は各票の状態行です (ここは要約)。

- **C11 への移行** (P0) — カーネル・ブート・ユーザーランド・SDK の実装を gnu11 に (2026-09-30 受入)
- **メモリマップの作り直し** (P1、T1〜T7 は NP21/W で受入、一部は実機での確認待ち)
  - 物理地図と所有権の台帳、アプリは 0x80000000〜 の私有写像 (lease 窓つき)
  - カーネル帯 3MB + 常駐シェル 1MB の固定帯、カーネル像は圧縮して読み込む
  - **ドライバ・部品の動的読み込み** — SQLite・FEP・CD・漢字 ROM・FM・PCM・V86・LAN・Cirrus を `/boot/*.mod` に分け、像と部品の世代を照合して読み込む
  - 低位 640KB を V86 に渡す、OpenType フォント (字形の整数化・先読みで、実機の 40 字の描画が 300 → 100ms)
- **KernelAPI v96** — 診断が未提供の構成では kbd_diag・kbd_diag_log・gfx_stats が OS32_ERR_NOSYS を返す。
- **KernelAPI v95** — V86 のソフト FM を音源の標本時計に接続 (slot 352 に v86s_run_batch を追加)
- **KernelAPI v94** — PowerMac の HDD 全体置換を予約する `install_begin_replace` を末尾に追加
- **実機 (PC-9821Ra266)**
  - 内蔵 **Intel 82557** の LAN ドライバ (OS32 で初めての PCI 装置)。LAN 版 SerialFS で、HDD 起動のままの更新 (`hsync`) がシリアルの約 4 倍に
  - シリアル・LAN 経由のメモリの読み出し (KPEEK)、実機試験を決まった状態へ戻す処理 (realhw_recover)
  - 増設の **GeForce 6200** の初期化を試行中。装置ごとの部分を部品 `/boot/hwdev.mod` に分ける作業 (HWDEV) が進行中
- **ラスタパレットのスプラッシュ** (2026-11-04) — 標準の 16 色の画面のまま、走査線ごとにパレットを書き換えて 1 枚の絵を出す (画像形式 `.osri`、1 行は 16 色、画面全体では数百色。ネオン街の例で 518 色)
  - 起動するとまず VRAM に書いた絵をデフォルトパレットで約 2 秒見せ、そこから行ごとのパレットの再生で突然カラフルになる。これは演出で、色が崩れているのではない
  - `/boot/user.osri` を置けばその絵を優先して出す。変換はホストで `python3 tools/img2osri.py 画像 -o user.osri`
- 次の予定: 実機ドライバの残り (PCM、Trident)、実行モデル (番犬)、v3 後半の GUI・アプリ層 ([V3_PLAN §4・§5](docs/tasks/v3/V3_PLAN.md))

## 主な機能 (fork 時点、v2.1)

### カーネル

- **i386 プロテクトモード** (フラットモデル + ページング)
- **IDT/PIC** 完全制御 (IRQ再マッピング, ISR ハンドラ)
- **ページング** + ガードページ による安全なメモリ管理
- **kmalloc** カーネルメモリアロケータ
- **KernelAPI v107** — 関数表 (容量 384、使用 348 (うち予約 1)、空き 36) + 固定オフセットのデータ欄による外部プログラムインタフェース
- プログラム終了時の**リソース自動回収** (FD, リダイレクト, パイプ, 共有メモリ)

### ファイルシステム

- **VFS** (仮想ファイルシステム) 基盤
- **ext2** 読み書き対応
- **FAT12** 読み込み対応 (フロッピーディスク)
- **ISO 9660** 読み込み対応 (CD-ROM)
- パイプ・リダイレクト (`|`, `>`, `>>`, `<`, `2>`)

### デバイスドライバ

| ドライバ | 対象ハードウェア |
|---------|----------------|
| KBD | uPD8251A キーボード (IRQ1) |
| IDE | IDE HDD (NHD イメージ) |
| ATAPI | ATAPI CD-ROM ドライブ |
| FDC | uPD765A フロッピーディスク (fd0) |
| Serial | uPD8251A RS-232C (IRQ4) |
| FM | YM2203 (OPN) FM3+SSG3 |
| RTC | uPD4990A リアルタイムクロック |
| KCG | JIS第1/2水準漢字ROM |

### シェル

- **外部プログラム方式** の高機能シェル
- Tab補完、コマンド履歴、環境変数、`$VAR` 展開、`~` 展開
- ワイルドカード (`*.txt`)、引用符 (`"..."`, `'...'`)
- **スクリプトエンジン** (`source`/`if`/`goto`/`return`/`ask` によるバッチ実行)
- `/etc/profile` による起動時自動設定

### コマンド一覧

#### ファイル操作
`ls` `cat` `cp` `mv` `rm` `mkdir` `rmdir` `touch` `head` `tail` `more` `grep` `wc` `tee` `hexdump` `find` `sort` `diff` `du`

#### システム
`ver` `date` `uptime` `tick` `time` `sleep` `cal` `mem` `env` `echo` `clear` `reboot` `np2`

#### ストレージ
`mount` `umount` `sync` `format` `ide` `dev`

#### ネットワーク・転送
`send` `recv` `serial` `upload` `rshell`

#### エディタ・ビューア
`edit` (VZ Editor インスパイア) `man` `mdview` (Markdown ビューア)

#### グラフィックス
`gfx_demo` `vbzview` `vdpview` `spr_test` `raster` `ekakiuta` `demo1`

### GUI シェル (1.1〜1.4、GUI の版は 1.4 で閉じた)

- **gshell** — Win3.1 風の協調型 GUI デスクトップ (WM はシェル帯に常駐)。`os32gui` で CUI と往復
- **libos32gui** 共有ライブラリ (0x400000、ジャンプ表) — 窓 / イベント / ウィジェット木 / 箱レイアウト
- WM 側 FEP (SHIFT+SPACE)、14 色リース、モーダル、CTRL+STOP でアプリを畳む
- マウスなしの操作 (Win98 準拠: CTRL+ESC、GRPH+TAB、GRPH+SPACE の窓メニュー、カナでマウスキー)。一覧は `man os32gui`
- 9821 対応: **PEGC 640×480×256 色**、**Cirrus GD5430 (Xe10)** の HW 塗り / BLT (バックエンド表で切替)
- v3 では GUI に版を付けず、入れ物 (メモリマップ・ドライバの置き場) の作り直しの上で続ける ([docs/decisions/VERSIONS.md §1](docs/decisions/VERSIONS.md))

### グラフィックス

- **640×400 16色** CPU直接描画 (9801。EGC/GRCG は使わない)、9821 は上記の PEGC / Cirrus バックエンド
- [`libos32gfx2.a`](sdk/README.md) による全画面描画 (直線・矩形塗りつぶし・文字)
- ダーティレクタングル管理による効率的なVRAM転送
- サーフェス・スプライト (`gfx2_draw_sprite_*`)
- PC-98 のネイティブ機能 (2 ページの切り替え・ハードウェアスクロール・行ごとのパレット) は専用の `libos32pc98.a` で

### 実機 (PC-9821Ra266、v2.1)

- FD 起動 (2HD 1232KB / 1.44MB)、CD からの HDD インストール (`cdinst`)、HDD 起動、シリアル 115200 と SerialFS (HDD 起動のまま更新)、PCI 列挙
- v3 で続ける実機の票 (82557 LAN、GeForce 6200、Trident、PEGC 480、1.44MB FD など) の索引は [docs/tasks/realhw/PLAN.md](docs/tasks/realhw/PLAN.md)、機体の構成は [docs/decisions/realhw/RA266.md](docs/decisions/realhw/RA266.md)

### ホストとの LAN の接続 (推奨)

OS32 とホスト (LAN 版 SerialFS・Host Services を動かす PC) のあいだの通信は**平文で、認証もありません** — OS32 はホストを無条件に信用します。
そのため、**ホストに普段の LAN とは別の口 (USB の LAN アダプタなど) を用意し、PC-98 とクロスケーブルで 1 対 1 につなぐ**ことを推奨します。
こうしておけば、PC-98 に届く通信はそのホストからのものだけになり、セキュリティの問題はホスト側 (ホストのプログラムを動かすユーザーの権限、公開するディレクトリ、書き込みの許可) の扱いに閉じます。
開発の現状 (2026-11) はスイッチで普段の LAN とつないでいて、まだ分けていません。

## クイックスタート

[INSTALL.md](INSTALL.md) を参照してください。

## ディレクトリ構成

正典は [docs/08_build.md §8-3](docs/08_build.md#8-3-ディレクトリ構造)。以下はその要約。

```text
os32-v3/
├── boot/       — ブートローダー (16bit/32bit ASM + C)
├── init/       — 起動順序・起動情報・設定・スプラッシュ
├── kernel/     — 常駐サービス (irq/time/module/console/ime/v86)・GUI の背骨・診断
├── mm/         — ページング・物理ページ台帳・kmalloc・DMA プール・SHM・shlib
├── arch/       — CPU 依存実装 (x86/kernel/ に IDT/GDT/TSS・例外入口・入口 asm)
├── platform/   — 機種依存実装 (pc98/ に PIC・装置の配線・機種固有 I/O)
├── drivers/    — 装置の種類ごとのドライバ (base/ata/block/char/dma/input/pci/net/sound/video)。部品の窓口・本体と表示バックエンドは装置の隣
├── gfx/        — 描画 HAL の共通層 (装置別バックエンドは drivers/video/ の下)
├── fs/         — VFS・fd・パイプの共通層と ext2/fat/isofs/serialfs (FatFs は fat/fatfs/)
├── exec/       — プログラムローダー (OS32X)
├── kapi/       — KernelAPIラッパー (自動生成)
├── kdebug/     — デバッグ・実機試験の部品 (KDEBUG=1 で読み込む)
├── hwdev/      — 装置ごとの試行の部品 (hwdev.mod、GeForce 6200)
├── net/        — リンク層 (link.c と、NIC の種類に依らない口。カードの部品は sys/dev/net/ の下: e82557.mod は e82557/、lgy98.mod は ne2000/)
├── lib/        — ユーティリティ (UTF-8/パス/LZ4/SQLite)
├── include/    — 共通ヘッダ
├── userland/   — ユーザー空間 (シェル/コマンド/ライブラリ/Rust)
├── apps/       — 標準アプリ (private submodule。SDK だけでビルドする独立ツリー)
├── game/       — ゲーム (private submodule。同上)
├── sdk/        — 配布 SDK (ヘッダ/crt/リンカスクリプト/サンプル)
├── build/      — モジュール化 Makefile 群・リンカスクリプト
├── tools/      — ビルドツール・スクリプト
└── docs/       — 仕様書・開発ドキュメント (docs/hw/ は著作権物のミラーで git に入れない)
```

## ドキュメント

- [ドキュメント索引](docs/INDEX.md) — 冒頭の「情報単位ごとの正典」表が更新先を決める
- [KernelAPI 仕様書](docs/KAPI_SPEC.md)
- [開発ガイドライン](docs/DEVELOPMENT.md)
- [開発ポリシー](docs/POLICY_DEV.md) / [デバッグポリシー](docs/POLICY_DEBUG.md)
- [リリースロードマップ](docs/ROADMAP.md)
- [開発の経緯](docs/HISTORY.md) / [ケーススタディ](docs/CASE_STUDIES.md)

## ビルド

```bash
make all           # カーネル + 全プログラム + SDK + D88イメージ + ISO (apps/game が無くても組める)
make external      # apps/ + game/ — H-7 の再開決定後だけ (下記参照)
python3 -B -m tests.infra.ci run --check docs_links  # 登録検査を 1 本実行する例
make clean         # クリーン
make deploy        # HostDrv (C:\os32) へのデプロイ (再起動不要)
make deploy-kernel # NHDイメージへのデプロイ (要NP21/W再起動)
```

必要なツールチェインと導入手順は [§8-5 開発環境の構築](docs/08_build.md#8-5-開発環境の構築) を参照してください。
日本語フォント (IPAex) はリポジトリに無く、初回の `make all` (または `make fonts`) が IPA の公式配布から取得します —
IPA Font License v1.0 への同意を聞きます (非対話は `OS32_ACCEPT_IPA_LICENSE=1`、[docs/08_build.md](docs/08_build.md) §8-1)。
CI (GitHub Actions) は実装済みです。[現行の CI 運用](docs/08_build.md#8-6-github-actions-での本体ビルド) を参照してください。

## ライセンス

[MIT License](LICENSE)。取り込んでいる第三者の部品 (SQLite、zlib、FatFs、IPADIC、IPAex フォントなど) と
その配布条件は [THIRD_PARTY.md](THIRD_PARTY.md)。ホストの Python 依存は [requirements.txt](requirements.txt)。

PCM の合成器 (OPNA、実装予定) は **fmgen** (Copyright (C) cisc 1998, 2003) を移植します。fmgen の条件 (出所と著作権の明記・フリーソフトとして配布・改変の明示・作者の `fmgen_readme.txt` を改変せず添付) は、MIT のフリーソフトである OS32 で満たします。fmgen 由来の部分は MIT ではなく fmgen の条件のままで、**商用ソフトへの組み込みには作者の事前の合意が要ります**。取り込むときに THIRD_PARTY.md と添付文書に記します。

Copyright (c) 2025-2026 すけさん
