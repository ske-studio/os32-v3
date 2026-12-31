#include "media_int.h"

extern const MReader mr_ps, mr_pull, mr_raw;
extern const MDecoder md_mpa, md_ac3, md_adpcm, md_flac, md_vorbis, md_mpv1, md_mpv;

const MReader *const media_readers[] = { &mr_ps, &mr_wav, &mr_pull, &mr_raw, 0 };
const MDecoder *const media_decoders[] = { &md_pcm, &md_mpa, &md_ac3, &md_adpcm, &md_flac, &md_vorbis, &md_mpv1, &md_mpv, 0 };
