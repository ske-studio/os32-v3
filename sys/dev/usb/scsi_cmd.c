/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2008-2022 Hans Petter Selasky.
 * Copyright (c) 2021-2022 Idwer Vollering.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */
/* FreeBSD sys/dev/usb/usb_msctest.c (f22d6599), USB_STORAGE_DESIGN §3. */
#include "sys/dev/usb/umass_bbb.h"
#include "kstring.h"

/* INQUIRY also runs asynchronously at attach. The caller supplies the
 * DMA buffer or page list and the byte count for READ/WRITE. */
int scsi_command(struct bbb_cmd *c, u8 op, struct usb_dma *buf, u32 lba, u16 blocks, u32 bytes)
{
    kmemset(c, 0, sizeof(*c));
    c->cdb[0] = op;
    c->cdb_len = op < 0x20 ? 6 : 10;
    c->timeout_ms = 5000;
    switch (op) {
    case 0x00: return 0; /* TEST UNIT READY */
    case 0x35: c->timeout_ms = 60000; return 0; /* SYNCHRONIZE CACHE */
    case 0x12: c->len = c->cdb[4] = 36; break; /* INQUIRY */
    case 0x03: c->len = c->cdb[4] = 18; break; /* REQUEST SENSE */
    case 0x25: c->len = 8; break; /* READ CAPACITY */
    case 0x5a: /* MODE SENSE, all pages, header only */
        c->cdb[2] = 0x3f;
        c->len = c->cdb[8] = 8;
        break;
    case 0x28: /* READ */
    case 0x2a: /* WRITE */
        if (!blocks || !bytes || bytes > USB_BULK_MAX) return -USB_E_INVAL;
        for (int i = 0; i < 4; i++) c->cdb[5 - i] = lba >> (8 * i);
        c->cdb[7] = blocks >> 8;
        c->cdb[8] = blocks;
        c->len = bytes;
        c->timeout_ms = 30000;
        break;
    default: return -USB_E_INVAL;
    }
    if (!buf || (!buf->va && !buf->pages) || c->len > buf->size) return -USB_E_INVAL;
    c->data = *buf;
    c->dir = op == 0x2a ? 1 : USB_DIR_IN;
    return 0;
}

static int execute(struct bbb *b, const struct bbb_cmd *cmd)
{
    u32 flags = usbp_irq_save();
    int rc = bbb_start(b, cmd);
    usbp_irq_restore(flags);
    if (rc < 0) return rc == -USB_E_HC ? BBB_GONE : BBB_ERROR;
    usb_wait(bbb_idle, b);
    return b->gone || b->closing ? BBB_GONE : b->result;
}

enum { SCSI_RETRY = 1 };

static int sense_result(struct bbb *b)
{
    /* Reuse the CBW slot after OUT completes. CSW has its own slot. */
    struct bbb_cmd sense;
    if (scsi_command(&sense, 3, &b->small[0], 0, 0, 0) < 0) return SCSI_E_IO;
    int rc = execute(b, &sense);
    if (rc == BBB_GONE) return SCSI_E_GONE;
    if (rc != BBB_OK || b->actual < 14) return SCSI_E_IO;
    const u8 *p = sense.data.va;
    u8 key = p[2] & 15, asc = p[12], ascq = p[13];
    if (key == 6 && asc == 0x28) return SCSI_E_CHANGED;
    if (key == 6) return SCSI_RETRY;
    if (key == 2 && asc == 0x3a) return SCSI_E_NOMEDIA;
    if (key == 2 && asc == 4 && ascq == 1) return SCSI_E_BECOMING;
    if (key == 7) return SCSI_E_PROTECT;
    if (key == 5) return SCSI_E_ILLEGAL;
    return SCSI_E_IO;
}

int scsi_result(struct bbb *b)           /* 終わった命令の結果。sense まで読む */
{
    if (b->gone || b->closing || b->result == BBB_GONE) return SCSI_E_GONE;
    return b->result == BBB_OK ? SCSI_OK : b->result == BBB_FAILED ? sense_result(b) : SCSI_E_IO;
}

int scsi_run(struct bbb *b, const u8 *cdb, u8 n, u8 dir, struct usb_dma *buf,
             u32 len, u32 timeout_ms, u32 *actual)
{
    struct bbb_cmd cmd = { .cdb_len = n, .dir = dir, .len = len, .timeout_ms = timeout_ms };
    if (actual) *actual = 0;
    if (!cdb || !n || n > sizeof(cmd.cdb)) return SCSI_E_IO;
    kmemcpy(cmd.cdb, cdb, n);
    if (buf) cmd.data = *buf;
    for (int retry = 0; ; retry++) {
        int rc = execute(b, &cmd);
        if (rc == BBB_GONE) return SCSI_E_GONE;
        if (rc == BBB_ERROR) return SCSI_E_IO;
        if (actual) *actual = b->actual;
        rc = scsi_result(b);
        if (rc != SCSI_RETRY) return rc;
        if (retry) return SCSI_E_IO;
    }
}
