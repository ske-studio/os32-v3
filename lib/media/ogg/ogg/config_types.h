#include <stdint.h>
typedef int16_t ogg_int16_t;
typedef int ogg_int32_t;  /* newlib の int32_t は long。Tremor は int と混ぜて指す */
typedef int64_t ogg_int64_t;
typedef uint16_t ogg_uint16_t;
typedef unsigned int ogg_uint32_t;
typedef uint64_t ogg_uint64_t;
