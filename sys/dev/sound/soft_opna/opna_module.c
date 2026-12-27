#include "opna_module_contract.h"
#include "os32_opna/opna_kernel.h"
#include "../../../kern/module/module_runtime.h"
#include "opna_imports.h"
#include "config.h"
#include "os32_kapi_shared.h"

static const struct opna_core_ops *core;
static struct module_handle handle;
static int start(struct module_record *r, u32 entry, u32 *exports)
{
    (void)r; (void)exports;            /* exports の候補は触らない */
    core = ((const struct opna_core_ops *(*)(void))(uptr)entry)();
    return 0;
}
int opna_module_need(void)
{
    if (module_exports(handle)) return 0;
    handle = (struct module_handle){0};            /* 失敗した回の記録は ABSENT に戻っている */
    int rc = module_part_load(&opna_request,
        &(struct module_lifecycle){.start = start}, 0, &handle);
    return !rc ? 0 : rc == MODULE_NO_PAGES ? OS32_ERR_NOSPC : OS32_ERR_NOSYS;
}
int opna_kernel_init(void *s, unsigned n, unsigned char *ram, unsigned m, unsigned *lv)
{ return core->init(s, n, ram, m, lv); }

unsigned opna_kernel_read(void *s, unsigned reg, unsigned status, unsigned *value, unsigned *lv)
{ return core->read(s, reg, status, value, lv); }

unsigned opna_kernel_write(void *s, unsigned reg, unsigned char data, unsigned *lv)
{ return core->write(s, reg, data, lv); }

unsigned opna_kernel_render(void *s, unsigned char *out, unsigned limit, unsigned *edge, unsigned *lv)
{ return core->render(s, out, limit, edge, lv); }

int opna_rhythm_pack(void *s, const unsigned char *pack, unsigned len, unsigned char *pcm, unsigned bytes)
{ return core->rhythm_pack(s, pack, len, pcm, bytes); }
