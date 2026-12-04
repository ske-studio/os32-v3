#ifndef HWDEV_PRIVATE_H
#define HWDEV_PRIVATE_H
#include "../../include/types.h"
#include "sys/dev/video/geforce/diag/recover.h"
#define HWDEV_ABI 1U
#define HWDEV_MODULE_OPS_VERSION 2U
#define HWDEV_KIND_GF6200 1U
#define HWDEV_LIFETIME_FLAGS 7U
#define HWDEV_WORK_MAX_PAGES 269U
/* Resident accessors reread the production module slots on every call. */
struct gf_diag_services {
    const struct gf4_test_ops *(*display)(void);
    const struct gf4_restore_ops *(*restore)(void);
    const struct gf5_test_ops *(*feature5)(void);
    int (*heat_clear)(void);
    struct GfxBackend *backend;
};
extern const struct gf_diag_services *hwdev_gf_services;
struct hwdev_identity {
    u32 abi, size, kind, build_id, profile_version;
    u32 kernel_pair_crc, core_image_crc, contract_crc;
};
struct hwdev_ops {
    u32 abi, size;
    int (*call)(u32 op, void *copied_req, u32 size,
                const struct recover_ops *base,
                struct recover_transport *transport,
                const struct recover_profile *s0);
    void (*release_work)(void);
    void (*display_owner_exit)(int id);
};
struct hwdev_manifest {
    struct hwdev_identity identity;
    u32 version, size, layout_crc, lifetime_flags;
    u32 work_max_pages, dma_max_pages, ops_abi, ops_size, reserved;
};
#endif
