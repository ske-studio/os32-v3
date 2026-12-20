# feature/fm owns this selection.
C_FEATURES += sys/dev/sound/fm/fm_module.c sys/hal/sound/snd_wake_tick.c
C_FEATURES += sys/dev/sound/pcm86/pcm86_module.c
INCLUDE_FEATURES += sys/dev/sound/fm
MODULE_FEATURES += fm pcm86
MODULE_MK_fm = build/fm-module.mk
MODULE_MK_pcm86 = build/pcm86-module.mk
