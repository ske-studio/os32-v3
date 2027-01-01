/* Foreground-only LOG adapter. Permanent refusal consumes and counts a loss. */
#include "lan_boot.h"
#include "bootlog.h"
#include "kstring.h"
#include "kprintf.h"
#include "boot_token.h"
#include "sys/net/link.h"
#include "sys/net/link_notify.h"
#include "sys/net/host_mailbox.h"
#include "os32/os32_kapi_shared.h"

#define CHUNK_BYTES 256u
#define REQUEST_BYTES 160u
static i32 handle = -1;
static u32 sent, seq, length, written, generation, lost_records, lost_bytes;

/* LOG offsets continue past the frozen boot log, including on host replay. */
static char link_text[512];
static u32 link_len;

void pm_link_log_append(const char *buf, u32 len)
{
    u32 room = sizeof(link_text) - link_len;
    if (len > room) len = room;
    if (!len) return;
    kmemcpy(link_text + link_len, buf, len);
    link_len += len;
}

static void close_request(void)
{
    if (handle >= 0) (void)link_host_close(handle, 0);
    handle = -1;
    written = 0;
}
void pm_link_log_poll(void)
{
    struct HostAlive alive;
    const char *text;
    host_alive_snapshot(&alive);
    /* 新しいホストの HELLO の後も、前の ALIVE が残る。世代が合うまで送らない。 */
    if (!link_hello_ok || !alive.valid || alive.host_generation != link_notify_generation()) {
        close_request();
        return;
    }
    if (generation != alive.host_generation) {
        close_request();
        generation = alive.host_generation;
        sent = seq = length = lost_records = lost_bytes = 0;
    }
    u32 left = bootlog_text(sent, &text);
    if (!left && link_len) {
        u32 off = sent - bootlog_len();
        text = link_text + off;
        left = link_len - off;
    }
    /* Keep the advertised size across partial writes and retries. */
    if (!length) length = left < CHUNK_BYTES ? left : CHUNK_BYTES;
    if (!length) return;
    if (handle < 0) {
        static const char hex[] = "0123456789abcdef";
        char request[REQUEST_BYTES], *p = request;
        u8 boot[16];
        boot_token_get(boot);
        *p++ = 'L'; *p++ = 'O'; *p++ = 'G'; *p++ = ' ';
        for (u32 i = 0; i < 16; i++) {
            *p++ = hex[boot[i] >> 4]; *p++ = hex[boot[i] & 15];
        }
        u32 fields[] = { seq, lost_records, bootlog_dropped() + lost_bytes, 0, length };
        for (u32 i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
            *p++ = ' ';
            p += kutoa_dec(fields[i], p, sizeof(request) - (p - request));
        }
        handle = link_host_open(request, (u32)(p - request), 0);
        return;
    }
    u32 status;
    i32 rc = link_host_status(handle, &status, 0, 0);
    if (rc != OS32_ERR_AGAIN) {
        if (!rc && (status == 200 || (status >= 400 && status < 500))) {
            if (status != 200) {
                lost_records++;
                lost_bytes += length;
            }
            sent += length;
            seq++;
            length = 0;
        }
        close_request();
        return;
    }
    if (written < length) {
        rc = link_host_write(handle, text + written, length - written, 0);
        if (rc > 0) written += (u32)rc;
        else if (rc != OS32_ERR_AGAIN) close_request();
    }
}
