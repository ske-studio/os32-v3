/* ======================================================================== */
/*  CONFIG.H — OS32 システム全般設定                                         */
/*                                                                          */
/*  システムの挙動、デフォルトファイルパス、各種タイムアウト等の定数を定義します。*/
/* ======================================================================== */

#ifndef CONFIG_H
#define CONFIG_H

/* ====================================================================== */
/*  バージョン                                                              */
/*                                                                          */
/*  OS 全体のバージョン文字列。git のタグ (vX.Y.Z) と歩調を合わせること。   */
/*  ここが唯一の定義で、ver コマンドはこれを表示する。                       */
/* ====================================================================== */
#define SYS_VERSION           "3.0-dev"

/* ====================================================================== */
/*  スタートアップ設定                                                       */
/* ====================================================================== */
#define SYS_SHELL_BIN         "/sys/shell.bin"     /* システムシェル (HDD/FDD共通) */
#define SYS_SHELL_BIN_FDD     "/sys/shell.bin"     /* FDDフォールバック (統一パス) */
#define SYS_GSHELL_BIN        "/bin/gshell.bin"    /* GUI シェル (WM 常駐、W1 が実体を作る、契約 T9) */
#define SYS_SQLITE_MOD        "/boot/sqlite.mod"
#define SYS_V86_MOD           "/boot/v86.mod"
#define SYS_OPNA_MOD          "/boot/opna.mod"
#define SYS_FM_MOD            "/boot/fm.mod"
#define SYS_GEFORCE_MOD       "/boot/geforce.mod"
#define SYS_TRIDENT_MOD       "/boot/trident.mod"
#define SYS_CIRRUS_MOD        "/boot/cirrus.mod"
#define SYS_RAGE128_MOD       "/boot/rage128.mod"
#define SYS_PCM86_MOD         "/boot/pcm86.mod"
#define SYS_PCM_MOD           "/boot/pcm.mod"
#define SYS_USB_MOD           "/boot/usb.mod"
#define SYS_OHCI_MOD           "/boot/ohci.mod"
#define SYS_XGIP_MOD           "/boot/xgip.mod"
#define SYS_HIDPAD_MOD         "/boot/hidpad.mod"
#define SYS_USBMOUSE_MOD       "/boot/usbmouse.mod"
#define SYS_USBKBD_MOD         "/boot/usbkbd.mod"
#define SYS_USBSTOR_MOD         "/boot/usbstor.mod"
#define SYS_E82557_MOD         "/boot/e82557.mod"
#define SYS_GEM_MOD            "/boot/gem.mod"
#define SYS_LGY98_MOD          "/boot/lgy98.mod"
#define SYS_FATX_MOD          "/boot/fatx.mod"
#define SYS_ATAPI_MOD         "/boot/atapi.mod"
#define SYS_KCG_MOD           "/boot/kcg.mod"
#define SYS_FEP_MOD           "/boot/fep.mod"
#define SYS_SETTINGS_DB "/etc/settings.db"
#define SYS_HWDEV_MOD         "/boot/hwdev.mod"
#define SYS_KDEBUG_BIN        "/boot/kdebug.bin"
#define SYS_SPLASH_IMAGE      "/boot/splash.osri"
#define SYS_SPLASH_USER_IMAGE "/boot/user.osri"
#define SYS_NETCD_CFG         "/etc/netcd.cfg"     /* FD-only network CD boot settings */
#define SYS_USR_NAMES         "/usr", "/db", "/home", "/data", "/test"
#define SYS_SYSTEM_CFG        "/etc/system.cfg"    /* 起動設定 (JSON) */
#define SYS_CFG_ERROR         "%s: cannot read or invalid JSON; fix or remove the file.\n"
#define SYS_CFG_PAGES         1
#define SYS_MACHINE_CFG       "/etc/machine.cfg"
#define SYS_GFXSYNC_CFG       "/etc/gfx/sync.cfg"
#define SYS_PROFILE_SYS       "/etc/profile"       /* システムプロファイル */
#define SYS_FB_FONT           "/fonts/shino16.kcg"
#define SYS_FB_FONT_LICENSE   "/fonts/shino16.txt"
#define SYS_UNICODE_BIN       "/sys/unicode.bin"   /* Unicodeテーブル */
/* 起動ログ (sys/kern/init/bootlog.c)。最初の kprintf から常駐シェルを exec する
 * 直前までの出力を溜め、ルートが ext2 / FAT のときだけ書き出す。実機で
 * 流れてしまう [selftest] などを `cat /var/log/boot.log` で読むため。
 * FAT (FatFs、LFN なし) は 8.3 しか作れないので、前回分だけ名前が違う。 */
#define SYS_BOOTLOG_VAR_DIR   "/var"
#define SYS_BOOTLOG_DIR       "/var/log"
#define SYS_BOOTLOG_FILE      "/var/log/boot.log"
#define SYS_BOOTLOG_NEW       "/var/log/boot.new"     /* 今回分の一時ファイル (8.3) */
#define SYS_BOOTLOG_OLD       "/var/log/boot.log.1"   /* ext2 */
#define SYS_BOOTLOG_OLD_83    "/var/log/bootlog.1"    /* FAT (8.3) */
#define SYS_BOOTLOG_FS_EXT2   "ext2"     /* 書き出す FS (vfs_fstype の名前) */
#define SYS_BOOTLOG_FS_FAT    "fat"
#define SYS_BOOTLOG_TEXT_MAX  0x4000UL   /* 本文の容量 16KB (静的配列) */
#define SYS_SHLIB_DIR         "/sys/lib/"
#define SYS_SHLIB_GUI         SYS_SHLIB_DIR "libos32gui.shlib"
                                                   /* GUI 共有ライブラリ (K3/C3)。
                                                    * 起動時に常駐。無ければ
                                                    * 静かに未ロード (CUI は動く) */

/* ====================================================================== */
/*  デフォルトコマンド検索パス                                                */
/* ====================================================================== */
/* Raw-disk writers: exact loader paths, matched before entering user code. */
#define SYS_DISK_WRITE_PATHS  { "/sbin/install.bin", "/sbin/cdinst.bin", "/sbin/fdisk.bin", "/sbin/fsck.bin" }
#define SYS_DEFAULT_PATH      "/bin:/sbin:/usr/bin"
#define SYS_DEFAULT_HOME      "/home/user"
#define SYS_DEFAULT_SHELL     "/shell"

/* ====================================================================== */
/*  RS-232C シリアル設定                                                     */
/* ====================================================================== */
/* RS-232C の既定速度。
 *
 * **9600 は 1.9968MHz と 2.4576MHz の**どちらでもちょうど出る**唯一の標準速度。**
 * 速度は 8253 TCU カウンタ#2 の分周 (整数) で決まるので、割り切れない値は
 * 必ずずれる — 1.9968MHz (8MHz系) で 38400 を頼むと count=3 になり
 * 実効 41600bps (+8.3%)。UART の許容を超えるので実機では通らない。
 * 詳しい表と根拠は sys/dev/char/serial.h、経緯は docs/POLICY_DEBUG.md#4-49-シリアルの実効速度。
 *
 * 2026-09-18 まで 38400 だった。エミュレータは通信速度をモデル化して
 * いないので通っていただけで、**実機では未検証のまま壊れていた。**
 * 速くしたい実機では 0434h の 4 分周を外すか (極性が機種依存、serial.h)、
 * 2.4576MHz 機なら 38400 がちょうど出る。 */
#define SYS_SERIAL_BAUD       9600

/* ====================================================================== */
/*  ブロックデバイスのセクタ長 (ユーザーランドから見える値)                  */
/*                                                                          */
/*  drivers 側の正典は ATAPI_SECTOR_SIZE (sys/dev/ata/atapi.h) と               */
/*  FDC_SECTOR_SIZE (sys/dev/block/fdc.h)。どちらもカーネル内部ヘッダなので、      */
/*  外部プログラム (シェルの dd 等) が読む口をここに置く。値を変えるときは    */
/*  必ず drivers 側と一緒に見ること。                                        */
/* ====================================================================== */
#define SYS_CDROM_SECTOR_SIZE 2048    /* = ATAPI_SECTOR_SIZE (cd*) */
#define SYS_HDD_SECTOR_SIZE   512     /* IDE の物理セクタ (hd*) */
#define SYS_BLOCK_SECTOR_SIZE 1024    /* = FDC_SECTOR_SIZE (fd* ほか既定) */

/* ====================================================================== */
/*  LAN (LGY-98, docs/tasks/network/PLAN.md)                                */
/*                                                                          */
/*  BASE 0 = 無効。製品の既定は有効 (build/config.mk)。make kernel-lgy98 (戻すのは */
/*  kernel-nolgy98)。build/config.mk がスタンプを見て CONFIG_LGY98_* を -D で   */
/*  渡す。広域スキャンや IRQ の                                              */
/*  自動検出はしない。値は PIC IRQ (3 / 5 / 6)。                             */
/* ====================================================================== */
#ifndef CONFIG_LGY98_BASE
#define CONFIG_LGY98_BASE     0
#endif
#ifndef CONFIG_LGY98_IRQ
#define CONFIG_LGY98_IRQ      0
#endif
#ifndef CONFIG_LGY98_FLAGS
#define CONFIG_LGY98_FLAGS    0       /* LGY98_FLAG_DIAG 1 | LGY98_FLAG_LOOPBACK 2 */
#endif

#endif /* CONFIG_H */
