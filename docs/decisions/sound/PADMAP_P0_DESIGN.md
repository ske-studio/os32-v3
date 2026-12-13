# 段 P0 — パッドの対応表 (padmap) の確定設計

> 出所: ~/os32-tmp/run/padmap-design/DESIGN.final.md (astra 起草 r1〜r2・追記 1、sol のレビュー 3 回、PM が反映)
> 状態: **現行 (2026-12-13)** — 抜粋収録と変換物の配布は承認済み。P0 はホストで独立して進め、P1〜P5 と IP は PC-98 だけを対象とする。

## 段 P0 の詳細 (2026-12-13)

[AV_HAL_DESIGN](AV_HAL_DESIGN.md) §13 の P0 は、固定した入力からホストで表を生成し、対応をバイト単位で確かめる所まで。P1 は表の読出しと状態変換、P2〜P5 は機器との接続を担う。以下の値と境界は OS32 の仕様。上流の版と承認は追記 1、実際の行は §5 による。

### 1. 原本と採録

**推奨は USB の一般 HID 用に選んだ行だけを収録する。** Xbox One/Series の GIP と 360 の XUSB は機器側で直接 §5-1 の形を作り、§5-4 の `in2_pad_report_native` に渡す。表に同じ VID/PID があっても native を優先する。SDL の物理番号は OS とドライバに依存する。全件を同梱しても OS32 が同じ番号で報告できる機種は増えない。

> 注　末尾の「確定の後の追記 1 (2026-12-13、モジュールの置き場)」 の §1 を参照。

- 収録時に `assets/padmap/` に `LICENSE` 原文、`gamecontrollerdb.txt` 抜粋、`README.OS32` を置く。抜粋は原本の表示と関連注記を保ち、先頭コメントで OS32 の抜粋と明示。データ行は行末を LF に揃える以外は原文のまま。README.OS32 に取得日、固定 URL、3 原本の SHA-256、許諾確認者・結果、各条件→対応→同梱先、変更点、採録行ごとの固定 SHA・原本行番号・採用枠・GUID・platform・機種・選定理由・物理番号の根拠（検証用のみならその旨）を残す。`THIRD_PARTY.md` の部品・版・ライセンス・置き場・改変・原文の所在の 6 欄に追記する。配布開始時にゲスト側一覧も直し、一覧と原文、改変記録を同梱する。
- 初版は下記 5 の実データ 10 行を生成対象とし、P0 では配布しない。P1 以降、製品用には機器の報告記述子と採取した操作ごとの報告から、参照する全番号・向き・可動域が一致した行だけを別途 `assets/padmap/devices.txt` に複写する（試験用抜粋は保持）。版の出所（GUID の版と USB bcdDevice の対応根拠）、HID インターフェース番号・コレクションのパス、Report ID と各番号の対応を README.OS32 に残す。未確認の行、§3 の衝突キーと照合対象を一意に選べないキーは製品表に入れない。これで試験用の機種を対応済みと誤認しない。
- 更新は PM が更新日を基準に同じ手順で再固定し、許諾差分を先に確認する。旧行を GUID と platform で追い、消失・競合・番号変更を一覧化する。変更された製品行は再照合まで外す。抜粋、記録、一覧、手計算の期待を同時に見直し、5 の正常・変異を再実施する。原本全体は PM の取得場所にだけ置く。

### 2. 1 行から 64 B への変換

**推奨は §5-5 の寸法を保ち、各入力を 1 B に閉じる。** 添字は 0 始まり。UTF-8、空行と先頭の空白を除いて # で始まる行は飛ばす。行をカンマで分け、先頭 2 欄が GUID と空でない名前、以降は順不同の `出力:入力`。欄の外側の空白と末尾の空欄 1 個を許す。引用・エスケープなし。名前は診断専用。platform は必須。重複した出力・属性、空の入力、未知の欄、条件付き指定、出力側の +/- は行番号と理由を出して失敗する。guide、misc1、paddle1〜4、touchpad は §5-1 に出力がないので、入力も下表の構文・範囲を検査してから捨てる。割当てが一つも残らない行は失敗。未対応の行は採録時点で除き、採録済みの入力で黙って欠落させない。

OS32 の採録規則として、出力半軸、同一出力への複数割当て、複合 hat マスク、ボタン／hat→スティックを除外する。platform 必須、候補の固定順位、CRC 付きの除外、版の完全一致も OS32 固有の制限とする。

| レコード内位置 | 値 |
|---|---|
| 0, 2, 4, 6 | 各 u16 LE の vid, pid, ver, flags。ver は第 3 項で定める機器の版、flags は全 bit 0 |
| 8〜23 | btn_src[0..15]。順に dpup, dpdown, dpleft, dpright, start, back, leftstick, rightstick, leftshoulder, rightshoulder, 予約, 予約, a, b, x, y。成立時に buttons の同じ bit を立てる |
| 24〜29 | axis_src[0..5]。leftx, lefty, rightx, righty, lefttrigger, righttrigger の順で lx, ly, rx, ry, lt, rt に入れる |
| 30〜63 | rsv[34] は全て 0。将来の拡張に使う時は形式版を替える |

両配列とも欠番・予約は 0x00。以下の N, H, M は符号なし十進数。範囲外、表にない符号は不可。

| 入力 | 1 B の値 | Pad2Raw からの読出し |
|---|---|---|
| bN | 0x20 + N、N=0..31 | btn の bit N |
| hH.M | 0x40 + 16×H + M、H=0..1、M=1,2,4,8 | hat[H] と M の AND が非 0。上・右・下・左の順。斜め 3 は上と右の両方 |
| aN, +aN, -aN | それぞれ 0x60, 0x68, 0x70 に N=0..7 を加える | axis[N] の全域、正側、負側 |
| 上の軸の末尾に ~ | 上記軸符号に 0x80 を OR | 選んだ区間の向きを反転する。例 a2~ は 0xe2、-a2~ は 0xf2 |

§13 の「反転の bit を無視」は変異である。通常の生成で bit 7 を保存し、P1 で適用する。flags に重ねて持たない。P1 は入力数が 32/8/2 を超える報告を捨て、欠番・実数外の参照と未受信の入力は反転も換算もせず出力 0（離し）とする。受信済みの軸値 0 には通常の換算を適用する。各報告を全 0 から作る。

- ボタン・hat はボタン出力なら真偽、トリガなら離し 0、押し 255。スティックへのデジタル入力は方向が定まらないため生成エラー。
- 軸値 x は符号付き 32 bit に広げる。正側で x<0、負側で x>0 なら ~ の有無によらず直ちに出力 0（離し）。0 は両区間に含む。範囲内で正側は `v=2*x-32768`（x=32767 だけ 32767）、負側は `v=min(65535,-2*x)-32768`。全域は `v=x`。これは OS32 の整数換算で、SDL 内部の丸めへの一致は要求しない。
- トリガとボタンでは ~ があれば `v=-1-v` としてから、トリガは `(v+32768)>>8`、ボタンは `v>=0`。ボタンへの軸入力は半軸のみ。全域 aN と aN~ は共に生成エラーとし、中立時の押下を反転の有無で選ばない。
- スティックは全域だけを許す。~ と Y の上下変換（下正から上正）の排他的論理和が真なら `min(32767,-x)`、偽なら x とする。反転が二つなら相殺し、飽和は最後の一度だけ。デッドゾーンなし。例として +a2 の x=0,16384,32767 は lt=0,128,255、-a2 の x=-32768 は 255、a2~ の x=-32768 は lx=32767。

### 3. GUID と platform

**推奨は版を含む USB キーの完全一致。** 物理番号の異なるプラットフォームを混ぜない。次は OS32 が受理する部分集合であり、他形式を推定しない。

- 32 桁の ASCII 16 進を左から 2 桁ずつ 16 B に戻す。先頭から 0 始まりで 0..1 が 03 00、2..3、6..7、10..11、14..15 は全て 00 の行だけを採る。4..5 が vid、8..9 が pid、12..13 が ver、いずれも LE。vid または pid が 0、文字列 xinput、名前由来、Bluetooth、CRC やドライバ識別子付きは対象外。例 `03000000341200007856000002010000` は 1234/5678/0102（16 進）。
- 試験・照合候補の選定に限り同じキーなら **Linux → Windows → Mac OS X**。Linux を先にするのは USB の版を区別できる行を優先候補にするための規約。同じキー内では固定順による再現性だけを保証する。名前や行順では決めない。各 platform 内で同じ 64 B は一つにまとめ、異なるなら生成失敗。次に最高順位の 1 行を丸ごと取り、落とした候補を診断する。他の platform は採録対象外。製品用の判定には順位適用前の候補を使う。
- 製品は照合済みの割当て 1 種／キー。同一キーで platform やインターフェース、コレクションをまたいで異なる割当て・報告配置が判明したらキーごと外す。既存分も更新時に外す。同じ割当ては 1 件にまとめる。ただし、キーごとに照合済みの HID インターフェース番号とコレクションのパスの組を一意に指定し、列挙時にも識別できることを採録条件とする。満たせないキーは既存分を含め製品表から外す。製品生成は順位処理を通さず、入力に異なる割当ての衝突が残れば生成失敗。
- P1 は USB の idVendor, idProduct, bcdDevice を数値で受け取る。ver=0 も実値 0 にだけ一致し、版不明は不一致。版違いへの代用はしない。USB の版と対応しない行は試験用に限る。HID 側は §5-5 の raw の各番号を記述子の該当入力の出現順（配列内は要素順、定数を除く）で固定し、hat を方向 bit に、軸を最小 -32768、最大 32767 に正規化する。番号が違う場合は platform の順位で救済しない。

### 4. padmap.bin と P1 の入口

> 注　末尾の「確定の後の追記 1 (2026-12-13、モジュールの置き場)」 の §4 に差し替える。

### 5. §13 の pad2_map_host

**推奨は実データ 10 行と境界用の自作例を分ける。** 自作例の開発では下の自作例と変異を一時入力だけで直接試せるようにし、実例・期待ファイルの読込みと正式登録は実例選定後に行う。PM は候補版で適格な行数・異なるキー数、各枠の候補数と使用済み除外後の充足を先に記録する。実データは 2、3 に適合する一般 USB HID 候補から GIP・XUSB を除き、同一 platform 内で競合するキーを除外して順位を適用する。異なるキーを次の順で各 1 件、使用済みを除いてキー最小から採る。同じ内容なら原本の先の行を使う。

| 枠 | 優先する実例 |
|---|---|
| 1, 2, 3 | 順に Linux、Windows、Mac OS X |
| 4, 5 | dpup が h0.1、dpup が bN |
| 6, 7 | 左右スティック 4 軸あり、左右トリガが共に aN |
| 8, 9, 10 | ~ 付き、+aN 付き、-aN 付き |

該当なしの枠は最後に残りをキー昇順で補う。補充枠と元の条件の不足を記録し、欠けた文法は自作例で必ず試す。10 件に満たなければ正式登録と受入を保留し、 PM に不足数と理由を戻し、推奨は同じ版の別 platform 行も単独入力で数える案を再審議すること。選定後は行と期待を固定し、毎回選び直さない。個々の行について原文の各欄を人が 2 の表で引き、キー、16 個と 6 個の符号を十六進で fixture に記す。検査側で予約部の 0 と見出しを補い、各 1 件と全 10 件（652 B、逆順入力も同じ）を全バイト比較する。期待の作成に生成器やその出力を使わない。

自作の基準行は次とする。

```text
03000000341200007856000002010000,Example,a:b31,dpup:h0.1,dpright:h1.2,leftx:a2~,lefty:a1,rightx:a7,righty:a0,lefttrigger:+a2,righttrigger:-a2,platform:Linux,
```

単独の見出しは `50 4d 41 50 01 00 40 00 01 00 00 00`。先頭 8 B は `34 12 78 56 02 01 00 00`、btn_src は [0]=41、[3]=52、[12]=3f、他 00、axis_src は `e2 61 67 60 6a 72`、残り 34 B は 00（全て 16 進）。さらに b0、h1.8、半軸反転、同一 GUID で a が異なる 3 platform の順序交換、同順位一致と競合、ver=0 と別版の共存、数値順が LE バイト順と逆のキー、0/64/65 件を試す。b32、a8、h2.1、h0.3、出力重複、未知欄、非 USB、短い GUID、半軸からスティックは非 0 終了と出力未更新を確かめる。

自作例で aN／aN~→ボタン、捨てる guide:b32 も拒否し、半軸→ボタンは正負・反転とも受理する。異なる platform 間の衝突は候補モードでのみ順位を試し、製品モードでは順序によらず拒否する。

P1 の C 実関数には次の期待を固定する。各欄はトリガ値／ボタン押下 bit。

| 入力 | x=-32768 | -1 | 0 | 1 | 32767 |
|---|---|---|---|---|---|
| +a2~ | 0/0 | 0/0 | 255/1 | 255/1 | 0/0 |
| -a2~ | 0/0 | 255/1 | 255/1 | 0/0 | 0/0 |

正負それぞれの側で |x|=16383,16384 は通常 127/0,128/1、反転 128/1,127/0。x=-32768,-1,0,1,32767 の通常 Y と反転 X は 32767,1,0,-1,-32767、反転 Y と通常 X は元の x。予約ボタン各欄の非 0、欠番の反転、異常報告前後の状態保持、attach 後の一時コピー変更も試す。P5・N5 接続時は異なる ID の交互報告で他方の押下が残り、変化した bit だけが通知されることを確かめる。
- P5・N5 接続時に、a2 を含む ID 2 より先に別のボタンだけの ID 1 を送る。+a2~ を割り当てたトリガ／ボタンは 0／離し、a2 全域の別トリガも 0 で、軸由来の押下通知はない。次に ID 2 で x=0 を送ると順に 255／押下、128 となり、再度 ID 1 を送っても保持する。再 attach 後は未受信に戻る。
- 同一キーの機器に照合済みと未照合の HID 候補を並べ、列挙順を替えても前者だけが attach されること、一致が 0 件または複数ならどれも attach されないことを確かめる。

自作例だけを試す時はリポジトリ直下で新設の `python3 -B tests/input/pad2_map_host.py --synthetic`（正常）と `python3 -B tests/input/pad2_map_host.py --synthetic --mutate`（正常対照と変異）を実行する。登録や実例ファイルには依存しない。正常は上記 P0 自作例の全バイト、順位・重複処理、拒否時の非 0 終了と出力未更新が全て期待どおりなら合格。変異は正常対照の合格後、下表の 3 置換をそれぞれ別の生成器の一時コピーに 1 か所ずつ適用する。同じ自作例で各試験が対応する fail の診断を出して失敗した場合だけ検出とする。入口は各モードの全条件を満たしたときだけ 0 で終了する。

正典 §13 の実データ 10 行はP0 の受入条件であり、自作例では代替しない。実例 10 行と手計算の期待が揃い、単独・一括比較が通った段で正式登録する。登録案は本節を正典へ入れた後の `tests/registry.toml` に置く。POLICY_DEV §6 の basis と env_limit は現行の spec と limits に対応する。変異の old/new は実装時に一意な式に合わせる。

```toml
[[check]]
id = "pad2_map_host"
spec = { path = "docs/decisions/sound/PADMAP_P0_DESIGN.md", section = "段 P0 の詳細 (2026-12-13)" }
subsystem = "input"
level = "L1"
sources = ["tools/gen_padmap.py", "assets/padmap/gamecontrollerdb.txt", "tests/support/fixtures/padmap/expected.txt"]
environment = "python"
arch = { host = ["local"] }
needs = []
expect = "実データ10行と自作例の全バイト、競合解決、範囲外拒否が仕様に一致"
limits = "P1の状態換算、USBの物理番号、振動と操作感は未観測"
gates = ["push", "main"]
mutations = [
  { id = "pad2_ignore_invert", config = "local", when = "after_build", replace = "tools/gen_padmap.py", old = "0x80 if invert else 0", new = "0", fail = "pad2 invert mismatch" },
  { id = "pad2_swap_half", config = "local", when = "after_build", replace = "tools/gen_padmap.py", old = "0x68", new = "0x70", fail = "pad2 half mismatch" },
  { id = "pad2_drop_hat_index", config = "local", when = "after_build", replace = "tools/gen_padmap.py", old = "16 * hat", new = "0", fail = "pad2 hat mismatch" }
]
```

本体の verify 内で毎回隔離木の生成器を一時出力先で起動する。実 10 行に出力へ残る反転があれば、自作例に先立ち実例の該当バイトの bit 7 を比較し、反転変異がそこで失敗することを確認する。なければ自作例の leftx で検出し、実例は全バイト正常比較までと記録する。いずれも `pad2 invert mismatch` に入力種別・行・位置・期待値・実値を添える。半軸と hat の変異は自作例の該当欄で識別し、その後に全体比較する。正式登録時は `python3 -B -m tests.infra.ci lint` と `python3 -B -m tests.infra.ci run --check pad2_map_host --mutate` で正常対照の成功と各変異の検出を確認する。P1 で実関数を通す別契約を加え、2 の端点・中立・斜め・欠番、版不一致、不正な表、C 側で bit 7 の判定を常に偽にする独立の変異（+a2~ の x=0 で 255 が 0 になる）を扱う。IP の受入は §13 の in2_test と実機 USB で 3 種の状態・振動を確認する。

### 6. P0 の差分見込み

> 注　末尾の「確定の後の追記 1 (2026-12-13、モジュールの置き場)」 の §6 と P1 の受入条件に差し替える。

反論なし。

## 確定 (2026-12-13、sol の第 2 回の条件 3 点を astra が反映)

1. P1/P5 で未受信入力を出力 0／離しとし、別 ID が先着する試験を追加した。
2. 製品は 1 キー 1 割当てを保ち、照合済みの HID 対象だけに attach し、一意に選べないキーを除外した。
3. 許諾前の自作例の正常・変異の入口と合格条件を定め、正典 §13 の実 10 行を許諾後の受入とした。

## 確定の後の追記 1 (2026-12-13、モジュールの置き場)

**P0 (ホストの変換器と試験) は、置き場の決定と独立して今の形で実装できる。**

### §1　ユーザー決定 2026-12-13

- 抜去 (ユーザー 2026-12-13「電源がなくなったら自動的に止る」): 抜いた時は電源が無くなり振動は自然に止まる。停止の転送は送らず、予約の取消しと送り先の解除だけを行う (§5-4 の抜去の行のとおり)。抜去の停止の確かめは IP に置かない。
- PowerMac (ユーザー 2026-12-13「x86と流れが異なるなら現状手を入れない」): PowerMac の部品の読み込みの流れは x86 と違うので、今は USB に手を入れない。案 A・案 B のどちらも採らず、P1〜P5 と IP は PC-98 だけで進める。PowerMac のパッドは、PowerMac の部品の流れを x86 に揃える時に改めて設計する。下の「PowerMac の選択」の節は、その時の材料として残す。

「padmap.bin承認」。[SDL_GameControllerDB](https://github.com/mdqinc/SDL_GameControllerDB/tree/7593c5fe37f730b9a0dba7f60e1cb2d22ee6e4de) の抜粋の収録と、変換した padmap.bin の配布を承認済み。初版候補を同リンクの `7593c5fe37f730b9a0dba7f60e1cb2d22ee6e4de` に固定する。PM 取得の upstream/head.txt と LICENSE（zlib、Copyright (C) 1997-2025 Sam Lantinga、PACK 記載の SHA-256 は `97f35b302b361680ec1e891e95d2d52097bb95abff361434916d99dc1305f127`）による。旧 §5-5 の「見込み」と確定時の許諾待ちは解消した。

同版の LICENSE・README.md・gamecontrollerdb.txt は `https://raw.githubusercontent.com/mdqinc/SDL_GameControllerDB/<SHA>/` から PM が取得し、DB の注記も照合して本文 §1 の記録を残す。出所を正しく示し、抜粋と変換を明示し、原文の通知を保持する。生成時に上流へ接続しない。更新時は更新日までの既定枝 first-parent 上の最終版を再固定する。SDL 本体や OS ドライバのコードは含めない。

### §4　padmap.bin の形と置き場

**製品表は USB 本体と同じ像の読取り専用領域に 1 回だけ埋め込む。** PC-98 は /boot/usb.mod に置く。 最大 4,108 B で、変換器と表を一緒に更新できる。/sys の別ファイル方式では、列挙前の読込み、欠落や版ずれの処理、保持領域が要る。照合条件も P5 と一緒に更新するので、表だけの交換に利点が少ない。/sys に置くのは表示用の文書とする。

P0 は Python 標準ライブラリだけで `python3 tools/gen_padmap.py <入力> build/out/padmap.bin` として生成する。入力は自作例の一時ファイル、実例試験では `assets/padmap/gamecontrollerdb.txt`。候補の順位適用は試験専用の `--candidates` 指定時だけとする。生成物は追跡しない。エラーは非 0 終了、全行成功まで出力を置換しない。

| 位置 | 内容 |
|---|---|
| 0..3 | ASCII PMAP |
| 4..5 | u16 LE 形式版 1 |
| 6..7 | u16 LE レコード長 64 |
| 8..11 | u32 LE 重複解決後の件数 n、0..64 |
| 12.. | 2 のレコード n 件、隙間・末尾詰めなし |

長さは厳密に 12+64n B。上限は初期の少数機種で表本体を 4 KiB に収めるため。超過は生成失敗。空表は未照合の機器しかない段で使える。キーの符号なし数値組 (vid,pid,ver) の昇順、重複なし。時刻・パスを入れない。

P1 は devices.txt から同じ形式で生成し、USB 側の開始・終了ラベルで長さを取る（整列の詰め物は範囲外）。以下は sys/dev/usb/ 内部だけの宣言。

```c
int pad2_map_init(const u8 *data, u32 len);
int pad2_map_lookup(u16 vid, u16 pid, u16 ver, Pad2Map *out);
int pad2_map_apply(const Pad2Map *map, const Pad2Raw *raw, u8 axis_seen, IN2_Gamepad *out);
```

- 初期化時に pad2_map_init が見出し、件数、厳密長、キーの昇順と一意性、flags・rsv・btn_src[10,11] のゼロ、符号と出力の組を検証する。LE をバイトから読み、直接キャストしない。正常（空表を含む）は 0 で USB 側に先頭と件数だけを保持、不正は -1 で表全体を無効にする。native・鍵盤・マウスは継続する。
- GIP、XUSB を優先する。P5 は §1 のキー別の照合条件を USB 側に持つ。版が既知でインターフェース番号、コレクションのパス、Report ID ごとの配置まで一致する HID 候補がちょうど 1 件の場合だけ、接続時に最大 64 件を線形探索する。lookup は一致で 1、ホスト順の値を返す。無効・未一致は 0 で out 不変。一意に決まらなければ登録しない。
- USB 側は入力元 dev を確保し、下記 attach の成功時に返る枠番号と対応づけて HID の割当てを値で保持する（§5 の一時コピー変更試験の対象）。失敗は負値で dev と仮状態を返す。native に表の写しは不要。
- P5 は接続時にボタン・hat・axis_seen を 0 にする。短い報告と未知 ID を更新前に捨て、ID ごとの最新値を合成し、軸 N の初回受信で bit N を立てる。個数は記述子全体の値。Pad2Raw の予約欄は使わない。
- apply は成功で 0（欠番と axis_seen の bit が立っていない軸も成功、§2 の換算前に該当出力だけ 0）。個数超過、raw の rsv 非 0、有効な hat 欄の上位 4 bit 非 0 は -1 で out 不変。失敗時は前回状態を保持し通知しない。N5 が成功時の全状態を native と同じ経路で前回と比較し、PADBTN の x/y に buttons/changed を載せる。P1 の変換はイベントを作らない。

接続・通知・解除の契約は末尾「正典に反映する差分」の §5-4 にまとめる。

### §6　触るファイルと像の増分

| ファイル | 見込み |
|---|---|
| tools/gen_padmap.py | 150〜200 行（§13 の P0〜P5 合計 1,300 行のうち製品側） |
| assets/padmap/gamecontrollerdb.txt、LICENSE、README.OS32 | 10 行と表示、許諾全文、記録 25〜40 行 |
| THIRD_PARTY.md | 一覧 1 行 |
| tests/input/pad2_map_host.py、tests/support/fixtures/padmap/expected.txt、tests/registry.toml | 100〜150 行、10 件、約 20 行 |
| docs/decisions/sound/AV_HAL_DESIGN.md | 本節を設計確定時に追加 |

P0 の生成物は build/out/padmap.bin だけ。製品用 devices.txt、像と配布文書の規則、C 側は P1 以降。公開 SDK、KAPI、USB ドライバに P0 の変更はない。

**現行の組み方と変更案**（main b617dc086）

| 役目 | PC-98 | PowerMac |
|---|---|---|
| 現行 USB | build/platform/pc98.mk（PC98_USB_BODY_SOURCES） の部品本体、build/usb-module.mk（USB_GEN・USB_OBJS） の型付き import と通常・R1 別の梱包。sys/platform/pc98/usb_load.c（pc98_usb_load） がロード・開始 | build/ppc.mk（PPCBOOT.ELF） は独立ブートストラップ。製品は sys/conf/images/powermac.mk（FEATURE_USB） の USB 有効、build/sources/common.mk（C_COMMON_USB・C_COMMON） と build/platform/powermac.mk（C_PLATFORM_USB） の USB 群を build/targets/ppc-powermac.mk（KB_C・KB_OBJ・KB_ELF） でカーネルにリンク |
| 起動・部品 | 既存 usb.mod を拡張。tools/prototypes/usb_imports.def に in2_int.h の型から後掲 §5-4 のパッド 3 口と入力元 2 口を登録し、生成物・契約版・対の像を同期 | sys/platform/powermac/ppc_kernel.c（platform_boot_services） から input_keymap_backend.c（pm_usb_boot） の pm_usb_boot、usb_boot.c（service・pm_usb_scan） の service・走査へ直結。部品の先例は build/targets/ppc-powermac.mk（ppc-fep-module.mk の include）、build/ppc-fep-module.mk（fep.elf）、build/ppc-module.ld（SECTIONS） の別リンク、再配置、mkmod と sys/kern/ime/fep_module.c（fep_module_load_after_sql） のロード・開始 |

**共通の変更と見積り**　P1 は assets/padmap/devices.txt、表を取り込む .S、sys/dev/usb/pad2_map.c と内部ヘッダ、USB 初期化、実関数の試験と登録を追加。P2〜P5 は後掲 §13 の 4 本を sys/dev/usb/usb_classes.c に接続する。build/sources/common.mk の hid_*.c から分けて明示列挙し、PC-98 の規則と build/sources/ownership.mk に登録する。N5 は sys/hal/input/in2_int.h と pad2_core.c を担当する。

- PC-98 の新規常駐パッド処理は N5（約 180 行、4 枠）。表・変換・各クラス・割当ての写しによるカーネル増分は 0 B。型付き kexports、契約情報、ローダー、既存の USB 資源・入力仲介も常駐するので変更前後を測る。通常・R1 は各カーネルと対の usb.mod を作る。
- PC-98 の製品 USB に加わる量は P1 の表 12〜4,108 B（10 件で 652 B）と検証・探索・換算コード、P2〜P5 のクラスと照合条件。旧 1,300 行から生成器を引くと P1〜P5 合計約 1,100〜1,150 行。実行時は表の参照と件数、割当て最大 64×4 = 256 B、ID 別状態・受信マスク・転送領域も測る。BSS・動的確保はファイル長と分ける。

### PowerMac の選択（ユーザー決定 2026-12-13: 今は手を入れない。材料として残す）

**以下は将来の検討資料。旧案では A を推奨した。** 両機種の USB と N5 の境界が揃い、表やクラスの追加が常駐カーネルを大きくしない。既存 USB の移行費は P0〜P5 と別に計上する。以下の増分は現行製品比の内訳で、バイト数の実測は P1 の受入で行う。

| 比較 | 案 A　P1 の前に USB 本体を部品化 | 案 B　常駐 USB に共通パッド処理を静的リンク |
|---|---|---|
| カーネル像の増分 | N5＋ローダー・型付き公開口・仲介の増分から移設する既存 USB を引く。P1〜P5 は 0 B。内蔵 root 込みの起動像には部品が入る | N5＋表 12〜4,108 B＋P1〜P5 のコード・照合条件・整列。既存 USB は残り、USB 用の新規ローダーは 0 B |
| 変える物 | OHCI・列挙・クラス・service を別リンク。機種資源、入力仲介、poll 呼出し元、64 KiB DMA プールは常駐。下記の媒体・契約も変更 | 現行 pm_usb_boot・poll・統計と OHCI を維持。製品のリンク対象に共通ソースと表を加え、同じ型の関数を直呼び。救済構成からパッド分を除く |
| 受入 | P1 着手前に下記全媒体の実ロード・従来入力・失敗経路と部品上限を確認。続いて P1・IP | 製品で静的収録が 1 回、救済で 0 回、いずれも usb.mod に依存せず従来入力が使えること。P1・IP は共通 |
| 危険 | 再配置・サイズ超過、ペア違い、ロード失敗で USB 鍵盤・マウスも失う。移行条件を満たすまで P1 保留 | 移行は小さいが表・変換が常駐し、更新ごとにカーネルを交換。起動像の容量と両機種の構成差を継続管理する |

**案 A の起動契約**　製品規則 build/targets/ppc-powermac.mk に build/ppc-usb-module.mk を加え、FEP と同じ別リンク・--emit-relocs・mkmod.py --target ppc-powermac を使う。PC-98 の vmkernel 指定は使わない。usb_resident.h の PC-98 固有部を分け、共通入力と機種別提供関数の型付き import を生成する。sys/platform/powermac/usb_load.c が root 確立後、現行 pm_usb_boot の位置で入力開始前に /boot/usb.mod をロードする。

tools/module_schema.py の USB ops v1（initialize のみ）を v2（initialize、poll、stat_view の順、3 枠、export_max 3）へ更新する案とし、両機種の生成物・提供側・呼出し側・ペアを同期する。poll は void (void) で現行の割込み状態保存と 10 ms 間隔を守る。stat_view は void (struct usb_stat_view *) で非診断構成は空を返す。PC-98 の既存駆動は維持し、使わない入口にも空実装を置く。

欠落・ペア違い・版違い・再配置失敗では initialize を呼ばない。初期化失敗も含め、成功まで呼出し先を公開せず、失敗時は tick を残さず、poll は何もせず統計は hosts=NULL、count=0。部品内への参照が残る間は像を解放しない。起動ログに媒体・パス・失敗段・理由を出し、USB 無効で起動を続ける。各失敗を起こして診断と未呼出しを確認する。USB 入力が使えない起動は正常媒体の合格に数えない。

| PowerMac の媒体 | 案 A で実ロードする対 | 案 B の収録 |
|---|---|---|
| 内蔵 root | module_pair.c の起動時検証と root の CRC・長さ確認を通った verified_pair の製品版 | 内蔵 root 用製品カーネルに静的収録 |
| 製品 HDD | product_boot.c の起動計画検証後の pm_distribution_pair に合わせた製品版。インストール後の HDD からもロード | 配布する製品カーネルに静的収録 |
| 救済 FD | build/ppc-fd-root.json に FD 起動カーネルと対のパッドなし版 | FD 用に従来 USB のみ |
| 物理インストール CD | INSTALL_CD_PHYSICAL の起動カーネル専用のパッドなし版。インストール先用の製品版とは分ける | 起動側は従来 USB のみ |

### 正典に反映する差分

#### §5-4　パッドの入口と寿命

旧 attach から map 引数を除き、in2_pad_report_raw を削除する。パッドの宣言を次の 3 口に置換する。

```c
int in2_pad_attach(u8 dev, const IN2_PadCaps *caps,
                   void (*rumble)(void *ctx, u16 l, u16 r), void *ctx);
void in2_pad_report_native(int slot, const IN2_Gamepad *g);
void in2_pad_detach(int slot);
```

部品からはこの 3 口と既存の `int input_src_register(u8 kind, u8 origin, u16 *generation)`、`void input_src_release(u8 src, u16 generation)` を型付き import する。USB 側が登録で得た dev と generation を保持する。登録失敗なら attach せず、attach が負値なら同じ組で release し仮状態を戻す。成功時は返された slot に対応づける。

N5 は 4 枠の dev・能力の写し・前回状態・packet・振動先と前景制御を持つ。GIP/XUSB と P5 の apply 成功時は完成状態だけを report_native に渡す。割当て・raw・axis_seen は USB 側に閉じる。N5 はボタン差分がある時に既存の in2 リングへ PADBTN（x=buttons、y=changed）を積む。現行 input_capture はパッドを受け付けない。振動はコールバックで予約し usb_service で送る。

- 抜去時は報告を止め、保留出力を取り消す。N5 の detach で押下中の離しを通知し、振動先を解除して枠を返す。USB 側は保持した dev・generation で input_src_release する。ここでいう振動停止は予約取消しと送り先解除を指す。既に DEV_DETACHED なので停止転送は送らない。
- 通常のクラス detach で所有する制御要求を取り消し、転送の解体を開始する。usb_class_unsetup_done 後のクラス release で初めて ctx と合成状態・割当てを解放する。
- HC 故障の gone でも上位の解除を行い、未返却の枠と dev を一度だけ返す。転送には触れず、sc・ctx・DMA は隔離したまま保持する。後続の release に依存しない。

#### §5-5　許諾・表・換算

冒頭の許諾見込みと旧換算の段落を次で置換する。Pad2Map・Pad2Raw の型と対応順は維持し、一般 HID の採用には §4 の一意照合を要する。

- SDL_GameControllerDB は zlib。2026-12-13 に抜粋収録と変換物配布を承認済み。追記 §1 の固定版・原文通知・改変記録と本文 §1 の採録条件を転記する。tools/gen_padmap.py が PMAP v1（12 B＋64 B×最大 64 件）を生成し、USB 側が LE で読む。本文 §2 の符号表・換算と追記 §4 の検証・照合を併記する。
- 欠番・未受信・半軸の範囲外は反転前に 0。受信済みの 0 は換算する。32 bit で全域は v=x、正側は 2x−32768（32767 のみ 32767）、負側は min(65535,−2x)−32768。トリガ・ボタンは bit 7 で v=−1−v としてからそれぞれ (v+32768)>>8、v>=0（ボタンは半軸のみ）。デジタル入力は真偽またはトリガ 0/255。スティックは全域だけで、bit 7 と Y 変換の XOR が真なら min(32767,−x)、偽なら x。デッドゾーンなし。

#### §13　段と受入

N5・P0〜P5 の行を次で置換する。P1〜P5 と IP は PC-98 に限る。以下の受入 2 節も §13 に収録し、段の行と §13-1 から直接参照する。

| 段 | ファイル | 依存 | 状態 | 行 | 統合 | 前提 |
|---|---|---|---|---:|---|---|
| N5 | sys/hal/input/pad2_core.c（常駐） | F1・N1・N2 | pad2_slots[4]、能力・状態・振動先・差分 | 180 | IA | AV0 |
| P0〜P5 | P0 tools/gen_padmap.py（ホスト）、P1 padmap.bin・pad2_map.c、P2 xgip_pad.c、P3 xusb_pad.c、P4 hid_report.c、P5 hid_pad.c（C は sys/dev/usb/） | P0 独立、接続は §5-4 の 5 口 | 表・割当て・ID 別状態・転送は USB 側（PC-98 の usb.mod） | 1,300 | [IP](#ip-の受入条件) | P1 以降は PC-98 のみ、USB 段 1 の後。[P1](#p1-の受入条件) |
| PowerMac | 今は手を入れない (2026-12-13) | — | — | — | — | — |

§13-1 の IP 行を置換する。

| I | 入口 | 観測 | 合格 |
|---|---|---|---|
| IP | P0〜P5 | PC-98 の in2_test と実機 USB | [P1 の受入条件](#p1-の受入条件)を満たし、[IP の受入条件](#ip-の受入条件)の全操作に合格 |

##### P1 の受入条件

1. PC-98 で本文 §5 の P1 実関数試験と独立の反転変異を通す。壊れた表では表全体だけを無効にし、鍵盤・マウスを維持し native 経路を遮断しない。各起動媒体でシェル入力と既存マウス操作を確認する。
2. 同一構成で変更前、N5 後、P1 後を分け、リンクマップの所有・二重収録、kernel 各節と圧縮後、部品長・ロード後占有、媒体使用量・空きを製品表と最大 64 件で測る。スタブ・再配置・整列・梱包を含め、usb.mod は image・mem 各 65,536 B、load span 81,920 B、再配置 2,048 件以内。機種側 DMA プールは別計上。P2〜P5 でも再測定し、超過時は内訳と不足量を PM に戻し保留する。
3. PC-98 は通常・R1 の対を確認する。NORMAL に部品と文書を含め、起動 FD と MINIMAL には部品・表・専用文書の追加 0 B。カーネル増分込みで FD の空き 64 KiB 以上と各媒体上限を守る。
4. 各製品の収録表を生成物と全バイト照合する。ゲスト一覧から /sys/licenses/padmap/ の原文・改変記録を参照でき、README.OS32 と一致する。パッドの実機操作は IP で判定する。

##### IP の受入条件

PC-98 実機で in2_test を使い、表示・エラー・状態・イベントを確認する。

1. 未接続 4 枠を照会後、GIP・XUSB・照合済み HID を順に接続する。未照合 HID は登録されない。
2. 各パッドでボタンの押下・保持・離し、軸・トリガを操作し、状態・packet と PADBTN の buttons/changed、変化のない時の重複通知なしを確認する。
3. 前景を切り替え、前景制御と振動の停止を確認する。能力に応じて振動の開始・停止または非対応の応答を確認する。
4. 押下中・振動予約中に抜去し、離し、振動予約の取消しと送り先の解除（停止転送なし）、未接続への復帰、再接続で枠と dev が再利用できることを確認する。HC 故障の gone も別途 §5-4 の返却と隔離を確認する。
