#ifndef OS32_KDEBUG_RESIDENT_CONTRACT_H
#define OS32_KDEBUG_RESIDENT_CONTRACT_H

#include "types.h"
#include "os32_kapi_shared.h"

#define KDEBUG_OPS_VERSION 6U

struct hwdev_core_api;

/* Wire slots 1..19 follow version. */
struct kdebug_ops {
    u32 version;
    void (*selftest_run)(void);
    void (*selftest_post_exec)(void);
    void (*audit)(const char *tag);
    void (*selftest_post_probe)(void);
    void (*crt_diag_bootlog)(void);
    int (*gcap_capture)(int mode, V86Gcap *out);
    int (*gcap_active)(void);
    int (*gcap_keep_if)(void);
    int (*gcap_insn_abort)(int opsize16, u8 op);
    int (*gcap_port_passed)(u16 port);
    int (*gcap_pass_in)(u16 port, int size, u32 *value);
    int (*gcap_pass_out)(u16 port, int size, u32 value);
    void (*gcap_note_in)(u16 port, int size, u32 value);
    void (*gcap_note_out)(u16 port, int size, u32 value);
    void (*gcap_detach)(void);
    void (*gcap_release)(void);
    void (*nic_trace)(u32 stage); /* Normal context only: uses VFS. */
    i32 (*dbg_call)(u32 op, void *buf, u32 size); /* KAPI kdebug_call (S5). */
    const struct hwdev_core_api *(*hwdev_core_get)(void);
};

struct kdebug {
    u32 state, pair_crc, base, base_pa, pages, owner, open_count;
    struct kdebug_ops ops;
};
extern struct kdebug kdebug;

/* Boot only, after dma_pool_init; cooperative, normal kernel context. */
#if defined(PM_LOAD_KDEBUG) && !PM_LOAD_KDEBUG
static inline void kdebug_load(void) {}
#else
void kdebug_load(void);
#endif

const char *kdebug_state_name(int state);

enum kdebug_state {
    KDEBUG_OFF = 0, KDEBUG_RUNNING = 1, KDEBUG_NOT_FOUND = 2,
    /* 3..6 and 9/11/12 come from module_image_result. */
    KDEBUG_NO_PAGES = 7, KDEBUG_SHORT_READ = 8, KDEBUG_INIT_FAILED = 10
};

extern u8 kdebug_post_probe_armed;

static inline void kdebug_audit(const char *tag)
{
    if (kdebug.state == KDEBUG_RUNNING) kdebug.ops.audit(tag);
}

static inline void kdebug_post_probe_once(void)
{
    if (!kdebug_post_probe_armed) return;
    kdebug_post_probe_armed = 0;
    if (kdebug.state == KDEBUG_RUNNING) kdebug.ops.selftest_post_probe();
}

#endif
