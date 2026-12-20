#include "pcm86.h"
#include "pcm86_module.h"

const SndBackend *pcm86_module_init(void)
{
    return &pcm86_backend;
}

const struct {
    u32 version;
    const SndBackend *(*initialize)(void);
} pcm86_module_ops = {PCM86_MODULE_OPS_VERSION, pcm86_module_init};
