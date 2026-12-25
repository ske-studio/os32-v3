#define main df_main
#include "userland/cmds/df.c"
#undef main

static int redirected(int fd) { return 0; }
void os32_msg_bind(const char *scope, void *(*alloc)(unsigned long), unsigned long cap) {}
const char *os32_msg(unsigned long id, const char *en) { return en; }

static int lookup(const char *path, OS32_Stat64 *st, u32 len)
{
    if (len != sizeof(*st)) return OS32_ERR_INVAL;
    *st = (OS32_Stat64){.size = sizeof(*st)};
    return strcmp(path, "/file") ? OS32_ERR_NOTFOUND : 0;
}

static int info(const char *path, u32 index, OS32_FsInfo *out, u32 size)
{
    static const OS32_FsInfo rows[] = {
        {sizeof(*out), 1024, 262144, 9216, "hd0", "/"},
        {sizeof(*out), 512, 2464, 824, "fd0", "/fd"},
        {sizeof(*out), 0, 0, 0, "host", "/host"},
        {sizeof(*out), 1024, 1023, 0, "lo0", "/a"},
        {sizeof(*out), 1024, 1024, 0, "lo1", "/b"},
        {sizeof(*out), 1024, 10239, 0, "hd0p2", "/c"},
        {sizeof(*out), 1024, 10240, 0, "lo3", "/d"},
    };
    if (index >= sizeof(rows)/sizeof(rows[0])) return OS32_ERR_NOTFOUND;
    if (size != sizeof(*out) || (path && (index || strcmp(path, "/file"))))
        return OS32_ERR_INVAL;
    *out = rows[index];
    return 0;
}

int main(int argc, char **argv)
{
    KernelAPI mock = {.sys_isatty = redirected, .sys_stat64 = lookup, .sys_fs_info = info};
    return df_main(argc, argv, &mock);
}
