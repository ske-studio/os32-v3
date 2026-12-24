/* ========================================================================
 *  sh_ls.inc — SHELL_AS_APP の os32_ls 写し取り (Codex 往復 6 の B2)
 *
 *  main.c が #ifdef SHELL_AS_APP の中で #include する。拡張子が .c でないの
 *  は build/programs.mk の SHELL_SRC が userland/shell 下の .c を wildcard で
 *  拾うためで、sh_launch.inc / sh_pipe.inc / sh_redraw.inc と同じ理由。
 *
 *  c3 以後は os32_ls が値返しの窓を受け取り、ユーザー空間で callback を
 *  呼ぶため、CPL=3 の callback から KAPI を呼べる。ここでは表示と収集を
 *  分け、一覧・glob の上限と溢れ報告を揃えるため写し取りを維持する。
 *
 *  写し取りは 1 本きり。`os32_ls` を呼ぶ直前に sh_ls_reset() し、戻ってから
 *  sh_ls_count_get() / sh_ls_fill() で読む — 入れ子で使わないこと。
 * ======================================================================== */

/* 1 ディレクトリぶんの上限。ui.c の TAB_MAX_MATCHES や filer の
 * FL_MAX_ENTRIES と同じ「一覧は上限つき」の作法。溢れた分は数だけ数えて
 * 呼び手が「(... N more)」を出す。 */
#define SH_LS_MAX       128
static DirEntry_Ext sh_ls_buf[SH_LS_MAX];
static int sh_ls_count;      /* 写し取った数 (<= SH_LS_MAX) */
static int sh_ls_total;      /* ふるいを通った数 (溢れた分も数える) */

/* R4: 写す前のふるい。**純関数だけ**を渡すこと (コールバックの中なので
 * KAPI は呼べない)。glob は「一致したものだけ」を写したい — 列挙順の先頭
 * 128 件で切ると、不一致が先に並ぶディレクトリで一致を取り逃がす。 */
static int (*sh_ls_filter)(const char *name);

void sh_ls_reset(void)
{
    sh_ls_count = 0;
    sh_ls_total = 0;
    sh_ls_filter = (int (*)(const char *))0;
}

void sh_ls_set_filter(int (*f)(const char *name))
{
    sh_ls_filter = f;
}

/* sys_ls のコールバック。**KAPI を 1 つも呼ばない**のがこの関数の仕事。 */
void sh_ls_collect_cb(const DirEntry_Ext *entry, void *ctx)
{
    (void)ctx;

    if (sh_ls_filter && !sh_ls_filter(entry->name)) return;

    sh_ls_total++;
    if (sh_ls_count >= SH_LS_MAX) return;

    sh_ls_buf[sh_ls_count++] = *entry;
}

int sh_ls_count_get(void) { return sh_ls_count; }
int sh_ls_dropped(void)   { return sh_ls_total - sh_ls_count; }

/* 写しから DirEntry_Ext を組み立てる。呼び手は既存のコールバックへそのまま
 * 流せる (表示の書式を二重に持たないため)。 */
void sh_ls_fill(int i, DirEntry_Ext *out)
{
    if (i < 0 || i >= sh_ls_count || !out) return;
    *out = sh_ls_buf[i];
}
