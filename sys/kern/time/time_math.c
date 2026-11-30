#include "time_math.h"

unsigned long long time_monotonic_us(unsigned long long us, unsigned long long last)
{
    return us < last ? last : us;
}
