#include "device_reservation.h"

/* Validated device resources and atomic MMIO/RAM reservations. */
/* ======================================================================== */
/*  MMIO 登録と検証済み資源レコード (§3-1・§3-2、T1d、D33・X4)               */
/*                                                                          */
/*  予約権限は資源レコード (decode 範囲 + その根拠) から来る。生の {first,   */
/*  end} だけでは予約できない。1 レコード = decode 区間 1 組 (B10)。         */
/* ======================================================================== */
/* Kernel-owned windows; end == 0 marks an unused slot. Paging holds saved
 * IRQs from its final prepare through PTE/TLB updates and commit. */
static struct ledger_device_map ledger_device_maps[LEDGER_MAX_DEVICE_MAPS];
STATIC_ASSERT(sizeof(ledger_device_maps) == 1024, ledger_device_maps_1024);

int ledger_resource_page_mapped(u32 rid, u32 pfn)
{
    unsigned int flags = irq_save();
    int mapped = 0;
    if (rid < LEDGER_MAX_RESOURCES && ledger_resources[rid].bus &&
        pfn < PHYSMEM_MAX_PFN) {
        const struct ledger_resource *r = &ledger_resources[rid];
        mapped = r->map_first <= pfn && pfn < r->map_end;
        for (u32 i = 0; !mapped && i < LEDGER_MAX_DEVICE_MAPS; i++) {
            const struct ledger_device_map *m = &ledger_device_maps[i];
            if (m->end && m->rid == rid && m->first <= pfn && pfn < m->end)
                mapped = 1;
        }
    }
    irq_restore(flags);
    return mapped;
}

static int verified_width(const struct ledger_resource *r, int committed)
{
    if (r->width_basis >= LEDGER_WB_SIZING &&
        r->width_basis <= LEDGER_WB_GLUE_CONST) return 1;
    return committed && r->pad == 1 && r->width_basis == LEDGER_WB_BARLEN_UPPER &&
           r->bus == LEDGER_BUS_PCI && r->vendor == 0x1023 && r->device == 0x9660 &&
           r->revision == 0xd3 && r->bar <= 2 && !(r->raw_bar & 15U);
}

int ledger_device_map_prepare(u32 owner, u32 rid, u32 first, u32 end,
                              int unmap, u32 *slot)
{
    unsigned int flags = irq_save();
    u32 free_slot = LEDGER_MAX_DEVICE_MAPS;
    int rc = -1, reserved = 0;
    const struct ledger_resource *r;
    if (!online || !slot || !owner_ok(owner) ||
        ledger_owners[owner].kind != LEDGER_KIND_DEVICE ||
        rid >= LEDGER_MAX_RESOURCES || first >= end || end > PHYSMEM_MAX_PFN)
        goto done;
    r = &ledger_resources[rid];
    if (!r->bus || !verified_width(r, 1) ||
        first < r->decode_first || end > r->decode_end) goto done;
    for (u32 i = 0; i < ledger_region_count; i++) {
        const struct ledger_region *g = &ledger_regions[i];
        if (g->type == LEDGER_R_DEVICE && g->owner == owner &&
            g->cache == LEDGER_CACHE_UC && (g->res_mask & (1UL << rid)) &&
            g->first <= first && end <= g->end) reserved = 1;
    }
    if (!reserved) goto done;
    if (unmap) {
        for (u32 i = 0; i < LEDGER_MAX_DEVICE_MAPS; i++) {
            const struct ledger_device_map *m = &ledger_device_maps[i];
            if (m->end && m->owner == owner && m->rid == rid &&
                m->first == first && m->end == end) {
                *slot = i;
                rc = 0;
                goto done;
            }
        }
        goto done;
    }
    /* Physical overlap is forbidden even across different resources/owners.
     * Adjacent windows deliberately retain their separate identities. */
    for (u32 i = 0; i < LEDGER_MAX_RESOURCES; i++) {
        const struct ledger_resource *s = &ledger_resources[i];
        if (s->bus && s->map_first < s->map_end &&
            first < s->map_end && s->map_first < end) goto done;
    }
    for (u32 i = 0; i < LEDGER_MAX_DEVICE_MAPS; i++) {
        const struct ledger_device_map *m = &ledger_device_maps[i];
        if (!m->end) {
            if (free_slot == LEDGER_MAX_DEVICE_MAPS) free_slot = i;
        } else if (first < m->end && m->first < end) goto done;
    }
    if (free_slot == LEDGER_MAX_DEVICE_MAPS) goto done;
    *slot = free_slot;
    rc = 0;
done:
    irq_restore(flags);
    return rc;
}

void ledger_device_map_commit(u32 slot, const struct ledger_device_map *map)
{
    if (map) ledger_device_maps[slot] = *map;
    else ledger_device_maps[slot] = (struct ledger_device_map){0};
}

int ledger_resource_add(const struct ledger_resource *rec, u32 *rid)
{
    u32 i;
    unsigned int flags;
    int ok;
    flags = irq_save();
    ok = 0;
    if (!rec || !rid || !rec->bus || rec->bus > LEDGER_BUS_FIXED ||
        !rec->width_basis || rec->width_basis > LEDGER_WB_PROBE_UNVERIFIED ||
        rec->decode_first > rec->decode_end || rec->decode_end > PHYSMEM_MAX_PFN ||
        rec->map_first > rec->map_end ||
        (rec->map_first < rec->map_end &&
         (rec->map_first < rec->decode_first || rec->map_end > rec->decode_end)))
        goto done;
    /* Adding static provenance must not absorb an already live window. */
    if (rec->map_first < rec->map_end) {
        for (i = 0; i < LEDGER_MAX_DEVICE_MAPS; i++) {
            const struct ledger_device_map *m = &ledger_device_maps[i];
            if (m->end && rec->map_first < m->end && m->first < rec->map_end)
                goto done;
        }
    }
    for (i = 0; i < LEDGER_MAX_RESOURCES && ledger_resources[i].bus; i++) {}
    if (i == LEDGER_MAX_RESOURCES) {
        ledger_res_overflow++;
        goto done;
    }
    ledger_resources[i] = *rec;
    ledger_resources[i].pad = 0;
    *rid = i;
    ok = 1;
done:
    irq_restore(flags);
    return ok;
}

int ledger_resource_set_map(u32 rid, u32 first, u32 end)
{
    unsigned int flags = irq_save();
    int ok = 0;
    if (rid < LEDGER_MAX_RESOURCES && ledger_resources[rid].bus) {
        struct ledger_resource *r = &ledger_resources[rid];
        if ((!first && !end) || (first < end && first >= r->decode_first &&
                               end <= r->decode_end)) {
            if (first != r->map_first || end != r->map_end) {
                for (u32 i = 0; i < LEDGER_MAX_DEVICE_MAPS; i++) {
                    const struct ledger_device_map *m = &ledger_device_maps[i];
                    if (m->end && (m->rid == rid ||
                        (first < m->end && m->first < end))) goto done;
                }
            }
            r->map_first = first;
            r->map_end = end;
            ok = 1;
        }
    }
done:
    irq_restore(flags);
    return ok;
}

/* pending[i] backs spans[i] before publication. Caller holds IRQs saved. */
static int reserve_spans(u32 owner, const struct ledger_span *spans, u32 n,
                         const struct ledger_resource *pending)
{
    struct ledger_span s[LEDGER_MAX_SPANS], t;
    const struct ledger_resource *rr;
    const struct ledger_region *g;
    struct ledger_region *r;
    u32 i, j, k, p, mine, hit;
    u32 count = n;
    /* (e) 正規化の前に span ごとに自分の資源レコードと照合する (B10)。空きの
     * レコードは width_basis 0 なのでここで落ちる。res は根拠のビットにして
     * 先頭の順に並べる。 */
    for (i = 0; i < n; i++) {
        t = spans[i];
        if (t.res >= LEDGER_MAX_RESOURCES) return DEVRES_E_CONFLICT;
        rr = pending ? &pending[i] : &ledger_resources[t.res];
        if (!verified_width(rr, pending != 0) ||
            t.first >= t.end || t.first < rr->decode_first ||
            t.end > rr->decode_end ||
            (t.kind != LEDGER_SPAN_MMIO && t.kind != LEDGER_SPAN_RAM)) return DEVRES_E_CONFLICT;
        /* 以後 kind は区間のキャッシュ属性で持つ (MMIO = UC、RAM = WB)。 */
        t.kind = t.kind == LEDGER_SPAN_MMIO ? LEDGER_CACHE_UC : LEDGER_CACHE_WB;
        t.res = 1UL << t.res;
        for (j = i; j && s[j - 1].first > t.first; j--) s[j] = s[j - 1];
        s[j] = t;
    }
    /* 正規化: 同種の重なる・接する span を併合 (根拠は和)、異種の重なりは拒否。 */
    k = 0;
    for (i = 0; i < n; i++) {
        if (k && s[i].first <= s[k - 1].end && s[i].kind == s[k - 1].kind) {
            if (s[i].end > s[k - 1].end) s[k - 1].end = s[i].end;
            s[k - 1].res |= s[i].res;
        } else {
            if (k && s[i].first < s[k - 1].end) return DEVRES_E_CONFLICT;
            s[k++] = s[i];
        }
    }
    n = k;
    /* 区間の表との照合 (§3-1 の拒否規則 (a)〜(c))。自分の DEVICE 区間は
     * 完全一致の判定に回す。 */
    mine = hit = 0;
    for (j = 0; j < ledger_region_count; j++) {
        g = &ledger_regions[j];
        if (g->type == LEDGER_R_DEVICE && g->owner == owner) {
            mine++;
            for (i = 0; i < n; i++)
                if (g->first == s[i].first && g->end == s[i].end &&
                    g->res_mask == s[i].res && g->cache == s[i].kind) hit++;
            continue;
        }
        if (g->type == LEDGER_R_BACKGROUND) continue;
        for (i = 0; i < n; i++)
            if (s[i].first < g->end && g->first < s[i].end) return DEVRES_E_CONFLICT;
    }
    /* 同 owner は同一集合だけ冪等 (何も変えない)、部分一致は拒否。 */
    if (mine) {
        return !pending && hit == n && mine == n ? DEVRES_OK : DEVRES_E_STATE;
    }
    if (n > LEDGER_MAX_REGIONS - ledger_region_count) return DEVRES_E_CAPACITY;
    /* (d) 管理範囲の中: L2 に owner があれば拒否 (使用中のページ — allocated
     * ⇔ owner ≠ 0 — と永久予約の両方)、RAM 種別 (WB) は全ページ eligible で
     * 管理範囲の内側。 */
    for (i = 0; i < n; i++) {
        if (s[i].kind == LEDGER_CACHE_WB && s[i].end > limit_pfn) return DEVRES_E_CONFLICT;
        for (p = s[i].first; p < s[i].end && p < limit_pfn; p++)
            if (owner_map[p] ||
                (s[i].kind == LEDGER_CACHE_WB && !bit(eligible, p))) return DEVRES_E_CONFLICT;
    }
    /* All fallible work is above this line. */
    if (pending) {
        if (owner != LEDGER_OWNER_GFX)
            ledger_owners[owner] = (struct ledger_owner){
                .kind = LEDGER_KIND_DEVICE, .id = (u8)pending->bdf, .name = "pci"
            };
        for (i = 0; i < count; i++) ledger_resources[spans[i].res] = pending[i];
    }
    ledger_span_sets++;
    for (i = 0; i < n; i++) {
        for (p = s[i].first; p < s[i].end && p < limit_pfn; p++) {
            if (bit(eligible, p)) {
                eligible[p / BITS_PER_U32] &= ~(1UL << (p % BITS_PER_U32));
                total_pages--;
            }
        }
        r = region_put(LEDGER_R_DEVICE, owner, s[i].first, s[i].end, s[i].kind,
                       LEDGER_RF_PERMANENT);
        r->res_mask = s[i].res;
        r->span_set = ledger_span_sets;
    }
    return DEVRES_OK;
}

int ledger_reserve_set(u32 owner, const struct ledger_span *spans, u32 n)
{
    unsigned int flags;
    int ok;
    flags = irq_save();
    ledger_note(LEDGER_OP_RESERVE, owner, LEDGER_CALLER());
    ok = 0;
    if (!online || !paging_boot_context() || !owner_ok(owner) ||
        ledger_owners[owner].kind != LEDGER_KIND_DEVICE || !spans || !n ||
        n > LEDGER_MAX_SPANS) goto done;
    ok = reserve_spans(owner, spans, n, 0) == DEVRES_OK;
done:
    irq_restore(flags);
    return ok;
}

static int same_window(const struct ledger_resource *a, const struct ledger_resource *b)
{
    return a->bus == b->bus && a->bdf == b->bdf && a->bar == b->bar &&
           a->vendor == b->vendor && a->device == b->device &&
           a->revision == b->revision && a->raw_bar == b->raw_bar &&
           a->decode_first == b->decode_first && a->decode_end == b->decode_end;
}

/* Only a DEVICE region binds a record to a group. A record can back several
 * legacy spans, so visit each rid once. Never infer a BDF from owner.id. */
static int existing_group(u32 group, const struct ledger_resource *records,
                          u32 n, u32 *owner, struct ledger_span *spans)
{
    u32 seen = 0, matches = 0;
    for (u32 j = 0; j < ledger_region_count; j++) {
        const struct ledger_region *g = &ledger_regions[j];
        if (g->type != LEDGER_R_DEVICE) continue;
        u32 mask = g->res_mask & ~seen;
        seen |= mask;
        for (u32 rid = 0; rid < LEDGER_MAX_RESOURCES; rid++) {
            if (!(mask & (1UL << rid))) continue;
            const struct ledger_resource *r = &ledger_resources[rid];
            u32 key = g->owner == LEDGER_OWNER_GFX ? DEVRES_GROUP_FIXED :
                      DEVRES_GROUP_PCI(r->bdf);
            if (!r->pad || key != group) {
                for (u32 i = 0; i < n; i++)
                    if (r->bus == LEDGER_BUS_PCI && records[i].bus == LEDGER_BUS_PCI &&
                        records[i].bdf == r->bdf) return DEVRES_E_STATE;
                continue;
            }
            u32 i;
            for (i = 0; i < n; i++)
                if (same_window(r, &records[i]) && r->width_basis == records[i].width_basis &&
                    r->boot_gen == records[i].boot_gen) break;
            if (i == n || spans[i].res != LEDGER_MAX_RESOURCES) return DEVRES_E_STATE;
            spans[i].res = rid;
            *owner = g->owner;
            matches++;
        }
    }
    return matches && matches != n ? DEVRES_E_STATE : DEVRES_OK;
}

int ledger_device_commit(u32 group, const struct ledger_resource *records,
                         u32 n, u32 *owner_out, u32 *rids_out)
{
    struct ledger_resource pending[DEVRES_MAX_DEVICE_RES];
    struct ledger_span spans[DEVRES_MAX_DEVICE_RES];
    u32 owner = 0;
    unsigned int flags = irq_save();
    int rc = DEVRES_E_CTX;
    if (!initialized || !online || !paging_boot_context() ||
        kctx_irq_depth || kctx_exc_depth) goto done;
    rc = DEVRES_E_INVAL;
    if (!records || !owner_out || !rids_out || !n) goto done;
    if (n > DEVRES_MAX_DEVICE_RES) {
        rc = DEVRES_E_CAPACITY;
        goto done;
    }
    for (u32 i = 0; i < n; i++) {
        struct ledger_resource *r = &pending[i];
        *r = records[i];
        /* The kernel caller has already resolved any fixed-group aliases. */
        if (!r->bus || r->bus > LEDGER_BUS_FIXED || r->map_first || r->map_end ||
            r->decode_first >= r->decode_end || r->decode_end > PHYSMEM_MAX_PFN ||
            (group != DEVRES_GROUP_FIXED &&
             (r->bus != LEDGER_BUS_PCI || group != DEVRES_GROUP_PCI(r->bdf)))) goto done;
        r->boot_gen = 1;
        r->pad = 1;
        if (!verified_width(r, 1)) {
            rc = DEVRES_E_UNVERIFIED;
            goto done;
        }
        for (u32 j = 0; j < i; j++) {
            const struct ledger_resource *p = &pending[j];
            if (r->bus == LEDGER_BUS_PCI ?
                p->bus == r->bus && p->bdf == r->bdf && p->bar == r->bar :
                same_window(p, r)) {
                rc = DEVRES_E_STATE;
                goto done;
            }
        }
        spans[i] = (struct ledger_span){r->decode_first, r->decode_end,
                                        LEDGER_SPAN_MMIO, LEDGER_MAX_RESOURCES};
    }
    rc = existing_group(group, pending, n, &owner, spans);
    if (rc != DEVRES_OK) goto done;
    if (!owner) {
        rc = DEVRES_E_CAPACITY;
        owner = LEDGER_OWNER_GFX;
        if (group != DEVRES_GROUP_FIXED) {
            for (owner++; owner < LEDGER_MAX_OWNERS; owner++)
                if (!ledger_owners[owner].kind) break;
            if (owner == LEDGER_MAX_OWNERS) goto done;
        }
        u32 rid = 0;
        for (u32 i = 0; i < n; i++) {
            while (rid < LEDGER_MAX_RESOURCES && ledger_resources[rid].bus) rid++;
            if (rid == LEDGER_MAX_RESOURCES) goto done;
            spans[i].res = rid++;
        }
        rc = reserve_spans(owner, spans, n, pending);
        if (rc != DEVRES_OK) goto done;
    }
    *owner_out = owner;
    for (u32 i = 0; i < n; i++) rids_out[i] = spans[i].res;
done:
    irq_restore(flags);
    return rc;
}
