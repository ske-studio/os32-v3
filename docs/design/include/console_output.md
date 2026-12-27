# sys/include/console_output.h — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_D2_DESIGN (D1 で移した)
ソース: `sys/include/console_output.h`

- 通常の直列出力は `port_putchar` を使う。緊急出力はリンク時に固定する。PC-98 は登録前も既定の UART に出し、PowerMac は ESCC の登録後だけ直書きする。

```c
typedef struct EmergencyOps {
    void (*puts_polled)(const char *);
    int (*gate_active)(void);
} EmergencyOps;
extern const EmergencyOps emergency_output; /* platformがリンク時に供給 */
```

- 協調ログは呼出側の `!serial_gate_active()` 判定を保持。例外/二重障害/teardown失敗は従来どおりgateを迂回してpolledへ。
- 緊急表はIRQ/例外/IF=0で呼べる。割当・ロック・通常console・hlt・校正依存待機を使わない。`sys/dev/char/serial.c` の有限spin、改行順、io_waitを維持。
- driver依存の全体撤去ではない。serialfs等drivers側からserialへの呼出し、D2外の装置専用APIは残す。
