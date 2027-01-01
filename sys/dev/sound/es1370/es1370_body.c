#include "es1370.h"

const struct {
    u32 version;
    const SndBackend *(*init)(struct es1370_context *);
} es1370_module_ops = {1, es1370_module_init};
