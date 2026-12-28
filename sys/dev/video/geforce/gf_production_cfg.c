#include "gf_production.h"

static int gf_selected;
void gf_production_select(void)
{
    gf_selected = 1;
}
int gf_production_selected(void)
{
    return gf_selected;
}
