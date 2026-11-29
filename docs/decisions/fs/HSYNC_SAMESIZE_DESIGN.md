# HSYNC-SAMESIZE 設計票（r4・確定）

> 状態: **確定 (2026-11-29、sol 3 回で確定可)** — ユーザーの決裁 §7 の 2 件は U43 (2026-11-29) で案 A・完成木の運用に決まった — 実装に進む。台帳 [DEFERRED_TESTS](../../tasks/DEFERRED_TESTS.md) の HSYNC-SAMESIZE。費用は Ra266 の LAN の実測 (ユーザー 2026-11-29「シリアルの記録を消してLANの実測に」)。

## r3 → r4 の変更点

- §4・§7 の判断材料を HostDrv の全体時間と、実機で優先する LAN 版 SerialFS の inventory 比較に改めた。§6 に Ra266 の LAN で無変更・変更の両方を測る手順を加えた。

## r2 → r3 の変更点

- §3・§6 にローカルの全量ビルドと公開の受入手順を追加した。U3 では起動 FD、配備元、期待集合を同じ deploy-u3 呼出しで揃える。
- §6 で候補 hsync のゲスト絶対パスと実読 CRC を確かめ、実行ログと一緒に記録する。

## r1 → r2 の変更点

- 公開前に同じビルドの期待集合を明示して全量を検査する。CI 配布物を受け取るノートにも同じ手順を適用する。
- 同サイズ比較とコピーの照合順を分け、時刻設定の省略、dry-run、短い read、目録自身の更新を受入に加えた。
- Ra266 は最後の再起動まで一つの木を保持する。HostDrv と Ra266 の LAN の実測を既定変更の判断材料にする (LAN は実測待ち)。

> 完了の基準案　既定の `hsync bin` が同サイズ・同 mtime の旧 gshell を更新し、再実行は SAME。目録と異なるコピーは相対パスと期待・実読の組を示して失敗する。公開済み配備元 A は次版 B の作成後も A 一式を返す。下表のホスト回帰・変異・PC-98 ゲストの証跡を揃える。

## 1　何が確定しているか

調査は main e5b0e1adf の hsync-samesize/REPORT.md。本票は main 3801ec491 および origin/wt/docs の台帳行を照合した。台帳の二つの症状を分けて受け入れる。

| 実行中に選ぶ経路 | 根拠と帰結 |
|---|---|
| サイズ・既知の時刻が一致 | userland/system/hsync.c:2098 の早期 return は読み取りゼロ。旧宛先が残る。現行設計 hsync_compare.md の判定9を改訂する。 |
| コピーに進む | 同 :835 の目録読込は開始時に一度、:1199 で相対パスの行とコピー中の CRC を照合する。早期 return が FAIL を出すという解釈は実物と食い違う。req129 でどちらが古かったかは未確定。 |
| inventory が得られる | hsync_inventory.inc:154 以降が今回の要求の token で木を取得。hsync.c:2107 は宛先 CRC とレコードを比較し、:1214 はコピー実読を inventory と照合する。token が固定するのはレコードで、本体の open 先はパス。単一ファイル指定では :3156 で inventory を取得しない。 |
| 配備元を作る | tools/hostdrv_deploy.py:187 は配備先ファイルを実読し :254 はコピー済み・同一スキップ済みを含む目録を書き、:306 で目録を置換する。:425 の同期はそれより先に各本体を更新する。目録単体の置換で木全体の世代は固定できない。 |

## 2　比較と診断の契約

**案 A（推奨）**　同サイズなら既定でも現在の内容比較へ進む。日時を保つ配備、手作業の差し替え、宛先だけの変更のいずれも同じ操作で直る。
inventory がある木ではホストで作ったレコードと宛先実読を照合する。強制・新規・サイズ差を除いた同サイズ比較に入り、目録にも行がある場合は SAME／MTIME の両判定より先に、そのサイズ・CRC と inventory のサイズ・CRC を比較し、相違なら `source_changed` で失敗する（双方は配備元の記述で、まだ本体実読ではない）。
inventory のない木や単一ファイルは :1116 のバイト比較を使う。目録だけを信じて SAME を出す近道は設けない。
目録自身は自身の行を持てないので、inventory に自身の行があればその CRC と宛先実読を比較し、なければバイト比較する。目録なしの旧配備は従来どおり比較可能、期待 build 指定時の必須条件は維持する。

案 B　配備世代が変わった時だけ全件を比較し、同じ世代なら日時で省く。差分なしの再実行は速いが、部分同期や途中失敗の後で全体を済扱いにできず、同じ世代で宛先だけを書き換えた場合も見逃す。正しく使うには宛先・同期範囲別の完了記録と適用条件が要る。

判定順は保護・型・サイズ上限 → 新規／強制／サイズ差 → 同サイズの内容比較。内容差は既存の置換経路、同内容・時刻差は MTIME、内容・時刻とも一致なら SAME。比較 I/O 失敗は FAIL。dry-run はコピー予定と時刻更新予定だけを PLAN で示す。SAME 行は詳細表示時のみ。書込みは行わず、予定があっても正常終了は 0、比較失敗は 1。既存の --verify を引き続き受理し、help と man の既定の説明を揃える。

コピーの既存境界は `static int copy_body(const char *src, int fd, u32 *out_crc, u32 *out_total, const char **reason)`（hsync.c:1164）。戻す CRC は読戻し側が受ける途中状態のまま。EOF 後、目録に行があり実読長または最終 XOR 後 CRC が違えば、その場で次の詳細を一度表示し、既存の reason と -1 を返す。

```text
  manifest path=bin/gshell.bin expected_crc=f5a8f51e expected_size=292192 actual_crc=de36cb00 actual_bytes=292192
```

呼出側の FAIL と errors の加算は一度。通常の一時ファイル方式では公開前に破棄し旧宛先を保つ。直接上書きオプションの失敗に原状回復は約束しない。強制・新規・サイズ差では記述同士の事前照合を通らずコピーへ進む。実読結果をまず目録、次に inventory と照合し、最初の失敗で止める。.old 複製・目録にない余剰には目録照合を適用しない。短い read は既存の read_fill で集め、負の read は I/O エラーとして扱う。

## 3　公開する木を一つ選ぶ

世代は「一度完成して検査を通した配備ディレクトリ」。同じ commit で診断バイナリだけ再ビルドできるため build ID 単独を世代キーにしない。CI は既に一時 root で検査後に hostdrv.tar.gz を作る（.github/workflows/restructure-build.yml:163）。この単位をローカル配備と利用側にも通す。

1. ローカルでは対象構成で先に `make all` を完走し、期待集合に含む `build/out/settings.v2.fixture` と GUI の G16 を含めて全量の入力を揃える。構成とソースを保ったまま空の作業根を用意する。
   - HostDrv だけの配備は `make deploy HOSTDRV_DIR=<作業根>` を実行する。
   - U3 の予行・実機更新は `make deploy-u3 HOSTDRV_DIR=<作業根>` を一度実行する。この呼出しで配備した起動 FD と作業根を組にして確保し、予行・更新にはこの組を使う。deploy と deploy-fd を別々に呼ぶとカーネルが再生成される。
   - どちらも配備に成功した呼出しが生成した `build/out/deploy-set.json` を次のビルドより前に確保する。CI は同じビルドの deploy-set.json で検査してから hostdrv.tar.gz を作り、同じ成果物に両方を収める。ノートは同じ run・attempt の成果物一つから両方を取り出し、空ディレクトリに tar を展開する。検査・公開する根は展開先の内側の `hostdrv/`。
2. 準備コマンドは `python3 tools/deploy_source_check.py --root <根> --deploy-set <今回のJSON>` を実行する。期待集合の全必須パスが目録にあり、本体のサイズ・SHA-256 が期待集合と一致し、目録全行の本体サイズ・CRC も一致することを求める。JSON の既定パスには依存しない。失敗時は非零で公開せず、成功時だけ同一 FS の未使用の公開先へ根を rename する。公開済み A の実パスと内容は保持する。
3. NP21/W は停止中に共有先を B の実パスに指定して起動する。固定共有パスが必要なら停止中に共有用の参照先だけを B に切り替える。LAN／シリアルは旧配信プロセスを終了し、lanfs_host.py の --root または rshell_serial.py の --serve-host に B の実パスを渡して起動し直す。HostFS は起動時の root fd を保持する。Ra266 は boot → 再起動 → 全体・sys → 再起動 → ver 確認まで B を使い、途中で配信を再起動する場合も B を指定する。次版への切替は一連の更新完了後。各回の inventory、列挙、目録、各チャンクの open は同じ木を指す。hsync --root が替えるのは宛先。
4. 従来の --tag／--no-manifest による作業用配備では目録を消す仕様を保つ。公開コマンドは全量だけを受ける。任意の書換可能な共有フォルダからの実行は引き続き可能で、世代固定の条件は満たさない。req129 の再現時は公開先の目録と本体をホストでも実読し、ゲストの診断値と突き合わせる。

## 4　費用の見積り

既存ゲスト計測 hsync-measure-x86/hostdrv_measure.txt の HostDrv 大木は、260 件・16,237,823 B の日時一致で 1.231 秒（比較 0）。ほぼ同じ木で 255 件が内容比較に入った回は比較だけで 4.937 秒、全体 6.740 秒。案 A では同規模の無変更再実行に **約5秒の比較を追加、全体約6.2秒（1.231＋4.937）** と見込む。変更ありの回からの概算で、修正後の測定値ではない。

実機 Ra266 は LAN 版 SerialFS を先に使う（docs/decisions/realhw/RA266.md §0）。LAN + inventory では、ゲストは同サイズ比較のために宛先を読み、ホストが返した CRC と照合する。一致したファイルの本体転送は 0 B。費用は Ra266 の LAN の実測で書く (2026-11-29、~/os32-tmp/evidence/2026-11-29/hsync-lan-measure/ — 版 2967c0c、transport=lan・82557、lanfs は常駐の版、hsync -n の予行を各 2 回): 既定 2.5・2.6 秒 (SFS 要求 351)、`--verify` (案 A の費用に当たる全件の中身の比較) 36.4・37.5 秒 (要求 19,212、平均 1.3 ms)。261 件・約 19 MB、resent・timeouts・bad_crc は 0。この実測は compare=legacy (local_crc_files=0) — 常駐の lanfs で inventory の比較が使われず、宛先と元の両方を読んでいる — ノートの常駐の写し /opt/os32/tools (2026-11-14) は inventory (TreeManifest、328cdcd11、2026-11-16) より前で、serialfs_host.py に TreeManifest が無い (PM が 2026-11-29 に確かめた)。常駐の写しの入れ替えは sudo が要りユーザーの操作。inventory が効けば元の本体の読みが無くなり減る見込み (未実測)。過去の実機の LAN の実録 (ノートの TIMES.txt): 全体の `hsync --fep-off` が 53 秒 (2026-11-06)・34〜69 秒 (2026-11-13)。2026-11-28 (sfs-deadline-ra266、版 a77e100、常駐の lanfs) の全体の hsync は 68 秒で、日時の違う 241 件を compare=legacy で中身まで比べて metadata_updated=241 — 中身の比較が全件に及ぶ時の LAN の実録で、今日の --verify の約 37 秒 (予行) と桁が合う。同じ日のシリアル (リポジトリの serve-host) の回は compare=crc で、inventory は配信側がリポジトリの版なら実機でも効く。

現行の tools/lanfs_host.py:192 と tools/rshell_serial.py:695 はともに serialfs_host.HostFS を生成し、同クラスは TreeManifest を生成して仮想ファイルの stat/read を処理する（tools/serialfs_host.py:299、:482、:541）。通常の木は両経路とも inventory 対応。hsync_inventory.inc の hsi_acquire は、初回の `.os32-manifest/new` が NOTFOUND 等の非対応応答、または HMD1 識別子なしなら legacy に戻す。現行配信側でもパス長・深さ・名前長・子数の上限、生成時の FULL、一覧のサイズ超過、ゲストの確保失敗では legacy に戻り得る（同 hsi_decode、hsync.c の inventory_prepare）。タイムアウトや取得中のデータ破損は失敗。単一ファイル指定は最初から legacy を使う。


## 5　機種と利用者の入口

| 項目 | PC-9821 | PowerMac G4 |
|---|---|---|
| コマンド・表示 | hsync bin、--verify、--root、SAME／MTIME／FAIL と上記詳細 | 提供時は同じ引数・既定・理由・詳細を使う |
| 現在の受入経路 | NP21/W HostDrv、Ra266 SerialFS/LAN。シリアルと LAN は同じ HostFS の木で受ける | ownership.mk:1284 の hsync は pc98 登録。PPC_LAN_DESIGN.md:230 は hsync を別票にしている。現段ではホスト側契約を共用し、PPC ビルド成果物の配備入口とゲスト受入は PPC 提供段で定義する |
| 提供者の差 | HostDrv は legacy 比較、SerialFS/LAN は inventory 対応なら CRC、非対応なら legacy | link 側にも同じ木・相対パス・CRC の意味を適用。機種別の比較関数・表示は増やさない |

## 6　段と受入

各行は検査・設計追従込みの変更行数の概算。試験は新設の登録検査 hsync_samesize と deploy_generation に分け、tests/registry.toml に spec・sources・mutations を登録する。ホスト側は本番 C の同期入口を KAPI のファイルモックで駆動する。文字列のソース検索を合否に使わない。

| 段・変更ファイル（新設は＋） | ホスト回帰・変異 | ゲスト受入 |
|---|---|---|
| 1 診断、約270行。userland/system/hsync.c、＋tests/system/hsync_samesize.py、tests/registry.toml、docs/design/userland/system/hsync_manifest.md | A目録/B本体と逆順を同サイズでコピーし、上記5欄の値、FAIL 1件、旧宛先と一時物削除を照合。長さだけ違う目録行も失敗。強制コピーで inventory と目録を違え、実読が inventory と一致すれば目録の詳細が先に出る。実読が目録と一致すれば inventory 照合で失敗する。変異は期待・実読CRCを交換、長さ判定削除 | NP21/W の隔離木で意図的な組違いを強制コピーし、診断と旧宛先 CRC を採取 |
| 2 比較、約290行。同 C・同検査・登録、docs/design/userland/system/hsync_compare.md、docs/manpages/hsync.1 | 既定で同サイズ同時刻 A→B、再実行 SAME、時刻差のみ MTIME、--verify、dry-run、単一ファイル、目録なし。inventory 有無で同じ結果、旧 inventory と新目録は同サイズ比較で日時一致・不一致とも source_changed。目録自身も inventory 行あり／なしで同サイズ旧内容から更新する。変異は日時 return 復活、inventory/目録の事前照合削除 | NP21/W HostDrv で同サイズ同秒の実行可能な gshell 2版を使用。既定の hsync bin 後にゲスト宛先 CRC と再起動後の新版表示を確認。--verify を付けず、再実行は -v で SAME、コピー0・errors=0 を記録。費用測定は別に §4 の無変更大木で行う |
| 3 世代の準備、約300行。＋tools/prepare_hostdrv_tree.py、＋tests/tools/deploy_generation.py、登録、docs/design/userland/system/hsync_manifest.md。既存の hostdrv_deploy.py と deploy_source_check.py を呼ぶ | A公開後、同じ build ID の B から必須本体と目録行を共に除いた場合、または B に別版の JSON（同名必須本体の SHA-256 が違う）を渡した場合は、各々非零・B未公開・A全件一致。B成功後も A/B 各根で目録・inventory・実読が各版と一致。既存公開先への再準備を拒否。変異は公開前の検査省略、準備先を A に変更 | NP21/W は停止中に B の木へ切替。Ra266 は §3 の全手順で B を供給し、版・宛先 CRC・再実行結果を採取。LAN とシリアルの inventory 受入は同内容ファイルを含む木で compare=crc と CRC 比較件数が正であることを確認。legacy は別計測 |
| 4 利用手順、約100行。docs/08_build.md、docs/manpages/hsync.1、docs/tasks/DEFERRED_TESTS.md（台帳行がある枝で更新） | §3 のローカル手順を全量ビルドから実行する。HostDrv 専用・U3 の各例で、空の作業根への配備、今回の JSON での検査、公開、共有先の選択まで通す。U3 は同じ呼出しの FD と公開木のカーネルの build が一致することも確認する。既存 x86_media_build と tests/infra/test_hostdrv_archive.py の媒体・アーカイブ検査も継続。変異は段3の不完全な公開で担保 | [V1] に従いゲスト宛先と起動した版まで照合して台帳へ。実機・PPC の未実行項目は機種・理由を明記 |

各ゲスト受入の前に、対象カーネルで動く候補 hsync を試験用ゲストに配置する。実行直前にそのファイルを実読して CRC32 を候補ビルドの hsync.bin と照合し、一致した絶対パスをコマンドに指定する。証跡には実行コマンド、期待 CRC・実読 CRC、比較試験の `compare=` 行と件数を同じ実行ごとに残す。§4 の旧版の計測にも同じ識別手順を使う。

段2の費用測定は NP21/W HostDrv と Ra266 の LAN で行う。Ra266 は現行 lanfs_host.py で同じ公開木（約 260 件・16 MB）を配信し、隔離した宛先に全件同内容・同時刻の無変更条件と、指定した同サイズ・同時刻のファイルだけ内容を違えた変更条件を用意する。旧版と候補を同じ初期状態から条件ごとに既定の比較で実行し、各回の全体所要、コピー・無変更・エラー件数、および `compare=crc local_crc_files=… local_crc_bytes=… local_crc_ms=…` の行を記録する。候補は両条件で CRC 比較件数が対象の同サイズファイル数に一致し、無変更時はコピー 0、変更時は差し替えた件数だけコピーし、宛先 CRC が公開木と一致すること。両条件で errors=0 を確認する。

段2のホスト試験では、同内容で元 mtime=0 のとき設定呼出し0回、既知の時刻差で設定が NOSYS のとき設定試行1回を確認する。各々の省略理由と件数、unchanged=1、errors=0、終了値0を照合する。dry-run は内容差・時刻差で各 PLAN、同内容同時刻で PLAN なし、書込み0・終了値0。legacy 比較では正の短い read を左右で別々に分割しても SAME、バイト差なら更新。予定長前の EOF と負の read は各々 FAIL 1件・コピー0・終了値1で、dry-run でも同じ失敗を返す。

本体の変更は既存比較・失敗分岐の近傍に限る。hsync.bin の文字列と照合で増分約1 KiB 未満の見込み、新規常駐バッファは不要。実装時はビルド前後の実サイズ・起動 FD 空きを記録する。カーネル、MINIMAL の常駐部、kdebug.bin、KAPI の追加はない。

## 7　ユーザーに諮ること

1. 実機の第一経路である LAN + inventory では、同サイズ比較の主な追加作業は宛先の CRC 計算になる。Ra266 の LAN の実測 (版 2967c0c、compare=legacy): 既定の予行 約 2.5 秒に対し全件の中身の比較 約 37 秒 (+約 34 秒、261 件・約 19 MB)。inventory が効く配信側なら減る見込み。HostDrv の無変更再実行は全体約 6.2 秒の見込み。この費用で同サイズ・同時刻の更新を拾うため、既定を毎回の内容比較（案 A）に改めてよいか。推奨は A。
2. 正規の全量配備では、同じビルドの期待集合と照合した完成木を選び、Ra266 は最後の再起動と版確認まで同じ木を使い、一連の更新後に次の根で配信を起動し直す運用でよいか。推奨はこの方式。固定パスの作業ツリーを使う従来手順には、目録と本体を同世代として扱う保証が付かない。
