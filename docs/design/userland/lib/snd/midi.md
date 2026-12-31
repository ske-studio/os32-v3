# Host MIDI の同期 API

[確定設計](../../../../decisions/sound/MIDI_HOST_DESIGN.md) §2〜4、§6、§8 に従う。PC-98 と PowerMac の共有音源表で装置 0 を扱う。PowerMac の ppc_sndl_host は偽音源で確認する。

## midi_host

PROBE は分割読みした 4 バイトを下位から復元し、直後の OPEN に 8 桁で渡す。
404 は空本文だけ NOSYS、本文付きは IO。503 は NOSYS。
AGAIN と FULL は譲って同じ要求を待つ。期限は要求ごとに 100 tick。
OPEN 成功時だけホストの枠を保持し、他は失敗時も閉じる。時刻指定は通信しない。

## midi_api

取得中は count と info をキャッシュし、410・500・断・期限で枠を外す。
同時に HOSTDOWN が判明した場合はこれを優先する。
short と long は確定した status を共有し、RESET 成功で消す。
途中切れとデータ位置の A/D は INVAL、先頭の A/D と任意位置の F 系は NOSYS。
拒否時は全体を送らず以前の status を保つ。表の下限は bind が 18、各 MIDI 入口は添字より大きい欄数を要する。

## midi_abi

表 v1 の 32 欄中 18〜24 を count、info、open、short、long、reset、close の順に使う。
現行 SDK と現行像を組み合わせ、既存の PCM 出力と MIDI 各入口の戻りを確認する。

## midi_link

OPEN と未読要求が占有中の NO_SLOT は同じ rid で再試行し、発音は一度。
SEND の解放では音を保ち、owner 終了で一度消音する。

## ppc_sndl_image

PowerMac のツリー内 USER 用 libos32sndl.a は公開ヘッダを共用し、音像の依存印と
世代刻印を持つ。音像は 0x80080000 から 0x80100000 未満に収める。
外側 64 バイトは LE の PPC32 | SHLIB、入口 0。先頭頁の内表は BE で版 1、
protocol は現行値、32 欄は SDK 順の命令番地とする。予約入口は NOSYS を返す。
先頭頁を含む RO と頁境界からの data・ゼロ補完の長さを ELF・raw と照合する。
map と入力記録で libc の採用メンバーと実パス、刻印対象の divdi3.o を確認し、
libgcc を含めない。protocol だけの LE 化と MIDI open・close の交換をそれぞれ検出する。
PPC 用の配布 SDK は提供しない。製品 HDD 用の収録は ppc_sndl_product で確認する。

## ppc_sndl_exec

PowerMac の通常アプリは音 stub を使うと OSLK に libos32snd を宣言して protocol 4 を刻む。
GUI と音の両方の宣言を持てる。常駐 shell、compat probe、SHLIB への音依存は拒否する。
宣言がなければ protocol は 0。非ゼロの protocol 不一致は拒否する。

7450 の HDD 単独起動で製品 shell から音像の直接実行は拒否し、音アプリを 2 回、非依存アプリを 1 回起動する。
実音像と BSS を 2 頁増やした試験像の各々で、表・コードは USER RO の原本、data/BSS は USER RW の私有複製となる。
初期化前の sound_api は毎回ゼロで、stub から初期化できる。最後の利用者の終了で原本も返し、非依存アプリには音を写像しない。宣言のないアプリでは 0x90000000 直下のスタックが USER RW であることを見る。

同じ起動で `fp_probe` を子の起動ありで 2 回動かす。子の始まりが初期像である事と、KAPI の呼び出し・割り込み・子の終了の後に、親の FPR・v0〜v31・VRSAVE・VSCR が残る事を見る (期待の出所は [arch/ppc](../../../arch/ppc/README.md) の「浮動小数点と AltiVec」)。

初期化前に実 ELF の BSS 各頁と追加 2 頁の両端がゼロであることを確認する。
試験用カーネルで原本または私有複製の 2 頁目の確保を別々に一度だけ失敗させる。
どちらもシェル復帰時に fd が閉じ、原本の一覧と SHLIB 所有頁数が起動前に戻り、
同じ音アプリを再起動できることを確認する。
通常終了と失敗のどちらでも終了した AS の所有頁は 0、exec_as_leftover_pages は増えない。

## ppc_sndl_product

PowerMac 製品の HDD の荷物 (NORMAL と DEBUG) に /sys/lib/libos32snd.shlib と
/usr/bin/sndl_test.bin を収録する。空の出力先から -j4 で製品 USER を一度だけ呼び、
共用 CRT と nano の archive・receipt を一度だけ生成する。片方ずつ更新しても
両方の展開内容が入力と一致すること。7450 の週次導入では ext2 上の両ファイルと
HDD シェルの引数なし sndl_test の PASS・終了値 0 を確認する。
