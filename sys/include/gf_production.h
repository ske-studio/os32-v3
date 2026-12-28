/* Core GF selection and boot-lifetime return hook. No KDEBUG dependency. */
#ifndef GF_PRODUCTION_H
#define GF_PRODUCTION_H
int gf_production_selected(void);
/* 起動の予約の途中で、使う装置が GeForce に決まった時に 1 回だけ呼ぶ。 */
void gf_production_select(void) __attribute__((weak));
#endif
