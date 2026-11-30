#ifndef MUCOM88_PRIVATE_H
#define MUCOM88_PRIVATE_H
#include <stddef.h>
#include <stdint.h>

/* Private ABI. C owns all buffers. Writable spans must be disjoint from
 * every other span. A zero length permits NULL. DATA is the raw LE song
 * body (MU_TOP at DATA+5), borrowed unchanged until state is discarded.
 * Empty DATA selects a silent stream. Allocate size bytes at align alignment. */
struct mucom_event {
    uint32_t tick, cursor;
    uint8_t bank, reg, value, reserved;
};
enum { MUCOM_INVALID = -1, MUCOM_PENDING = -2 };
uint32_t mucom_state_size(void);
uint32_t mucom_state_align(void);
int32_t mucom_init(void *state, uint32_t size, const uint8_t *data, uint32_t len);
/* Precondition: mucom_init returned success on this same state block, and the
 * caller has kept that block (and DATA) intact since; never call it on an
 * uninitialized block or one whose mucom_init failed.
 * Through inclusive tick. Return rows written in order, zero at end.
 * A pending row with zero capacity returns MUCOM_PENDING without advancing.
 * As in the original, draining an infinite cycle that never advances time
 * never completes. mucom_next can hang. Use CTRL+STOP to interrupt playback.
 * Resume at the state's cursor after a short batch. */
int32_t mucom_next(void *state, uint32_t tick, struct mucom_event *rows, uint32_t cap);
/* After draining a tick on initialized state, 1 when all parts ended without loops. */
int32_t mucom_finished(const void *state);
/* Precondition: same as mucom_next (mucom_init succeeded on this block, kept
 * intact). After draining the desired tick with mucom_next, call mucom_stop to
 * emit MSTOP at that tick. Same capacity and resume rules. After the first stop
 * call use only mucom_stop until it returns zero; after it returns zero, do not
 * call mucom_next again until mucom_init succeeds on the block. */
int32_t mucom_stop(void *state, struct mucom_event *rows, uint32_t cap);
/* Stage 0 reports empty/unsupported input to the C diagnostic sink.
 * Locations are 1-based CP932 line and byte. */
typedef void (*mucom_diag)(int32_t code, uint32_t line, uint32_t byte);
int32_t mucom_compile(const uint8_t *src, uint32_t len, uint8_t *out,
                      uint32_t cap, mucom_diag diagnostic);
/* The CLI terminates its process on panic. The OS reclaims owned resources. */
_Noreturn void mucom_abort(void);

/* Optional CLI voice override. bank is NULL or points to 8192 read-only bytes borrowed for this call.
 * zero may be NULL, otherwise success writes one byte. cap includes the NUL.
 * Filename returns the byte count excluding NUL, or zero for no usable path. */
uint32_t mucom_voice_filename(const uint8_t *src, uint32_t len, uint8_t *dest, uint32_t cap);
int32_t mucom_compile_bank(const uint8_t *src, uint32_t len, uint8_t *out, uint32_t cap,
                           mucom_diag diagnostic, uint8_t *zero, const uint8_t *bank);
/* Caller owns info, aligned and disjoint from all other arguments. Initialize
 * size to sizeof(*info) (or a larger allocation) and version to 1. Success
 * fills this prefix, in native byte order. voices holds DEFVOICE entries
 * (original number + 1) in first-use order, followed by zeros. Input and
 * optional 8192-byte bank are borrowed only for this call. Optional tags points
 * to tag_cap writable bytes, disjoint from all spans. Success returns the
 * DATA size and sets tag_size to bytes written (zero if tags is NULL). */
struct mucom_compile_info {
    uint32_t size, version;
    uint16_t jump_count, jump_line, channels, voice_count;
    uint8_t voices[32];
    uint32_t tag_size;
    uint8_t pcm_name[512]; /* NUL-terminated explicit #pcm, empty if absent. */
};
int32_t mucom_compile_info(const uint8_t *src, uint32_t len, uint8_t *out, uint32_t cap,
                           mucom_diag diagnostic, const uint8_t *bank, struct mucom_compile_info *info,
                           uint8_t *tags, uint32_t tag_cap);

/* Inspect initialized song tracks for direct rhythm key-on writes. */
int32_t mucom_direct_rhythm(const void *state);

/* Driver PCM. The caller supplies the complete PCM section (including payload)
 * and owns the 32-entry output. Empty slots become zero. Invalid input returns
 * MUCOM_INVALID and leaves the table intact. Fields use native byte order. */
struct mucom_pcm_voice { uint16_t start, end, volume; };
int32_t mucom_pcm_table(const uint8_t *pcm, uint32_t len, struct mucom_pcm_voice out[32]);
/* After successful mucom_init and before the first mucom_next, copy all 32
 * entries into state. The caller may release or change its table on return. */
int32_t mucom_set_pcm(void *state, const struct mucom_pcm_voice table[32]);
enum { MUCOM_START, MUCOM_BEAT, MUCOM_STOP };
int32_t mucom_play_step(void *state, uint32_t action,
                        int (*write)(void *, uint8_t, uint8_t, uint8_t), void *ctx);
#endif
