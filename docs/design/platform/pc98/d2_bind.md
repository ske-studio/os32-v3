# sys/platform/pc98/d2_bind.c — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_D2_DESIGN (D1 で移した)
ソース: `sys/platform/pc98/d2_bind.c`

```c
/* platform側: 既存driver関数をそのまま表に入れる（型の違う所だけadapter）。 */
void pc98_d2_bind(void) {
    input_register(&pc98_input); mouse_pointer_backend_register(&pc98_mouse_backend);
    port_register(&pc98_port); clock_register(&pc98_clock);
}
/* unsigned long baudとの関数ポインタ型不一致をcastで隠さない。 */
static void pc98_port_init(u32 baud) { serial_init((unsigned long)baud); }
/* sys/platform/pc98/d2_bind.c: 登録前から有効、書換なし。 */
const EmergencyOps emergency_output = {
    pc98_serial_puts_polled, pc98_serial_gate_active
};
```
