#include "syscall_code.h"
#include "ring3_str.h"
#include "ring3_ls.h"
#include "paging.h"

int arch_syscall_layout(unsigned capacity, struct syscall_layout *out)
{
    struct syscall_layout l;
    if (!out || capacity > KAPI_FUNC_CAPACITY) return 0;
    l.stub_off = RING3_USTR_STUB_OFF;
    l.stub_stride = KAPI_STUB_SIZE;
    l.stub_count = capacity;
    l.scratch_off = RING3_USTR_OFF;
    l.scratch_bytes = RING3_USTR_CAP;
    l.ls_off = RING3_LS_SHIM_OFF;
    l.ls_bytes = RING3_LS_SHIM_CAP;
    /* Subtractions bound every addition/multiplication, including capacity=0. */
    if (sizeof(KernelAPI) > l.scratch_off || l.scratch_off > PAGE_SIZE ||
        l.scratch_bytes > PAGE_SIZE - l.scratch_off ||
        l.stub_off < PAGE_SIZE || l.stub_off > l.ls_off ||
        l.stub_count > (l.ls_off - l.stub_off) / l.stub_stride ||
        l.ls_off > RING3_TRAMP_BYTES ||
        l.ls_bytes > RING3_TRAMP_BYTES - l.ls_off) return 0;
    l.total_bytes = RING3_TRAMP_BYTES;
    *out = l;
    return 1;
}
