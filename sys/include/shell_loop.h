#ifndef SHELL_LOOP_H
#define SHELL_LOOP_H

struct gui_fallback;
struct shell_loop_ops {
    int  (*prepare)(int gui, struct gui_fallback *notice);  /* 0 = 用意できた、1 = 字形が無い、2 = GUI を出せない (notice に理由) */
    void (*loading)(const char *path, int gui, const struct gui_fallback *notice);
    void (*result)(const char *path, int rc, int gui, int streak);
};
extern const struct shell_loop_ops platform_shell_ops;

void shell_loop_run(const struct shell_loop_ops *ops);

#endif
