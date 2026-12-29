/* Common ver/About identity lines and bounded line builder. */
#include "ver_backend_contract.h"
#include "bootinfo.h"
#include "display_provider.h"
#include "kdebug_resident_contract.h"
#include "config.h"
#include "kstring.h"

#define VER_VERSION_MAX 20u
#define VER_IDENTITY (OS32_VER_IDENTITY | OS32_VER_INDENT)
STATIC_ASSERT(sizeof(SYS_VERSION) - 1 <= VER_VERSION_MAX, ver_version_length);
STATIC_ASSERT(OS32_VER_COLS < OS32_VER_TEXT, ver_nul_capacity);
STATIC_ASSERT(OS32_VER_LINES >= 16, ver_line_capacity);

void ver_text(VerLineBuilder *b, const char *text)
{
    while (*text && b->used < OS32_VER_COLS)
        b->line->text[b->used++] = *text++;
    if (*text) b->overflow = 1;
    b->line->text[b->used] = '\0';
}

/* Fixed-size snapshot strings need not be scanned beyond their storage. */
static void ver_saved_text(VerLineBuilder *b, const char *text, u32 size)
{
    u32 n = 0;
    while (n < size && text[n]) n++;
    if (n == size) {
        b->overflow = 1;
        return;
    }
    ver_text(b, text);
}

void ver_number(VerLineBuilder *b, u32 value, int hex_digits)
{
    static const char digits[] = "0123456789abcdef";
    char buf[U32_DEC_BUFSIZE];
    u32 n = 0;
    u32 base = hex_digits ? 16u : 10u;
    do {
        buf[n++] = digits[value % base];
        value /= base;
    } while (value || (hex_digits && n < (u32)hex_digits));
    while (n) {
        char one[2] = {buf[--n], '\0'};
        ver_text(b, one);
    }
}

VerLineBuilder ver_line(OS32_VerInfo *out, u32 kind, const char *label)
{
    VerLineBuilder b = {&out->lines[out->count++], label, 0, 0};
    b.line->kind = kind;
    ver_text(&b, label);
    ver_text(&b, ": ");
    return b;
}

void ver_end(VerLineBuilder *b)
{
    if (b->overflow) {
        b->used = 0;
        kmemset(b->line->text, 0, sizeof(b->line->text));
        ver_text(b, b->label);
        ver_text(b, ": unknown");
    }
}

static void __attribute__((cold)) ver_image(const VerSnapshot *s, OS32_VerInfo *out)
{
    VerLineBuilder b;
    b = ver_line(out, VER_IDENTITY, "Image CRC");
    if (s->boot.crc_valid) {
        ver_number(&b, s->boot.image_crc, HEX32_DIGITS);
        ver_text(&b, " ("); ver_number(&b, s->boot.image_size, 0);
        ver_text(&b, " bytes");
        static const char *const loaders[] = {
            [BOOTINFO_SRC_FD] = ", FD loader", [BOOTINFO_SRC_HDD] = ", HDD loader",
            [BOOTINFO_SRC_CD] = ", CD loader", [BOOTINFO_SRC_LAN] = ", LAN loader"
        };
        if (s->boot.source && s->boot.source < sizeof(loaders) / sizeof(loaders[0]))
            ver_text(&b, loaders[s->boot.source]);
        ver_text(&b, ")");
    } else ver_text(&b, "none (loader did not record)");
    ver_end(&b);
}

static void __attribute__((cold)) ver_debug(const VerSnapshot *s, OS32_VerInfo *out)
{
    VerLineBuilder b;
    b = ver_line(out, OS32_VER_DEBUG, "kdebug");
    if (!s->debug_ok) ver_text(&b, "unknown");
    else if (s->debug.kdebug_state == KDEBUG_OFF) ver_text(&b, "off");
    else if (s->debug.kdebug_state == KDEBUG_RUNNING) {
        ver_text(&b, "on (pair ");
        ver_number(&b, s->debug.kdebug_pair_crc, HEX32_DIGITS);
        ver_text(&b, ")");
    } else {
        ver_text(&b, "rejected "); ver_number(&b, s->debug.kdebug_state, 0);
        ver_text(&b, " ");
        ver_text(&b, kdebug_state_name((int)s->debug.kdebug_state));
    }
    ver_end(&b);
    if (s->debug_ok && s->debug.kdebug_state == KDEBUG_RUNNING) {
        b = ver_line(out, OS32_VER_DEBUG, "kdebug pages");
        ver_text(&b, "body="); ver_number(&b, s->debug.kdebug_pages, 0);
        ver_text(&b, " owner="); ver_number(&b, s->debug.kdebug_owner_pages, 0);
        ver_end(&b);
    } else if (s->debug_ok && s->debug.kdebug_state != KDEBUG_OFF) {
        b = ver_line(out, OS32_VER_DEBUG, "kdebug file pair");
        ver_number(&b, s->debug.kdebug_pair_crc, HEX32_DIGITS);
        ver_end(&b);
    }
    b = ver_line(out, OS32_VER_DEBUG, "sqlite stack high-water");
    /* This legacy diagnostic has '=' rather than ': '. */
    b.used -= 2;
    ver_text(&b, "="); ver_number(&b, s->services.stack_used, 0);
    ver_text(&b, " of "); ver_number(&b, s->services.stack_size, 0);
    ver_end(&b);
    b = ver_line(out, OS32_VER_DEBUG | OS32_VER_INDENT, "services");
    ver_saved_text(&b, s->services.state, sizeof(s->services.state));
    ver_text(&b, " public="); ver_number(&b, s->services.public, 0);
    ver_end(&b);
}

static void ver_gfx_value(VerLineBuilder *b, const VerSnapshot *s, const char *backend_name)
{
    if (!backend_name || !s->gfx.width || !s->gfx.height || !s->gfx.bpp)
        ver_text(b, "unknown");
    else {
        ver_text(b, backend_name); ver_text(b, " ");
        ver_number(b, s->gfx.width, 0); ver_text(b, "x");
        ver_number(b, s->gfx.height, 0); ver_text(b, "x");
        ver_number(b, s->gfx.bpp, 0); ver_text(b, " bpp");
    }
    ver_text(b, s->gfx_active ? "; active" : "; GUI target");
}

void __attribute__((cold)) ver_media(const VerSnapshot *s, OS32_VerInfo *out, const char *prefix)
{
    VerLineBuilder b;
    b = ver_line(out, VER_DEVICE, "SND");
    ver_text(&b, prefix);
    ver_text(&b, s->pcm[0] ? s->pcm : "none");
    ver_end(&b);
    if (s->usb.reach || s->usb.idle) {
        b = ver_line(out, VER_DEVICE, "USB tick");
        ver_text(&b, "reach="); ver_number(&b, s->usb.reach, 0);
        ver_text(&b, " deny="); ver_number(&b, s->usb.deny, 0);
        ver_end(&b);
        b = ver_line(out, VER_DEVICE, "USB scan");
        ver_text(&b, "run="); ver_number(&b, s->usb.run, 0);
        ver_text(&b, " idle="); ver_number(&b, s->usb.idle, 0);
        ver_end(&b);
    }
}

void ver_display(const VerSnapshot *s, OS32_VerInfo *out)
{
    VerLineBuilder b;
    const struct gfx_provider *p = display_provider_by_kind(s->gfx_kind);
    b = ver_line(out, VER_DEVICE, "GFX");
    /* gfx2_adapter_info takes its name from the same V1 backend. */
    ver_gfx_value(&b, s, p ? p->v1->name : NULL);
    ver_end(&b);
}

void __attribute__((cold)) ver_format(const VerSnapshot *s, OS32_VerInfo *out)
{
    VerLineBuilder b;
    kmemset(out, 0, sizeof(*out));
    b = ver_line(out, OS32_VER_HEAD, "OS32");
    b.used = 0;
    ver_text(&b, platform_ver_backend.head);
    ver_end(&b);

    platform_ver_backend.devices(s, out);
    b = ver_line(out, VER_IDENTITY, "API");
    ver_text(&b, "v"); ver_number(&b, s->api_version, 0);
    ver_end(&b);
    b = ver_line(out, VER_IDENTITY, "Build");
    ver_saved_text(&b, s->build, sizeof(s->build));
    ver_end(&b);
    if (s->boot_ok) {
        b = ver_line(out, VER_IDENTITY, "Commit");
        ver_saved_text(&b, s->boot.commit, sizeof(s->boot.commit));
        ver_end(&b);
        ver_image(s, out);
    }
    ver_debug(s, out);
}
