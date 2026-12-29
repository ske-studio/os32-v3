#ifndef OS32_RT_OUT_H
#define OS32_RT_OUT_H

/* 標準出力用。書式は %s、%c、%% のみ。
 * 端末以外へは終了まで溜めるので、sys_write(1, ...) と混ぜると順が変わる。 */
void os32_out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
