/* Probe and IRQ models have no registered ADPCM output. */
int fm_adpcm_output(void) { return -1; }
int fm_adpcm_open(struct opn_chip *c) { return OS32_ERR_NOSPC; }
void fm_adpcm_close(struct opn_chip *c) {}
void fm_adpcm_quiet(struct opn_chip *c) {}
int fm_adpcm_prepare(struct opn_chip *c) { return OS32_ERR_BUSY; }
#ifndef CLOCK_GUEST
int snd2_stream_start(u32 id) { return OS32_ERR_BUSY; }
void opna_b_write(void *p, unsigned r, u8 v) {}
u8 opna_b_read(void *p, unsigned r) { return 0; }
u8 opna_b_status(void *p, u8 v) { return v; }
#endif
