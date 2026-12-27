#include "atapi_module.h"
#include "atapi_imports.h"
#include "config.h"
#include "kprintf.h"

static struct module_handle atapi_handle;
static AtapiModuleApi candidate;

static int atapi_start(struct module_record *r, u32 entry, u32 *exports)
{
    (void)r;
    (void)exports;
    int (*init)(AtapiModuleApi *) = (int (*)(AtapiModuleApi *))(uptr)entry;
    return init(&candidate) ? MODULE_INIT_FAILED : 0;
}

int atapi_module_load(void)
{
    if (atapi_handle.generation) return MODULE_BUSY;
    int rc = module_part_load(&atapi_request,
        &(struct module_lifecycle){.start = atapi_start}, 0, &atapi_handle);
    if (rc == MODULE_INIT_FAILED) return rc;
    if (!rc) rc = dev_register_cd(candidate.device, -1);
    module_part_log("atapi", rc);
    return rc;
}
