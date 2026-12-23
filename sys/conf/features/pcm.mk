# feature/pcm owns this selection.
C_FEATURES += sys/dev/sound/cs4231/pcm_module.c
INCLUDE_FEATURES += sys/dev/sound/cs4231
ifeq ($(PCM_E4_DIAG_BUILD),1)
DIAGNOSTIC_PCM_E4_DIAG_BUILD = sys/dev/sound/cs4231/pcm_e4_diag.c sys/dev/sound/cs4231/pcm_e4_guest.c
DIAGNOSTIC_FLAG_PCM_E4_DIAG_BUILD = -DPCM_E4_DIAG
endif
