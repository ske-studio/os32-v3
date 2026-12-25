/* Dictionary metadata display. Keep byte slices intact, including UTF-8 splits. */
static int ime_info_error(const char *key, int rc)
{
    const char *reason;
    switch (rc) {
    case OS32_ERR_NOSYS: reason = os32_msg(M_NO_FEP); break;
    case OS32_ERR_AGAIN: reason = os32_msg(M_NO_DICT); break;
    case OS32_ERR_NOTFOUND: reason = os32_msg(M_NO_META); break;
    case OS32_ERR_IO: reason = os32_msg(M_META_IO); break;
    case OS32_ERR_STALE: reason = os32_msg(M_STALE); break;
    case OS32_ERR_BUSY: reason = os32_msg(M_BUSY); break;
    case OS32_ERR_INVAL: reason = os32_msg(M_INVALID); break;
    default: reason = os32_msg(M_QUERY); break;
    }
    printf("%s: ime info %s: %s (rc=%d).\n", os32_msg(M_INFO), key, reason, rc);
    return 1;
}

static int ime_info(KernelAPI *api)
{
    static const struct {
        int key;
        const char *name;
    } fields[] = {
        {IME_DICT_INFO_STATUS, "status"},
        {IME_DICT_INFO_FORMAT_VERSION, "format_version"},
        {IME_DICT_INFO_DICT_ID, "dict_id"},
        {IME_DICT_INFO_VARIANT, "variant"},
        {IME_DICT_INFO_ENTRY_COUNT, "entry_count"},
    };
    char chunk[IME_DICT_INFO_CAP];

    for (unsigned int i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
        int offset = 0;
        int n = api->ime_dict_info(fields[i].key, offset, chunk, sizeof(chunk));
        if (n < 0) return ime_info_error(fields[i].name, n);
        if (fields[i].key == IME_DICT_INFO_STATUS) {
            if (strcmp(chunk, "unloaded") == 0)
                return ime_info_error(fields[i].name, OS32_ERR_AGAIN);
        }
        printf("%s: ", fields[i].name);
        while (n > 0) {
            /* Do not decode/re-encode or treat dictionary text as a format. */
            fwrite(chunk, 1, (size_t)n, stdout);
            offset += n;
            n = api->ime_dict_info(fields[i].key, offset, chunk, sizeof(chunk));
        }
        putchar('\n');
        if (n < 0) return ime_info_error(fields[i].name, n);
    }
    return 0;
}
