# libos32msg と表示言語

## 辞書の生成

本体と os32-userland はそれぞれ自分の命令の文言を持ち、common は本体に置く。
外は `--common` で SDK の po から common を借りてヘッダだけを作る。
本体は外の木がある時に `--also os32-userland` で両方を検査し、
本体のヘッダと全区分の messages.db を作る。同じ内容なら書き直さない。
各木の assets/i18n/en.po の区分とキーが原典。ja.po の fuzzy と未訳は英語を使う。
区分は common または app:名前。番号はキーの CRC32 で、共通と個別を合わせても
別のキーと衝突してはならない。意味を変える時は新しいキーを使う。
tools/gen_messages.py は C と Rust の英語定数と、言語・区分・番号を主キーとする
SQLite の messages 表を作る。重複、未知構文、番号と変換型の不一致、Shift JIS に
ない字、max-cols と max-bytes の超過を拒む。引数は最大 9 個、複数の訳には位置指定が要る。

## 起動時の読み込み

組み込み lang [en|ja] は /etc/system.cfg の LANG を表示・変更する。
gshell は起動時に一度だけ読む。未設定と en は確保も DB 接続もしない。
それ以外は /db/messages.db を読み取り専用で開き、自分の区分と common を
番号順で読み、閉じる。各番号は符号なしで比較し、自分の訳が共通訳に優先する。
該当なしならその文の英語を返す。確保・読取・容量不足などの失敗時は
途中まで読んだ訳もすべて捨てて英語で続ける。

## PowerMac の配備

HDD では ext2 の辞書を直接開く。CD・救済 FD から起動した時は英語。導入用の
RAM root には SQLite も辞書も載せない。辞書は HDD の荷物から入る。
