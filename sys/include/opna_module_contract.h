#ifndef OPNA_MODULE_CONTRACT_H
#define OPNA_MODULE_CONTRACT_H
#define OPNA_MODULE_OPS_VERSION 1
struct opna_core_ops {                 /* 5 本とも部品の .text */
    int      (*init)(void *state, unsigned bytes, unsigned char *ram, unsigned ram_bytes, unsigned *level);
    unsigned (*read)(void *state, unsigned reg, unsigned status, unsigned *value, unsigned *level);
    unsigned (*write)(void *state, unsigned reg, unsigned char data, unsigned *level);
    unsigned (*render)(void *state, unsigned char *out, unsigned limit, unsigned *edge, unsigned *level);
    int      (*rhythm_pack)(void *state, const unsigned char *pack, unsigned len, unsigned char *pcm, unsigned pcm_bytes);
};
int opna_module_need(void);            /* 0 / OS32_ERR_NOSYS / OS32_ERR_NOSPC */
void synth_panic(void) __attribute__((noreturn));
#endif
