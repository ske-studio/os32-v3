# gshell の操作音と起動音

[se.rs](../../../../../userland/gshell/src/se.rs) は [GUI_SE_DESIGN](../../../../decisions/sound/GUI_SE_DESIGN.md) §1〜4 の 4 音を扱う。
デスクトップ・ダイアログ・メニューの入口は `request` で番号だけを残す。後の要求で上書きし、起動音の待機中と再生中は上書きしない。
`pending` の間はアプリの待ちで gshell に制御を戻す。

前景の gshell が `step` で実 FM を優先して装置を開き、100 Hz の tick で段を進める。開けなければその要求を捨てる。
入れ替えは同じ装置で 3 声を止めてから書く。ソフト OPNA は毎周 run し、新規に開いた時だけ後続の段を 9 tick 早める。
保持時間に 10 tick 足すのもソフトだけで、閉じる前に reset する。

起動時に `UISND` を読み、0 だけを切とする。Settings で変更すると `consume_boot` が保存に成功した時に `set_on` で反映する。
切にした時、アプリ起動前、全画面中、CUI 切替前と終了時に `stop` が要求を捨てて装置を返す。
