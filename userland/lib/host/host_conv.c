#include "host_call_internal.h"
#include "os32api.h"

struct ImageSink {
    host_sink_fn sink;
    void *ud;
    int status;
};

static int image_body(void *ctx, const u8 *buf, u32 n)
{
    struct ImageSink *s = ctx;
    if (s->status != 200) return HOST_ESERVICE;
    return s->sink && s->sink(s->ud, buf, n) ? HOST_EABORT : 0;
}

/* Keep the transport mapping in sync with libos32host.c service_error. */
static int service_error(int rc)
{
    if (rc >= 0) return 0;
    switch (rc) {
    case OS32_ERR_HOSTDOWN:
    case OS32_ERR_STALE: return HOST_ELINK;
    case OS32_ERR_NOSYS: return HOST_ENODEV;
    case OS32_ERR_TIMEOUT: return HOST_ETIMEOUT;
    case OS32_ERR_INVAL: return HOST_EINVAL;
    case HOST_ESERVICE: return HOST_ESERVICE;
    case HOST_EABORT: return HOST_EABORT;
    default: return HOST_EIO;
    }
}

int os32_host_conv_image(const char *spec, const char *src,
                         host_sink_fn sink, void *ud, u32 *nbytes, u32 *svc_status)
{
    char line[HOST_REQ_MAX];
    const char *parts[] = { "os32.conv.image CONVERT ", spec, " ", src };
    u32 n = 0;
    struct ImageSink s = { sink, ud, 0 };

    for (u32 i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
        for (const char *p = parts[i]; *p; p++) {
            if (n == sizeof(line)) return HOST_EINVAL;
            line[n++] = *p;
        }
    }
    int rc = host_exchange(line, n, 0, 0, image_body, &s, &s.status, HOST_CALL_TIMEOUT_MS);
    if (svc_status && s.status != 200) *svc_status = s.status;
    if (rc < 0) return service_error(rc);
    if (s.status != 200) return HOST_ESERVICE;
    if (nbytes) *nbytes = (u32)rc;
    return 0;
}
