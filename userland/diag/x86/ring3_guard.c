/* PM observation / per-case expectations: ring3_marker.h acceptance table. */
#include "ring3_marker.h"
#include "os32_gui_shared.h"
#include "os32api.h"

/* crt0 を使わないので KAPI データ欄の配置の刻印を自分で置く (ヘッダ v3、票
 * TASK_KAPI_DATA_FIELDS)。mkos32x.py は刻印の無い ELF を断る。この試験は
 * データ欄を読まないが、exec は配置を照合するので v63 の値を持たせる。 */
OS32_KAPI_LAYOUT_STAMP();

void _start(int argc, char **argv) __attribute__((section(".text.startup"), used, noreturn));

void _start(int argc, char **argv)
{
    volatile unsigned long *mark = r3_marker(0x4752UL); /* RG */
    static volatile OS32Import gui __attribute__((section(".os32_imports"), aligned(4))) =
        {"libos32gui", GUI_PROTO_VERSION, 0};
    volatile unsigned int *shtext = (volatile unsigned int *)gui.base;
    /* 表示面 (レビュー #5 ②)。Cirrus はグルーの lin_base (sys/platform/pc98/wab_xe10.h、
     * 01000000h)、PEGC は PEGC_LINEAR_BASE (F00000h)。直値なのは上と同じ理由。 */
    volatile unsigned int   *cirrus_vis = (volatile unsigned int *)0x01000000UL;
    volatile unsigned int   *pegc_vis   = (volatile unsigned int *)0x00F00000UL;
    /* 旧BB番地。現在はV86_LOW、CPL3からの直書きは引き続き拒否。 */
    volatile unsigned int   *pc98_bb    = (volatile unsigned int *)0x6A000UL;
    char sel = (argc > 1 && argv[1]) ? argv[1][0] : 0;

    if (sel == 'b') {
        /* ---- ケース E: 9801 主記憶バックバッファ (supervisor、error 7 で kill) ---- */
        /* 0x3F3F4242 = LE 42 42 3F 3F = "BB??" */
        r3_arm(mark, 0x3F3F4242UL, (unsigned long)pc98_bb);
        *pc98_bb = 0x00000000UL;   /* 生き残れば下の "SURV" まで進む */
    } else if (sel == 'c') {
        /* ---- ケース C: Cirrus 表示面 (リニア窓オフセット 0) ---- */
        /* 0x3F534956 = LE 56 49 53 3F = "VIS?" */
        r3_arm(mark, 0x3F534956UL, (unsigned long)cirrus_vis);
        *cirrus_vis = 0xDEADBEEFUL;
    } else if (sel == 'p') {
        /* ---- ケース D: PEGC 表示面 (F00000h) ---- */
        /* 0x3F474550 = LE 50 45 47 3F = "PEG?" */
        r3_arm(mark, 0x3F474550UL, (unsigned long)pegc_vis);
        *pegc_vis = 0xDEADBEEFUL;
    } else if (argc > 1) {
        /* ---- ケース B: 共有ライブラリ .text への書き込み (K3) ---- */
        /* 0x3F424C53 = LE 53 4C 42 3F = "SLB?" */
        r3_arm(mark, 0x3F424C53UL, (unsigned long)shtext);
        *shtext = 0xDEADBEEFUL;
    } else {
        /* ---- ケース A: ヒープ/スタック間のガードページ (v2 M3) ---- */
        /* 0x3F445247 = LE 47 52 44 3F = "GRD?" */
        MemStat self;
        unsigned long rc = KAPI_SLOT_MEM_STAT;
        __asm__ __volatile__("pushl %2\n\tpushl %1\n\tpushl $-1\n\tpushl $0\n\t"
                             "int $0x80\n\taddl $16, %%esp"
                             : "+a"(rc) : "r"(&self), "i"(sizeof(self)) : "memory", "cc");
        if (rc != sizeof(self)) r3_exit(2);
        volatile unsigned int *guard = (volatile unsigned int *)self.guard_b;
        r3_arm(mark, 0x3F445247UL, (unsigned long)guard);
        *guard = 0xDEADBEEFUL;
    }

    /* ここに来た = 書けた。b2 後のケース E は kill が正解で、ここに来たら退行。
     * 0x56525553 = LE "SURV" */
    mark[1] = R3_SURV;

    r3_exit(0);
}
