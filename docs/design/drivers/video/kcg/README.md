# drivers/video/kcg/README — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_A_DESIGN (D1 で移した)
ソース: `drivers/video/kcg/README`

### kcg_module

```c
/* read_ank/read_kanji は既存 kcg_rom_read_* → public_api() → 4枠表 */
```

```c
/* sys/dev/video/kcg/kcg_module.c: module状態とinvalidate呼出しは元の所有者 */
void kcg_v86_restore(void) {
    platform_display_kcg_code(); /* outp(MODE_FF1_PORT,MFF1_KCG_CODE); io_wait(); */
    public_api()->invalidate();
}
```

### V86 ゲストの文字パターン読み出し

通常の V86 は KCG の A1h・A3h (文字コード)、A5h (行)、A9h
(パターン) のバイト I/O を実ポートへ通す。表示 I/O 観測中は同じ
4 ポートを捕捉して実ポートへ中継する。A7h はこの許可に含めない。
