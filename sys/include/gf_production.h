/* Core GF selection and boot-lifetime return hook. No KDEBUG dependency. */
#ifndef GF_PRODUCTION_H
#define GF_PRODUCTION_H
int gf_production_selected(void);
/* Called once before gfx_boot_reserve; GUI omitted is supplied as zero. */
void gf_production_configure(const char *gfx, int gui);
#endif
