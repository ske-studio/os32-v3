#include "sys/dev/char/np2sysp.h"
#include "check.h"

/* Deliver a timer edge at the last byte of "ver", when port 7EF switches
 * from receiving a command to serving its response. */
#define IO_H
static int masked, pending, inject, polls, long_reply, reads;
static const char *reply = "";
static i16 x, y;
int seamless_mouse_poll(i16 *, i16 *);
static unsigned irq_save(void)
{
    unsigned previous = masked;
    masked = 1;
    return previous;
}
static void irq_restore(unsigned previous)
{
    masked = previous;
    if (pending && !masked) {
        pending = 0;
        ++polls;
        check(seamless_mouse_poll(&x, &y), "NP2 timer coordinates");
    }
}
static void outp(unsigned port, unsigned value)
{
    check(masked, "NP2 command atomicity");
    if (port != NP2PORT_STR) return;
    if (value == 'r' && inject) {
        reply = "version";
        pending = 1;
    }
    if (value == 's') reply = "20,40";
}
static unsigned inp(unsigned port)
{
    check(masked, "NP2 response atomicity");
    ++reads;
    return long_reply ? 'a' : *reply ? *reply++ : 0;
}
#include "sys/dev/char/np2sysp.c"
#include "sys/dev/input/mouse_seamless.c"

static void bound(int (*query)(char *, int), int capacity)
{
    const int sizes[] = {-1, 0, 1, 3, capacity - 1, capacity, capacity + 1};
    for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; ++i) {
        char buf[66];
        int n = sizes[i], stored = n < capacity ? n : capacity;
        stored = stored > 0 ? stored - 1 : 0;
        for (unsigned j = 0; j < sizeof buf; ++j) buf[j] = '!';
        reads = 0;
        check(query(buf, n) == stored && reads == stored, "NP2 response bound");
        check(buf[stored] == (n > 0 ? 0 : '!') && buf[stored + 1] == '!',
              "NP2 terminator");
        for (int j = 0; j < stored; ++j) check(buf[j] == 'a', "NP2 payload");
    }
}
void _start(void)
{
    char buf[12];
    inject = 1;
    check(np2_get_version(buf, sizeof buf) == 7
          && polls == 1 && x == 10 && y == 20 && !masked, "NP2 interleaved query");
    for (int i = 0; i < 8; ++i) check(buf[i] == "version"[i], "NP2 version");
    masked = 1;
    check(np2_get_version(buf, sizeof buf) == 7 && masked && pending && polls == 1,
          "NP2 saved IF");
    irq_restore(0);
    check(polls == 2 && !pending, "NP2 deferred timer");
    inject = 0;
    long_reply = 1;
    bound(np2_get_version, 64);
    bound(np2_get_cpu, 64);
    bound(np2_get_clock, 32);
    bound(np2_check_hostdrv, 32);
    passed();
}
