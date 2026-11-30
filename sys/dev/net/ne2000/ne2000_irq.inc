/* 共有線の他装置の割り込みでは、ページや DMA を変更しない。 */
int ne2k_irq_shared(unsigned int irq, void *arg)
{
    (void)irq;
    (void)arg;
    nic.st.irq_count++;
    if (nic.state != NE2K_STATE_RUNNING && nic.state != NE2K_STATE_OVW_WAIT)
        return IRQ_NONE;
    if (nic.busy) {
        nic.irq_pending = 1;
        nic.st.irq_deferred++;
        return IRQ_DEFERRED;
    }
    if (!(rd(NE2K_P0_ISR) & nic.imr_written)) return IRQ_NONE;
    ne2k_enter();
    ne2k_leave();
    return nic.imr_written ? IRQ_HANDLED : IRQ_DEFERRED;
}

void ne2k_irq_enable(void)
{
    if (nic.state != NE2K_STATE_RUNNING) return;
    ne2k_enter();
    nic.imr_mask = NE2K_IMR_MASK;
    nic.irq_on = 1;
    ne2k_leave();
}
