#include "awacs.h"

const SndBackend *awacs_module_init(void)
{
    return &awacs_backend;
}

const struct {
    u32 version;
    const SndBackend *(*init)(void);
} awacs_module_ops = {1, awacs_module_init};
