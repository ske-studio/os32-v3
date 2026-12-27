/* GFX3D_GEFORCE §4.10 */
#include "gf_prop.h"
#include "gf_v2.h"
#include "geforce_module.h"
#include "feature5.h"

static int prop_rc(int rc, bool writing)
{
    switch (rc) {
    case 0: return 0;
    case GF5_ENODEV: case GF5_ENOTSUP: return OS32_ERR_NOSYS;
    case GF5_EINVAL: case GF5_ERANGE: return OS32_ERR_INVAL;
    case GF5_EBUSY: case GF5_ESTATE: return OS32_ERR_BUSY;
    default: return writing ? OS32_ERR_IO : OS32_ERR_NOSYS;
    }
}

static u32 *clock_field(struct gf5_clock *clock, u32 item)
{
    return item == 3 ? &clock->core_khz : &clock->mem_khz;
}

static int clock_change(const struct gf5_test_ops *ops, const struct gfx2_prop_record *prop, bool apply)
{
    const GFX2_Prop *p = &prop->p;
    struct gf5 *ctx = ops->ctx;
    struct gf5_clock now;
    struct gf5_plan plan = {0};
    int rc = ops->clock_read(ctx, &now);
    if (rc || !p->set) return rc;
    /* Only user requests must match a performance entry. Restore uses the saved clock. */
    if (!apply && p->item == 3 && p->value > now.core_khz) {
        u32 uv;
        if (ops->volt_get(ctx, &uv) || gf5_perf_check_voltage(ctx, p->value, uv, false))
            return GF5_EINVAL;
    } else if (!apply) {
        u32 n, i;
        rc = ops->perf_count(ctx, &n);
        if (rc) return rc;
        for (i = 0; i < n; ++i) {
            struct gf5_perf_entry e;
            rc = ops->perf_get(ctx, i, &e);
            if (rc) return rc;
            if (*clock_field(&e.clock, p->item) == p->value) break;
        }
        if (i == n) return GF5_EINVAL;
    }
    *clock_field(&now, p->item) = p->value;
    now.shader_khz = 0; /* Shared PLL follows the core, including on restore. */
    rc = ops->clock_calc(ctx, &now, &plan);
    if (rc || !apply) return rc;
    if (p->item == 4) return ops->ram_prog(ctx, &plan);
    if (prop->restoring && gf5_plan_domain_ceiling(ctx, &plan, false) == GF5_EBUSY) {
        /* Keep the thermal cap, but cool toward the owner's saved shared PLL. */
        ctx->heat.entry_clock.core_khz = ctx->heat.entry_clock.shader_khz = p->value;
        return GF5_EBUSY;
    }
    rc = ops->clock_prog(ctx, &plan);
    if (!rc) ctx->heat.down_active = false;
    return rc;
}

/* Only the duty is returned to the caller. Keep the original AUTO
 * policy even if a performance entry changes cstate before owner exit. */
static u32 fan_snapshot(const struct gf5_fan_saved *fan, u32 duty)
{
    return duty | (fan->cstate << 8) | (fan->mode << 16) | (fan->min_duty << 24);
}

static u32 fan_floor(const struct gf5_fan_saved *fan, u32 saved)
{
    return fan->min_duty ? fan->min_duty : (saved & 0xff);
}

static int fan_check(const struct gf5_test_ops *ops, const struct gfx2_prop_record *prop,
                     u32 percent, bool automatic)
{
    struct gf5 *ctx = ops->ctx;
    u32 duty;
    bool stage = prop->p.item == 8;
    int rc = ops->fan_get(ctx, &duty);
    if (stage && rc == GF5_ENODEV) return 0;
    if (stage && (!percent || percent > 100)) return OS32_ERR_INVAL;
    if (rc) return OS32_ERR_NOSYS;
    if (!prop->p.set) return 0;
    u32 saved = prop->dirty & (1u << 2) ? (u32)prop->saved[2] : fan_snapshot(&ctx->fan, duty);
    u32 floor = fan_floor(&ctx->fan, saved);
    u32 original = saved & 0xff;
    if (!automatic && (!percent || percent > 100)) return OS32_ERR_INVAL;
    if (!floor || floor > ctx->fan.max_duty) return OS32_ERR_NOSYS;
    if (((saved >> 16) & 0xff) != GF5_FAN_AUTO &&
        (original < floor || original > ctx->fan.max_duty)) return OS32_ERR_NOSYS;
    if (!automatic && !stage && percent < floor) return OS32_ERR_INVAL;
    return 0;
}

int gf_prop_check(struct gf_v2 *g, const GFX2_Prop *p)
{
    const struct gfx2_prop_record *prop = (const void *)p;
    const struct gf5_test_ops *ops = gf_v2_features();
    if (p->item == 6 || p->item == 7)
        return p->head >= 2 || (p->set && p->value > (p->item == 6 ? 255u : 63u))
            ? OS32_ERR_INVAL : 0;
    if (!ops) return OS32_ERR_NOSYS;
    struct gf5 *ctx = ops->ctx;
    struct gf5_thermal t;
    u32 value;
    int rc;
    switch (p->item) {
    case 1: rc = ops->therm_read(ctx, &t); break;
    case 2: return fan_check(ops, prop, p->value, p->value == 0xffffffff);
    case 3: case 4: rc = clock_change(ops, prop, false); break;
    case 5:
        rc = ops->volt_get(ctx, &value);
        if (!p->set) break;
        if (rc || gf5_volt_check_uv(ctx, p->value)) return OS32_ERR_INVAL;
        if (p->value < value) {
            struct gf5_clock now;
            if (ops->clock_read(ctx, &now)) return OS32_ERR_INVAL;
            rc = gf5_perf_check_voltage(ctx, now.core_khz, p->value, true);
            if (!rc && ctx->heat.down_active)
                rc = gf5_perf_check_voltage(ctx, ctx->heat.entry_clock.core_khz, p->value, true);
        }
        break;
    case 8:
        rc = ops->perf_count(ctx, &value);
        if (!rc && !value) return OS32_ERR_NOSYS;
        if (!rc && p->set) {
            struct gf5_perf_entry entry;
            if (p->value >= value) return OS32_ERR_INVAL;
            rc = ops->perf_get(ctx, p->value, &entry);
            struct gf5_plan plan;
            if (!rc) rc = ops->clock_calc(ctx, &entry.clock, &plan);
            if (!rc) return fan_check(ops, prop, entry.fanspeed, false);
        }
        break;
    default: return OS32_ERR_INVAL;
    }
    return prop_rc(rc, false);
}

static int head_value(struct gf_v2 *g, const GFX2_Prop *p, bool write, u32 *value)
{
    struct gf_io *io = &g->ch->f->io;
    u32 offset = p->head * 0x2000, port = 0x6013d4 + offset;
    int rc;
    if (p->item == 7) {
        u32 addr = 0x680634 + offset;
        if (write) rc = io->write(io->opaque, 0, addr, 4, *value);
        else {
            rc = io->read(io->opaque, 0, addr, 4, value);
            if (!rc) *value &= 63;
        }
    } else {
        rc = io->write(io->opaque, 0, port, 1, 0x45);
        if (!rc && write) {
            *value &= 0xfc;
            rc = io->write(io->opaque, 0, port + 1, 1, *value ? 0x80 : 0);
        } else if (!rc) rc = io->read(io->opaque, 0, port + 1, 1, value);
        if (!rc && *value) {
            rc = io->write(io->opaque, 0, port, 1, 0x5b);
            if (!rc) rc = write ? io->write(io->opaque, 0, port + 1, 1, *value)
                                : io->read(io->opaque, 0, port + 1, 1, value);
        }
    }
    return rc ? (write ? OS32_ERR_IO : OS32_ERR_NOSYS) : 0;
}

static int fan_change(const struct gf5_test_ops *ops, const struct gfx2_prop_record *prop)
{
    struct gf5 *ctx = ops->ctx;
    u32 saved = prop->saved[2];
    enum gf5_fan_mode mode = (saved >> 16) & 0xff;
    if (prop->restoring || prop->p.value == 0xffffffff) {
        ctx->fan.cstate = (saved >> 8) & 0xff;
        if (!prop->restoring || mode == GF5_FAN_AUTO)
            return ops->fan_mode_set(ctx, GF5_FAN_AUTO);
        int rc = gf5_fan_manual(ctx, saved & 0xff);
        if (rc || mode == GF5_FAN_MANUAL) return rc;
        return ops->fan_mode_set(ctx, GF5_FAN_NONE);
    }
    return gf5_fan_manual(ctx, prop->p.value);
}

/* Exit emits voltage before core. Defer a decrease until the core has
 * actually been restored. A lone voltage write has no paired clock. */
static int restore_pair(const struct gf5_test_ops *ops, const struct gfx2_prop_record *prop)
{
    struct gf5 *ctx = ops->ctx;
    u32 saved = prop->saved[5], current;
    int rc = ops->volt_get(ctx, &current);
    if (rc) return rc;
    if (prop->p.item == 5)
        return saved > current ? ops->volt_set(ctx, saved) : 0;
    if (saved > current) return GF5_ESTATE;
    rc = clock_change(ops, prop, true);
    if (!rc && saved < current) rc = ops->volt_set(ctx, saved);
    return rc;
}

int gf_prop_set(struct gf_v2 *g, const GFX2_Prop *p)
{
    const struct gfx2_prop_record *prop = (const void *)p;
    const struct gf5_test_ops *ops = gf_v2_features();
    u32 value = p->value;
    if (p->item == 6 || p->item == 7) return head_value(g, p, true, &value);
    if (!ops) return OS32_ERR_NOSYS;
    struct gf5 *ctx = ops->ctx;
    int rc;
    if (prop->restoring && (p->item == 3 || p->item == 5) &&
        (prop->dirty & (1u << 3)) && (prop->dirty & (1u << 5)))
        return prop_rc(restore_pair(ops, prop), true);
    if (p->item == 2 && !(prop->dirty & (1u << 2))) return OS32_ERR_NOSYS;
    if ((p->item == 2 || p->item == 8) && (prop->dirty & (1u << 2))) {
        u32 floor = fan_floor(&ctx->fan, prop->saved[2]);
        if (!floor || floor > ctx->fan.max_duty) return OS32_ERR_NOSYS;
        ctx->fan.min_duty = floor;
    }
    switch (p->item) {
    case 2:
        rc = fan_change(ops, prop);
        if (prop->restoring) ctx->fan.min_duty = (u32)prop->saved[2] >> 24;
        break;
    case 3: case 4: rc = clock_change(ops, prop, true); break;
    case 5: rc = ops->volt_set(ctx, value); break;
    case 8:
        rc = ops->perf_select(ctx, value);
        if (!rc) ctx->heat.down_active = false;
        break;
    default: return OS32_ERR_INVAL;
    }
    return prop_rc(rc, true);
}

int gf_prop_get(struct gf_v2 *g, const GFX2_Prop *p, i32 *v)
{
    const struct gf5_test_ops *ops = gf_v2_features();
    u32 value = 0;
    if (p->item == 6 || p->item == 7) {
        int rc = head_value(g, p, false, &value);
        if (!rc) v[0] = v[1] = value;
        return rc;
    }
    if (!ops) return OS32_ERR_NOSYS;
    struct gf5 *ctx = ops->ctx;
    struct gf5_thermal t;
    struct gf5_clock now;
    int rc;
    switch (p->item) {
    case 1:
        rc = ops->therm_read(ctx, &t);
        if (!rc) value = t.milli_c;
        break;
    case 2: rc = ops->fan_get(ctx, &value); break;
    case 3: case 4:
        rc = ops->clock_read(ctx, &now);
        if (!rc) value = *clock_field(&now, p->item);
        break;
    case 5: rc = ops->volt_get(ctx, &value); break;
    case 8: {
        u32 n;
        rc = ops->perf_count(ctx, &n);
        if (rc) break;
        if (!n) return OS32_ERR_NOSYS;
        rc = ops->clock_read(ctx, &now);
        value = 0xffffffff;
        for (u32 i = 0; !rc && i < n; ++i) {
            struct gf5_perf_entry e;
            rc = ops->perf_get(ctx, i, &e);
            if (!rc && e.clock.core_khz == now.core_khz && e.clock.mem_khz == now.mem_khz) {
                value = i;
                break;
            }
        }
        break;
    }
    default: return OS32_ERR_INVAL;
    }
    if (rc) return prop_rc(rc, false);
    v[0] = v[1] = value;
    if (p->item == 2) v[1] = fan_snapshot(&ctx->fan, value);
    /* Under a thermal cap, restore toward the clock before it, not the cap. */
    if (p->item == 3 && ctx->heat.down_active) v[1] = ctx->heat.entry_clock.core_khz;
    return 0;
}
