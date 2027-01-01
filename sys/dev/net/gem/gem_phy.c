#include "gem.h"

/* OpenBSD mii.h: register and IEEE 802.3 bit definitions. */
#define BMCR 0
#define BMSR 1
#define PHYID1 2
#define PHYID2 3
#define ANAR 4
#define ANLPAR 5
#define GTCR 9
#define GTSR 10
#define BMCR_RESET 0x8000
#define BMCR_LOOP 0x4000
#define BMCR_AUTOEN 0x1000
#define BMCR_STARTNEG 0x0200
#define BMSR_EXTSTAT 0x0100
#define BMSR_ACOMP 0x0020
#define BMSR_LINK 0x0004
#define ANAR_CSMA 0x0001
#define ANAR_TX_FD 0x0100
#define EXTSR 15
#define BRG_AUXSTS 0x19
#define BRG_IMR 0x1b
#define GTCR_1000_ADV 0x0200 /* Full duplex only. */
#define PHY_POLLS 1000000U

enum { PHY_START, PHY_LOOP_WAIT, PHY_RESET_WAIT, PHY_AN_WAIT, PHY_DONE };
enum { PARTNER_UNKNOWN, PARTNER_SEEN, PARTNER_RELINK };

/* OpenBSD miidevs:46,178 and bmtphy.c:67-68; miivar.h:236-238,
 * mii.h:103-104 define the OUI/model extraction. BCM5201 needs only
 * mii_phy_reset (bmtphy.c:236-). Measured: BCM5400 (0020/6047) on PowerMac3,3 and
 * BCM5411 (0020/6071) on PowerMac3,5. NetBSD brgphy.c:809-827 brgphy_reset follows the reset
 * with brgphy_bcm5401_dspcode (:1047) and brgphy_bcm5411_dspcode (:1074). */
struct phy_write { u32 reg, value; };
static const struct phy_write bcm5401_dspcode[] = {
    { 0x18, 0x0c20 }, { 0x17, 0x0012 }, { 0x15, 0x1804 }, { 0x17, 0x0013 },
    { 0x15, 0x1204 }, { 0x17, 0x8006 }, { 0x15, 0x0132 }, { 0x17, 0x8006 },
    { 0x15, 0x0232 }, { 0x17, 0x201f }, { 0x15, 0x0a20 }, { 0, 0 },
};
static const struct phy_write bcm5411_dspcode[] = {
    { 0x1c, 0x8c23 }, { 0x1c, 0x8ca3 }, { 0x1c, 0x8c23 }, { 0, 0 },
};
static const struct { u32 oui, model; const struct phy_write *dsp; u8 brg; } supported_phys[] = {
    { 0x001018, 0x21, 0, 0 },
    { 0x000818, 0x04, bcm5401_dspcode, 1 },
    { 0x000818, 0x07, bcm5411_dspcode, 1 },
};

static int phy_index(u32 id1, u32 id2)
{
    u32 oui = (id1 << 6) | (id2 >> 10);
    u32 model = (id2 & 0x03f0) >> 4;
    for (u32 i = 0; i < sizeof(supported_phys) / sizeof(supported_phys[0]); ++i)
        if (oui == supported_phys[i].oui && model == supported_phys[i].model) return (int)i;
    return -1;
}
static int valid_id(const struct gem *g)
{ return g && g->phy_id1 && g->phy_id1 != 0xffff && g->phy_id2 && g->phy_id2 != 0xffff; }

static unsigned long long ticks(u32 hz, u32 us)
{
    unsigned long long n = (unsigned long long)hz * us + 999999U, q = 0;
    for (int i = 63; i >= 0; --i) {
        if ((n >> i) >= 1000000U) {
            n -= (unsigned long long)1000000U << i;
            q |= 1ULL << i;
        }
    }
    return q;
}

/* OpenBSD gem_mii_readreg/writereg :1286-1344: TA0 and 100 x 1us. */
static int frame(struct gem *g, u32 addr, u32 reg, u32 op, u32 *data)
{
    u32 v = op | (addr << GEM_MIF_PHY_SHIFT) | (reg << GEM_MIF_REG_SHIFT);
    if (op == GEM_MIF_FRAME_WRITE) v |= *data;
    g->io.write32(g->io.ctx, GEM_MIF_FRAME, v);
    for (u32 n = 0; n < 100; ++n) {
        unsigned long long start = g->io.tb(g->io.ctx);
        for (u32 spin = 0; spin < 10000; ++spin)
            if (g->io.tb(g->io.ctx) - start >= ticks(g->io.tb_hz, 1)) break;
        v = g->io.read32(g->io.ctx, GEM_MIF_FRAME);
        if (v & GEM_MIF_FRAME_TA0) { *data = v & GEM_MIF_FRAME_DATA; return GEM_OK; }
    }
    return GEM_ETIME;
}

static int rd(struct gem *g, u32 addr, u32 reg, u32 *v)
{ return frame(g, addr, reg, GEM_MIF_FRAME_READ, v); }
static int wr(struct gem *g, u32 reg, u32 v)
{ return frame(g, g->phy_addr, reg, GEM_MIF_FRAME_WRITE, &v); }

int gem_mif_init(struct gem *g)
{
    u32 config, a, b;
    if (!g || !g->io.read32 || !g->io.write32 || !g->io.tb || !g->io.tb_hz)
        return GEM_EINVAL;
    /* OpenBSD gem.c:1260-1268 gem_mifinit; clear POLL_ENA too to stop firmware polling. */
    config = g->io.read32(g->io.ctx, GEM_MIF_CONFIG);
    config &= ~(GEM_MIF_CONFIG_BB_ENA | GEM_MIF_CONFIG_POLL_ENA);
    g->io.write32(g->io.ctx, GEM_MIF_CONFIG, config);
    /* NetBSD gem.c:1145-1152, FreeBSD if_gem.c:267, NetBSD if_gm.c:590. */
    g->io.write32(g->io.ctx, GEM_MII_DATAPATH_MODE, GEM_MII_DATAPATH_MII);
    g->phy_id1 = g->phy_id2 = 0;
    /* OpenBSD gem.c:249-293 gem_config: external first, internal fallback. */
    for (u32 port = 1; ; --port) {
        if (!port || (config & GEM_MIF_CONFIG_MDI1)) {
            u32 selected = port ? config | GEM_MIF_CONFIG_PHY_SEL : config & ~GEM_MIF_CONFIG_PHY_SEL;
            g->io.write32(g->io.ctx, GEM_MIF_CONFIG, selected);
            for (u32 addr = 0; addr < 32; ++addr) {
                int r = rd(g, addr, PHYID1, &a);
                if (r != GEM_OK) return r;
                r = rd(g, addr, PHYID2, &b);
                if (r != GEM_OK) return r;
                if (a && a != 0xffff && b && b != 0xffff) {
                    g->phy_addr = addr; g->phy_port = port;
                    g->phy_id1 = a; g->phy_id2 = b; g->phy_step = PHY_START;
                    return GEM_OK; /* RH_PHY_ACCEPT: unknown IDs remain readable. */
                }
            }
        }
        if (!port) break;
    }
    return GEM_EUNSUPPORTED;
}

/* NetBSD sys/dev/mii/ukphy_subr.c:68-119: current BMSR, BMCR and
 * intersection of advertisements. Sampling performs no MII writes. */
int gem_phy_sample(struct gem *g, struct gem_phy_sample *out)
{
    if (!out || !valid_id(g)) return GEM_EUNSUPPORTED;
    struct gem_phy_sample v = {.port=g->phy_port, .addr=g->phy_addr,
                              .id1=g->phy_id1, .id2=g->phy_id2};
    int r;
    r = rd(g, g->phy_addr, BMCR, &v.bmcr); if (r) goto done;
    r = rd(g, g->phy_addr, BMSR, &v.bmsr); if (r) goto done;
    r = rd(g, g->phy_addr, BMSR, &v.bmsr); if (r) goto done; /* RH_PHY_SECOND */
    r = rd(g, g->phy_addr, ANAR, &v.anar); if (r) goto done;
    r = rd(g, g->phy_addr, ANLPAR, &v.anlpar); if (r) goto done;
    if (v.bmsr & BMSR_EXTSTAT) {
        v.gtcr = g->phy_gtcr;
        if ((g->phy_anar || rd(g, g->phy_addr, GTCR, &v.gtcr) == GEM_OK) &&
            rd(g, g->phy_addr, GTSR, &v.gtsr) == GEM_OK &&
            v.gtcr != 0xffff && v.gtsr != 0xffff) v.gigabit_valid = 1;
    }
    v.link = !!(v.bmsr & BMSR_LINK) && !(v.bmcr & (BMCR_RESET | 0x0c00));
    if (!v.link) goto done;
    /* After STARTNEG use the negotiated result even when AUTOEN does
     * not read back (BCM5201 in QEMU). Preserve pre-reset diagnostics. */
    if (g->phy_step == PHY_AN_WAIT || g->phy_step == PHY_DONE || (v.bmcr & BMCR_AUTOEN)) {
        if (!(v.bmsr & BMSR_ACOMP)) goto done;
        /* NetBSD brgphyreg.h:134-155, brgphy.c:515-556. */
        int index = phy_index(v.id1, v.id2);
        if (index >= 0 && supported_phys[index].brg) {
            r = rd(g, g->phy_addr, BRG_AUXSTS, &v.auxsts); if (r) goto done;
            u32 mode = (v.auxsts >> 8) & 7;
            v.speed = mode == 7 ? 1000 : mode > 5 ? 0 : mode >= 3 ? 100 : mode ? 10 : 0;
            v.full_duplex = mode == 7 || mode == 5 || mode == 2;
            goto done;
        }
        u32 common = v.anar & v.anlpar;
        if (v.gigabit_valid && (v.gtcr & 0x200) && (v.gtsr & 0x800)) {
            v.speed = 1000; v.full_duplex = 1;
        } else if (common & ANAR_TX_FD) { v.speed = 100; v.full_duplex = 1; }
        else if (common & (0x200 | 0x80)) v.speed = 100;
        else if (common & 0x40) { v.speed = 10; v.full_duplex = 1; }
        else if (common & 0x20) v.speed = 10;
    } else {
        v.speed = (v.bmcr & 0x40) ? 1000 : (v.bmcr & 0x2000) ? 100 : 10;
        v.full_duplex = !!(v.bmcr & 0x100);
    }
done:
    g->phy_sample = *out = v;
    return r;
}

static void next(struct gem *g, u32 step, unsigned long long now)
{ g->phy_step = step; g->phy_started = now; g->phy_polls = 0; }

/* NetBSD brgphy.c:445-459,814-826,1047-1090. */
static int write_dsp(struct gem *g, int index)
{
    if (index < 0) return GEM_OK;
    const struct phy_write *dsp = supported_phys[index].dsp;
    for (const struct phy_write *w = dsp; w && w->reg; ++w) {
        int r = wr(g, w->reg, w->value);
        if (r) return r;
    }
    if (dsp == bcm5401_dspcode) {
        unsigned long long start = g->io.tb(g->io.ctx), delay = ticks(g->io.tb_hz, 40);
        for (u32 spin = 0; spin < 10000; ++spin)
            if (g->io.tb(g->io.ctx) - start >= delay) break;
    }
    return GEM_OK;
}

/* OpenBSD mii_physubr.c:148-176 and brgphy.c:712-745. No pause. */
static int advertise(struct gem *g, int brg)
{
    int r;
    if (!g->phy_anar) {
        u32 status;
        r = rd(g, g->phy_addr, BMSR, &status); if (r) return r;
        if (status & BMSR_EXTSTAT) {
            u32 value = GTCR_1000_ADV << 4;
            if (!brg) { r = rd(g, g->phy_addr, EXTSR, &value); if (r) return r; }
            g->phy_gigabit = !!((value >> 4) & GTCR_1000_ADV);
        }
        g->phy_anar = ((status & 0xf800) >> 6) | ANAR_CSMA;
    }
    r = wr(g, ANAR, g->phy_anar); if (r) return r;
    if (g->phy_gigabit) {
        g->phy_gtcr = g->gig_failures < GEM_GIG_FAILURES ? GTCR_1000_ADV : 0;
        r = wr(g, GTCR, g->phy_gtcr); if (r) return r;
        if (brg) {
            r = rd(g, g->phy_addr, GTCR, &g->phy_gtcr); if (r) return r;
        }
    }
    r = wr(g, BMCR, BMCR_AUTOEN | BMCR_STARTNEG); if (r) return r;
    return brg ? wr(g, BRG_IMR, 0xff00) : GEM_OK;
}

int gem_phy_step(struct gem *g, unsigned long long now)
{
    u32 v, status;
    int r;
    if (!valid_id(g)) return GEM_EUNSUPPORTED;
    int index = phy_index(g->phy_id1, g->phy_id2);
    struct gem_phy_sample sample;
    unsigned long long limit = GEM_LINK_SECONDS * g->io.tb_hz;
    switch (g->phy_step) {
    case PHY_START:
        if (index >= 0 && supported_phys[index].brg) {
            r = wr(g, BMCR, BMCR_LOOP); if (r) return r;
            next(g, PHY_LOOP_WAIT, now); return GEM_AGAIN;
        }
        /* fall through */
    case PHY_LOOP_WAIT:
        /* NetBSD brgphy.c:756-804 brgphy_loop: drop the old link before the reset, 150ms at most. */
        if (g->phy_step == PHY_LOOP_WAIT) {
            r = rd(g, g->phy_addr, BMSR, &v); if (r) goto retry;
            if ((v & BMSR_LINK) && now - g->phy_started < ticks(g->io.tb_hz, 150000)) return GEM_AGAIN;
        }
        /* OpenBSD mii_physubr.c:282-307 mii_phy_reset; NetBSD mii_physubr.c:396-415.
         * Use steps to avoid blocking; NetBSD permits 500ms, OpenBSD waits 100ms. */
        r = wr(g, BMCR, BMCR_RESET); if (r != GEM_OK) { g->phy_step = PHY_START; return r; }
        next(g, PHY_RESET_WAIT, now); return GEM_AGAIN;
    case PHY_RESET_WAIT:
        r = rd(g, g->phy_addr, BMCR, &v); if (r != GEM_OK) { g->phy_step = PHY_START; return r; }
        if (v & BMCR_RESET) {
            if (now - g->phy_started >= ticks(g->io.tb_hz, 500000) || ++g->phy_polls >= PHY_POLLS) { g->phy_step = PHY_START; return GEM_ETIME; }
            return GEM_AGAIN;
        }
        r = write_dsp(g, index); if (r) goto retry;
        r = advertise(g, index >= 0 && supported_phys[index].brg); if (r) goto retry;
        g->phy_partner = PARTNER_UNKNOWN;
        g->phy_partner_at = now;
        next(g, PHY_AN_WAIT, now);
        return GEM_AGAIN;
    case PHY_AN_WAIT:
    case PHY_DONE:
        /* LINK latches low. NetBSD brgphy.c:410-415. */
        r = rd(g, g->phy_addr, BMSR, &v); if (r) goto retry;
        r = rd(g, g->phy_addr, BMSR, &status); if (r) goto retry;
        break;
    default: return GEM_EINVAL;
    }
    if (g->phy_step == PHY_DONE) {
        int lost = !(status & BMSR_LINK);
        if (!lost && !(v & BMSR_LINK)) {
            r = gem_phy_sample(g, &sample); if (r) goto retry;
            lost = sample.speed != g->link_speed || sample.full_duplex != g->link_fdx;
        }
        if (lost) {
            gem_record_gigabit_result(g, now);
            r = GEM_EIO;
            if (g->gig_failures == GEM_GIG_FAILURES) {
                /* The advertisement changes: drop 1000, or offer it again after 100. */
                if (g->link_speed != 1000) g->gig_failures = 0;
                goto retry;
            }
            /* NetBSD brgphy.c:405-459: the DSP again when the media changes. ANLPAR can still name the old peer. */
            if (write_dsp(g, index)) goto retry;
            g->phy_partner = PARTNER_RELINK;
            next(g, PHY_AN_WAIT, now);
            return r;
        }
        if (g->link_speed != 1000 || now - g->phy_started < limit) return GEM_OK;
        if (!gem_record_gigabit_result(g, now)) return GEM_OK;
        r = GEM_EIO;
        goto retry;
    }

    if (g->phy_partner == PARTNER_UNKNOWN) {
        u32 partner = 0;
        if (now >= g->phy_partner_at || now - g->phy_started >= limit) {
            r = rd(g, g->phy_addr, ANLPAR, &partner); if (r) goto retry;
            g->phy_partner_at = now + g->io.tb_hz / 10;
        }
        if (partner || (status & BMSR_ACOMP)) {
            g->phy_partner = PARTNER_SEEN;
            g->phy_started = now;
        }
    }
    if ((status & (BMSR_LINK | BMSR_ACOMP)) == (BMSR_LINK | BMSR_ACOMP)) {
        r = gem_phy_sample(g, &sample); if (r) goto retry;
        if (sample.link && sample.speed) {
            r = write_dsp(g, index); if (r) goto retry;
            g->link_speed = sample.speed;
            g->link_fdx = sample.full_duplex;
            g->link_rx_packets = g->rx_packets;
            next(g, PHY_DONE, now);
            return GEM_OK;
        }
    }
    if (now - g->phy_started < limit) return GEM_AGAIN;
    /* A cable left out must not keep 1000 out of the next connection. */
    if (g->phy_partner == PARTNER_UNKNOWN || g->gig_failures == GEM_GIG_FAILURES) g->gig_failures = 0;
    else if (g->phy_partner == PARTNER_SEEN && g->phy_gtcr) g->gig_failures++;
    r = GEM_ETIME;
retry:
    g->phy_step = PHY_START;
    return r;
}
