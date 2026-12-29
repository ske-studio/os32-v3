#include "production.h"
#include "kstring.h"

/* STUB(gf-attach): PCI の識別結果と BAR を取得する */
int gf_production_identify(struct gf_production_resources *out)
{
    if (out) kmemset(out, 0, sizeof(*out));
    return -1;
}
