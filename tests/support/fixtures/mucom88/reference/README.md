# MUCOM88 単音基準

入力は OS32 の新規 MML（A パートの c、CRLF）。note.mub は Linux で上流 1.7 の内蔵コンパイラを走らせた出力、note.data はその DATA 区画、note.csv は同じ DATA をbin_music（ver1.2） で再生した順序列。十進 tick,bank,reg,value、tick 0 は MSTART、1–52 は Timer B の INT3、最終 tick の末尾に MSTOP の消音を含む。コンパイルの総カウントは24。試験用で製品像には収録しない。

MUCOM88 © Yuzo Koshiro、Windows 版 ONION software/onitama。上流 https://github.com/onitama/mucom88/tree/2c8adbed5b21a8876bc530925c8308048e254dfc の src/bin_17 と VM に由来。OS32 の加工は上記入力のコンパイル、DATA 抽出、VM のレジスタ書込み採録。U38 により派生資材は CC BY-NC-SA 4.0（https://creativecommons.org/licenses/by-nc-sa/4.0/）。商用配布には作者の合意が必要。添付の license.txt と readme.txt は上流 package/ の原文で、英語部の ND/SA 表記の混在も保存した。

D2 の macro・timing・voice・repeat・lfo は段1の first/ の MUB8 と同じ曲の採録。*.rows は CSV 各行を順に Python の struct.pack("<IBBB", tick, bank, reg, value) で保存したもの。banks.muc は上記と同じコンパイラで採取した6声の追試で、banks と note282 はそれぞれ banks.mub と note.mub を trace で282拍まで再生して停止した列。

voices32 は @1 から @32 を各1拍鳴らす曲、nested は `A [[c]2]2`、looprepeat は `A L[c]2`。各 .muc を同じ Linux 1.7 の内蔵コンパイラと voice.dat でコンパイルし、bin_music（ver1.2） の trace を総カウントの2倍+4拍で停止した。順に68拍1340行、196拍468行、100拍279行。各 .rows は MSTART と MSTOP を含む。

escape は再レビューの反例 `A L[[/c]2]2`。同じ Linux 1.7 でコンパイルし、120拍で停止した319行を収録した。

inner_l は `A [cLd]2`、nested_l は `A [c[Ld]2e]2`、end_l は `A cL`。同じ Linux 1.7 でコンパイル・採録し、順に240拍579行、480拍1111行、300拍683行で停止した。

採録は bin_music を B000h にロードし、WKGET（B=1～11）、MSTART（A=0）、REDOF（A7BCh）の順で開始した。旧 music2 列との差は各曲とも先頭の消音10行のみ。

large は `A [[p3]200]200c` の160拍40,384行。第1拍の定位40,000回と直後のキーオンを含む。double は `A [c/Lp3]2` の160拍418行。
