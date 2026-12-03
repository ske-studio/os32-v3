/* post-exec は PCM 部品のロードより前。常駐側の初期状態を確認する。 */
static void test_pcm(void)
{
    check(pcm_state() == PCM_ST_CLOSED, "pcm:closed");
}
