#include "cd_int.h"
#include <stdlib.h>
#include <string.h>

/* MAME cdrom.cpp (9ae08f81)。高密度側の先頭を第 2 セッションとして扱う。 */
int cd_open_gdi(CD *cd, const char *path)
{
    u32 len;
    char *text = cd_text_load(path, &len), *save;
    if (!text) return OS32_ERR_IO;
    char *line = strtok_r(text, "\r\n", &save);
    int tracks = line ? cd_number(cd_word(&line), 99) : -1;
    int rc = OS32_ERR_IO, session = 1;
    for (int i = 1; i <= tracks; i++) {
        line = strtok_r(NULL, "\r\n", &save);
        if (!line || cd_number(cd_word(&line), 99) != i) goto done;
        int lba = cd_number(cd_word(&line), 0x7fffffff);
        int kind = cd_number(cd_word(&line), 4);
        int stride = cd_number(cd_word(&line), 2352);
        char *name = cd_word(&line);
        if (lba < 0 || (kind != 0 && kind != 4) || !name ||
            (stride != 2352 && !(kind == 4 && stride == 2048)) ||
            cd_number(cd_word(&line), 0) || cd_word(&line)) goto done;
        int file = cd_name_add(cd, path, name);
        if (file < 0 || cd->file[file].size % stride) goto done;
        CdSpan s = {.track = i, .lba = lba, .stride = stride, .file = file,
                    .mode = kind ? CD_MODE1 : CD_AUDIO, .count = cd->file[file].size / stride};
        if (lba == 45000) session = 2;
        if (s.lba < cd->toc.leadout || cd_append(cd, s, session,
            lba == 45000 ? 0 : s.lba - cd->toc.leadout, 0)) goto done;
    }
    if (!strtok_r(NULL, "\r\n", &save)) rc = 0;
done:
    free(text);
    return rc;
}
