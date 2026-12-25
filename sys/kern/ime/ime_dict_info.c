#include "ime_store.h"
#include "redir_access.h"
#include "exec.h"
#include "kstring.h"
#ifdef OS32_FEP_MODULE
#include "fep_imports.h"
#define services_public fep_services_public()
#endif

static int ime_info_slice(const void *value, int len, int offset,
                          char *out, int capacity)
{
    int n = 0;
    if (offset < len) {
        n = len - offset;
        if (n > capacity - 1) n = capacity - 1;
        kmemcpy(out, (const char *)value + offset, (u32)n);
    }
    out[n] = 0;
    return n;
}

static int dictionary_info(int key, int offset, char *out, int capacity)
{
    int entries = ime_kkc_entries();
    const char *value;
    char number[11];
    if (entries < 0 && key != IME_DICT_INFO_STATUS) return OS32_ERR_AGAIN;
    switch (key) {
    case IME_DICT_INFO_STATUS: value = entries < 0 ? "unloaded" : "meta"; break;
    case IME_DICT_INFO_FORMAT_VERSION: value = "1"; break;
    case IME_DICT_INFO_DICT_ID: value = FEP_KKC_ID; break;
    case IME_DICT_INFO_VARIANT: value = "M"; break;
    case IME_DICT_INFO_ENTRY_COUNT:
        number[sizeof(number) - 1] = 0;
        int start = sizeof(number) - 1;
        do {
            number[--start] = '0' + entries % 10;
            entries /= 10;
        } while (entries);
        value = number + start;
        break;
    default: return OS32_ERR_NOTFOUND;
    }
    return ime_info_slice(value, (int)kstrlen(value), offset, out, capacity);
}

int ime_dict_info_facade(int key, int offset, char *out, int capacity)
{
    struct caller_access caller;
    char staging[IME_DICT_INFO_CAP];
    int n;
    if (!services_public) return OS32_ERR_NOSYS;
    if (key < IME_DICT_INFO_STATUS || key > IME_DICT_INFO_CHECKSUM ||
        offset < 0 || capacity < 2 || !out) return OS32_ERR_INVAL;
    if (capacity > IME_DICT_INFO_CAP) capacity = IME_DICT_INFO_CAP;
    if (!caller_access_get(&caller)) return OS32_ERR_INVAL;
    if (!check_caller_write_range(&caller, out, (u32)capacity)) {
        ring3_fault_kill();
        return OS32_ERR_INVAL;
    }
    n = dictionary_info(key, offset, staging, capacity);
    if (n >= 0 && !copy_to_caller(&caller, out, staging, (u32)n + 1))
        return OS32_ERR_IO;
    return n;
}
