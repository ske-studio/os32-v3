# Host MIDI の同期 API

[確定設計](../../../../decisions/sound/MIDI_HOST_DESIGN.md) §2〜4、§6、§8 に従う。PC-98 の共有音源表で装置 0 を扱う。PowerMac での提供と実音の判定は別段。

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
この段では配布 SDK と製品媒体への収録は行わない。
