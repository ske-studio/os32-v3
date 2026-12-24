#ifndef GUI_FALLBACK_H
#define GUI_FALLBACK_H

struct gui_fallback {
    const char *warning;
    const char *help;
};

/* 未ロードだけなら静的な gshell は起動できる。 */
int gui_fallback_shlib(struct gui_fallback *out);
void gui_fallback_exec(int rc, int layout_rejected, struct gui_fallback *out);

#endif
