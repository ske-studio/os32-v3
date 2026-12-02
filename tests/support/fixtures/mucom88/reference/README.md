# MUCOM88 単音基準

入力は OS32 の新規 MML（A パートの c、CRLF）。note.mub は Linux で上流 1.7 の内蔵コンパイラを走らせた出力、note.data はその DATA 区画、note.csv は同じ DATA をbin_music（ver1.2） で再生した順序列。十進 tick,bank,reg,value、tick 0 は MSTART、1–52 は Timer B の INT3、最終 tick の末尾に MSTOP の消音を含む。コンパイルの総カウントは24。試験用で製品像には収録しない。

MUCOM88 © Yuzo Koshiro、Windows 版 ONION software/onitama。上流 https://github.com/onitama/mucom88/tree/2c8adbed5b21a8876bc530925c8308048e254dfc の src/bin_17 と VM に由来。OS32 の加工は上記入力のコンパイル、DATA 抽出、VM のレジスタ書込み採録。U38 により派生資材は CC BY-NC-SA 4.0（https://creativecommons.org/licenses/by-nc-sa/4.0/）。商用配布には作者の合意が必要。添付の license.txt と readme.txt は上流 package/ の原文で、英語部の ND/SA 表記の混在も保存した。

親ディレクトリの lengths、limit254、limit0、limit255、tag は OS32 の新規
CRLF 入力。lengths は十六進、空白、負数、16 bit 折返し、tag の「あ」は
CP932。各 .data は上記固定版の Linux 参照機で同名の .muc から採った。
入力を置いたディレクトリで次を実行する（R は参照機の ref ディレクトリ、
n は拡張子を除いた曲名）。出所とライセンスは単音基準と同じ。

```sh
"$R/build/mucom88" -c -g -f mucom88 -v "$R/inputs/voice.dat" -o "$PWD/$n.mub" "$n.muc"
python3 - "$n" <<'PY'
import pathlib, struct, sys
p = pathlib.Path(sys.argv[1])
b = p.with_suffix(".mub").read_bytes()
offset, size = struct.unpack_from("<II", b, 4)
p.with_suffix(".data").write_bytes(b[offset:offset + size])
PY
```

limit254 は音長を 127+127 に分割して次の d に進む。limit0 と limit255 の
参照 DATA はそれぞれ終端 00 と分割後の休符 80 を含む。OS32 でも次の d とチャンネル表を含む DATA 全体を照合する。

octave、counts、volume、instruments、detune、timer、rests、ties、gate、shift、envelopes
も同じ採取手順・条件の CRLF 入力と DATA。instruments は標準 voice.dat を使う。

D2 の macro・timing・voice・repeat・lfo は段1の first/ の MUB8 と同じ曲の採録。*.rows は CSV 各行を順に Python の struct.pack("<IBBB", tick, bank, reg, value) で保存したもの。banks.muc は上記と同じコンパイラで採取した6声の追試で、banks と note282 はそれぞれ banks.mub と note.mub を trace で282拍まで再生して停止した列。

voices32 は @1 から @32 を各1拍鳴らす曲、nested は `A [[c]2]2`、looprepeat は `A L[c]2`。各 .muc を同じ Linux 1.7 の内蔵コンパイラと voice.dat でコンパイルし、bin_music（ver1.2） の trace を総カウントの2倍+4拍で停止した。順に68拍1340行、196拍468行、100拍279行。各 .rows は MSTART と MSTOP を含む。

escape は再レビューの反例 `A L[[/c]2]2`。同じ Linux 1.7 でコンパイルし、120拍で停止した319行を収録した。

inner_l は `A [cLd]2`、nested_l は `A [c[Ld]2e]2`、end_l は `A cL`。同じ Linux 1.7 でコンパイル・採録し、順に240拍579行、480拍1111行、300拍683行で停止した。

採録は bin_music を B000h にロードし、WKGET（B=1～11）、MSTART（A=0）、REDOF（A7BCh）の順で開始した。旧 music2 列との差は各曲とも先頭の消音10行のみ。

large は `A [[p3]200]200c` の160拍40,384行。第1拍の定位40,000回と直後のキーオンを含む。double は `A [c/Lp3]2` の160拍418行。

ssg・envelope・rhythm・sampl2・sampl3 は段1と同じ入力と MUB8、ver1.2 bin_music の first/ から採録した。停止拍は各曲の MaxCount × 2 + 4。sampl2.muc と sampl3.muc は Copyright(C) by Yuzo Koshiro。採録・配布条件は上記と同じ。

sampl1（Copyright(C) by Yuzo Koshiro）は同じ first/ の MUB8 と6148拍の採録。effects.muc は FM・SSG のリバーブと特殊 FM・PCM の追試。上記のコンパイラと mucompcm.bin で MUB8 を作り、84拍で停止した。配布条件は上記と同じ。

fmrev30 と pcmLfoMod はレビューの MUC・MUB8 を ref2 の bin_music で100拍まで採録した列。table_volume は FMVDAT の末尾から CRYDAT・PALDAT・PCMLR・チャンネルワークまでを FM リバーブで読み、table_carrier は SSG の RF0 から FM パンのキャリアビットを読む。table_pan はリズム定位の楽器番号5、6、8、15を通る。各原稿は固定コンパイラの入力バイトを保つため CRLF で収録した。

table_pitch は A・D・K の各4音をコンパイルした後、DATA の各音符の音高バイトの下位4ビットだけを順に12、13、14、15へ変更して採録した。元の MUC にこの変更は含まれない。これら4曲は ref2 と同じ採録器・開始手順で MaxCount × 2 + 4 拍まで再生した。bin_music.dat は同じ固定版の src/bin_17/bin_music.h の配列4517バイト。mucom88_reference が B000h 起点の該当範囲と移植版の表をバイト単位で照合する。配布条件は上記と同じ。

U44 案 C の c_limits は同じ 1.7 と voice.dat でコンパイルし、bin_music で148拍581行を採録した。SSG @15、G p53（楽器5）、半音11、FM リバーブの添字19–27を通る。repeat_zero は反復0を516拍2141行で照合する。ssg33、ssg46、r127 はレビュー8と同じ MUB8 で、演奏時の MUCOM_INVALID を確認する。旧 table_pan・table_pitch・table_volume の表外部分は案 C の全行一致の対象から外れた。

### 段 4 の PCM 比較元

隣の finite.pcm.gz と sampl1.pcm.gz は基点 1b5dbd5 の MUCOM ユーザーランド経路で録音した S16LE ステレオ、22,050 Hz。有限曲は `A @1 v12 o4 l4 cde` の自然終了まで（157,946 フレーム）。sampl1.mub は旧側に現行 rhythm.pak を復号した 6 声を渡し、先頭 220,500 フレームを採った。比較時だけ展開し、有限曲の末尾は装置の 256 フレーム境界までゼロを補う。
