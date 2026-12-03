#include "pcm_module.h"
#include "pcm_hw.h"

int pcm_module_init(PcmModuleApi *out)
{
    *out = (PcmModuleApi){
        .state = pcm_state,
        .present = pcm_present,
        .tick = pcm_tick, .quiet = pcm_hw_quiet
    };
    pcm_init();
    return pcm_present() ? pcm_hw_register() : 0;
}

const struct {
    u32 version;
    int (*initialize)(PcmModuleApi *);
} pcm_module_ops = {PCM_MODULE_OPS_VERSION, pcm_module_init};
