#include "module_image.h"
#include "os32_kapi_shared.h"
#include "os32_generations.h"
#include "le_internal.h"
#include "matrix.h"

/* module_load() uses these resident policy fields before allocating the body. */
int probe(void)
{
    for (unsigned i = 0; i < sizeof(cases)/sizeof(cases[0]); i++) {
        struct test_case *c = &cases[i];
        struct module_image_policy policy = {
            .module_id = c->id, .module_abi_gen = c->abi,
            .pair_image_crc = c->pair, .img_valid = 1,
            .kapi_abi_gen = KAPI_VERSION, .layout_gen = OS32_MEMORY_LAYOUT_GENERATION,
            .ops_version = c->ops, .import_count = c->imports
        };
        if (module_image_header(c->header, MODULE_HEADER_SIZE, c->size, &policy, 0)) return 1;
        policy.pair_image_crc = c->other_pair;
        if (module_image_header(c->header, MODULE_HEADER_SIZE, c->size, &policy, 0)
            != MODULE_PAIR_MISMATCH) return 2;
        policy.module_abi_gen = c->previous;
        if (module_image_header(c->header, MODULE_HEADER_SIZE, c->size, &policy, 0)
            != MODULE_ABI_MISMATCH) return 3;
        policy.module_abi_gen = c->abi;
        for (unsigned j = 0; j < MODULE_WORD_BYTES; j++)
            c->header[MI_ABI * MODULE_WORD_BYTES + j] = c->previous >> (8 * j);
        if (module_image_header(c->header, MODULE_HEADER_SIZE, c->size, &policy, 0)
            != MODULE_ABI_MISMATCH) return 3;
    }
    return 0;
}
