# sys/platform/pc98/input/kbd.c — PC-98 キーボード受信

> 状態: **現行 (2026-10-31)**

8251 の IRQ1 受信を分類し、キー状態と入力配送を管理する。

## 落とし穴

- **8251 の状態と反射**: コマンド 0x16 は RxE と RTY# HIGH を保つ。0x14 は RTY# を LOW にする (`sys/platform/pc98/input/kbd.c`)。
  IRQ では先に状態を読み、空ならデータを読まない。PE/FE は捨て、OE のみなら受信バイトを使ってエラーを解除する (`sys/platform/pc98/input/kbd.c` の `kbd_irq_handler()`)。
  実データのない IRQ を V86 に反射すると偽のキーになるため、分類結果に従って反射する。
  `make check-kbd-status-host` と起動時のキーボード自己試験が守る。信号線の効果は実機でも確認する。

## 設計の補足

PC-98 の `pc98_boot_input` は共通の `input_bridge_boot` で本体配列、HID 配列、入力方針の順に登録する。続いて `kbd_init` で本体の入力元を確保し、世代番号を使って本体配列に結び付けてから IRQ1 を開く。PowerMac は `pm_usb_boot` で USB の準備と走査の間に同じ橋を初期化する。

両機種とも `legacy_ring.c` の各打鍵に修飾を保存する。IME は `input_shift_state` で取り出した打鍵の修飾を読むので、SHIFT+SPACE の直後に SHIFT を先に離しても切り替わる。現在の押下状態は `input_get_modifiers` で読む。

その先で溢れた打鍵は**カーネルが捨てて数える** (`legacy_ring.c` の満杯分岐で `kbd_dropped` を増やす。KAPI `kbd_dropped_count()` で読む)。

raw 満杯時の CTRL+STOP make は末尾を置換し、捨てた1件を数える。

### U2a. キー入力と文字入力の分離 — 確定 2026-09-04 (Key.code の体系)

事実: カーネルのキー待ち行列は `(scancode << 8) | ascii` の 16bit (sys/platform/pc98/input/kbd.c)。scancode は
PC-98 の 7bit コード (`sys/platform/pc98/input/kbd.h` の `KEY_*`: F1〜F10 = 62h〜6Bh、VF1〜5、ROLL UP/DOWN、
INS/DEL、HELP、XFER/NFER、COPY、STOP、テンキー) で、ascii は変換後の文字 (無ければ 0)。
修飾は `input_get_modifiers` の 5bit (SHIFT 01h / CAPS 02h / KANA 04h / GRPH 08h / CTRL 10h)。
