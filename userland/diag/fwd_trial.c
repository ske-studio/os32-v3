/* 前方互換の試しの枝だけのプログラム。main には入れない。 */
#include "os32api.h"
#include <stdio.h>

int main(int argc, char **argv, KernelAPI *api)
{
    (void)argc; (void)argv;
    int rc = api->fwd_trial(4);
    printf("fwd_trial: %s (%d)\n", rc == 122 ? "PASS" : "FAIL", rc);
    return rc == 122 ? 0 : 1;
}
