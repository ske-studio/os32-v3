/* 8237 の起動時初期化・実チャネルのマスクと TC を確認する。 */
static void test_dma8237(void)
{
    static char owner;
    int done = -1, tc = -1;

    check(dma8237_ready() != 0, "dma:init b4 fdc");
    check(dma_above_1mb_state() != DMA_A20_UNKNOWN,
          "dma:0439h recorded");

    if (dma_chan_acquire(3, &owner)) return;

    /* 引数が通っても **マスクしていなければ積まない**。ch3 は誰も使って
     * いないので、ここで触っても他の装置に当たらない。 */
    check(dma_chan_setup(3, &owner, MEM_DMA_POOL_BASE, 512, DMA_DIR_TO_MEM,
                         DMA_MODE_SINGLE) < 0,
          "dma:unmasked refused");

    /* マスクしてから積むと通り、done / tc_event が落ちている。
     * **積んだだけでマスクは外れない**ので、ch3 は閉じたまま。 */
    dma_chan_mask(3, &owner);
    check(dma_chan_setup(3, &owner, MEM_DMA_POOL_BASE, 512, DMA_DIR_TO_MEM,
                         DMA_MODE_SINGLE) == 0,
          "dma:masked setup ok");
    check(dma_chan_state(3, &done, &tc) == 0, "dma:state readable");
    check(done == 0 && tc == 0, "dma:setup cleared TC");
    dma_chan_mask(3, &owner);
    dma_chan_release(3, &owner);
}
