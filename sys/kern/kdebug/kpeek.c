/* ======================================================================== */
/*  KPEEK.C — kdebug_call の peek 本体 (TASK_KPEEK §2-4)                      */
/*                                                                          */
/*  KAPI kdebug_call → kdebug ops slot 19 dbg_call → kpeek_call。 */
/*  読むだけで、書く口は持たない。1 回の呼び出しで最大 KDEBUG_PEEK_CHUNK    */
/*  バイトを KdebugPeek.data へ写し、結果は status / fail_addr。              */
/*                                                                          */
/*  -k / -p (RAM、恒等写像): 範囲の全ページを先に調べる — 写像が無ければ    */
/*  NOMAP、PCD/PWT のページ (装置) と機種の予約帯は DENY (K1・R2)。    */
/*  1 ページでも断れば 1 バイトも読まない。fail_addr はそのページの先頭。    */
/*                                                                          */
#include "kpeek.h"
#include "memmap.h"
#include "sys/kern/mm/paging.h"
#include "platform_kpeek.h"

#define KPEEK_PAGE_MASK ((u32)PAGE_SIZE - 1U)

/* 計算した番地 (恒等の RAM、または張ったばかりの窓の VA) から幅どおりに
 * 読む。装置は幅で振る舞いが変わるので幅をそのまま使う。リトルエンディアン
 * で data へ並べる。 */
void kpeek_load(u32 addr, u32 width, u32 len, u8 *out)
{
    u32 i;
    for (i = 0; i < len; i += width) {
        volatile void *p = P2V_IO(addr + i);
        u32 v;
        if (width == 4) v = *(volatile u32 *)p;
        else if (width == 2) v = *(volatile u16 *)p;
        else v = *(volatile u8 *)p;
        out[i] = (u8)v;
        if (width >= 2) out[i + 1] = (u8)(v >> 8);
        if (width == 4) {
            out[i + 2] = (u8)(v >> 16);
            out[i + 3] = (u8)(v >> 24);
        }
    }
}

static u32 kpeek_ram(KdebugPeek *req)
{
    u32 page = req->addr & ~KPEEK_PAGE_MASK;
    u32 last = (req->addr + req->len - 1U) & ~KPEEK_PAGE_MASK;
    for (;;) {
        u32 st = KDEBUG_PEEK_OK;
        if (!paging_is_present(page))
            st = KDEBUG_PEEK_NOMAP;
        else if (paging_pte_flags(page) & (PTE_PCD | PTE_PWT))
            st = KDEBUG_PEEK_DENY;
        else if (platform_kpeek_denied(page))
            st = KDEBUG_PEEK_DENY;
        if (st != KDEBUG_PEEK_OK) {
            req->fail_addr = page;
            return st;
        }
        if (page == last) break;
        page += PAGE_SIZE;
    }
    kpeek_load(req->addr, req->width, req->len, req->data);
    return KDEBUG_PEEK_OK;
}

static u32 kpeek_run(KdebugPeek *req)
{
    u32 w = req->width;
    u32 st;
    if (w != 1U && w != 2U && w != 4U) return KDEBUG_PEEK_WIDTH;
    if (req->len == 0 || req->len > KDEBUG_PEEK_CHUNK) return KDEBUG_PEEK_ARG;
    if ((req->addr | req->len) & (w - 1U)) return KDEBUG_PEEK_ARG;
    if (req->addr + (req->len - 1U) < req->addr) return KDEBUG_PEEK_ARG;
    if (req->flags & ~(u32)KDEBUG_PEEK_F_LAN) return KDEBUG_PEEK_ARG;
    if ((req->flags & KDEBUG_PEEK_F_LAN) && !PLATFORM_KPEEK_LAN)
        return KDEBUG_PEEK_LAN;
    if (req->space == KDEBUG_PEEK_SPACE_RAM) st = kpeek_ram(req);
    else if (req->space == KDEBUG_PEEK_SPACE_MMIO) st = kpeek_mmio(req);
    else return KDEBUG_PEEK_ARG;
    if (st == KDEBUG_PEEK_OK && (req->flags & KDEBUG_PEEK_F_LAN)) {
        st = kpeek_lan_send(req);
        if (st != KDEBUG_PEEK_OK) req->fail_addr = req->addr;
    }
    return st;
}

/* ops slot 19。戻り 0 = 要求を扱った (結果は status)、OS32_ERR_INVAL =
 * buf / size が KdebugPeek でない (1 バイトも書かない)、OS32_ERR_NOSYS =
 * 知らない op。 */
i32 kpeek_call(u32 op, void *buf, u32 size)
{
    KdebugPeek *req = (KdebugPeek *)buf;
    if (op != KDEBUG_OP_PEEK && op != KDEBUG_OP_PEEK_LAN_PROBE)
        return OS32_ERR_NOSYS;
    if (!req || size != sizeof(KdebugPeek)) return OS32_ERR_INVAL;
    if (op == KDEBUG_OP_PEEK_LAN_PROBE) {
        req->status = kpeek_lan_probe(req);
        return 0;
    }
    req->fail_addr = 0;
    req->status = kpeek_run(req);
    if (req->status == KDEBUG_PEEK_ARG || req->status == KDEBUG_PEEK_WIDTH) {
        if (!req->fail_addr) req->fail_addr = req->addr;
    }
    return 0;
}
