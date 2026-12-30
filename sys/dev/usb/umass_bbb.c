/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 1999 MAEKAWA Masahide <bishop@rr.iij4u.or.jp>,
 *		      Nick Hibma <n_hibma@FreeBSD.org>
 * All rights reserved.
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
 *	$NetBSD: umass.c,v 1.28 2000/04/02 23:46:53 augustss Exp $
 */
/* FreeBSD sys/dev/usb/storage/umass.c (f22d6599), USB_STORAGE_DESIGN §3. */
#include "sys/dev/usb/umass_bbb.h"
#include "kstring.h"

enum { IDLE, CBW, DATA, DATA_CS, CSW, CSW_CS, RESET1, RESET2, RESET3 };

int bbb_open(struct bbb *b, struct usb_dev *d, struct usb_iface *f)
{
    const u8 *in = 0, *out = 0;
    int selected = 0;
    kmemset(b, 0, sizeof(*b));
    b->dev = d;
    b->iface = f;
    b->atapi = f->subclass == 2 || f->subclass == 5;
    /* usb_cfg_parse already checked descriptor lengths. */
    for (const u8 *p = d->cfg; p < d->cfg + d->cfg_len; p += p[0]) {
        if (p[1] == USB_DESC_INTERFACE)
            selected = p[2] == f->num && p[3] == f->alt;
        if (selected && p[1] == USB_DESC_ENDPOINT && (p[3] & USB_EP_TYPE_MASK) == USB_EP_BULK) {
            if (p[2] & USB_DIR_IN) in = p;
            else out = p;
        }
    }
    if (!in || !out) return -USB_E_INVAL;
    int rc = usb_xfer_setup_ext(d, f, in, USB_BULK_MAX, &b->in);
    if (rc < 0) return rc;
    rc = usb_xfer_setup_ext(d, f, out, USB_BULK_MAX, &b->out);
    if (rc < 0) return rc;
    for (int i = 0; i < 2; i++) {
        rc = usb_dmamem_alloc(d->hc, USB_CLASS_BUF_SIZE, 16, &b->small[i]);
        if (rc < 0) return rc;
    }
    return 0;
}

void bbb_close(struct bbb *b)
{
    b->closing = 1;
    usb_ctrl_cancel_owner(b->dev, b->iface);
    if (b->in.open) usb_xfer_unsetup_begin(&b->in);
    if (b->out.open) usb_xfer_unsetup_begin(&b->out);
}

void bbb_release(struct bbb *b)
{
    for (int i = 0; i < 2; i++)
        if (b->small[i].va) usb_dmamem_free(b->dev->hc, &b->small[i]);
}

int bbb_idle(void *ctx)
{
    struct bbb *b = ctx;
    return b->phase == IDLE || b->gone;
}

static void finish(struct bbb *b, u8 result)
{
    b->result = result;
    b->phase = IDLE;
}

static void bulk_done(struct usb_xfer *x);
static void ctrl_done(struct usb_ctrl_req *r);

static struct usb_xfer *data_pipe(struct bbb *b)
{
    return b->cmd.dir == USB_DIR_IN ? &b->in : &b->out;
}

static int bulk(struct bbb *b, struct usb_xfer *x, struct usb_dma buf, u32 len, u32 ms)
{
    x->buf = buf;
    x->len = len;
    x->short_ok = b->phase == DATA && x == &b->in;
    x->deadline_ms = usbp_ms() + ms;
    x->done = bulk_done;
    x->ctx = b;
    return usb_xfer_start(x);
}

static int submit(struct bbb *b, u8 phase)
{
    struct usb_setup reset = { .type = USB_REQ_CLASS | USB_RECIP_INTERFACE, .request = 0xff };
    int rc;
    b->phase = phase;
    switch (phase) {
    case CBW:
        rc = bulk(b, &b->out, b->small[0], 31, 5000);
        break;
    case DATA:
        rc = bulk(b, data_pipe(b), b->cmd.data, b->cmd.len, b->cmd.timeout_ms);
        break;
    case CSW:
        rc = bulk(b, &b->in, b->small[1], 13, b->cmd.timeout_ms);
        break;
    case RESET1:
        reset.index[0] = b->iface->num;
        rc = usb_ctrl_async(b->dev, b->iface, &reset, 0, 0, ctrl_done, b);
        break;
    case DATA_CS:
        rc = usb_clear_halt(data_pipe(b), ctrl_done, b);
        break;
    case RESET3:
        rc = usb_clear_halt(&b->out, ctrl_done, b);
        break;
    default: /* CSW_CS, RESET2 */
        rc = usb_clear_halt(&b->in, ctrl_done, b);
        break;
    }
    if (rc < 0) finish(b, BBB_ERROR);
    return rc;
}

static void ctrl_done(struct usb_ctrl_req *r)
{
    struct bbb *b = r->ctx;
    if (b->closing || r->error == USB_X_CANCELLED) finish(b, BBB_GONE);
    else if (b->phase == RESET3) finish(b, BBB_ERROR);
    else if (b->phase == RESET2) submit(b, RESET3);
    else if (b->phase == RESET1) submit(b, RESET2);
    else submit(b, r->error ? RESET1 : CSW);
}

static void bulk_done(struct usb_xfer *x)
{
    struct bbb *b = x->ctx;
    if (b->closing || x->error == USB_X_CANCELLED) {
        finish(b, BBB_GONE);
        return;
    }
    if (b->phase == DATA) b->actual = x->actual;
    if (x->error == USB_X_STALL && b->phase == DATA) {
        submit(b, DATA_CS);
    } else if (x->error == USB_X_STALL && b->phase == CSW && !b->csw_retried) {
        b->csw_retried = 1;
        submit(b, CSW_CS);
    } else if ((x->error && !(x->short_ok && x->error == USB_X_SHORT)) ||
               (!x->short_ok && x->actual != x->len)) {
        submit(b, RESET1);
    } else if (b->phase == CBW) {
        submit(b, b->cmd.len ? DATA : CSW);
    } else if (b->phase == DATA) {
        submit(b, CSW);
    } else {
        const u8 *p = x->buf.va;
        if (le32_rd(p) != 0x53425355 || le32_rd(p + 4) != b->tag || p[12] >= 2)
            submit(b, RESET1);
        else finish(b, p[12] ? BBB_FAILED : BBB_OK);
    }
}

int bbb_start(struct bbb *b, const struct bbb_cmd *cmd)
{
    if (b->closing || b->gone) return -USB_E_HC;
    if (b->phase != IDLE) return -USB_E_BUSY;
    if (!cmd || !cmd->cdb_len || cmd->cdb_len > sizeof(cmd->cdb) ||
        cmd->len > USB_BULK_MAX || cmd->len > cmd->data.size ||
        (cmd->len && ((!cmd->data.va && !cmd->data.pages) ||
                       (cmd->dir != USB_DIR_IN && cmd->dir != 1))))
        return -USB_E_INVAL;
    kmemcpy(&b->cmd, cmd, sizeof(*cmd));
    b->actual = b->csw_retried = 0;
    u8 *p = b->small[0].va;
    kmemset(p, 0, 31);
    le32_wr(p, 0x43425355);
    le32_wr(p + 4, ++b->tag);
    le32_wr(p + 8, cmd->len);
    p[12] = cmd->dir & USB_DIR_IN;
    p[14] = b->atapi ? 12 : cmd->cdb_len;
    kmemcpy(p + 15, cmd->cdb, cmd->cdb_len);
    return submit(b, CBW);
}
