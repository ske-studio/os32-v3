# MUCOM88 単音基準

入力は OS32 の新規 MML（A パートの c、CRLF）。note.mub は Linux で上流 1.7 の内蔵コンパイラを走らせた出力、note.data はその DATA 区画、note.csv は同じ DATA を内蔵 music2 で再生した順序列。十進 tick,bank,reg,value、tick 0 は MSTART、1–52 は Timer B の INT3、最終 tick の末尾に MSTOP の消音を含む。コンパイルの総カウントは24。試験用で製品像には収録しない。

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
