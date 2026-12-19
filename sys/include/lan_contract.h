/* Shared LAN contract; device registers remain in drivers/. */
#ifndef LAN_CONTRACT_H
#define LAN_CONTRACT_H
#include "types.h"
struct pci_dev;

#define E82557_LOG_PATH "/var/log/lan.log"
enum e82557_stat_idx {
    E82557_ST_CX, E82557_ST_FR, E82557_ST_RNR, E82557_ST_SWI,
    E82557_ST_OTHER, E82557_ST_TX_DMA_DONE, E82557_ST_TX_FAIL,
    E82557_ST_RX_OK, E82557_ST_RX_DROP, E82557_ST_RECOVER_TOTAL,
    E82557_ST_RECOVER_OK, E82557_ST_SCB_STUCK,
    E82557_ST_COUNT
};
#ifdef LANBENCH_MEASURE
#define E82557_BENCH_RX_IRQ (E82557_ST_COUNT + 3)
#define E82557_BENCH_TX_IRQ (E82557_ST_COUNT + 4)
#endif
enum e82557_trace_stage {
    E82557_TRACE_WIN = 2, E82557_TRACE_RST,
    E82557_TRACE_BASE, E82557_TRACE_EEPROM, E82557_TRACE_DMA,
    E82557_TRACE_CFG, E82557_TRACE_IA, E82557_TRACE_TX, E82557_TRACE_STOP,
    E82557_TRACE_PHY, E82557_TRACE_LINK, E82557_TRACE_TX2, E82557_TRACE_STAT,
    E82557_TRACE_DONE,
    E82557_TRACE_IRQ, E82557_TRACE_RING, E82557_TRACE_LB, E82557_TRACE_CMP,
    E82557_TRACE_RST2, E82557_TRACE_CFG2, E82557_TRACE_IA2, E82557_TRACE_RU,
    E82557_TRACE_SWI, E82557_TRACE_BOUND
};
enum e82557_state {
    E82557_OFF, E82557_STARTING, E82557_RUNNING, E82557_RECOVER,
    E82557_RX_WAIT, E82557_FAILED, E82557_STOPPING, E82557_QUARANTINED
};
/* Foreground only; send success means queued, not transmitted on the wire. */
int e82557_send(const void *buf, u32 len);
int e82557_recv(void *buf, u32 cap, u32 *len);
void e82557_get_mac(u8 *mac);
int e82557_state(void);
u32 e82557_rx_free(void);
int e82557_rx_ready(void); /* RUNNING and hardware RU ready; no restart/ack. */
void e82557_tick(void); /* IRQ0, IF=0, at most one SCB issue per tick */
int e82557_loopback(int on);
/* 0 cx(+cna), 1 fr, 2 rnr, 3 swi, 4 other(mdi/dead), 5 tx_dma_done,
 * 6 tx_fail, 7 rx_ok, 8 rx_drop, 9 recover_total, 10 recover_ok, 11 scb_stuck.
 * TCB C is DMA completion, never evidence of wire success (SDM :4648-4663). */
u32 e82557_stat(u32 idx);

/* SerialFS の LAN セッションのあいだ、部品を降ろさせない。 */
int lan_module_session_acquire(void);
void lan_module_session_release(void);

#endif
