#include "media_int.h"

extern const MReader mr_raw;
extern const MDecoder md_mpa;

const MReader *const media_readers[] = { &mr_wav, &mr_raw, 0 };
const MDecoder *const media_decoders[] = { &md_pcm, &md_mpa, 0 };
