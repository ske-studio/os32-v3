#ifndef OS32_USERLAND_SNDRESET_H
#define OS32_USERLAND_SNDRESET_H

#include "os32api.h"

static inline int sndreset_hardware(KernelAPI *api)
{
    if (api->version < 90) return OS32_ERR_NOTFOUND;
    int count = api->snd2_dev_count ? api->snd2_dev_count() : OS32_ERR_NOSYS;
    if (count == OS32_ERR_NOSYS) return OS32_ERR_NOTFOUND;
    if (count < 0) return count;
    int result = OS32_ERR_NOTFOUND;
    for (int i = 0; i < count; ++i) {
        SND2_DevInfo info;
        int rc = api->snd2_dev_info(i, &info);
        if (rc) return rc;
        if (info.kind == SND2_KIND_PCM_OUT) {
            SND2_Caps caps;
            rc = api->snd2_caps(info.dev, &caps, sizeof caps);
            if (rc) return rc;
            SND2_StreamDesc desc = {.size=sizeof desc, .dev=info.dev, .fmt=caps.fmt[0]};
            u32 stream;
            rc = api->snd2_stream_open(&desc, &stream);
            if (rc) return rc;
            rc = api->snd2_stream_close(stream, SND2_CLOSE_ABORT);
            if (rc) return rc;
            result = 0;
            continue;
        }
        if (info.kind != SND2_KIND_FM) continue;
        u32 handle;
        rc = api->snd2_chip_open(info.dev, &handle);
        if (rc) return rc;
        rc = api->snd2_chip_reset(handle);
        int close_rc = api->snd2_chip_close(handle);
        if (rc || close_rc) return rc ? rc : close_rc;
        result = 0;
    }
    return result;
}

#endif
