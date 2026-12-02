#ifndef OS32_USERLAND_SNDRESET_H
#define OS32_USERLAND_SNDRESET_H

#include "os32api.h"

static inline int sndreset_pcm(KernelAPI *api, u32 dev)
{
    SND2_Caps caps;
    int rc = api->snd2_caps(dev, &caps, sizeof caps);
    if (rc) return rc;
    SND2_StreamDesc desc = {.size=sizeof desc, .dev=dev, .fmt=caps.fmt[0]};
    u32 stream;
    rc = api->snd2_stream_open(&desc, &stream);
    if (rc) return rc;
    return api->snd2_stream_close(stream, SND2_CLOSE_ABORT);
}

static inline int sndreset_fm(KernelAPI *api, u32 dev)
{
    u32 handle;
    int rc = api->snd2_chip_open(dev, &handle);
    if (rc) return rc;
    rc = api->snd2_chip_reset(handle);
    int close_rc = api->snd2_chip_close(handle);
    return rc ? rc : close_rc;
}

static inline int sndreset_hardware(KernelAPI *api)
{
    if (api->version < 90) return OS32_ERR_NOTFOUND;
    int count = api->snd2_dev_count ? api->snd2_dev_count() : OS32_ERR_NOSYS;
    if (count == OS32_ERR_NOSYS) return OS32_ERR_NOTFOUND;
    if (count < 0) return count;
    int first_error = 0;
    int result = OS32_ERR_NOTFOUND;
    for (int i = 0; i < count; ++i) {
        SND2_DevInfo info;
        int rc = api->snd2_dev_info(i, &info);
        if (!rc) {
            if (!(info.flags & SND2_DEV_READY) || (info.flags & SND2_DEV_FAULTED)) continue;
            if (info.kind == SND2_KIND_PCM_OUT) rc = sndreset_pcm(api, info.dev);
            else if (info.kind == SND2_KIND_FM && !(info.flags & SND2_DEV_SOFT_CPU)) rc = sndreset_fm(api, info.dev);
            else continue;
            if (!rc) result = 0;
        }
        if (rc && !first_error) first_error = rc;
    }
    return first_error ? first_error : result;
}

#endif
