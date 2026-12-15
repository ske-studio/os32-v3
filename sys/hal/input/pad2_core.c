#include "in2_int.h"
#include "av_contract.h"
#include "io.h"
#include "kstring.h"

extern int res_owner_get(void);

struct PadSlot {
    u8 dev;
    IN2_PadCaps caps;
    IN2_PadState state;
    void (*rumble)(void *, u16, u16);
    void *ctx;
};

static struct PadSlot pad2_slots[IN2_MAX_PADS];

static int foreground(void)
{
    int owner = res_owner_get();
    return owner && owner == av_focus_owner();
}

/* USB owns the registered source until after detach. */
int in2_pad_attach(u8 dev, const IN2_PadCaps *caps,
                   void (*rumble)(void *, u16, u16), void *ctx)
{
    if (!dev || dev > IN2_MAX_DEV || !caps) return OS32_ERR_INVAL;
    unsigned flags = irq_save();
    int slot = 0;
    while (slot < IN2_MAX_PADS && pad2_slots[slot].dev) ++slot;
    if (slot < IN2_MAX_PADS)
        pad2_slots[slot] = (struct PadSlot){
            .dev = dev, .caps = *caps, .rumble = rumble, .ctx = ctx
        };
    irq_restore(flags);
    return slot < IN2_MAX_PADS ? slot : OS32_ERR_BUSY;
}

static void buttons_changed(u8 dev, u16 buttons, u16 changed, u32 time_ms)
{
    InputEvent event = {
        .src = dev, .type = INPUT_EVENT_PADBTN, .time_ms = time_ms,
        .x = (i16)buttons, .y = (i16)changed
    };
    in2_ring_push(&event);
}

void in2_pad_report_native(int slot, const IN2_Gamepad *g)
{
    if ((unsigned)slot >= IN2_MAX_PADS || !g) return;
    struct PadSlot *p = &pad2_slots[slot];
    unsigned flags = irq_save();
    IN2_PadState *s = &p->state;
    if (p->dev && memcmp(&s->pad, g, sizeof(*g))) {
        u16 changed = s->pad.buttons ^ g->buttons;
        s->pad = *g;
        ++s->packet;
        s->time_ms = in2_time_ms();
        if (changed) buttons_changed(p->dev, g->buttons, changed, s->time_ms);
    }
    irq_restore(flags);
}

void in2_pad_detach(int slot)
{
    if ((unsigned)slot >= IN2_MAX_PADS) return;
    struct PadSlot *p = &pad2_slots[slot];
    unsigned flags = irq_save();
    if (p->state.pad.buttons)
        buttons_changed(p->dev, 0, p->state.pad.buttons, in2_time_ms());
    /* USB cancels pending output. The disconnected device needs no transfer. */
    *p = (struct PadSlot){0};
    irq_restore(flags);
}

/* Caller holds interrupts disabled. Queue stops even after focus changed. */
void in2_pad_stop_all(void)
{
    for (int i = 0; i < IN2_MAX_PADS; ++i) {
        struct PadSlot *p = &pad2_slots[i];
        if (p->dev && p->rumble) p->rumble(p->ctx, 0, 0);
    }
}

int in2_pad_state(u32 slot, IN2_PadState *o)
{
    if (slot >= IN2_MAX_PADS || !o) return OS32_ERR_INVAL;
    struct PadSlot *p = &pad2_slots[slot];
    unsigned flags = irq_save();
    int connected = p->dev;
    if (connected) *o = foreground() ? p->state : (IN2_PadState){0};
    irq_restore(flags);
    return connected ? 0 : OS32_ERR_NOTFOUND;
}

int in2_pad_caps(u32 slot, IN2_PadCaps *o)
{
    if (slot >= IN2_MAX_PADS || !o) return OS32_ERR_INVAL;
    struct PadSlot *p = &pad2_slots[slot];
    unsigned flags = irq_save();
    int connected = p->dev;
    if (connected) *o = p->caps;
    irq_restore(flags);
    return connected ? 0 : OS32_ERR_NOTFOUND;
}

int in2_pad_vibrate(u32 slot, const IN2_Vibration *v)
{
    if (slot >= IN2_MAX_PADS || !v) return OS32_ERR_INVAL;
    if (!foreground()) return OS32_ERR_BUSY;
    struct PadSlot *p = &pad2_slots[slot];
    unsigned flags = irq_save();
    /* The callback only reserves output for usb_service. */
    if (p->rumble) p->rumble(p->ctx, v->left, v->right);
    int connected = p->dev;
    irq_restore(flags);
    return connected ? 0 : OS32_ERR_NOTFOUND;
}
