#include "fe_rules.h"

int os32_fe_replace_plan(unsigned long long size, unsigned block, unsigned total, unsigned free, const char *dev, unsigned ino, unsigned nlink, unsigned sectors)
{
    return fe_replace_plan(size, block, total, free, dev, ino, nlink, sectors);
}

int os32_fe_is_program(const char *name, unsigned len)
{
    return fe_is_program(name, len);
}
