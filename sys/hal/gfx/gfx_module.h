/* Resident display module state. Publish only after module_start succeeds. */
#ifndef GFX_MODULE_H
#define GFX_MODULE_H

#include "gfx_hal.h"
#include "sys/kern/module/module_runtime.h"
#include <stdbool.h>

#define GFX_BACKEND_ABSENT { .name = "unavailable" }

struct gfx_module {
    struct module_handle handle;
    GfxBackend *backend;
    const void *context;
    int (*started)(struct module_record *, u32 *exports);
    GfxBackend candidate;
    bool registered;
};

int gfx_module_load(struct gfx_module *m, const struct module_request *q);
void gfx_module_withdraw(struct gfx_module *m);
int gfx_module_in_ro(const struct module_record *r, const void *p, u32 bytes);

#endif
