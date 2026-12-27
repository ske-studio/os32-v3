# PowerMac の仮想 CD 導入と HDD 初回起動

## 1. 導入媒体

[FD 相当の起動環境と仮想 CD](PPC_FD_BOOT_DESIGN.md) を使い、接続した唯一の HDD に製品を入れる。配布物は同じビルドの組を使う。製品と HDD 用 ELF は `os32_build_commit` で照合し、製品 root の目録は先頭の `/` を補って比べる。通常の導入に事前の hdprep は要らない。

## 2. 利用者の手順

1. ホストで製品の配布 ISO を Host Agent の install に割り当てる。接続は起動中も維持する。
2. FD 相当の環境を起動する。ファームウェアの一時指定は §6・§7 の設備手順で扱う。
3. シェルで cdinst を実行する。cd0 が未 mount なら既存の処理が /cd0 に mount する。
4. 表示された構成から選ぶ。1 は Minimal、2 は Normal、3 は Full、0 は取消。
5. パッケージ検査後、表示された HDD、容量、区画と消去範囲を照合する。
6. PC-98 と同じ y/N、既存媒体の再初期化を要する場合は同じ ERASE 入力で確定する。
7. 完了表示を待ち reboot。起動先に導入済み HDD を一度指定する。
8. 製品のシェルで ver と ls。設定とシステムファイルが導入した内容に一致することを確かめる。
## 3. 区画と起動資材

LBA 0〜63 がゼロなら空と扱い、次の配置を作る。後方のデータは保護しない。

|対象|512 B sector での fresh 配置・契約|
|---|---|
|LBA 0|ドライバ記述ブロック。対象容量を反映する。|
|APM #1|LBA 1 から 63 sectors。表のエントリ数・型・範囲を検読する。|
|Apple_HFS #2|LBA 64 から 16,384 sectors。BOOT.HFS が区画をちょうど満たす。|
|Apple_UNIX_SVR2 #3|LBA 16,448 から。min(容量, 2^28) − 16,448 セクタを上限に ext2 の長さを選び、製品が入ることを先に確かめる。|

既存の APM は #2 が 16,384 セクタの Apple_HFS、#3 が使える Apple_UNIX_SVR2 なら番号・開始・長さを保つ。Apple_Free の区画を使うには先に hdprep が必要。異種の表や小さすぎる root を置き換える場合は `ERASE` を求める。読取り失敗、複数台、root 使用中は断る。

[共通手順](../../design/userland/system/inst_hdd.md) で ext2 を整形する。新規・置換時には DDR と APM #1〜#3 を書いて読み戻す。`/hd0` に載せたまま別区画の HFS を書いて検読し、ファイルを配置して同期する。表の復元は行わない。

### HFS と plan

```c
/* struct pm_boot_plan の媒体上の順。各語を BE32 として記入する。 */
boot_partition, root_partition, root_start, root_sectors, root_type
/* fresh 配置の値 */
2, 3, 16448, plan.root_ext2.sectors, 3
```

- PLAN.BIN は 20 B の配布記述子。上記 20 B の導入値とは用途が異なる。install_target.c（validate_source・write_hfs） の検査と符号化を使う。
- BOOT.HFS のルート直下に LOADER.ELF と PRODUCT.ELF を置く。APM は HFS の外に書く。
- HFS へコピーしながら pm_loader_plan と pm_expected_plan の両位置を同じ値に置換する。
- 全 sector を再読し、置換したバイトを含めて照合する。ホストのテンプレートと配布 ISO は再利用できる。

## 4. HDD からの起動

導入直後は以下の HFS 起動。LAN 更新後の ext2 優先と引渡し v2 は [PowerMac の HDD 更新](PPC_HSYNC_DESIGN.md) を参照。

1. OF の device alias を実ディスクに照合する。fresh 配置で hd が対象なら一時指定は `boot hd:2,\LOADER.ELF`。
2. alias が別装置なら同じ構文で実際の device path を使う。再利用配置では実 APM から作った plan の検読済み HFS 番号を使う。
3. LOADER は /chosen/bootpath の block 装置と明示区画を解釈し、記入済み plan の boot_partition と比較する。
4. root 番号、型、開始と長さを検査し、同じ HFS 直下の PRODUCT.ELF を開く。ゼロ plan は FD 用の分岐である。
5. 製品 PT_LOAD を確保し、先頭 +256 の 296 B に handoff を置く。r3 がその番地、r4 が長さ、r5 が OF CI。
6. 製品は pm_expected_plan と引渡しを照合し、OF のパスから物理 unit を決める。
7. APM から hdN の ext2 を解決し / に一度 mount。/hdN の二重 mount がなく、製品の /etc・/sys・/db を読めることを確認する。
8. 初回 ver は製品の起動表示と対象 CPU を示す。ls と既知ファイルの内容で、FD から起動し直した場合を識別する。

## 6. 受入試験と実装順

QEMU は現行 CD の LOADER から開始し。各 CPU が自分の空 HDD 像を持つ。配布 ISO と FD 像は同一ビルドを両 CPU が共有する。

|順|設備・操作|合格の観測|
|---|---|---|
|1|7400/mac99,via=pmu と 7450/mac99 を別々に起動。空の書込み可能な IDE HDD と fd.iso を接続。|OF が FD の LOADER を実行し ver が FD loader。|
|2|仮想 CD の install に製品 ISO を提供。|ホストに BOPEN/BREAD、/cd0/PPC に BOOT.PKG、MINIMAL.PKG、MINIMAL2.PKG。物理 FD 媒体にこの 3 本を入れない。|
|3|QMP の send-key で前景シェルに cdinst＋Return。端末画面の Select [0-3] に構成番号、対象表示と Continue? [y/N] に y。置換ケースは Type ERASE: を待ち Shift＋各文字と Return。|終了成功、同期後に === Installation Complete ===。HDD に APM、HFS、ext2 と製品ファイル。|
|4|reboot を送り、QMP RESET を待ち停止。別 QEMU に同じ raw HDD のみ接続し、CD 固定の引数を外す。|FD、netcd、TFTP、-kernel のどれからも製品を供給できない。|
|5|第2 QEMU の一時 -prom-env boot-device に §4 の HDD パスを渡し OF に自動 boot させる。製品 ELF のシンボルで端末画面を読み、QMP 打鍵で ver・ls を実行。|HDD loader、PRODUCT、hd0 の root、製品 shell。ver の CPU と ls の結果を各 CPU 別に保存。|
|6|製品目録から選んだ /etc のファイルを読み戻す。|導入時の内容一致。二重 mount、FD loader 表示、古い serial 出力による合格を排除。|

置換と再導入では、MBR と空の表、保証範囲外の残存データを扱う。中断は `Mounted /hd0.` の表示後、同期前。新表が書かれたことを確認し、再実行時に既存 APM として導入を完了する。試験機では unit 0 と `/hd0` の二重 mount がないことから root を確認する。

## 7. 実機 G4 の手順

1. 実機で網から第 1・第 2 段の取得成功を確認後、両 CPU で通った LOADER、FD PPCKERN、製品 ISO のハッシュを配信側で照合する。同じ配信ディレクトリに前二者を置く。
2. Host Agent で install にその ISO を指定し、OF telnet に接続する。devalias で搭載 HDD と enet を特定し、既存の起動先を記録する。
3. G4 成功記録にある `boot enet:…` の確定引数をそのまま一時指定する。両 ELF の RRQ と終了をホストで確認する。
4. OF telnet から本体の画面・USB キーボードの前景 CUI に移り、FD シェルの ver、/cd0 のパッケージ一覧を確認する。消去操作は次の 1 か所に集約する。
5. **承認済み HDD への書込み**　cdinst で構成を選び、対象・容量・管理 LBA と HFS・root の消去範囲を手順 2 の搭載 HDD と照合し y と要求された ERASE を入力する。同期後の完了表示と HFS 番号を記録する。
6. reboot 後に既定の OF telnet へ再接続する。対象 alias と番号を使って §4 の boot を一度だけ入力する。
7. ver、ls、/etc の内容と root を記録して終了する。NVRAM の boot-device、boot-file、auto-boot? は更新しない。
