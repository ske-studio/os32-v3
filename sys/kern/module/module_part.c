#include "module_runtime.h"
#include "platform_module_pair.h"
#include "kprintf.h"

int module_part_load(const struct module_request *part, const struct module_lifecycle *life,
                     const struct module_handle *dep, struct module_handle *out)
{
    struct module_request q = *part;
    q.lifecycle = *life;
    if (dep) { q.dependencies = dep; q.dependency_count = 1; }
    int rc = module_load(&q, out);
    return rc ? rc : module_start(*out);
}

void module_part_log(const char *name, int rc)
{
    u32 pair = 0;
    platform_module_pair(&pair);
    kprintf(KLOG_ATTR, "[%s] module rc=%d pair=%08x\n", name, rc, pair);
}
