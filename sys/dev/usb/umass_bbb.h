#ifndef UMASS_BBB_H
#define UMASS_BBB_H
#include "sys/dev/usb/usb_core.h"
enum { BBB_OK, BBB_FAILED, BBB_ERROR, BBB_GONE };
struct bbb_cmd {
    u8 cdb[12], cdb_len, dir; /* 0: none, USB_DIR_IN: read, 1: write */
    struct usb_dma data; /* caller owns the buffer and any page list through completion */
    u32 len, timeout_ms;
};
struct bbb {
    struct usb_dev *dev;
    struct usb_iface *iface;
    struct usb_xfer in, out;
    struct usb_dma small[2];
    struct bbb_cmd cmd;
    u32 tag, actual;
    volatile u8 phase, result, gone; /* HC death alone bypasses cancellation */
    u8 closing, csw_retried, atapi;
};
/* Even a partial open needs close and subsequent release after unsetup. */
int bbb_open(struct bbb *, struct usb_dev *, struct usb_iface *);
/* Foreground callers must hold usbp_irq_save across start. */
int bbb_start(struct bbb *, const struct bbb_cmd *);
int bbb_idle(void *bbb);
void bbb_close(struct bbb *);
void bbb_release(struct bbb *);
enum { SCSI_OK = 0, SCSI_E_IO = -1, SCSI_E_GONE = -2, SCSI_E_CHANGED = -3, SCSI_E_NOMEDIA = -4,
       SCSI_E_BECOMING = -5, SCSI_E_PROTECT = -6, SCSI_E_ILLEGAL = -7 };
int scsi_command(struct bbb_cmd *, u8 op, struct usb_dma *, u32 lba, u16 blocks, u32 bytes);
int scsi_result(struct bbb *b);
int scsi_run(struct bbb *, const u8 *cdb, u8 n, u8 dir, struct usb_dma *buf, u32 len, u32 timeout_ms, u32 *actual);
#endif
