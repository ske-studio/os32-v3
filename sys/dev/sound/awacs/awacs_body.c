#include "awacs.h"

static const SndBackend *awacs_init(void)
{
    return &awacs_backend;
}

const struct {
    u32 version;
    const SndBackend *(*init)(void);
} awacs_module_ops = {1, awacs_init};
