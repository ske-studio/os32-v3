#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define main imgconv_main
#include "userland/cmds/imgconv.c"
#undef main

static int scenario;
static FILE *file;
static const unsigned char payload[] = { 'O', 'S', 0, 255, 'I' };

static u32 tick(void) { return 0; }

static i32 request(const char *req, u32 len)
{
    fwrite(req, 1, len, stderr);
    return scenario == 0 ? OS32_ERR_HOSTDOWN : 1;
}

static i32 status(i32 h, u32 *code, u32 *length)
{
    *code = scenario < 0 ? 200 : scenario;
    *length = scenario == 422 ? 0 : sizeof(payload);
    return 0;
}

static i32 receive(i32 h, void *buf, u32 cap)
{
    static u32 pos;
    if (scenario == 422) return 0;
    u32 n = sizeof(payload) - pos;
    if (n > 3) n = 3;
    if (n > cap) n = cap;
    memcpy(buf, payload + pos, n);
    pos += n;
    return n;
}

static i32 finish(i32 h) { return 0; }

static int create(const char *path, int mode)
{
    if (scenario == -1) return -1;
    file = fopen(path, "wb");
    return file ? 3 : -1;
}

static int save(int fd, const void *buf, u32 n)
{
    if (scenario == -2) return -1;
    return fwrite(buf, 1, n > 2 ? 2 : n, file);
}

static void close_file(int fd) { fclose(file); }

static KernelAPI api = {
    .sys_isatty = redirected,
    .get_tick = tick, .host_open = request, .host_status = status,
    .host_read = receive, .host_close = finish, .sys_open = create,
    .sys_write = save, .sys_close = close_file,
};
KernelAPI *kapi = &api;

int main(int argc, char **argv)
{
    scenario = atoi(argv[1]);
    return imgconv_main(argc - 1, argv + 1, kapi);
}
