#include "os32api.h"
#include "../../../sys/include/snd_gap_contract.h"
#include <stdio.h>
#include <string.h>

#define PATH_BYTES 256
#define JSON_BYTES 512
static struct snd_gap_read chunk;

static int output(KernelAPI *api, const char *dir, const char *name,
                  u32 kind, u32 offset, u32 bytes, const char *json)
{
    char path[PATH_BYTES];
    int len = snprintf(path, sizeof(path), "%s/%s", dir, name);
    if (len < 0 || len >= (int)sizeof(path)) return OS32_ERR_INVAL;
    int fd = api->sys_open(path, KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_TRUNC);
    if (fd < 0) return fd;
    int rc = 0;
    while (bytes) {
        u32 count = bytes < SND_GAP_CHUNK ? bytes : SND_GAP_CHUNK;
        const void *data = json;
        if (!json) {
            chunk.kind = kind;
            chunk.offset = offset;
            chunk.count = count;
            rc = api->kdebug_call(SND_GAP_READ, &chunk, sizeof(chunk));
            if (rc) break;
            data = chunk.data;
        }
        int written = api->sys_write(fd, data, count);
        if (written <= 0) {
            rc = written ? written : OS32_ERR_IO;
            break;
        }
        if (json) json += written;
        offset += written;
        bytes -= written;
    }
    api->sys_close(fd);
    return rc;
}

static int save(KernelAPI *api, const char *dir)
{
    struct snd_gap_info s;
    int rc = api->kdebug_call(SND_GAP_INFO, &s, sizeof(s));
    if (rc) return rc;
    u32 dma_bytes = s.data_periods * SND_GAP_PERIOD_BYTES;
    u32 tail_bytes = (s.periods - s.data_periods) * SND_GAP_PERIOD_BYTES;
    rc = output(api, dir, "submitted.pcm", SND_GAP_SUBMITTED, 0, s.submitted_bytes, 0);
    if (rc) return rc;
    rc = output(api, dir, "dma.pcm", SND_GAP_DMA, 0, dma_bytes, 0);
    if (rc) return rc;
    rc = output(api, dir, "dma-tail.pcm", SND_GAP_DMA, dma_bytes, tail_bytes, 0);
    if (rc) return rc;
    rc = output(api, dir, "periods.bin", SND_GAP_PERIODS, 0,
                s.periods * sizeof(struct snd_gap_period), 0);
    if (rc) return rc;
    char json[JSON_BYTES];
    int len = snprintf(json, sizeof(json),
                       "{\"device\":\"soft_opna\",\"rate\":%lu,\"period\":%lu,"
                       "\"lead\":%lu,\"stop\":\"%s\",\"rc\":%ld,\"played\":%lu,"
                       "\"written\":%lu,\"underruns\":%lu,\"epoch\":%lu,\"lost\":%lu,"
                       "\"periods\":%lu,\"data_periods\":%lu,\"max_pi_copy_us\":%lu}\n",
                       (unsigned long)s.rate, (unsigned long)s.period, (unsigned long)s.lead,
                       s.drain ? "drain" : "incomplete", (long)s.rc, (unsigned long)s.played,
                       (unsigned long)s.written, (unsigned long)s.underruns,
                       (unsigned long)s.epoch, (unsigned long)s.lost, (unsigned long)s.periods,
                       (unsigned long)s.data_periods, (unsigned long)s.max_pi_copy_us);
    if (len < 0 || len >= (int)sizeof(json)) return OS32_ERR_IO;
    return output(api, dir, "capture.json", 0, 0, (u32)len, json);
}

int main(int argc, char **argv, KernelAPI *api)
{
    int rc;
    if (argc == 2 && !strcmp(argv[1], "arm"))
        rc = api->kdebug_call(SND_GAP_ARM, 0, 0);
    else if (argc == 3 && !strcmp(argv[1], "read"))
        rc = save(api, argv[2]);
    else {
        printf("usage: snd_gap arm | snd_gap read <existing-directory>\n");
        return 1;
    }
    if (rc) printf("snd_gap: %d\n", rc);
    return rc ? 1 : 0;
}
