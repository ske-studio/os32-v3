/* この像にはフックの提供者が無い (build/sources/hooks.mk)。宣言の側のヘッダを読む。 */
#define OS32_HOOK_SHLIB 0
#include "exec_shlib.h"
#include "os32_kapi_shared.h"
int exec_shlib_acquire(const char *name, u32 version, int (*cancelled)(void),
                       struct shlib **lib, const char **why)
{
    (void)name;
    (void)version;
    (void)cancelled;
    (void)lib;
    *why = "shared libraries unavailable";
    return EXEC_ERR_INVALID;
}
int exec_shlib_attach(struct addrspace *as, struct shlib *lib) { (void)as; (void)lib; return -1; }
void exec_shlib_addrspace_detach(struct addrspace *as) { (void)as; }
void exec_shlib_release_unused(void) {}
int exec_shlib_read_page(u32 va, u32 frame) { (void)va; (void)frame; return 0; }
