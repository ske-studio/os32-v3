/* 期待の出所: LAN_BULK_DESIGN §2・§3、追記 2026-12-19。容量境界は §6。 */
#include "sys/net/nic.h"

int main(void)
{
    /* 6 pages for control, 5 per bulk frame, 6 per legacy frame. */
    if (net_bulk_page_capacity(5, 0) || net_bulk_page_capacity(10, 0) ||
        net_bulk_page_capacity(11, 0) != 1 ||
        net_bulk_page_capacity(86, 0) != 16 ||
        net_bulk_page_capacity(116, 0) != 22 ||
        net_bulk_page_capacity(22, 6 + 5) != 1)
        return 1;
    /* GEM FIFO, 82557 RFD and link SW queue each keep a control slot. */
    if (net_bulk_slot_capacity(1, 0) || net_bulk_slot_capacity(0, 1) ||
        net_bulk_slot_capacity(4, 0) != 3 || net_bulk_slot_capacity(4, 2) != 1 ||
        net_bulk_slot_capacity(8, 0) != 7 || net_bulk_slot_capacity(23, 0) != 22)
        return 2;
    if (net_bulk_capacity(3, 22, 8) != 3 || net_bulk_capacity(22, 3, 8) != 3 ||
        net_bulk_capacity(22, 22, 8) != 8 || net_bulk_capacity(3, 3, 0) ||
        net_bulk_capacity(40, 40, 40) != 32)
        return 3;
    /* Ring permits 26 frames, but 23 RXQ slots must leave one for control. */
    if (net_bulk_ne2k_capacity(138, 0, 23, 0) != 22 ||
        net_bulk_ne2k_capacity(86, 0, 23, 0) != 16)
        return 4;
    return 0;
}
