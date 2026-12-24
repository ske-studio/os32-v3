# PowerMac の仮想 CD 導入と HDD 初回起動　詳細設計 r3

> 出所: PowerMac PM 確定設計 DESIGN.final.md（r3、2026-11-30）。
> 状態: **現行 (2026-11-30)** — 段 F の実装・受入基準。末尾の「確定」を優先する。

## 0. 目的地（U49）

ユーザーの言葉「実際は X86 の PC98 と同じようにハードディスクにインストールしてハードディスクから起動するということが最終的な目的地です」。

PM の解釈では、OF から救援環境を起動し、仮想 CD の製品を HDD に導入して、その HDD 単独で製品シェルを使うところまでを受入とする。[FD 基準起動の設計 §0](PPC_FD_BOOT_DESIGN.md#0-目的地とこの設計の位置2026-11-30決定一覧-u49)

## r2→r3 の変更

- P1-1　§3・5・6 で PC-98 install の先行識別を旧位置に残し、表示順・終了値・無書込みを旧版と照合する。
- P1-2　§3・5・6 で COMMIT 失敗時の生存予約を管理側で即時 ABORT し、復旧回数と同一ゲストでの再予約を検査する。
- P2-1　§5・6 に置換 KAPI の末尾追加、版上げ、生成手順と ABI・PC-98 非対応の受入を追加した。

## r1→r2 の変更

- P3-1　§1 に実装済みの呼出経路と未検証の通し受入を区別した。
- P2-1　§1・§6 に外来表と先頭だけゼロの媒体の置換を加えた。
- P1-1　§2 に両機種の固定メニュー、欠品時の応答と入力の対照表を置いた。
- P1-2　§2・§5 で消去範囲を機種から渡し、確認対話を共用する。
- P1-3　§3・§5 で置換専用の追加入口、照合と退避の範囲を決めた。
- P1-4　§3・§6 に予約後の abort、終了時回収、同一ゲスト再導入を定めた。
- P2-2　§3・§5・§6 で install の先行判定を cdinst と揃えた。
- P2-3　§3・§4 に fresh の管理書込み、root 上限と再利用時の plan の出所を明記した。
- P2-4　§3 に FD 像の基準長、圧縮 root と段 C 合流後の二つの上限を加えた。
- P1-5　§6 に前景 CUI の打鍵、reset と HDD 単独の OF 起動を定めた。
- P2-5　§6 に登録先・時間見積と各変異の適用段・診断を定めた。
- P2-6　§7 に段 C の確定引数と実機での前景入力経路を明記した。

2026-11-30。U49、PPC_FD_BOOT_DESIGN §0・§6・§7 F。実装前の設計。
完了条件は、OF で救援環境を起動した利用者が cdinst で導入し、同じ HDD だけで製品シェルを使えること。

## 1. 実物の確認と統合判断

|役目|本線とこの作業木の根拠|
|---|---|
|CD 導入|userland/system/cdinst.c（main） が cd0 を mount、同（main） が BOOT.PKG を検査。選択・確認・展開はこのプログラムにある。|
|FD 導入|docs/design/userland/system/install.md（媒体と写し先） の install はディレクトリからコピーする。今回はパッケージを読む cdinst を呼ぶ。|
|PC-98 の書込み|docs/design/userland/system/inst_hdd.md（順序） の順に ext2、区画表の検読、mount、ローダ、IPL。その後にファイルを配置する。|
|パッケージ|docs/design/userland/system/cdinst.md（事前検査）、docs/design/userland/lib/rt/pkg.md（pkg_first_overflow）。選択した全表と展開先パスを先に検査する。|
|媒体別の境界|sys/platform/powermac/platform_install_layout.h（PLATFORM_BOOT_COUNT） に必須 root ファイルと 2 個の起動資材、同（PLATFORM_BOOT_AFTER_FILES） にファイル配置後の起動書込み指定がある。|
|区画作成|userland/shell/cmd_hdprep.c（cmd_hdprep） は drive・start・len で整形。userland/shell/hdprep_plan.c（hdprep_parse_mb） はサイズ引数、機種別の配置は sys/platform/powermac/install_target.c（hdprep_plan）。|
|対象予約と整形|sys/platform/powermac/install_backend.c（validate） が計画を検査、同（pm_format_register） が媒体 ops を登録、同（format_reserved） が予約範囲で整形を開始する。|
|段3a|docs/decisions/ppc/PPC_ROOT_MOUNT_ALIGN_X86_DESIGN.md（段3a） と tools/ppc/install_packages.py（installer_packages）。HFS にある両 ELF の plan 位置をビルド時に特定する。|
|導入 CD|build/ppc-install-boot.mk（HD_PKG_LIST） と tools/ppc/install_packages.py（installer_packages）。同じビルドから BOOT.PKG と連番の MINIMAL 系列が作れる。|
|起動|sys/platform/powermac/of_loader.c（select_file） のゼロ plan は PPCKERN、同（select_file） の HDD は PRODUCT。|
|現行受入|tests/system/ppc_fd_boot.py（exercise） は FD 表示を確認、同（verify） は marker と big.bin の ISO、同（verify） は両 CPU。|

POLICY_DEV §1 の判断は次の 3 点。

1. PC-98 に導入の対話・pkg・対象検査・ext2 がある。PowerMac にも同じ入口をビルドする規則がある。
2. cdinst、inst_hdd、pkg と formatter を共用する。OF のパス、APM、HFS と raw unit の照合だけを PowerMac 側が受け持つ。
3. FD 設計 §3 の仮想 CD、§4 の HDD handoff、段3a の媒体形式を接続する。初期 root を使用中に差し替える段は設けない。

設計記述・受入条件と実物の食い違いは次の 5 件。以下の番号を試験でも用いる。

|番号|差と処置|
|---|---|
|1|inst_hdd.md（導入契約） は PowerMac 実装を将来形で記すが、同（PowerMac の導入媒体と完了条件） は導入契約を記載。cdinst.c（main・install_packages） から install_target.c（platform_install_target・platform_install_package_boot） の対象準備・HFS 配備へ到達する実装はある。実導入から HDD 単独起動までの通し受入は未検証。|
|2|FD 用テンプレート単体は 4 項目だが、生成目録には導入コマンドがある。build/ppc-fd-root.json（FD 目録）、build/targets/ppc-powermac.mk（ROOT_MANIFEST）。重複収録を避ける。|
|3|U49 は現在のディスク全体の使用を認めるが、install_target.c（inspect_map・inspect） と install_backend.c（validate） は外来表を拒否し、空の判定は DDR と表 (LBA 0〜63) だけで行う。表の外の残存データは保護しない。|
|4|U49 の終点は HDD 単独起動。ppc_fd_boot.py（exercise・verify） の受入は仮想 CD の読取りと FD 再起動まで。別の登録試験で実導入する。|
|5|G4 の入口は網から第 2 像を読む。of_loader.c（select_file） は network を拒否する。この作業木で実機試験を通すには確定設計の段 C の合流が必要。|

## 2. 利用者の手順

1. ホストで製品の配布 ISO を Host Agent の install に割り当てる。接続は起動中も維持する。
2. FD 相当の環境を起動する。ファームウェアの一時指定は §6・§7 の設備手順で扱う。
3. シェルで cdinst を実行する。cd0 が未 mount なら既存の処理が /cd0 に mount する。
4. 表示された構成から選ぶ。今回の配布組では 1 を入力する。
5. パッケージ検査後、表示された HDD、容量、区画と消去範囲を照合する。
6. PC-98 と同じ y/N、既存媒体の再初期化を要する場合は同じ ERASE 入力で確定する。
7. 完了表示を待ち reboot。起動先に導入済み HDD を一度指定する。
8. 製品のシェルで ver と ls。設定とシステムファイルが導入した内容に一致することを確かめる。

利用者に hdprep の先行実行、手動 mkfs、HFS コピー、機種別コマンドを要求しない。
|操作|PC-98|PowerMac|
|---|---|---|
|構成の表示・入力|1 Minimal、2 Normal、3 Full、0 Cancel|同じ番号、説明、順序。両機種とも cdinst.c（main） の全文を使う。|
|0／選択構成の欠品|取消／不足名を列挙してエラー終了。書込みなし。|同じ表示・終了状態。2・3 も常に表示する。|
|対象と範囲|既存の対象表示。置換時は LBA 0 and 1。|unit・容量、置換時の LBA 0–3、上書きする HFS・ext2 範囲と旧区画廃棄を確定前に表示。|
|確認・拒否|Continue? [y/N]、置換時のみ ERASE。誤入力は Not erased. Nothing was written.|同じプロンプト、行末処理、取消文言。拒否は無書込み。|

ディレクトリ導入の install と一時領域を作る hdprep はそれぞれ現在の用途を維持する。

## 3. 部品の境目と媒体の大きさ

### コマンドから媒体へ

既存の代表的な呼出し形を示す。KernelAPI の呼出しは既存の CUI 認可を通す。

```c
int platform_install_target(KernelAPI *api, InstTarget *t);
int hdprep_plan(const HdprepGeom *g, unsigned long mb, HdprepPlan *out);
int platform_install_partition(KernelAPI *api, const InstTarget *t);
/* userland/shell/cmd_hdprep.c と同じ raw 座標 */
rc = api->ext2_format_at(p.drive, p.start, p.len);
```

- cdinst が選択と対話を所有する。pkg_parse で全エントリの型・長さ・パスと必要容量を確認する。
- /hd0 を付けたパスの最大長、分割パッケージの順序、後勝ちの最終サイズを展開前に確定する。
- BOOT.PKG の /boot/boot.hfs と /boot/plan.bin は無圧縮。HFS 全体の読取り、長さ、CRC、plan 位置を確認前に検査する。
- MINIMAL.PKG は対応する製品 ROOT.ISO のファイルと辞書を収録する。FD の shell や設定が製品を上書きしないよう製品目録から生成する。
- MINIMAL 系列の末尾に、docs/manpages/*.1 から製品 ROOT.ISO にある分を除いた説明書を、名前順に /usr/man に収録する。cdinst は MINIMAL 系列を連番の順に全部処理する。
- 固定メニューの後に選択構成の欠品を検査する。製品の build ID・目録・各資材のハッシュをホスト試験で一組として照合する。
- inst_hdd は対象検査、確認、予約、整形・区画表、mount の順を所有する。協調切替中も所有者と raw unit を予約に結ぶ。
- pkg_extract の展開後、必須の /sys/shell.bin と /sys/unicode.bin を製品目録と照合する。必須ファイルの短い読書きは失敗。
- 検読後に platform_install_package_boot を呼ぶ。同期成功と予約の正常終了を経て完了を出す。

### 区画と全体再初期化

|対象|512 B sector での fresh 配置・契約|
|---|---|
|LBA 0|ドライバ記述ブロック。対象容量を反映する。|
|APM #1|LBA 1 から 63 sectors。表のエントリ数・型・範囲を検読する。|
|Apple_HFS #2|LBA 64 から 16,384 sectors。BOOT.HFS が区画をちょうど満たす。|
|Apple_UNIX_SVR2 #3|LBA 16,448 から。min(容量, 2^28) − 16,448 セクタを上限に ext2 の長さを選び、製品が入ることを先に確かめる。|
|残容量|U49 の全体使用は旧区画の廃棄を許す。root の既定サイズと HDPREP の引数範囲は既存規則を用いる。|

- 諸元の出典は sys/platform/powermac/install_apm.h（PM_HFS_SECTORS）、install_target.c（hdprep_plan）。全体再初期化は新表で旧配置を置換する操作で、全 sector のゼロ埋めは不要。
- 空媒体、再利用可能な OS32 表は既存経路。異種・既存表を置換する場合だけ PC-98 と同じ分類・確認経路へ渡す。
- D2 の対象準備は二段に分ける。install は file_buf 確保成功直後（旧 install.c（main））に共通関数 int inst_hdd_identify(KernelAPI *api) を呼ぶ。これは platform_install_identify(api) の戻り値をそのまま返す。PC-98 は従来関数を使い、初期化表示 → ide_init → hd0 存在確認 → IDENTIFY → モデル・容量表示の順。失敗はその場で旧 goto end に戻る。成功時のみ precheck_media → 機種別媒体検査（該当時）→ measure_need → inst_hdd_check → inst_hdd_check_media → 対象表示・確認へ進む。後段の共通 inst_hdd_check は幾何・区画・mount を判定し、先行識別を繰り返さない。cdinst は従来の選択・媒体検査位置と後段の対象判定を使う。
- KAPI 末尾に install_begin_replace(const InstallPlanV1 *plan, u32 *handle) を 1 枠追加する。入口が意図を表し、版 1・固定長・予約語全ゼロ、既存番号と通常 begin の検証は維持する。hdprep は常に通常 begin。PC-98 の導入も既存経路のみで、新入口は未対応を返す。
- inspect は読取りのみ。唯一の未使用の対象で読取りに成功し、OS32 配置を再利用できず、外来表か表領域の残存データを認めた場合、または OS32 の 3 項目だけで root が新規計画より小さい場合に限り erase_needed を立てる。I/O エラーを残存データと区別する。ERASE 成功後だけ置換入口へ渡す。
- 置換計画は fresh 配置、raw unit、容量、512 B、serial_crc、original_table_sectors=4、LBA 0–3 の順の連結 CRC を持つ。予約下で同一性・CRC・使用状況・配置を再検査し、管理側が同じ 4 sector の旧内容を退避してから書込みを許す。旧表の件数に依存しない。通常 begin の 2 sector 計画には従来の blank_media 判定を残す。
- 内部の予約と medium の承認処理に置換区分を渡し、再試行の一致条件にも含める。置換時は fresh の許容内容と変更 LBA 0–3 を生成する。通常の再利用は読み取った APM の番号・開始・長さから plan を作る。

- 予約後に承認された root の drive/start/len の完全一致を確認し、本線 ext2_format_at と PPC medium ops に渡す。
- APM 書込み・検読・再認識後は hd0 の view が開始位置を一度加算する。ext2 の本体に endian 別の formatter を作らない。
- 予約取得後の整形・表検読・mount・展開・HFS 検読・同期の各失敗は両入口から機種の inst_hdd_incomplete へ集約し、生きた handle を一度だけ install_end(ABORT) に渡す。管理側の install_end(handle, COMMIT) は inspect(handle, 1) 成功なら 0。失敗なら同じ所有者・handle を lookup し直す。予約が残る場合だけ、その場で ABORT と同じ restore(r) を一度呼ぶ。復旧成功なら元の COMMIT エラー、復旧失敗なら復旧エラーを返す。予約消費済みなら inspect のエラーをそのまま返す。errno で生存を推定しない。これにより pm_hdprep_finish は同期的な終了処理から戻ってから handle をクリアし、失敗を報告する。呼出側からの二重 ABORT は不要。所有者終了時は install_reclaim_owner が回収する。管理側は view を破棄して媒体を再照合し、表変更時に退避 sector を復元・同期・検読する。成功は RAW_ONLY、復旧失敗は RECOVERING に隔離して既存再試行へ渡す。整形済みの旧データの復旧は保証できない。
- 中断後の再導入では対象と表を読み直して再確認する。読取失敗、対象曖昧、root 使用中は置換の候補にしない。

### HFS と plan

```c
/* struct pm_boot_plan の媒体上の順。各語を BE32 として記入する。 */
boot_partition, root_partition, root_start, root_sectors, root_type
/* fresh 配置の値 */
2, 3, 16448, plan.root_ext2.sectors, 3
```

- PLAN.BIN は 20 B の配布記述子。上記 20 B の導入値とは用途が異なる。install_target.c（validate_source・platform_install_package_boot） の検査と符号化を使う。
- BOOT.HFS のルート直下に LOADER.ELF と PRODUCT.ELF を置く。APM は HFS の外に書く。
- 予約済み HFS へコピーしながら pm_loader_plan と pm_expected_plan の両位置を同じ値に置換する。
- 全 sector を再読し、置換したバイトを含めて照合する。ホストのテンプレートと配布 ISO は再利用できる。

### FD の収録差分

|配信物|この作業木の基準|段 F の増分と測定|
|---|---:|---|
|LOADER.ELF|74,908 B|導入処理の追加 0 B。128 KiB まで 56,164 B。段 C 合流後の全長で再判定。|
|FD PPCKERN.ELF|1,339,176 B|インストーラを新規収録する増分は 0 B。共通コマンドやカーネルの改修差は再リンク後に測る。|
|FD root.iso／fd.iso|696,320 B／1,906,688 B|再リンク後に圧縮 root 長、PHDR と頁丸め後の予約地図を実像で照合。段 C 合流後は LOADER の配信全長 ≤128 KiB、常駐量 <64 KiB を個別判定。|
|/sbin/cdinst.bin|83,040 B|生成済み目録に収録済み。圧縮前のファイル長。|
|/sbin/install.bin|91,232 B|同じ目録に収録済み。既存のディレクトリ入口。|
|BOOT.HFS・製品パッケージ|FD への追加 0 B|外部 ISO に置き、HFS は sector 単位で読み出す。|

測定元は build/out/ppc-powermac-fd の実ファイルと root-manifest.json（FD 目録）。
実装時は同じ構成で前後の stat、sha256、PHDR、root 目録を記録し、fd.iso から抽出したものと一致させる。

## 4. HDD からの起動

導入直後は以下の HFS 起動。LAN 更新後の ext2 優先と引渡し v2 は [PowerMac の HDD 更新](PPC_HSYNC_DESIGN.md) を参照。

1. OF の device alias を実ディスクに照合する。fresh 配置で hd が対象なら一時指定は `boot hd:2,\LOADER.ELF`。
2. alias が別装置なら同じ構文で実際の device path を使う。再利用配置では実 APM から作った plan の検読済み HFS 番号を使う。
3. LOADER は /chosen/bootpath の block 装置と明示区画を解釈し、記入済み plan の boot_partition と比較する。
4. root 番号、型、開始と長さを検査し、同じ HFS 直下の PRODUCT.ELF を開く。ゼロ plan は FD 用の分岐である。
5. 製品 PT_LOAD を確保し、先頭 +256 の 296 B に handoff を置く。r3 がその番地、r4 が長さ、r5 が OF CI。
6. 製品は独立の pm_expected_plan、受渡し plan、起動ディスクの実 APM を照合して hd0 を登録する。
7. hd0/ext2 を / に一度 mount。/hd0 の二重 mount がなく、製品の /etc・/sys・/db を読めることを確認する。
8. 初回 ver は製品の起動表示と対象 CPU を示す。ls と既知ファイルの内容で、FD から起動し直した場合を識別する。

## 5. ファイルごとの変更一覧

|ファイル|担当する機能と差分|
|---|---|
|userland/system/cdinst.c|既存の選択・確認・展開。置換可能という分類を既存の ERASE 対話へ渡す。|
|userland/system/inst_hdd.c|消去範囲の文字列を対象記述から受け、y/N・ERASE・取消は共用。PC-98 側は現行の LBA 0 and 1 を渡す。拒否時の戻りと無書込みを保持する。|
|sys/platform/powermac/platform_install_layout.h|対象構造体に置換意図と照合用情報を持たせる。|
|sys/platform/powermac/install_target.c|対象を判別し、通常と全体置換の計画を選ぶ。既存の HFS 配備を再利用する。|
|sys/platform/powermac/install_backend.c|置換計画の予約、退避、許容 APM の検証を既存の管理処理へ結ぶ。|
|tools/ppc/install_packages.py|製品目録から配布組を作る現行生成点。資材欠損・異なる組の検査をここに対応させる。|
|build/ppc-install-boot.mk|生成済み製品 ISO を netcd 用 fixture に引き渡す依存元。|
|tests/system/ppc_hdd_install_{7400,7450}.py、tests/support/ppc_hdd_install.py|両 CPU の実導入、二度目の OF 起動、証跡収集。|
|userland/system/install.c、inst_hdd.[ch]、両機種の対象準備|旧 identify 呼出だけを §3 の薄い共通関数に差し替える。機種別の識別・表示と後段の検査位置を維持。|
|sys/kern/dev/install_management.c、install_medium 契約|通常と置換で検証・予約・退避・回収を共用。置換意図を medium に渡し、PC-98 は予約・書込み前に OS32_ERR_NOSYS。COMMIT は §3 の生存確認と即時復旧までを担当する。|
|sdk/kapi.json、sdk/include/os32/os32_kapi_shared.h、生成物|[ABI]・os32-kapi-add に従い api の末尾に install_begin_replace を追加。install_begin と同じ ret・args、in の plan は sizeof(InstallPlanV1)、out の handle は sizeof(u32)。既存スロット・構造体を維持し、JSON version と KAPI_VERSION を同時に 1 上げる。python3 sdk/gen_kapi.py と python3 sdk/kapi_rust_gen.py を順に実行し、git diff --stat と生成差分で C・Rust・スロット・関数表・ラッパーを確認する。|
|docs/KAPI_SPEC.md、build/app.conf、該当する指紋試験|オフセット表と新入口を使うプログラムの要求版を更新し、ROLES §4-3 の該当指紋をレビューする。make clean → make all、API 試験、python3 -B -m tests.infra.ci lint を実施。apps/game は H-7 再開決定後に make external。|
|tests/support/ppc_vm.py|CD 入口の既定を維持し、HDD 単独の OF 起動引数を選べるようにする。|
|tests/registry.toml|CPU ごとの ppc_hdd_install を system 検査に登録し、起動用 fixture、変異、時間枠を結ぶ。|

pkg.c、ext2 の媒体共通本体、OF の HDD 分岐、product_media.py は既存契約を試験する。
置換入口の追加は sdk/kapi.json を正本に追記・再生成し、clean → all と旧版の回帰を同段で行う。

## 6. 受入試験と実装順

QEMU は現行 CD の LOADER から開始し、段 C に依存しない。各 CPU が自分の空 HDD 像を持つ。配布 ISO と FD 像は同一ビルドを両 CPU が共有する。

|順|設備・操作|合格の観測|
|---|---|---|
|1|7400/mac99,via=pmu と 7450/mac99 を別々に起動。空の書込み可能な IDE HDD と fd.iso を接続。|OF が FD の LOADER を実行し ver が FD loader。|
|2|仮想 CD の install に製品 ISO を提供。|ホストに BOPEN/BREAD、/cd0/PPC に BOOT.PKG、MINIMAL.PKG、MINIMAL2.PKG。物理 FD 媒体にこの 3 本を入れない。|
|3|QMP の send-key で前景シェルに cdinst＋Return。端末画面の Select [0-3] に 1、対象表示と Continue? [y/N] に y。置換ケースは Type ERASE: を待ち Shift＋各文字と Return。|終了成功、同期後に === Installation Complete ===。HDD に APM、HFS、ext2 と製品ファイル。|
|4|reboot を送り、QMP RESET を待ち停止。別 QEMU に同じ raw HDD のみ接続し、CD 固定の引数を外す。|FD、netcd、TFTP、-kernel のどれからも製品を供給できない。|
|5|第2 QEMU の一時 -prom-env boot-device に §4 の HDD パスを渡し OF に自動 boot させる。製品 ELF のシンボルで端末画面を読み、QMP 打鍵で ver・ls を実行。|HDD loader、PRODUCT、hd0 の root、製品 shell。ver の CPU と ls の結果を各 CPU 別に保存。|
|6|製品目録から選んだ /etc のファイルを読み戻す。|導入時の内容一致。二重 mount、FD loader 表示、古い serial 出力による合格を排除。|

- 登録は powermac の CPU 別に分け、各 CPU で空の 48 MiB HDD への実導入と HDD 単独起動を確認する。7400 の LOADER・製品 plan の変異は RESET 済みの導入像を毎回コピーして照合・起動する。7450 の開始 LBA の変異は製品を再ビルドして空 HDD から導入する。ppc_seconds は7400 が 750 秒、7450 が 600 秒。PM の手元の実測は、7400 が正常 429 秒＋変異 306 秒、7450 が正常 324 秒＋変異 264 秒。
- 7450 の置換・再導入はppc_hdd_install_replace と ppc_hdd_install_reinstall に分ける。置換では MBR 付きと後方データのみの 2 像にそれぞれ ERASE で導入する。別の後方データ付き像では ext2 を作ってマウントしたところで QEMU を止め、同じ HDD を FD から再導入する。どちらも RESET 後は HDD 単独で手順 5・6 を照合する。両方で LBA 0 の 512 バイトを fresh の DDR と照合する。正常＋変異の見込みは置換 740 秒、再導入 380 秒で、PM が測る。
- 起動境界ごとに serial の読出し開始位置を保存する。失敗時は CPU、段、最後のコマンド、OF 出力、媒体ハッシュを残す。
- ホスト側の像検査は整数 sector 座標で APM と両 plan を独立に読む。ゲストの成功表示だけを判定に使わない。
- 別ケースでG4 搭載 HDD を想定した外来表付き像と、LBA 0/1 がゼロで後方にデータのある使い捨て像を使い、確認拒否時は像の全バイト一致、承認時は製品起動まで確かめる。
- ppc_hdd_install_failure (7450、正常＋変異の見込み 820 秒) は blkdebug で HFS の LBA 67 の書込みを 1 回失敗させ、完了表示なし、旧管理 sector の一致と復旧完了、障害を解除した同一ゲストで再確認後の再導入成功を確認する。

- install 用の比較検査は 1 本。両機種で同じ媒体状態を両入口へ渡し、対象・容量・消去分類、読取不能時の先行拒否、取消時の無書込みを比較する。
- PC-98 install は同じ入力・媒体像で旧版の端末出力全体（属性・順序を含む）と終了値を照合する。hd0 不在＋導入元不良では初期化表示の次に hd0 不在、IDENTIFY 失敗＋導入元不良では識別エラーで終了（ともに 1、媒体検査なし）。識別成功＋導入元不良ではモデル・容量の後に媒体診断、終了 1。正常導入と y/N・ERASE 取消は旧表示・終了 0、失敗・取消では像が不変。
- PC-98 cdinst も HDD 不在・識別失敗・媒体不良・通常取消・ERASE 取消・成功の各ケースで旧版の属性付き全文と終了値を照合する。cdinst は先にパッケージを検査するため、HDD 拒否のケースでは正常な CD を渡す。
- 管理試験は表変更後に COMMIT を状態不一致と処理中 I/O で個別に早期失敗させる。owner 終了前に restore が各 1 回、旧 handle が無効、完了表示なしを確認。I/O が残れば RECOVERING で新予約を拒否し、I/O 解放後に既存再試行で復旧する。inspect 内の検読失敗で復旧済みのケースも restore は 1 回。各ケースで復旧後の LBA 0–3 が退避値に一致し、同一ゲストで再予約・導入できること。
- kapi_abi で基点からの既存スロット互換、kapi_sync で版・生成物の一致を検査する。hdprep_pc98 は配置・I/O、hdprep_default は PowerMac の対象選択拒否を引き続き検査。別途 PC-98 で有効な plan と出力領域を使い生成ラッパー経由で新入口を呼び、OS32_ERR_NOSYS、予約なし、呼出前後の媒体全バイト一致を確認する。

|単独変異と適用段|赤になる観測|
|---|---|
|起動前の fixture で install alias に marker ISO を割り当てる|BOOT.PKG 事前検査失敗、空 HDD は不変。|
|パッケージ生成前に別ビルドの PRODUCT を混ぜる|生成時の HFS 内 ELF 照合または製品目録とハッシュの比較で不一致。|
|導入後の HFS で LOADER 側の boot_partition を変更|OF の区画照合で停止し、PRODUCT に到達しない。|
|導入後の HFS で製品側の root 番号だけを変更|HDD root partition number mismatch、shell に達しない。|
|製品ビルド前に hd0 の view に開始 LBA を二度加算|ext2 mount または既知製品ファイルの照合で失敗。|
|FD ビルド前に置換確認を飛ばす|拒否ケースで sector 差分、または確認前の書込み記録。|

|段（各半日〜1日）|完了条件・並列の可否|
|---|---|
|F1 資材|配布組・FD 目録・サイズ照合。F2、F3 の fixture 準備と並行可。|
|F2 全体置換|既存表→確認→予約の接続。拒否・復旧・PC-98 の確認順回帰。|
|F3 空 HDD 導入|F1 後、既存 cdinst で実導入。外来表の試験のみ F2 待ち。|
|F4 HDD 単独|F3 の実ディスクを引き継ぎ両 CPU、通常・変異を登録検査で通す。|
|F5 G4|F2・F4 と網の段 C の合流後に §7 を一度実施。|

変更した登録検査を通常と --mutate で実行する。既存 FD 起動・PC-98 導入・ext2 と層検査も変更後に実行する。

## 7. 実機 G4 の手順

1. 段 C の実機で網から第 1・第 2 段の取得成功を確認後、両 CPU で通った LOADER、FD PPCKERN、製品 ISO のハッシュを配信側で照合する。段 C の同じディレクトリに前二者を置く。
2. Host Agent で install にその ISO を指定し、OF telnet に接続する。devalias で搭載 HDD と enet を特定し、既存の起動先を記録する。
3. 段 C の G4 成功記録にある `boot enet:…` の確定引数をそのまま一時指定する。両 ELF の RRQ と終了をホストで確認する。
4. OF telnet から本体の画面・USB キーボードの前景 CUI に移り、FD シェルの ver、/cd0 のパッケージ一覧を確認する。消去操作は次の 1 か所に集約する。
5. **承認済み HDD への書込み**　cdinst で構成を選び、対象・容量・管理 LBA と HFS・root の消去範囲を手順 2 の搭載 HDD と照合し y と要求された ERASE を入力する。同期後の完了表示と HFS 番号を記録する。
6. reboot 後に既定の OF telnet へ再接続する。対象 alias と番号を使って §4 の boot を一度だけ入力する。
7. ver、ls、/etc の内容と root を記録して終了する。NVRAM の boot-device、boot-file、auto-boot? は更新しない。

## 8. 未決

ユーザー判断は 0 件。搭載 HDD の全体使用、NVRAM の維持、一時 boot は確定済み。両 CPU の先行受入は本設計の受入条件とする。
本稿は設計のみ。QEMU・実機への導入と段 F 実装後のサイズ測定は実装段の証跡とする。

反論 0 件。

## 確定 (2026-11-30、sol 第 3 回の条件を PM が反映。§6 の受入の文言はこの節が優先)

- P1-1 (§6 の PC-98 install): 「正常導入と y/N・ERASE 取消は旧版と同じ表示・終了値 0。上記の先行検査失敗と確認取消では HDD 像が不変であることを確認する。」(整形後のディレクトリ作成失敗で媒体に変更が残るのは旧版と同じで、不変の対象にしない)
- P1-2 (§6 の COMMIT 失敗): 「各失敗で、COMMIT が返るまでの `restore` 呼出が計 1 回、旧 handle が無効、完了表示なしを確認する。」「処理中 I/O のケースは `RECOVERING` で新予約を拒否し、I/O 解放後は既存の再試行で復旧する。」

## F1 の取り込みで PM が決めたこと (2026-11-30)

- 製品と HDD 側の ELF の結び付けは `os32_build_commit` の一致で足りるとする。同じ HEAD の未コミットの作業木で HDD 側のコードだけを変えた 2 つのビルドは同じ `<SHA>-dirty` になり区別できないが、配布物は CI の同じ回の 1 回のビルドから作るので起こらない (sol の F1 第 2 回 P2、シングルタスク・単一ビルドの前提で追わない)。
- 製品 root の目録の照合は、mkroot_image.py と同じく先頭の `/` を補って比べる (sol の F1 第 2 回 P3)。

## F3・F4 の取り込みで PM が決めたこと (2026-11-30)

- `/` のマウント元が hd0 の区画であることは、試験で直接は観測しない。製品のシェルには `/` のマウント元を表示するコマンドが無く、HDD 起動の root は sys/platform/powermac/root_boot.c の pm_root_boot で `vfs_mount("/", pm_partition_name(pm_root_unit), "ext2")` の 1 か所だけが決める。試験は pm_root_unit が 0 であることと `/hd0` が二重に mount されていないことで足りるとする (sol の F3 第 1 回 P2、観測のためのコマンドは足さない)。
