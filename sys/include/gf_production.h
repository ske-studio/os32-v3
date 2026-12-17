/* Core GF selection and boot-lifetime return hook. No KDEBUG dependency. */
#ifndef GF_PRODUCTION_H
#define GF_PRODUCTION_H
/* Four PTs for BAR0, two for BAR2 instmem, 64 shared by BAR1
 * DISPLAY/push/layer-3 views (the aligned 256MiB extent). */
#define GF_PRODUCTION_PT_PAGES 70UL
int gf_production_selected(void);
/* Called once before gfx_boot_reserve; GUI omitted is supplied as zero. */
void gf_production_configure(const char *gfx, int gui);
#endif
