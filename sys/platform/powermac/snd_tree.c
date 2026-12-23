/* PowerMac3,3 OF properties and register order: PPC_SOUND_DESIGN §2. */
#include "kboot_info.h"
#include "kstring.h"

#define DAVBUS_REG_BYTES 24

static int named(int node, const char *name)
{
    char buf[16];
    int n = ofw_getprop(node, "name", buf, sizeof(buf));
    int len = kstrlen(name);
    return (n == len || (n == len + 1 && !buf[len])) && !kstrncmp(buf, name, len);
}

static int screamer(int node)
{
    u8 id[4];
    char buf[PM_KBOOT_PROP_BYTES];
    if (!named(node, "sound") || ofw_getprop(node, "device-id", id, sizeof(id)) != 4 ||
        id[0] || id[1] || id[2] || id[3] != 5) return 0;
    int n = ofw_getprop(node, "compatible", buf, sizeof(buf));
    for (int i = 0; i < n;) {
        int end = i;
        while (end < n && buf[end]) end++;
        if (end - i == 8 && !kstrncmp(buf + i, "screamer", 8)) return 1;
        i = end + 1;
    }
    return 0;
}

static void walk(int node, int root, unsigned depth, struct pm_snd_boot *out)
{
    if (depth >= PM_KBOOT_ANCESTORS) return;
    for (; node && node != -1 && !out->found; node = ofw_peer(node)) {
        int child = ofw_child(node);
        if (!named(node, "mac-io")) {
            walk(child, root, depth + 1, out);
            continue;
        }
        for (int bus = child; bus && bus != -1; bus = ofw_peer(bus)) {
            if (!named(bus, "davbus")) continue;
            for (int s = ofw_child(bus); s && s != -1; s = ofw_peer(s)) {
                u32 reg, odma;
                if (screamer(s) &&
                    !pm_macio_reg(bus, node, root, 0, PM_SND_REG_BYTES,
                                  DAVBUS_REG_BYTES, &reg, NULL) &&
                    !pm_macio_reg(bus, node, root, 1, PM_SND_ODMA_BYTES,
                                  DAVBUS_REG_BYTES, &odma, NULL)) {
                    *out = (struct pm_snd_boot){reg, odma, 1};
                    return;
                }
            }
        }
    }
}

void pm_snd_capture(int root, struct pm_snd_boot *out)
{
    *out = (struct pm_snd_boot){0};
    walk(ofw_child(root), root, 0, out);
}
