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
    u8 causes = rd(NE2K_P0_ISR) & nic.imr_written;
    if (!causes) return IRQ_NONE;
    BULK_OBSERVE(if (causes & (NE2K_ISR_PRX | NE2K_ISR_RXE | NE2K_ISR_OVW)) bulk_count(BP_RX_IRQ);
                 if (causes & (NE2K_ISR_PTX | NE2K_ISR_TXE)) bulk_count(BP_TX_IRQ);)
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
