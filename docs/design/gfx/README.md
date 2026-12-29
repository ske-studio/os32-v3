# gfx/ — 設計
> 状態: **現行 (2026-10-31)** — 出所: DESIGN (D1 で移した)
ソース: `gfx/`

### gfx_vram

- 386 で GUI が成立するかは **CPU 世代ではなく、1 フレームに VRAM へ送る
  ダーティ面積 × 4 プレーン**で決まる。VRAM 書き込みはバスのウェイトで
  頭打ちになり、CPU が速くなっても縮まない。

## 索引

- [画面の面の置き場と合成](../../decisions/gui/SURFACE_PLACEMENT.md)・[窓の面をカードに置く](../../decisions/gui/WINDOW_VRAM_DESIGN.md)

- [gfx/gfx_core](gfx_core.md)

- [sys/kern/gfx/osri/gfx_osri.h](gfx_osri.h.md)
- [sys/kern/gfx/osri/gfx_osri.c](gfx_osri.c.md)
- [sys/kern/gfx/osri/osri_profile.h](osri_profile.h.md)
- [gfx_core_framebuffer](gfx_core_framebuffer.md)
- [gfx_core_surface](gfx_core_surface.md)
