#include "pcm_contract.h"
#include "sys/hal/sound/snd2.h"
#include "../fm_control/check.h"

/* With an empty device registry the backend open path is unreachable. */
int snd2_open_mode(const SND2_StreamDesc *desc, u32 *id, int v1)
{
    check(0, "unexpected backend open");
    return OS32_ERR_IO;
}

int main(void)
{
    check(pcm_state() == PCM_ST_CLOSED, "PCM initially closed");
    check(pcm_open(PCM_RATE_44100 + 1) == OS32_ERR_INVAL, "unpublished PCM rate refused");
    check(pcm_state() == PCM_ST_CLOSED, "PCM still closed");
    return 0;
}
