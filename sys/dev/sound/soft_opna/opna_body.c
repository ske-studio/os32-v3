#include "opna_module_contract.h"
#include "os32_opna/opna_kernel.h"
#include "types.h"

static const struct opna_core_ops ops = {opna_kernel_init, opna_kernel_read, opna_kernel_write,
                                         opna_kernel_render, opna_rhythm_pack};
const struct opna_core_ops *opna_module_init(void) { return &ops; }
const struct { u32 version; const struct opna_core_ops *(*init)(void); } opna_module_ops =
    {OPNA_MODULE_OPS_VERSION, opna_module_init};
