# MUCOM88 単音基準

入力は OS32 の新規 MML（A パートの c、CRLF）。note.mub は Linux で上流 1.7 の内蔵コンパイラを走らせた出力、note.data はその DATA 区画、note.csv は同じ DATA を内蔵 music2 で再生した順序列。十進 tick,bank,reg,value、tick 0 は MSTART、1–52 は Timer B の INT3、最終 tick の末尾に MSTOP の消音を含む。コンパイルの総カウントは24。試験用で製品像には収録しない。

MUCOM88 © Yuzo Koshiro、Windows 版 ONION software/onitama。上流 https://github.com/onitama/mucom88/tree/2c8adbed5b21a8876bc530925c8308048e254dfc の src/bin_17 と VM に由来。OS32 の加工は上記入力のコンパイル、DATA 抽出、VM のレジスタ書込み採録。U38 により派生資材は CC BY-NC-SA 4.0（https://creativecommons.org/licenses/by-nc-sa/4.0/）。商用配布には作者の合意が必要。添付の license.txt と readme.txt は上流 package/ の原文で、英語部の ND/SA 表記の混在も保存した。

D2 の macro・timing・voice・repeat・lfo は段1の first/ の MUB8 と同じ曲の採録。*.rows は CSV 各行を順に Python の struct.pack("<IBBB", tick, bank, reg, value) で保存したもの。banks.muc は上記と同じコンパイラで採取した6声の追試で、banks と note282 はそれぞれ banks.mub と note.mub を trace で282拍まで再生して停止した列。

voices32 は @1 から @32 を各1拍鳴らす曲、nested は `A [[c]2]2`、looprepeat は `A L[c]2`。各 .muc を同じ Linux 1.7 の内蔵コンパイラと voice.dat でコンパイルし、内蔵 music2 の trace を総カウントの2倍+4拍で停止した。順に68拍1350行、196拍478行、100拍289行。各 .rows は MSTART と MSTOP を含む。

escape は再レビューの反例 `A L[[/c]2]2`。同じ Linux 1.7 でコンパイルし、120拍で停止した329行を収録した。

inner_l は `A [cLd]2`、nested_l は `A [c[Ld]2e]2`、end_l は `A cL`。同じ Linux 1.7 でコンパイル・採録し、順に240拍589行、480拍1121行、300拍693行で停止した。
