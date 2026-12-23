/* ======================================================================== */
/*  HDATE.C — ホスト (WSL2) の時刻を 1 行表示する (票 N3 §2)                 */
/*                                                                          */
/*  libos32host の host_time を叩くだけ。手動設定は内蔵 date -s を使う。     */
/*  終了コード: 0 成功 / 2 リンク (host link down / timeout / NIC 無し)。     */
/*  ホスト TDD は -DHOST_TEST (host_cmd_host.c (旧版 72755fc95850))。                 */
/* ======================================================================== */

#include "msg_hdate.h"
#ifdef HOST_TEST
static const char *os32_msg(unsigned long id, const char *en) { (void)id; return en; }
#include <stdio.h>
#include <string.h>
#else
#include "os32api.h"
#include "msg/os32_msg.h"
#include <stdio.h>
#include <string.h>
#endif
#include "libos32host.h"

/* 終了コード ([C4]) */
#define HDATE_OK    0
#define HDATE_LINK  2

int main(int argc, char **argv
#ifndef HOST_TEST
         , KernelAPI *api
#endif
         )
{
    char t[HOST_TIME_BUF];
    int rc;

#ifndef HOST_TEST
    if (api->sys_isatty(1)) os32_msg_bind("app:hdate", api->mem_alloc, MSG_HDATE_BUF_BYTES);
#endif
    (void)argc;
    (void)argv;

    rc = host_time(t);
    if (rc == 0) {
        printf("%s\n", t);
        return HDATE_OK;
    }
    if (rc == HOST_ENODEV) printf(os32_msg(M_NIC));
    else if (rc == HOST_ETIMEOUT) printf(os32_msg(M_TIMEOUT));
    else printf(os32_msg(M_LINK));
    return HDATE_LINK;
}
