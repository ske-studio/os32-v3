# 字の番号と字形を両機種でそろえる (確定)

> 状態: 確定 (2026-12-29)。起草 fable → Opus と sol のレビュー → 別の Opus の採否 → PM。
> ユーザー「gitに入れない形ならロムからダンプして調べても良いですよ」— ROM の字形はリポジトリにも配布物にも入れない。

## 1. ねらいと事実

`lib/unicode_jis_table.h` にある字 (7,070 組) を、PC-98 と PowerMac で同じに出す。

- PC-98 の文字 ROM は旧い JIS の並び。2 区の後ろ・8 区・84 区 (0x74xx) の字を持たず、罫線は 12 区 (0x2C24 から U+2500 の並び)、¬ は 0x7C7B にある。
- 実機 Ra266 で点の並びを読んで確かめた: 22 組の字は旧字体と新字体が入れ替わって入っている。0x3646 = 堯、0x4B6A = 槇、0x4D5A = 遙、0x6076 = 瑤。
- PowerMac の字のファイルは、番号を euc_jp だけで読むと 13 区と 89〜92 区の 454 字が空白になる。表の逆引きを先に使い、東雲に絵が無ければ補充の 373 字、それも無ければ □ にする (§4)。

## 2. 表の番号 (117 組を変える。組の数と Unicode の順は変えない)

- 罫線 32 字: 0x2C24 + (u − 0x2500)。¬ U+00AC・￢ U+FFE2: 0x7C7B。
- 堯 0x3646・槇 0x4B6A・遙 0x4D5A・瑤 0x6076。
- 組の中で番号を入れ替える 22 組: 鯵鰺 鴬鶯 蛎蠣 撹攪 竃竈 潅灌 諌諫 頚頸 砿礦 蕊蘂 靭靱 賎賤 壷壺 砺礪 梼檮 涛濤 迩邇 蝿蠅 桧檜 侭儘 薮藪 篭籠。
- ROM に無い 35 字は外字にし、Unicode の小さい順に 0x7621〜0x7643: ¶†‡‰Å⇒⇔∀∂∃∇∈∋∝∧∨∬∽≪≫⊂⊃⊆⊇⌒◯♪♭♯ と 凜熙尭槙遥瑶 (Å は表にある U+212B)。
- 表に無い罫線 44 字 (破線を含む) は足さない。PowerMac の側に絵が無い。

## 3. PC-98 の外字

- `sys/platform/pc98/gaiji.c` に `platform_display_kcg_code()` を display.c から移し、その中で 35 字を書く。呼ぶのは 2 か所: 起動の `platform_boot_root_ready` で `kcg_module_load()` の直前に 1 回 (足す)、V86 のゲストから戻る `kcg_v86_restore()` (今のまま。書いた後に控えを捨てる順になっている)。ゲストは外字を書き換えられるので、戻りでも書く。
- 順: 68h ← 0Bh → 字ごとに A1h ← 番号の下位 (21h〜43h)、A3h ← 56h → 行 0〜15 で A5h ← 行|20h、A9h ← 左、A5h ← 行、A9h ← 右 → 68h ← 0Ah。OUT ごとに `io_wait()`。口の番号は今ある定数を使う。垂直同期は待たない。書く間 (3〜5 ms の見積もり) だけ文字画面の漢字が消える。
- 絵は `sys/platform/pc98/gaiji_glyphs.inc` (生成して追跡)。東雲から作るので PowerMac と同じ点になる。

## 4. PowerMac の字のファイル

- `assets/fonts/izumi16-ext.txt` (追跡): 1 行 `U+XXXX <16進 64 桁>` の 373 行。出水 16 ドット (JF-Dot-Izumi16.ttf) の 359 字、∑ (東雲の Σ)、互換漢字 11 字と ￤ の 12 字 (東雲の NFKC の字。￤ は ¦ の絵を 4 ドット右へ)、髙 (出水の 高 を直した手打ち)。頭の註に、元の zip の URL と SHA-256、書体の名前、使用条件、14 字の由来を書く。抜き出しに使った台本は追跡しない。
- 出水を選ぶ理由: 点の濃さと左右の空きが東雲に近い (漢字 6,355 字の平均の点は東雲 82・出水 80・jiskan16s 91、jiskan16s は 94% の字が左端まで使う)。
- `tools/gen_font16.py --ebdt` は、番号 → 字を「表の逆引き (後勝ち)、無ければ今の euc_jp」にする。全角の絵は「東雲 → izumi16-ext → 東雲の U+25A1」の順。字の無い番号は今と同じ空白。半角の道と引数は変えない。
- 残る 72 字 (JIS X 0213 に無い、まれな漢字) は PowerMac で □ になる。PC-98 は ROM の字が出るので、この 72 字だけは両機種で同じにならない。後で直す時は表に行を足す。

## 5. 触るファイル

- `lib/unicode_jis_table.h`、`tools/gen_font16.py` (`--gaiji INPUT OUTPUT` を足す: 表の 76 区を番号順に `static const u8 gaiji_glyphs[35][32]` で出す。0x7621 からの連番でない・東雲に絵が無い時は止める)、`assets/fonts/izumi16-ext.txt`。
- `build/font-fetch.mk`: `shino16.kcgfont` の依存に表と izumi16-ext.txt。手で回す目標 `gaiji-glyphs` (カーネルのビルドからは呼ばない)。
- `sys/platform/pc98/gaiji.c`・`gaiji_glyphs.inc` (新規)、`display.c`・`kernel.c`、`build/platform/pc98.mk`・`build/sources/ownership.mk`。
- 文書: `THIRD_PARTY.md`、`assets/fonts/README.OS32`、`docs/design/tools/gen_font16.md`、`docs/design/lib/utf8.md`、`docs/decisions/ppc/PPC_NOTES.md`。

KAPI・unicode.bin の大きさ・字のファイルの取得と CI は変えない。登録検査は足さない。

## 6. 確かめる事

- 373 字と外字 35 字を並べた絵を 1 回見る (特に 髙 と ￤)。
- NP21/W の文字画面とグラフィック画面、QEMU の PowerMac で、同じファイルを cat する。PowerMac の FD の空き (週次の ppc_fd_media)。
- 実機 1 回: 外字 35 字が文字画面とグラフィック画面に出る事、DOS のゲストから戻った後も残る事 (未確認)。
