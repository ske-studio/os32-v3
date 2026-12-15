#include <stdio.h>
#include <string.h>
#include "os32api.h"
#include "libos32gfx2.h"

static KernelAPI *kapi = NULL;
static int log_fd = -1;


/* PC-98 テキスト属性色 (os32_kapi_shared.h の定数を使用) */
#define COL_WHITE   ATTR_WHITE    /* 0xE1: 白 */
#define COL_GREEN   ATTR_GREEN    /* 0x81: 緑 */
#define COL_RED     ATTR_RED      /* 0x41: 赤 */
#define COL_CYAN    ATTR_CYAN     /* 0xA1: 水色 */

static void wait_ms(int ms) {
    u32 start = kapi->get_tick();
    /* PC-98 PIT timer 100Hz -> 10 ticks / 100ms */
    u32 wait_ticks = ms / 10;
    while (kapi->get_tick() - start < wait_ticks) {
        /* busy wait */
    }
}

static void wait_5sec(void) {
    kapi->kprintf(COL_WHITE, "Waiting 5 seconds...\r\n");
    wait_ms(5000);
}

static void log_result(const char *test_name, u32 ticks, const char *desc) {
    char buf[128];
    int len;
    
    kapi->kprintf(COL_GREEN, "%s: %u ticks (%s)\r\n", test_name, ticks, desc);
    
    if (log_fd >= 0) {
        len = sprintf(buf, "%s: %lu ticks (%s)\r\n", test_name, ticks, desc);
        kapi->sys_write(log_fd, buf, len);
    }
}

static void test_memory(void) {
    u32 start, end;
    int i, j;
    void *ptrs[10];

    kapi->kprintf(COL_WHITE, "--- Memory & CPU Test ---\r\n");
    start = kapi->get_tick();
    for (i = 0; i < 100; i++) {
        for (j = 0; j < 10; j++) {
            ptrs[j] = kapi->mem_alloc(4096);
            if (ptrs[j]) {
                memset(ptrs[j], 0xAA, 4096);
            }
        }
        for (j = 0; j < 10; j++) {
            if (ptrs[j]) {
                kapi->mem_free(ptrs[j]);
            }
        }
    }
    end = kapi->get_tick();
    log_result("Memory Test Done", end - start, "100 * 10 * 4KB alloc/free/memset");
}

static int test_graphics(int kcg) {
    const char *name = kcg ? "KCG" : "Graphics";
    GX *g;
    GXSurface *screen;
    GXRect full = {0, 0, 640, 480};
    GXColor bg = {GX_COLOR_INDEX, 0};
    u32 start = 0, end = 0;
    int rc, close_rc;

    kapi->kprintf(COL_WHITE, kcg ? "--- KCG Text Rendering Test ---\r\n"
                                : "--- Graphics (GFX) Test ---\r\n");
    rc = gfx2_draw_enter(0, &g);
    if (rc) goto failed;
    rc = gfx2_draw_screen(g, &screen);
    if (rc) goto close;
    if (kcg) kapi->kcg_init();

    start = kapi->get_tick();
    rc = gfx2_draw_fill(screen, full, bg);
    if (rc) goto close;
    if (kcg) {
        for (int y = 0; y < 400; y += 16) {
            rc = gfx2_draw_kcg_utf8(screen, 0, y, "OS32 Benchmark KCG Rendering Test - ABC",
                                    1, (GXColor){GX_COLOR_INDEX, 7}, &bg);
            if (rc < 0) goto close;
        }
    } else {
        for (int i = 0; i < 500; i++) {
            GXColor color = {GX_COLOR_INDEX, (i % 15) + 1};
            rc = gfx2_draw_line(screen, i % 640, 0, 639 - (i % 640), 399, color);
            if (rc) goto close;
            rc = gfx2_draw_fill(screen, (GXRect){(i * 7) % 600, (i * 13) % 350, 40, 40}, color);
            if (rc) goto close;
        }
    }
    rc = gfx2_draw_present(g, NULL);
    end = kapi->get_tick();
    if (rc) goto close;

    wait_ms(3000);
    rc = gfx2_draw_fill(screen, full, bg);
    if (!rc) rc = gfx2_draw_present(g, NULL);
close:
    close_rc = gfx2_draw_close(g);
    kapi->tvram_clear();
    if (!rc) rc = close_rc;
    if (!rc) {
        if (kcg) log_result("KCG Test Done", end - start, "Fullscreen text");
        else log_result("Graphics Test Done", end - start, "500 lines & rects & Screenshot");
        return 0;
    }
failed:
    kapi->kprintf(COL_RED, "%s Test failed rc=%d\r\n", name, rc);
    if (log_fd >= 0) {
        char buf[64];
        int len = sprintf(buf, "%s Test failed rc=%d\r\n", name, rc);
        kapi->sys_write(log_fd, buf, len);
    }
    return rc;
}

static void test_vfs(void) {
    u32 start, end;
    int fd;
    int i;
    char buf[128];
    OS32_Stat st;

    kapi->kprintf(COL_WHITE, "--- VFS (File System) Test ---\r\n");
    start = kapi->get_tick();

    kapi->sys_unlink("0:/bench.tmp");

    fd = kapi->sys_open("0:/bench.tmp", KAPI_O_CREAT | KAPI_O_WRONLY);
    if (fd >= 0) {
        memset(buf, 'X', sizeof(buf));
        for (i = 0; i < 50; i++) {
            kapi->sys_write(fd, buf, sizeof(buf));
        }
        kapi->sys_close(fd);
    } else {
        kapi->kprintf(COL_RED, "Failed to create file 0:/bench.tmp\r\n");
    }

    kapi->sys_stat("0:/bench.tmp", &st);

    fd = kapi->sys_open("0:/bench.tmp", KAPI_O_RDONLY);
    if (fd >= 0) {
        for (i = 0; i < 50; i++) {
            kapi->sys_read(fd, buf, sizeof(buf));
        }
        kapi->sys_close(fd);
    } else {
        kapi->kprintf(COL_RED, "Failed to open file for read\r\n");
    }

    kapi->sys_unlink("0:/bench.tmp");

    end = kapi->get_tick();
    log_result("VFS Test Done", end - start, "Create, Write, Read, Unlink");
}

int main(int argc, char *argv[], KernelAPI *api) {
    int rc;
    if (!api) {
        return -1;
    }
    kapi = api;
    
    log_fd = kapi->sys_open("0:/bench.log", KAPI_O_CREAT | KAPI_O_WRONLY | KAPI_O_TRUNC);
    
    api->kprintf(COL_WHITE, "OS32 Benchmark Started.\r\n");
    
    test_memory();
    wait_5sec();
    rc = test_graphics(0);
    if (!rc) {
        wait_5sec();
        rc = test_graphics(1);
    }
    if (!rc) {
        wait_5sec();
        test_vfs();
    }

    if (log_fd >= 0) {
        kapi->sys_close(log_fd);
    }
    
    if (rc) return 1;
    api->kprintf(COL_CYAN, "\r\nAll benchmarks completed.\r\n");
    
    return 0;
}
