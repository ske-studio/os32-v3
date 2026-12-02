#include "v86_io.c"
#include "check.h"

void _start(void)
{
    v86_io_observe = 1;
    for (u16 port = 0xa1; port <= 0xad; port += 2) {
        int expected = port == 0xa1 || port == 0xa3 || port == 0xa5 || port == 0xa9;
        int allowed = 0;
        for (unsigned i = 0; i < sizeof(v86_io_allow) / sizeof(v86_io_allow[0]); ++i) {
            const struct io_range *r = &v86_io_allow[i];
            if (port >= r->start && port <= r->end && (port - r->start) % r->step == 0)
                allowed = 1;
        }
        check(allowed == expected, "KCG guest port selection");
        check(io_is_observed(port) == expected, "KCG observed port selection");
    }
    passed();
}
