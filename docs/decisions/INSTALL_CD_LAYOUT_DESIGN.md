# インストール CD の配置とファイル名を両機種で揃える (PC-98・PowerMac)

> 出所: ~/os32-tmp/run/cd-unify/DESIGN.final.md (astra 起草、PowerPC の sol 2 往復で確定、2026-12-01)。
> 状態: **現行 (2026-12-01)** — PowerPC の sol で確定。本線の sol のレビュー待ち。実装は未着手。

## 0. 目的とユーザーの言葉

ユーザーの言葉 (2026-12-01、決定一覧 U49 の追記):
- 「CDブート出来るのであればCDINSTもそこから出来るようにすれば良かったのに」「次までに用意」
- 「CDからLOADER.ELFを読み込んでppcのインストールパッケージを読む形にすれば良いと思いますし、アーキテクチャ的にまとめた形とファイル名でCDイメージも統一すれば良いです」
- 旧い配置の CD の扱い (AskUserQuestion の回答): 「読ませず断る」。

PM の解釈: 目的地 (U49: PC-98 と同じく HDD に入れて HDD から起動) への入口として、PowerMac は CD 1 枚で LOADER.ELF から起動し、同じ CD の PowerPC 用のパッケージから cdinst する (Host Agent の仮想 CD からの導入も残す)。インストール CD は 1 枚に両機種を入れ、アーキテクチャごとのディレクトリにまとめる。

## 大きさ

- 公開名は今の `os32_install.iso` のまま (配布名を機種ごとに増やさない)。
- 大きさの見込み: 今の PC-98 の os32_install.iso は約 17 MB (2026-11-29 の int-ppc のビルドで 17,059,840 B)、PowerMac の製品の boot.iso は約 36 MB (f22943d6c で 35,850,240 B、中身の PPC/ に入れる物はこの一部)。両方を入れても 60 MB 未満の見込みで、PC-98 の CD-R (650 MB) に十分収まる。実装の段で実測を記録する。

## 本線 PM が決めた PC-98 の受入の合格条件 (2026-12-01)

1. pc98emu の instcmp で、FD → CD の導入の画面・終了値・導入の後の HDD 起動が、新しい配置で今と同じになる。違うのは、CD の中の path の行と、新しい「old layout」の文言の場合だけ。
2. 旧い配置の ISO を新しい cdinst に渡すと、決めた文言・赤・終了値 1 で断り、HDD に 1 バイトも書かない。
3. 新しい ISO を旧い cdinst に渡した時の動きも記録する (BOOT.PKG not found 等で書かずに終わるはず)。
4. PC-98 の分割 PKG の正常と破損の対照。
5. 同じ入力から 2 回作った ISO の sha256 が一致する。
6. 実機 Ra266 の CD からの導入は、この設計の実装が main に入った後に、ユーザーの立会いで 1 回 (DEFERRED に積む)。

---

# OS32 インストール CD 統一設計 r2（2026-12-01）

## r1→r2 の変更

- P1-1　旧配置の専用拒否を通常の欠品より先に判定し、PC-98 の旧版照合を維持。
- P1-2　CD と起動媒体の世代別の組合せを明記。
- P1-3　公開盤と PPC 内部像の make 入口、CI の工具と生成物を分離。
- P2-1　HFS で両 ELF の名前・内容を照合し、OF の実パスを記録。
- P2-2　物理用目録の生成指定と製品 PKG の依存元を明記。
- P2-3　生成器と時刻の固定方法、独立二生成の合格条件を指定。
- P2-4　登録検査、fixture、変異の変更先を指定。
- P2-5　分割 PKG の正常・破損を対で照合し、PC-98 実導入の受入を本線 PM に付託。

配布する ISO は両機種入りの `images/os32_install.iso` 1 本とする。
PC-98 は FD、PowerMac は同じ CD 上の OF ローダからシェルへ進み、どちらも `cdinst` で hd0 に導入する。
Host Agent にも同じ ISO を指定できる。導入完了の判定は媒体を外した HDD 単独起動とする（U49）。

## 1. 現物と統合の判断

確認した作業木は 1e4844e7c。指定の 42cb122 はその祖先。以下の目録とサイズは既存成果物から採った。
preflight は HEAD 完全一致と x86 カーネル成果物の鮮度が NG。以下は新規ビルドや実機起動の証跡ではない。

|現物|ISO 9660 のルート直下（isoinfo -f、版番号 ;1 は略）|生成元|
|---|---|---|
|PC-98 の images/os32_install.iso|BOOT、MINIMAL、GUI、NORMAL、NORMAL2、DEBUG、DEBUG2 の各 .PKG|build/image.mk で mkpkg、同 :59 で packages/ を xorriso に渡す|
|PowerMac の fd.iso|LOADER.ELF、PPCKERN.ELF（最小 RAM root 入り）|build/targets/ppc-powermac.mk の fd-media と同 :443 の専用出力|
|PowerMac の boot.iso|PPCKERN.ELF（製品）、LOADER.ELF、PRODUCT.ELF、BOOT.HFS、ROOT.ISO、FEP.DB、PLAN.BIN、BOOT.PKG、MINIMAL.PKG|build/targets/ppc-powermac.mk、build/ppc-install-boot.mk|
|PowerMac の netcd/install.iso|boot.iso と同一内容へのシンボリックリンク|build/ppc-install-boot.mk|

- PPC の両 ISO は tools/ppc/boot_media.py で ELF を PPCKERN.ELF として置き、追加資材を元の basename で平置きする。
- 同 :32 の genisoimage は HFS/ISO のハイブリッドを作る。Media.verify（同 :16）はルートの ELF を抽出する。
- tools/ppc/install_packages.py は HDD 用 plan と HFS を BOOT.PKG に、製品目録のファイルを MINIMAL.PKG に入れる。
- CD 外側の PLAN.BIN を cdinst が直接読んで HDD の設定を決める形ではない。
- userland/system/cdinst.c は cd0 を /cd0 に iso9660 で mount し、戻り値が非ゼロでも検査に進む。
- 同 :267 は固定 PKG_BOOT の stat 成功かつ長さ正を判定する。mount 済みの媒体も使える。
- 同 :38,283 は BOOT と分割系列を別々に組み立てる。番号の違うドライブは探索しない。
- sys/platform/powermac/root_boot.c は cd＋数字を VFS 名として扱う。root と CD の番号選択は別の仕事。
- sys/platform/powermac/ppc_kernel.c は RAM root 成立後、hostfs → IDE → 子 mount の順で進む。
- FD の NETCD=install で仮想登録が成功すると netcd=cd0、先頭 ATAPI=cd1。ホストの応答は登録の前提ではない。
- 設定なしまたは仮想登録失敗なら先頭 ATAPI=cd0（PPC_FD_BOOT_DESIGN.md）。

**目標と現物との食い違いは次の 3 件。**

1. 配布名・配置が別々で、同名の BOOT.PKG をルートに平置きしたままでは一枚に収録できない。
2. PPC の CD 起動最小像には導入される製品 PKG がなく、現行の導入試験は別 ISO をホストから渡す。
3. その最小像で仮想登録が成功すると起動した物理 CD は cd1 になり、cdinst の固定入口 cd0 と一致しない。

|POLICY_DEV §1 の判断|採る構成|
|---|---|
|① 同じ役目があるか|両機種は既に同じ cdinst と PKG 形式を使う。cdinst.md の媒体事前検査、install.md の HDD 処理と FD 専用設定の境界を使う。|
|② 一つにできるか|ISO 配置、系列探索、メニュー、受入手順を共有。OF/FD の起動、IPL/APM の書込みと機種定数は各機種の所有。|
|③ 確定設計に合うか|PPC_HDD_INSTALL_DESIGN.md の製品／最小 root 分離と U49 を維持。PPC_FD_BOOT_DESIGN.md の netcd 経路に物理 CD 経路を加える。|

- AC-BUILD-1 の profile ごとの生成物照合、AC-SFS-1 の期限付き読出しを維持する。
- 能力差は OF が CD のファイルを開けること。両機種の共通試験は §5 の媒体選択・欠品・HDD 導入である。

## 2. 配布名と盤面

|ISO 内の絶対パス|内容と読者|
|---|---|
|/PC98/BOOT.PKG|PC-98 の起動に使う既存エントリ。PC-98 cdinst が読む。|
|/PC98/MINIMAL.PKG|PC-98 の最小構成。|
|/PC98/GUI.PKG、NORMAL.PKG、DEBUG.PKG と各分割|すべて PC98/ 内。mkpkg の系列名と内容を保つ。|
|/PPC/LOADER.ELF|OF が直接開く、HDD plan 未設定の第 1 段。|
|/PPC/PPCKERN.ELF|同じ CD から起動する最小像。§3 の物理用設定を埋め込む。|
|/PPC/BOOT.PKG|製品 HFS と記述子を含む既存パッケージ。|
|/PPC/MINIMAL.PKG|対応する製品 root と辞書。提供する構成だけを収録。|

- ディレクトリ名は媒体上の固定名。ISO 9660 側は大文字 8.3、ボリューム名は OS32_INSTALL。
- HFS 側でも PPC ディレクトリと 2 本の ELF を同じ綴りで公開する。
- ISO の公開名は従来の PC-98 名を採用し、CPU 別の配布名やコピーを作らない。
- OF プロンプトで実行するコマンドは次の 1 行。
  
      boot cd:,\PPC\LOADER.ELF

- of_loader.c はゼロ plan の block 起動で最後の区切りの次だけを PPCKERN.ELF に置換する。
- 解決結果は cd:,\PPC\PPCKERN.ELF。CD のディレクトリをローダにハードコードする変更は不要。
- HDD の非ゼロ plan は従来どおり HFS 内の \PRODUCT.ELF を選ぶ。HDD の配置は CD の配置から独立。
- 製品検査用 boot.iso、netcd 入口の試験用 fd.iso はビルド内部に残す。

## 3. cdinst と cd0 の境界

- 既存の機種別 installer ヘッダに PLATFORM_INSTALL_CD_DIR を定義する。PC-98 は "PC98"、PowerMac は "PPC"。
- 共通側のパス生成は次の形にする。新しい KAPI、コマンド引数、機種選択メニューは不要。

```c
#define CD_MOUNT "/cd0"
#define PKG_DIR  CD_MOUNT "/" PLATFORM_INSTALL_CD_DIR
#define PKG_BOOT PKG_DIR "/BOOT.PKG"
#define PKG_PATH_BUF (sizeof(PKG_DIR "/12345678.PKG"))
```

- pkg_series_path の pre は PKG_DIR "/" とする。既存の 1 本目、2〜9 本目の規則を全構成で共用する。
- 一覧と展開時の表示は path + sizeof(PKG_DIR) で basename を得る（cdinst.c）。
- mount 後、PC98/ と PPC/ が共に存在せずルートに BOOT.PKG がある旧配置は、通常の欠品判定より先に赤で `Refused: This installation CD uses the old layout. Use the updated installation CD. Nothing was written.` と表示し、終了値 1。HDD に書かない。PC-98 の通常欠品は `BOOT.PKG not found on /cd0/` を含む旧版の出力・端末属性・終了値を保つ。
- sys_mount(CD_MOUNT, "cd0", "iso9660") の後に check_cd() を呼ぶ。既に mount 済みの場合も同じ。
- 自機種の BOOT が空か欠落なら HDD の確認前に終了する。他機種や旧ルートの BOOT を代用しない。
- パッケージ内の HDD 宛先パス、事前検査、書込み承認、インストール型の選択は既存処理を使う。

PC-98 起動 FD／PowerMac 網用 fd.iso と導入 CD の組合せ（U49 の原文追記は wt/docs の DECISIONS）。

|起動媒体|旧配置 CD|統一 CD|
|---|---|---|
|旧版|旧版のまま使用|組み合わせない。起動媒体も同時に更新する。|
|新版|旧配置として拒否|同じビルドの組で使用|

|起動のために供給する最小 root|/etc/netcd.cfg|登録結果（物理 CD 1 台）|cdinst の導入元|
|---|---|---|---|
|PPC 統一 CD 上の PPCKERN|収録しない|ATAPI=cd0|起動に使った盤の PPC/|
|PPC の網配信／同じビルドの fd.iso|NETCD=install|登録成功で netcd=cd0、ATAPI=cd1|ホストで install に割り当てた統一 ISO の PPC/|
|同上、仮想登録失敗|同上|ATAPI があれば cd0|物理媒体に PPC/ があれば利用可能|
|PC-98 FD|既存 FD の設定手順|物理または仮想を既存設定で cd0 にする|統一 ISO の PC98/|

- 物理用と網用で異なるのは最小 root の設定。両像とも FD 相当のシェルと導入コマンドを持つ。
- 最小 root の目録を同じテンプレートから派生し、物理用子 make のみ INSTALL_CD_PHYSICAL=1 を渡す。専用 KB_OUT 内で FD テンプレートから宛先 /etc/netcd.cfg の項目を除いた目録を生成し、物理用 ELF の依存にする。
- OS の登録順と mount の流れは共有する。OF の bootpath を cdinst に渡す ABI は不要。
- 対象構成は現行の先頭 ATAPI ドライブ。複数光学ドライブの OF パス照合は今回の受入に含めない。
- 仮想登録成功後のホスト切断は既存の期限付き失敗に従う。途中で別の CD に切り替えない。

## 4. ビルドとサイズ

|所有箇所|入力 → 出力と依存|
|---|---|
|build/image.mk|公開 iso から PC-98 packages と PPC 専用の install-inputs を要求。後者は ARCH=ppc PLATFORM=powermac の子 make へ委譲。|
|build/targets/ppc-powermac.mk|物理用の最小像を専用 KB_OUT・KB_SH_OUT に生成。FD profile の機能集合を再利用し、網用 fd-media と出力を分ける。|
|build/ppc-install-boot.mk|install-inputs は物理用 ELF 2 本と HD_PACKAGES の生成に依存。製品側の子 make で製品 ROOT_MANIFEST と KB_ELF に依存して HD_PACKAGES を生成する。物理用子 make の目録・ELF は渡さない。|
|tools/ppc/install_packages.py|BOOT/MINIMAL の生成・製品組照合を再利用。外側の PLAN.BIN は中間成果物。|
|tools/ppc/boot_media.py|統一盤用の明示モードを追加。従来の平置きモードを使う診断像とは、入力と verify の対象パスを分ける。|
|PPC の公開 iso／deploy-iso|製品構成の公開入口は共通の配布ターゲットへ委譲。診断用の各 IMAGE は既存の private boot.iso を使用。|
|install-fixture|依存先と install.iso のリンク先を統一盤に更新。親から絶対出力パスを渡し、KB_OUT の相対位置を仮定しない。|

- PPC の all が現在 iso を呼ぶ構成では private-iso に付け替え、既存 KB_OUT/boot.iso を生成する。PPC 媒体 CI の all iso も all private-iso に変更し、core は従来の kernel のみとする。製品直起動検査は内部 boot.iso を読む。
- 製品 iso と deploy-iso は ARCH=x86 PLATFORM=pc98 の共通公開入口で images/os32_install.iso を生成・配備する。PC-98 入力は同じ x86/pc98 指定、PPC 入力は ARCH=ppc PLATFORM=powermac の製品指定とし、呼出元の IMAGE・目録・出力の上書きを持ち込まない。install-fixture は同じ公開盤を要求する。公開盤を作る CI ジョブでは build-setup の i386-elf と ppc-setup の PPC 工具を両方供給する。
- 依存方向は「公開 ISO → 両側の入力」。install-inputs は公開 iso や install-fixture を呼ばない。
- 共通レシピが空の一時ツリーに PC98/ と PPC/ を作る。PC98/ は今回 mkpkg が生成した *.PKG を収録。
- PPC/ は表の 4 ファイルを明示コピーする。HD_MEDIA_FILES の丸ごとコピーを廃止するのは統一盤だけ。
- genisoimage 1.1.11 と libfaketime を生成環境に固定し、-hfs -r -part -no-desktop で生成し、-V OS32_INSTALL を付ける。既存の HFS 入口を保つ。
- 配布盤は直接上書きせず、同一ファイルシステム上の一時 ISO を検査後 rename する。
- PC-98 の既存 SOURCE_DATE_EPOCH 契約も適用する。入力日時と ISO/HFS の生成日時を固定し、独立二生成で SHA-256 を比較。
- TZ=UTC・LC_ALL=C、固定順で配置し、ファイルとディレクトリの mtime を SOURCE_DATE_EPOCH に揃える。libfaketime で生成プロセスの時計と stat 時刻を同じ epoch に固定し、ISO 記述子・ディレクトリと HFS volume・catalog の時刻にも適用する。別々のステージングディレクトリから同じ入力と epoch で作り、完成像全体の SHA-256 一致を必須とする。

|現行成果物の実測|バイト数|
|---|---:|
|PC-98 の ISO ／ PKG 合計|17,473,536 ／ 17,091,407|
|PPC fd.iso ／ 製品 boot.iso|2,099,200 ／ 36,741,120|
|PPC の FD LOADER ／ PPCKERN|82,908 ／ 1,499,084|
|PPC の BOOT ／ MINIMAL パッケージ|8,388,712 ／ 6,506,680|

- 現行素材を一度ずつ足した収録ファイル合計は 33,568,791 B（約 32.0 MiB）。製品 boot.iso 全体を足す計算はしない。
- この値に物理用再リンク差、セクタ丸め、ISO/HFS 管理領域が加わる。完成 ISO の長さは段 B で実測する。
- PKG は起動時に RAM root に展開しない。LOADER 配信全長 ≤128 KiB、常駐 <64 KiB と既存の LOAD 窓は別々に検査。

## 5. 段別の受入と変異

|段|実行と合格条件|
|---|---|
|A 共通パス|両機種設定で同一の cdinst 媒体試験を走らせる。mount 新規／既設、BOOT 欠落、分割、一覧、欠品、承認取消を照合。|
|B 盤の生成|ISO の両ディレクトリを列挙し、収録全ファイルを抽出して入力バイト列と照合。HFS カタログも独立に列挙し PPC/LOADER.ELF と PPC/PPCKERN.ELF の綴りと抽出バイト列を各入力と照合。再生成一致と最終サイズを記録。|
|C PowerMac 物理|7400/mac99,via=pmu と 7450/mac99 の各々で、空の 48 MiB IDE HDD と統一盤 1 枚だけを接続。Host Agent、TFTP、-kernel なし。|
|D PowerMac 仮想|統一盤と同じビルドの網用 fd.isoで起動し、Host Agent の install に同じ統一盤を指定。物理側は PKG のない fd.iso。|
|E PC-98|NP21/W で統一盤と同じビルドの起動 FD、空 HDD、統一盤を接続。物理 CD を cd0 にする設定で起動。|
|F 統合|両機種とも導入媒体を外した新規起動で HDD 上の製品シェルと製品ファイルを確認。|

- A は自機種の BOOT だけを削り、他機種には正常な BOOT を残す。診断と HDD 全バイト不変を要求。
- A の PC-98 登録検査では正常な NORMAL 系列を導入して NORMAL2.PKG の末尾ファイルを入力と照合。同じ盤の NORMAL2.PKG のみを破損させ、終了値 1 と試験前後の HDD 全バイト一致を確認。
- B は ppc_media_build とパッケージ検査のルート直下前提を改め、製品直起動の ppc_product_rshell は内部像で継続する。
- B の変異は PPC の PPCKERN を製品版に差し替える。単にファイル名が合うだけでは入力照合を通らない。
- C は §2 の OF コマンドを実行。実際の /chosen/bootpath とローダが open に渡した第 2 段パスを記録し、同じ PPC ディレクトリを指すことを照合。LOADER の入口印、最小 ROOT、cd0 の既知の PKG の順で証跡を採る。
- C は前景端末から cdinst → Minimal → HDD 確認 → 完了。試験制御用に Host Agent を暗黙に起動しない。
- C の変異は PPC/PPCKERN.ELF をルートに移し、LOADER 実行後、第 2 段に達しないことを確かめる。
- C は物理像への NETCD 設定混入を root 目録照合でも検出する。ホスト不在による登録失敗だけで合格にしない。
- D は cd0 の BOPEN/BREAD と cd1 の物理目録を区別してから Minimal を導入する。
- D の変異は alias の ISO を欠品盤に替え、承認前に戻り HDD が不変であることを調べる。
- E は FD シェルの cdinst で Minimal を導入する。別の空 HDD で分割を含む構成を選び、末尾 PKG のファイルまで照合。
- F は QEMU の RESET を待ち、同じ HDD のみで別プロセスを起動。APM/HFS の製品と ext2 root の証跡を確認。
- PC-98 も FD/CD を外して IPL → HDD ローダ → 製品シェルまで確認する。
- 既存 ppc_hdd_install の CPU 別試験は物理・仮想の双方を対象にし、HDD plan、区画、製品組の変異を引き継ぐ。
- tests/registry.toml の ppc_install_media は tests/infra/ppc_install_media.py で fixture の /PPC 目録と製品 PKG 内の製品組を照合。別媒体の変異は install-fixture の新しい絶対パスのリンク元を欠品盤へ替える。tests/support/ppc_hdd_install.py の媒体指定を更新し、ppc_hdd_install_{7400,7450} は C・D、同系列の replace・failure・reinstall は既存回帰、ppc_fd_boot は網用 FD の起動を担当する。
- install_replace の tests/support/fixtures/install_replace/fd_refusal.c は通常ケースを /PC98 配下で構成し、pc98_cdinst.json の既存期待値と照合する。旧配置は別ケースでルートに BOOT.PKG を置き、専用文言・赤・終了値 1 と HDD 不変を確認する。
- 変更した登録検査は最終ソースで通常と --mutate を実行。既存 FD 起動、PC-98 install/cdinst の対象検査も回す。
- 本稿の確認範囲はコード、既存 ISO 目録とサイズ。段 A〜F は実装後の受入で、今回の実行件数は 0。

## 6. 未決

PowerPC の sol の後、本線の sol にも回付する。段 E・F の PC-98 手順は受入案とし、pc98emu の instcmp と FD/CD 実導入の最終合格条件は本線 PM が決める。ユーザー判断を要する未決は 0 件。両機種入り 1 枚を配布し、物理・仮想ともにその盤面を使う。

反論なし。

## 確定 (2026-12-01、sol 第 2 回の条件を PM が反映。§4・§5 の該当の行はこの節が優先)

- §5 install_replace: PC-98 の `pc98_packages()` と `pc98.c` の媒体入力を `/PC98` 配下に更新し、通常欠品は既存の `pc98_cdinst.json` と照合する。旧配置の専用拒否と分割 PKG の正常・破損は PC-98 側に追加する。PPC の `fd_refusal.c` は `/PPC` 配下を使い、承認取消と HDD 全バイト不変を引き続き照合する。
- §4 PPC core: `core` のカーネル専用ビルドは `kernel` を使う。媒体 CI と `ppc_media_build` は `core` を含む対象構成で `all private-iso` を実行し、内部 `boot.iso` の照合と欠落変異を維持する。
- §4 生成と検査の工具: 公開盤を生成する配布・検査ジョブには、両クロス工具と固定版の `genisoimage`・`libfaketime` を供給する。段 B の実行環境には HFS の列挙・抽出工具も供給する。
- ユーザー決定 (2026-12-01): 旧い配置の ISO は新しい cdinst で読ませず断る (「Refused: This installation CD uses the old layout. Use the updated installation CD. Nothing was written.」、赤・終了値 1)。CD と起動媒体は同じビルドの組で使う。
