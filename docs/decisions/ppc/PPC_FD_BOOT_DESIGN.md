# PowerMac の FD 基準起動とホスト仮想 CD（U46、df2f6f9d1）

## 0. 目的地とこの設計の位置（2026-11-30、決定一覧 U49）

ユーザーの言葉（2026-11-30）:
- 「実際は X86 の PC98 と同じようにハードディスクにインストールしてハードディスクから起動するということが最終的な目的地です」
- 「PowerPC で追加される機能としてはオープンファームウェア経由でのインストールが増えるという状況になるべきであります」
- 「現在の状況はテルネットからカーネルがシェルをブートするということを確認するためだけのことをやっています」「経過措置としてのテルネット経由です」

同日のユーザーの選択（PowerPC PM の問いへの回答）: 受入の終点を「OF 経由で起動 → 仮想 CD からインストーラ → HDD に入れる → HDD から起動」に置き直す。OF の load の上限の観測はやめる。G4 にいま付いている HDD 全体に入れてよく、NVRAM の起動先は変えず、HDD からの起動は OF の telnet から 1 回だけの boot の命令で試す。

PM の解釈:
- この設計が受け持つのは目的地の前半、つまり PC-98 の FD 起動と同じ役目（最小の構成で上がり、そこから HDD に入れる）。OF が読む小さい第 1 段（LOADER.ELF）は、OF の読み込みの大きさに縛られないための手段。
- rshell の ver・ls・reboot は、カーネルがシェルまで上がったことを確かめる道具。関門でも製品の機能でもない。
- OF の telnet は、実機で媒体を試すための経過措置。
- 段 A・B・D・E（入口のローダ、FD 相当の像、仮想 CD、QEMU の CD 入口の検査）は手段としてそのまま使う。残りは、網から第 2 段を読む方式（段 C）と、インストーラ → HDD → HDD 起動の段（§6 の「目的地」の行）。
- やめたこと: OF の load の上限を測ること（1.2 MB・1.5 MB の試しの像、直接最小像の採否）。実機の G4 で確かめるのは、網の起動で第 1 段が読まれて入口に達するかと、§4 の受信域の地図だけ。


## r1→r2 の変更

- §1①　転送長と内容一致を別に測る。
- §1②　CD の入口と同梱物を別々に検査する。
- §1③　OF の network load と自前 TFTP を、網の起動で第 1 段が読めるかの確認で選ぶ。
- §1④　埋込み root と起動後の FD 読出しの対応を明示する。
- §1⑤　Host Agent・QEMU の SFS に ISO を渡す。
- §2　SQLite/FEP を外した FD 相当の第 2 段の全長を段 A で測る（OF に直接読ませる案は 2026-11-30 に採らないと決めた）。
- §3　CD 起動を先行し、自前転送の欠落・再送を試す。
- §4　VA→PA、available、一時域解放を引渡し条件に加える。
- §4　入口スタブで OF 復帰を保証し、引渡しの変異を加える。
- §5　ATAPI の固定 cd0 を直し、子 mount を最後にする。
- §5　FD プロファイルをサービス公開と ver に共用する。
- §6–7　製品の直起動を保存し、FD 相当経路と実機の ISO 読出しを独立に検査する。

**入口の形**　OF → 小型 LOADER.ELF → FD 相当の PPCKERN.ELF（カーネル＋最小 RAM root）→ シェル。インストール元の配布物は起動後に既存の netcd（ホストの ISO を仮想 CD として mount）で読み、PC-98 の CD 導入と同じ手順で HDD に入れる（§0）。CD の入口を先に作ったのは QEMU で確かめられるため。rshell の往復は起動の確認の道具。

## 1. 実物と統合判断

|依頼の前提から補正する点（5件）|実物と設計への帰結|
|---|---|
|1 MiB が既知の境界|調査票 RESEARCH.md:15,25。成功像も 1,086,088 B。失敗像 1,888,908 B は転送長一致後に OF が拒否。Adler-32 はホストと OF で異なり、内容一致は未確認。原因・閾値の特定を待たず、小さい配信予算を設ける。|
|CD にあるローダをそのまま CD の入口にできる|PPC_ROOT_MOUNT_ALIGN_X86_DESIGN.md「段3a の資材形式」、sys/platform/powermac/of_loader.c の powermac_boot。現 CD 入口は PPCKERN、LOADER は導入時の区画番号と PRODUCT の LOAD＋NOTE を要求する。|
|OF の網の read がファイルの続きを返す|NetBSD macppc/stand/ofwboot/netif_of.c:166,197。単位は Ethernet フレーム。第2 RRQ の所有者は §3 の方式に従う。|
|FD ローダが全モジュールを先読みする|boot/loader_fat_new.asm の loader_start は VMKRNL.LZ4 を読む。FD 上の救援環境は build/image.mk の FDD_IMAGE_ARGS、build/packages.yaml の fd の別ファイル。|
|仮想 CD を使うには PowerMac に SFS 網層を移植する必要がある|sys/platform/powermac/hostfs_boot.c の pm_hostfs_boot は既に persistent client を開始。sys/dev/block/netcd.c の netcd_clock・netcd_register が要るのはこの client と空いた cd0。ホスト側 SfsLink の空の ImageStore にも ISO を設定する。|

- POLICY_DEV §1 の役目判定：PC-98 IPL と OF は入口、FD ローダと LOADER は検証・配置・制御移譲を担う。既存 HDD ローダを拡張し、別系列の PPC ローダを増やさない。
- 共通化判定：OF client と FAT12/リアルモードは HAL 初期化前。役目と失敗の意味を共有し、実行コードは各起動環境に置く。起動後は SFS・Device・ISO9660 を共用する。
- 計画整合：目的地は HDD に入れて HDD から起動（§0）。U46 の小さな入口と FD 相当の像はその手段。U41・U45 の rshell の往復と reboot は、G4 に入れる像を QEMU・CI で確かめる最低の条件として残し、実機の上では確認の道具とする。段3a の HFS 資材・区画引渡しを保存し、インストール先の HDD の形式に使う。

## 2. OF が読む像

|候補|大きさ・依存|判断|
|---|---|---|
|最小 OS＋LAN＋root を OF が直接ロード → netcd|網のローダが不要。ただし既知の成功像だけで 1 MiB 超。最小 OS を組み直した場合の 現行 2 LOAD の ELF 全長・直起動・reboot の成立は未測定。|採らない（2026-11-30。OF の読み込みの大きさを測らず、小さい第 1 段で避けるため）。|
|既存 LOADER → 最小 OS → netcd|現 LOADER 70,864 B。自前転送なら OS 全長分の受信域は不要。後段の大容量取得は既存方式。|CD で先行検証。CD・網は同一バイト列。HDD は同一リンク成果の plan 欄だけを導入時にパッチ。|

- ELF32 BE/EM_PPC/ET_EXEC。sys/arch/ppc/boot.ld の PHDRS・SECTIONS の単一 PT_LOAD と既存 OF NOTE を保存。0x20000 起点、BSS と 8 KiB スタック込みの常駐量 <64 KiB。配信ファイル全長 ≤128 KiB（余裕 60,208 B）。フレームバッファは静的に取り、スタック使用量をリンク時予算と別に確認する。
- G4 3.4f1 の load-base を別機の値から推定しない。配信前に実機の load-base、連続空き領域、仮想→物理対応を採取し、受信域とローダの全 memsz が非交差、受信域に全ファイルが入ることを確認。これは入口実行前の条件。
- /chosen/bootpath を長さ付きで取得。device spec と引数を分離し alias 解決後の device_type を参照。network なら網、block ならインストーラ記入済みの有効な plan と一致する区画のみ HDD、それ以外の未記入テンプレートは CD の PPCKERN を選ぶ。壊れた plan は拒否。CD は OF の装置・区画・親ディレクトリを保存して末尾名を置換。

## 3. 媒体と FD の対応

|役目|PC-98 FD|PowerMac で読むもの・時期|
|---|---|---|
|入口|IPL → LOADER.BIN|OF が LOADER.ELF のみ取得。|
|カーネル|FAT12 の VMKRNL.LZ4|ローダが同じディレクトリの PPCKERN.ELF を取得。最小構成で既存 root_pair 形式に仕上げる。|
|自立する root|BOOT＋MINIMAL から fd.exclude を除き fd.only を追加（mkpkg --fd-args）|第2像の小型 ISO にシェル、ver/ls、起動設定、ISO9660、GMAC、SFS/link、rshell/reboot の依存を同梱またはカーネルにリンク。起動後の FD 読出しを埋込み root が代替し、物理 CD もホスト ISO も無しで / が成立する。|
|仮想 CD|FD 専用 netcd.cfg → lan.mod (今は e82557.mod か lgy98.mod。netcd は常駐) → cd0|最小 root の設定で alias=install を選び、常駐 SFS と netcd を登録。Host Agent／QEMU の link 用 SfsLink に install=<ISO> を設定し、 mount /cd0 cd0 iso9660。|
|導入・残りの部品|FD の cdinst が CD のパッケージを使用|cdinst と必要な読取・導入コマンドは最小側へ。大きな辞書、追加モジュール・製品 root は仮想 CD から HDD に入れる（目的地の段）。初期 / を使用中に差し替えない。|

- CD/HDD：OF open → seek(hi=0, lo=offset) → read の短い正値を累積 → close。要求完了前の 0、負値、過大応答は失敗。HDD は既存の PRODUCT.ELF と区画検証を使用。
### 網の第2像の選択

|取得者|入力・メモリ条件|3.4f1 での採用条件|
|---|---|---|
|OF network package|同じ server・親ディレクトリで別名を指定して open。call-method("load", ih, addr) の catch と返却長を検査。容量引数がないため、管理下の配信ファイルに上限を設け、最大配信長全体と OF 作業域を同時に確保できることが前提。|CD からの再 open は予備試験。採用は、網の起動の直後に同じ NIC で第 2 段を再 open・load・後始末できるかの確認で決める（下の段落）。|
|ローダの自前 TFTP|OF の Ethernet read/write、ARP・経路・再送をローダで実装し逐次配置。|OF 再取得が失敗するか安全な連続域が取れず、同機の raw NIC 再 open・受信と配信予算を確認できた場合に採用。双方失敗なら CD 段階に留める。|

網の方式の決め方（2026-11-30 に改めた）: OF の load の上限の実測はしない。OF の telnet（経過措置）から、網の起動で第 1 段の LOADER.ELF（約 75 KB）が OF に読まれて入口に達するかを確かめ、上の表の OF 方式の条件（同じ NIC の再 open・load・後始末）を満たすかで決める。満たさなければ自前 TFTP。どちらの確認も、同じ口で QEMU の OF に向けた手順を先に通す。設定の書込みや NVRAM の変更はしない。

- 自前方式の場合：第1 RRQ は OF。第2 RRQ は bootpath の server,filename,client,gateway から同じ server・親ディレクトリの PPCKERN.ELF を octet で要求。初回対象は依頼記載の明示 IPv4 設定。経路上の次ホップを ARP 解決し、生 network package を open して Ethernet/IP/UDP を送受信する。アドレス省略・不正なら対象欄を示して OF に戻る。
- BSD 手本：NetBSD sys/arch/macppc/stand/ofwboot/ofdev.c:82–84,112,435,497 と netif_of.c:166,180–202、boot.c:305–317。OpenBSD sys/arch/macppc/stand/ofdev.c:104–106,326,376、netif_of.c:177,208、Locore.c:224–338。ブロックの seek と網のパケット read/write を分ける。
- 自前方式のローダは通常 MTU 分の一フレームを一度に読む。空振り・一時不可は OF 時計の期限まで poll、恒久エラーは停止。IPv4/UDP 長・断片化・宛先と送信元を検査。初回の正当な DATA で server TID を固定。標準 512 B の DATA を順に受け、直前番号の再送は再 ACK のみ。最終は 512 B 未満（正倍数は空 DATA 必須）。ERROR は理由を表示、初回 DATA 前は1秒ごとに RRQ、転送途中は1秒ごとに直近の ACK を再送する。進展なしで5回再送後、次の期限で失敗。最終 ACK 後は5秒間だけ重複した終了 DATA に再 ACK し、待機期限は延長しない。
- 自前方式は全像を RAM に抱えず先頭 4 KiB 内で PHDR を収集し検証、保持した先頭から再生して各 LOAD のファイル区間だけを順次コピー、末尾の section table まで受信。LOAD の途中で EOF は失敗。初版は 16 bit ブロック番号の周回前に打切り（最大 65,534 × 512 + 511 = 33,553,919 B。上限−1・上限を受理し、上限＋1 は空の終端 DATA に番号 0 が必要になるため拒否する試験を CI に置く）。OF の制限とは独立。

## 4. KBOOT 境界

- tools/ppc/root_pair.py の wire・build の低位 LOAD・高位 R LOAD・組識別を保持。ローダは圧縮 root を展開しない。sys/platform/powermac/ppc_kernel.c の start_media_root・platform_boot_services の KBOOT ROOT が元の frame を検証・登録する。外部 ISO の pair 必須モジュールも同じ最小カーネル用の識別値で配布し、別ビルドの混在を拒否。
- ELF の型・エンディアン・PHDR 範囲・entry・flags・整列・filesz≤memsz を検証。加算は先に上限から減算して検査。低位 VA=PA=0x100000、高位=0x500000、各 memsz は既存カーネル窓・staging 窓内。入力区間も出力区間も重複禁止。未知 LOAD、実行可能外の entry、欠落した root は拒否。
- claim は各固定区間を全長確保し戻り値と VA→PA 対応を検査、コピー前に両方成功させる。失敗時は open 済み handle を閉じ確保済み区間を逆順に release、入口へ戻る。sys/platform/powermac/of_loader_entry.S の _start は入口時の OF の SP・LR と非揮発レジスタを保存し、C の失敗復帰時に復元して OF に return する。成功時は LOAD の所有を引き継ぎ、カーネルは二重 claim しない（sys/platform/powermac/kboot_capture.c の pm_kboot_refresh_available）。
~~~c
/* 概念コード。検査済み LOAD のみ。 */
copy_file_extents_and_zero_tails(loads);
close_input();
release_temporary_receive_area();
flush_dcache_lines(all_loaded_ranges);   /* dcbst、32 B 境界に丸める */
sync();
invalidate_icache_lines(executable_ranges);
sync(); isync();
entry(NULL, 0, ci);                     /* r3=0, r4=0, r5=OF client */
~~~
- 実機で両 LOAD 全頁の VA→PA 恒等対応を確認し、受信域解放後の /memory available を保存。両 LOAD は予約済み、低位像末尾〜0x500000 と root 末尾〜PM_WINDOW_END は sys/platform/powermac/kboot_reserve.c の pm_kboot_reserve と同じ頁境界で全域 available と照合する。第2 claim 失敗・短読後の停止・途中 EOF は handle 数と確保地図が開始時に戻り OF prompt に復帰すること。
- HDD のみ sys/platform/powermac/of_loader.c の powermac_boot の plan handoff をキャッシュ同期前に置く。入口 ABI は共通。PPC_KBOOT_DESIGN.md の pm_kboot_capture・入口/MSR の capture → TAKEOVER → OF 呼出禁止を維持し、ローダで quiesce しない。

## 5. 起動後の契約と層

- ver は救援環境の起動元を「CD loader」か「LAN loader」で示し (2026-12-29 まで PC-98 と同じ「FD loader」)、FD 相当の起動プロファイルをサービス登録と ver_backend に渡す。MINIMAL は SQLite 公開登録を抑止し、services は実登録表から public=0 を表示。PC-98 FD と PPC で ver・services・公開サービス検索の結果を照合する。実際の CD/TFTP/HDD は診断ログへ。利用者の ver・ls・mount・cdinst・reboot の綴り、引数、終了状態は共通。ローダ失敗は対象名＋理由（見つからない、途中終了、サイズ不正等）を OF stdout／PC-98 コンソールへ。§9 の差はファームウェア、物理配置、NIC、再起動先に限定する。
- sys/platform/powermac/ppc_kernel.c の platform_boot_services の現順は IDE → 子 mount → hostfs。最小 RAM root 成立後、GMAC/link の初期化後に pm_hostfs_boot を一度だけ実行し、/etc/netcd.cfg の NETCD を PC-98 と同じ規則で読み、有効なら netcd_register を物理 CD 列挙前に呼ぶ。登録は通信不要。sys/platform/powermac/ide_boot.c の pm_ide_boot の cd0 強制をdev_register_cd(cd.device, -1) に変更し ATAPI 登録後に子 mount。設定なし／SFS・netcd 登録失敗なら ATAPI が cd0、併存時は cd1 を検査。root 自身の発見に cd0 を使わない。
- Host Agent の ISO 指定と QEMU 試験の ISO fixture を、各々が生成する SfsLink の ImageStore に alias=install で渡す。再接続時も同じ設定で生成する。ゲスト PPC 集合に sfs_block.c と netcd.c を登録し、広告、BOPEN 成功、既知ファイルの内容一致を別々に検査。
- sys/platform/powermac/hostfs_link_io.c の pm_hostfs_io の SfsIo と sys/platform/powermac/hostfs_boot.c の pm_hostfs_boot のセッションを /host と共有。link が os32.iso9660 を発見し、データは SFS BOPEN/BREAD/BCLOSE で送る（docs/design/tools/host_services.md「今の一覧」）。sys/dev/block/netcd.c の netcd_check・netcd_read の期限・世代・stale 判定をそのまま使う。ホスト不在時は mount が期限で失敗してシェルに戻る。GMAC に第2受信ループを作らない。
- netcd は device、SFS は共通 FS、OF/GMAC の接続と順序は machine、キャッシュ命令は CPU。共通ヘッダに OF cell や lan_module を出さない。ownership.mk の所有者・コンパイル集合、include_layers/link_layers、src_owner/build_sources、ppc_common_compile を通す。

## 6. サイズと起動受入

|関門|証跡と合格条件|
|---|---|
|ビルド|配信する実ファイルと ISO 内の同名ファイルを照合。ELF 全長、各 PHDR、常駐長、entry、NOTE、最小 ISO の収録一覧・pair を記録。70,864 B は出発値。TFTP 実装増分の上限は約 58.8 KiB、実測で判定。|
|QEMU CD（確認の道具）|7400/PMU と 7450 の両方で CD 入口を明示して LOADER → PPCKERN → KBOOT ROOT → services MINIMAL → rshell ver, ls, reboot（シェルまで上がったことの確認）。reset 後の新しい firmware 起動と LOADER 入口への再到達を記録。ホスト ISO 接続時は mount と既知ファイルの内容を照合。QEMU に TFTP boot の合格を代行させない。|
|実機 G4（途中の確認）|G4 に入れるのは、QEMU・CI で rshell の往復と reboot が通った像だけ（U41・U45、試しの像を入れる前の最低の確かめ）。OF の telnet（経過措置）から指定 enet 引数で起動し、サーバ側で LOADER と PPCKERN の順の RRQ・各終了 ACK、ROOT、mount /cd0 cd0 iso9660、既知ファイルの内容一致を確かめる。実機での rshell の往復は確認の道具で、合否の条件ではない。reboot 後は NVRAM 既定の OF telnet へ再接続。ブート設定は永続変更しない。|
|KBOOT 地図|窓全体を /memory の RAM が覆うこと。低位 claim の頁境界末尾と __kernel_resident_end、高位 claim の頁境界末尾と root_frame_bytes から求めた予約末尾を同じ頁丸めで照合し、過不足を拒否。16–32 MiB に HPT 用の 128 KiB 整列・128 KiB の空きがあり、一時域解放後の地図とカーネルが取得した最終 available が §4 の予約・空き条件を満たすこと。|
|段 D の CD 番号と mount（既知の物理 CD を装着）|NETCD 設定なし、SFS 開始失敗、netcd 登録失敗を個別に起こし、各々 ATAPI=cd0 で物理 CD を mount・読出し。仮想登録成功なら netcd=cd0、ATAPI=cd1。ホスト不在でも番号を保ち、仮想 mount は期限で失敗してシェルへ戻り、物理 mount は成功。|
|目的地（受入の終点）|OF 経由で起動 → 仮想 CD のインストール元から PC-98 と同じ導入の手順で HDD に入れる → HDD から起動（QEMU の両 CPU で先に通す）。実機 G4 は、いま付いている HDD 全体に入れてよい。NVRAM の起動先は変えず、HDD からの起動は OF の telnet から 1 回だけの boot の命令で試す（ユーザー 2026-11-30）。段は別の設計で詰める。|
|その後|仮想 CD の差替え・切断復帰・実 CD 併存。|

## 7. 実装単位・試験と変異（各行 半日〜1日）

|順序・並列性|変更ファイルと担当する機能|受入 → 赤になる変異|
|---|---|---|
|A 起点|build/ppc-install-boot.mk＝配信ローダ、build/targets/ppc-powermac.mk＝最小 kernel/root 選択、最小 ISO の manifest＝FD 相当の依存集合|配信予算と ISO 内容 → ELF 末尾水増し、rshell 依存除去|
|B A と並行|sys/platform/powermac/of_loader.c＝媒体選択と後始末、新 of_loader_elf.c＝検証・配置、既存 HDD plan 分岐を保存|合成 ELF と CD → 重複 LOAD、memsz 溢れ、root 切詰め、失敗時の claim 残留|
|C B の入力契約後|網の起動で第 1 段が読めるかを先に確かめ（§3）、自前採用時は新 of_loader_tftp.c＝raw OF と順次受信。CD は既存 read_at を使用|host 側疑似フレーム列 → ARP・DATA・ACK 欠落、最終 ACK 消失、途中 EOF、512 B で早期終了、重複コピー、別 TID 受理、再試行無限|
|D A と並行|ppc_kernel.c＝初期化順、hostfs_boot.c＝共通 SFS の開始結果、最小 root の /etc/netcd.cfg の NETCD 読取り、PPC source set＝netcd 組込み、ownership.mk＝新規ソースの所有|ホスト無接続でシェル、接続で mount/読出し → 二重開始、物理 CD が cd0 を先取、古い ISO を読む|
|E CD は A・B・D 後（C と独立）|新 FD 相当検査（-no-reboot を外し、ローダ自身の入口印と reset 後の再度の入口印を採取）＝両 CPU の入口・コマンド・reset 証跡、tests/registry.toml＝形状・網状態機械・起動のチェック登録|CD 直起動への退行、reboot 応答だけで reset しない偽成功を検出|
|F 目的地の段|段3a の product_media.py＝HFS 配置の回帰、配布 manifest＝外部 ISO の完全な部品組、仮想 CD からの導入 → HDD 起動|HDD plan 不一致・別 pair を拒否、導入後の初回の HDD 起動|

- 段 A の測定組は ARCH=ppc PLATFORM=powermac IMAGE=powermac の製品既定と、同条件に FEATURE_SQLITE=0 FEATURE_FEP=0 KB_ROOT_FEP= FEATURE_LINK=1 および FD 用 ROOT_MANIFEST・PPC_SYSTEM_CFG を与えた FD 相当の第 2 段（PPCKERN.ELF）。KB_OUT は分離し、shell・GMAC・rshell・reboot を残す。map・root 目録で除外と依存を確認し、各配信用 PPCKERN.ELF に stat -c %s、sha256sum、readelf -l を実行。整列・末尾表込みの実測値を記録する。
- B の変異に BSS ゼロ化、キャッシュ同期、HDD handoff の各省略を追加。CD 同梱検査と OF の入口実行印は独立に判定。
- 触る既存検査は ppc_media_build（配布物と既定入口）。ppc_product_rshell は製品 PPCKERN の直起動・ver/ls 回帰として保存する。既存 KBOOT の kboot_audit.py / kboot_accept.py の直接 ELF 検査も維持。追加・変更した登録検査は通常と --mutate の両方を実行。
- 固定して回帰確認：ppc_boot、ppc_boot_74xx、ppc_link_session、ppc_hfs_cancel、§5 の層・所有検査、PC-98 FD の構成・起動。HDD plan/version/offset、KBOOT pair ワイヤ形式、SFS ワイヤ形式、既存 FD のファイル名とサービス表示を保持する。

## 8. ユーザー判断待ち

0 件。3.4f1 の load-base、raw network handle の動作、仮想 CD の実読出しは実装・確認の項目（OF の load の上限は測らない、2026-11-30）。今回の成果物は設計票で、ビルド・変異・実機試験は未実施。

反論：なし。


## 確定 (2026-11-29、sol 第 2 回の条件を反映)

- 第 1 段を網から読む前に、OF のメモリ・MMU 地図で受信域を事前判定する。
- 第 1 段の転送照合と OF 診断を記録し、無応答時は現地確認後に電源を入れ直す。
- 網方式は実際の網起動直後の同一 NIC での再取得と後始末で決める。
- 自前 TFTP の再送・終了待機期限と最大 33,553,919 B の境界試験を定めた。
- （2026-11-30 取りやめ）直接最小像の採否と、そのための OF の load の上限の観測。
- KBOOT は両 claim と実予約、窓の RAM 被覆、HPT 空き、最終 available を照合する。
- 段 D は NETCD の設定・失敗別に仮想／物理 CD の番号と mount を検査する。
- 静的形状、QEMU CD 入口・reset、仮想 CD 広告・BOPEN・内容一致、実機 G4 で第 1 段が網から読めるかを独立に判定する。

## 段 A の実装で設計者が決めたこと

- `make ARCH=ppc PLATFORM=powermac fd-media` は製品と別の `$(KB_OUT)-fd` に LOADER.ELF・PPCKERN.ELF と、その二つを収録した fd.iso を生成する。
- FEATURE_LINK=1 は powermac の像定義から取得する。最小 root は製品と同じシェル・フォント・導入コマンドを使い、system.cfg で KDEBUG=0、netcd.cfg で NETCD=install を指定する。
- USB 入力が必要とする修飾キー付きの読取りは、USB を選ぶ像の legacy_ring・legacy_keymap で有効にする。

## 段 B の実装で設計者が決めたこと

- block の CD は最後の区切り（コンマ、逆斜線、斜線）の後だけを PPCKERN.ELF に置換する。
- HDD の区画と plan 形式を open 前に検査し、PRODUCT の入口には既存 ABI の handoff 番地と長さを渡す。
- 固定 claim が別番地を返した場合は実際の返却番地を解放し、それまでの確保も巻き戻す。
- CD の段 B 受入では合成の第2像が root と BSS を読み OF stdout に入口印を出す。製品 root・rshell・reset は段 E で検査する。
- ELF の読込み・検証は of_loader_elf.c に置き、段 B は登録済みの of_loader.c の翻訳単位から取り込む。

## 段 D の実装で設計者が決めたこと

- Host Agent は CLI の `--iso FILE`、または JSON の任意項目 `iso`（絶対パス）で install の像を指定し、両方を指定した場合は JSON の値を使う。
- 常駐 SFS の開始結果を pm_hostfs_boot の返り値に保ち、netcd の登録失敗は PC-98 と同じ診断を出して起動を続ける。
- PowerMac の VFS の CD 名表に VFS_DEV_UNIT_MAX を使い、PC-98 と同じ番号範囲を子 mount とシェルに渡す。

## 段 E の実装で設計者が決めたこと

- fd-media のプロファイルは SQLite の起動を抑え、ver は CD loader か LAN loader と、実際の KAPI 表の読取り専用 DB 診断入口による公開状態を表示する。
- FD 像はカーネルの最終 OF 地図・常駐末尾・root frame 長・選んだ HPT を直列出力し、検査は CD 内 ELF の LOAD と照合する。
- reboot 送信時の直列ログ位置から新しい firmware・ローダ・ROOT を検査し、新しい boot ID の READY 後に ver を再実行する。
- CD ローダは媒体を閉じた直後、成功した両 claim の実区間と /memory available の各区間を OF stdout に記録する。
