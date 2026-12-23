#ifndef OS32_PLATFORM_OSRI_H
#define OS32_PLATFORM_OSRI_H

#define PLATFORM_OSRI_PEEK 1
#include "pcm_contract.h"
#include "av_contract.h"

#define platform_osri_mount_busy() 0
#define platform_osri_pcm_busy() (pcm_state() != PCM_ST_CLOSED || snd2_pcm_busy())

#endif
