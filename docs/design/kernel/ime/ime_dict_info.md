# sys/kern/ime/ime_dict_info.c — 辞書のメタ情報を返す KAPI `ime_dict_info`

## 口

`ime_dict_info(key, offset, out, capacity)` は UTF-8 のバイト位置から最大 capacity − 1 バイトをコピーし、末尾に NUL を付ける。
容量は 2 以上、上限 256。戻り値は NUL を除く長さ、終端以降は 0。
呼び手の書き込み範囲を確かめ、内部の一時領域から結果だけを渡す。

## 表示 (`ime info`)

`ime dict` と `ime info` は [KKD1](../../tools/kkc_build.md) の状態、形式 1、ID mozc-oss、種類 M、ヘッダの語数を表示する。
起動時に確認した辞書が使える間は STATUS が meta、停止中と段階 0 は unloaded になる。
辞書なしの他のキーは AGAIN、辞書ありで未収録のキーは NOTFOUND、範囲外は INVAL。
公開キーの番号と KAPI の版は保つ。問い合わせでファイルを開かない。
