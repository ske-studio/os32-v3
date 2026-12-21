/* 期待の出所: LAN_BULK_DESIGN 縮め §2 の待ちの規則 (前景の一巡が IO_MORE を返した間は
 * 既存の FG1 の待ちに入らない)。手本: OpenBSD sys/kern/kern_sched.c sched_idle、
 * NetBSD sys/kern/kern_idle.c idle_loop (走れる仕事が残る間は cpu_idle に入らない)。 */
#include "sys/kern/idle_work.c"

unsigned model_if = 1;
volatile u32 kctx_irq_depth;
static int recent, backlog, rounds, rests;

int io_dispatch(u32 budget_us) { (void)budget_us; rounds++; return 1; }
int net_rx_recent(u32 window_ms) { (void)window_ms; return recent; }
int net_link_backlog(void) { return backlog; }
void _idle(void) { rests++; }

int main(void)
{
    idle_wait_step();                       /* nothing left: one round, then rest */
    if (rounds != 1 || rests != 1) return 1;
    backlog = 1;                            /* link work left runnable: no rest */
    idle_wait_step();
    if (rounds != 2 || rests != 1) return 2;
    backlog = 0;
    recent = 1;                             /* existing rule: recent RX, no rest */
    idle_wait_step();
    if (rounds != 3 || rests != 1) return 3;
    recent = 0;
    idle_wait_step();
    return rounds == 4 && rests == 2 ? 0 : 4;
}
