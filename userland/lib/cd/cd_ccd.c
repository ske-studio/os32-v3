#include "cd_int.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* CloneCD の Entry と TRACK (BizHawk CCD_format.cs、NP2kai cdd_ccd.c)。 */
typedef struct {
    int session, point, lba;
} Entry;

static int parse(CD *cd, char *text)
{
    Entry entries[100] = {0}, entry = {0};
    int leadout[100] = {0}, mode[100], index0[100];
    memset(mode, -1, sizeof(mode));
    memset(index0, -1, sizeof(index0));
    int track = 0, in_entry = 0, last = 0;
    char *save;
    for (char *line = strtok_r(text, "\r\n", &save); ; line = strtok_r(NULL, "\r\n", &save)) {
        if (!line || *line == '[') {
            if (in_entry && (entry.point == 0xa2 || (entry.point > 0 && entry.point <= 99))) {
                if (entry.session < 1 || entry.lba < 0) return OS32_ERR_IO;
                if (entry.point == 0xa2) leadout[entry.session] = entry.lba;
                else {
                    entries[entry.point] = entry;
                    if (entry.point > last) last = entry.point;
                }
            }
            if (!line) break;
            char *end = strchr(line, ']');
            if (!end) return OS32_ERR_IO;
            *end = 0;
            line++;
            char *section = cd_word(&line);
            if (!section) return OS32_ERR_IO;
            in_entry = !strcasecmp(section, "Entry");
            entry = (Entry){0, 0, -1};
            track = 0;
            if (!strcasecmp(section, "TRACK")) {
                track = cd_number(cd_word(&line), 99);
                if (track < 1) return OS32_ERR_IO;
            }
            continue;
        }
        char *value = strchr(line, '=');
        if (!value) continue;
        *value++ = 0;
        if (!strcasecmp(line, "DataTracksScrambled") && cd_number(value, 0))
            return OS32_ERR_IO;
        if (in_entry) {
            if (!strcasecmp(line, "Session")) entry.session = cd_number(value, 99);
            else if (!strcasecmp(line, "Point")) {
                if (!strncasecmp(value, "0x", 2)) entry.point = strtoul(value, NULL, 16);
                else entry.point = cd_number(value, 255);
            } else if (!strcasecmp(line, "PLBA")) entry.lba = cd_number(value, 0x7fffffff);
        } else if (track) {
            if (!strcasecmp(line, "MODE")) mode[track] = cd_number(value, 2);
            if (!strcasecmp(line, "INDEX 0")) index0[track] = cd_number(value, 0x7fffffff);
        }
    }
    for (int i = 1; i <= last; i++) {
        Entry *e = &entries[i];
        int end = leadout[e->session];
        if (i < last && e[1].session == e->session)
            end = index0[i + 1] >= 0 ? index0[i + 1] : e[1].lba;
        int first = index0[i] >= 0 ? index0[i] : e->lba;
        if (!e->session || mode[i] < 0 || end <= e->lba || first > e->lba)
            return OS32_ERR_IO;
        CdSpan s = {.track = i, .mode = mode[i], .stride = 2352,
                    .lba = first, .off = (u64)first * 2352, .count = end - first};
        if (cd_append(cd, s, e->session, e->lba - first, e->lba - first))
            return OS32_ERR_IO;
    }
    return 0;
}

int cd_open_ccd(CD *cd, const char *path)
{
    if (cd_companion(cd, path, ".img") < 0 || cd->file[0].size % 2352) return OS32_ERR_IO;
    u32 len;
    char *text = cd_text_load(path, &len);
    if (!text) return OS32_ERR_IO;
    int rc = parse(cd, text);
    free(text);
    return rc;
}
