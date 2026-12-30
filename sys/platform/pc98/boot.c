#include "boot_root.h"
#include "input_service.h"
#include "sys/input/input_policy.h"
/* PC-9821 boot wiring. */
#include "boot.h"
#include "pci_resources.h"
#include "usb_probe.h"
#include "boot_display.h"
#include "input/kbd.h"
#include "input/mouse.h"
#include "../../dev/block/fdc.h"
#include "../../dev/ata/ide.h"
#include "../../dev/pci/pci.h"
#include "../../dev/net/ne2000/lgy98.h"
#include "config.h"
#include "../../dev/char/np2sysp.h"
#include "../../dev/net/e82557/e82557_module.h"
#include "dev.h"
#include "loop_dev.h"
#include "vfs.h"
#include "ext2.h"
#include "ext2_medium_contract.h"
#include "hostdrvfs.h"
#include "serialfs.h"
#include "io.h"
#include "pc98.h"
#include "bios_snapshot.h"
#include "text_screen.h"
#include "kprintf.h"

#include "fat/fatx_module.h"
extern int fatfs_init(void);

void pc98_boot_input(void)
{
    /* キーボード初期化。カナ・CAPS の初期値は保存済み BDA (053Ah) から取る。
     * page0 は通常 NP (sys/platform/pc98/pc98.h BIOS_WORK_KB_SHIFT、memmap.h)。 */
    input_bridge_boot(IKM_PLATFORM_PC98, &pc98_jp_backend);
    kbd_init();

    /* マウスドライバ初期化 (NP21/W検出→モード自動選択) */
    mouse_init();

}

void pc98_boot_floppy(u32 drive)
{
    /* FDC初期化 (I/Oポート直接制御) */
    fdc_init();
    /* FDC の中身を状態行にも出す。**成功しても出す**。
     * kprintf の [fdc] 行は属性が PC/AT 流のまま属性 VRAM へ書かれていて、
     * 実機 PC-9821Ra266 では 1 行も読めなかった (2026-09-22、sys/kern/kprintf_attr.c)。
     * 変換を入れて直したが、ここは属性を直に指定する tvram_print なので
     * 同じ穴に落ちない — 保険としてこの 1 行を残す ([V4])。
     * 書式: FDC rc=<n> st0=<xx> 0439h=<xx>-><xx> */
    {
        char line[48];
        char *q = line;
        u8 st0 = 0, dma_before = 0, dma_after = 0;
        int frc = fdc_get_last_init_status(&st0, &dma_before, &dma_after);

        q = tv_cat(q, "FDC rc=");
        q = tv_cat_dec(q, frc);
        q = tv_cat(q, " st0=");
        q = tv_cat_hex2(q, st0);
        q = tv_cat(q, " 0439h=");
        q = tv_cat_hex2(q, dma_before);
        q = tv_cat(q, "->");
        q = tv_cat_hex2(q, dma_after);
        *q = '\0';   /* 念のための終端 (tv_cat も写す) */
        /* 最下行に置く。console の通常出力は行 0 から進むので、行 5 だと IDE の
         * probe ログに root panic の前に上書きされる (Codex 往復 3 の指摘)。
         * 最下行は console が 19 行以上流れるまで無事で、root panic までに
         * それだけ流れることはない。 */
        tvram_print(0, TVRAM_ROWS - 1, line, (frc == 0) ? TATTR_WHITE : TATTR_YELLOW);
        /* 流れる側 (kprintf) にも同じ内容を残す — 属性変換で実機でも読める。 */
        kprintf(TATTR_WHITE, "[fdc] %s\n", line);
    }
    /* FD から起動したなら、その DA/UA でメディアを選ぶ。
     * 1.44MB (DA/UA 0x30 系) は 512B×18セクタで、2HD のまま読むと
     * ゴミを掴んで root マウントが落ちる (2026-09-18 に実測)。
     * 起動媒体を選んでから fd0・fd1 を登録する。
     *
     * 1.44MB を選ぶと fdc_set_media が 04BEh でアクセスモードも切り替える。
     * **失敗しても起動は止めない** — BIOS が起動時に既に正しいモードへ
     * 入れている場合があり (エミュレータはそう)、しかも 04BEh の読みは
     * 00BEh のデコードイメージで嘘をつく機種がある (io_fdd.md)。
     */
    fdc_boot_media(drive, v86_bios_real_lowmem()[BIOS_WORK_F144]);
}

void pc98_boot_dev_fs(void)
{
    /* デバイス初期化 */
    dev_init();
    int fdc_failed = fdc_register_devices() != 0;
    if (fdc_failed) kprintf(TATTR_WHITE, "[fdc] device registration failed\n");
    loop_dev_init();  /* lo0..lo3 ループバックデバイス登録 */
    ext2_medium_register(EXT2_MEDIUM_HD, &ext2_medium_ide_ops);
    ext2_medium_register(EXT2_MEDIUM_LOOP, &ext2_medium_loop_ops);
    ext2_medium_register(EXT2_MEDIUM_USB, &ext2_medium_usb_ops);
    int fs_registration_failed = ext2_init() != VFS_OK;
    fs_registration_failed |= fatfs_init() != VFS_OK;
    fs_registration_failed |= fatx_resident_init() != VFS_OK;
    fs_registration_failed |= hostdrvfs_init() != VFS_OK;
    fs_registration_failed |= serialfs_init() != VFS_OK;
    fs_registration_failed |= boot_root_fs_init() != VFS_OK;
    serialfs_session_set_fg(&sfs_session_fg);
    if (fs_registration_failed)
        kprintf(TATTR_WHITE, "VFS: filesystem registration failed\n");

}

void pc98_boot_pci_enum(void)
{
    /* PCI の列挙 (BAR の長さを測り、設定を復元)。**IDE より前**に置く: 実機 PC-9821Ra266 の
     * 内蔵 LAN (Intel 82557) を見つけるのが目的で、IDE の probe ログに
     * 流される前に [pci] の行を出したい (票 TASK_LAN_82557 §2 L-A)。
     * NP21/W は 0CF8h に書いた値をそのまま読み戻すので「mech#1 ok」と
     * 「0 devices」になる (2026-11-19 に pc98emu で確かめた、PCI の装置は無い)。 */
    pci_init();

}

void pc98_boot_disk(void)
{
    /* IDE/HDD 初期化と登録 (4ドライブ: IDE#0-#3) */
    {
        int n = ide_detect_devices();
        if (n > 0) {
            int d;
            for (d = 0; d < IDE_MAX_DRIVES; d++) {
                if (ide_drive_present(d)) dev_register_hdd(d);
            }
        }
    }

}

void pc98_boot_auto_mount(void)
{
    /* HostDrv(NT) 自動マウント (/host) */
    if (hostdrvfs_detect()) {
        int hrc = vfs_mount("/host", "hostdrv", "hostdrv");
        if (hrc == VFS_OK) {
            kprintf(KLOG_ATTR, "[host] hostdrv mounted\n");
        } else {
            kprintf(KLOG_ATTR, "[host] hostdrv mount failed\n");
        }
    } else {
        kprintf(KLOG_ATTR, "[host] hostdrv absent\n");
    }
}

void pc98_boot_resources(void)
{
    /* ⑥-0 (TASK_T1_LEDGER §3-3、B4): g_pci の
     * メモリ BAR をここで資源表へ RAW (採取値、予約権限なし) として取り込む。
     * 実機では [pci] の行のメモリ BAR の本数と raw= が一致し ovf=0 のこと。 */
    pc98_boot_pci_resources();
    pc98_usb_early_quiesce();
}

void pc98_boot_nic_legacy(void)
{
    /* LAN (LGY-98)。CONFIG_LGY98_BASE=0 なら何もしない (製品の既定は有効)。
     * カード未装着・応答不良でも NIC だけ無効にして起動を続ける。 */
    if (!e82557_up() && CONFIG_LGY98_BASE) lgy98_boot(np2_detect());

}
