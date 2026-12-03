/* Private paired PCM facade; public KAPI and S4 signatures stay unchanged. */
#ifndef PCM_MODULE_H
#define PCM_MODULE_H
#include "pcm_contract.h"
#include "../../../kern/module/module_runtime.h"
#include "../../../kern/irq/irq.h"
#include "../../../kern/mm/dma_pool.h"
#define PCM_MODULE_OPS_VERSION 2u
typedef struct {
    int (*state)(void);
    int (*present)(void);
    void (*tick)(void);
    int (*quiet)(void);
} PcmModuleApi;
#define PCM_MODULE_API_SLOTS 4u
void pcm_module_refill_tick(int dev);
int pcm_module_load(void);
int pcm_module_abort(void);
int pcm_module_quiet(void);
int pcm_module_irq_register(unsigned int irq, irq_handler_fn fn, void *arg, unsigned int flags);
int pcm_module_irq_unregister(unsigned int irq, irq_handler_fn fn, void *arg);
int pcm_module_dma_alloc(u32 size, u32 align, u32 limit, struct dma_buf *out);
unsigned int pcm_module_irq_line(void);
int pcm_module_bios_route(void);
int pcm_module_dma_acquire(const void *owner);
void pcm_module_dma_release(const void *owner, int quarantine);
int pcm_module_dma_free(const struct dma_buf *buf);
#endif
