"""Check PowerMac DMA ownership and mappings before device publication."""
import os
from pathlib import Path
import re
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC_MAKE, make
from tests.support.ppc_fixture import PM, edit
from tests.support.ppc_vm import guest


def observe(fault):
    case = "occupied" if fault else "normal"
    out = Path(os.environ["OS32_VERIFY_OUT"]) / case
    saved = {}

    def patch(path, *changes):
        source = saved[path] = path.read_text()
        for old, new in changes:
            source = edit(source, old, new)
        path.write_text(source)

    start = 'kprintf(7, "DMA start\\r\\n"); '
    try:
        boot = PM / "ppc_kernel.c"
        lan = "lan_started = pm_lan_start(&lan_boot) == LAN_OK;"
        usb = "pm_usb_boot(info->tb_hz);"
        if fault:
            site = "int reserved ="
            patch(PM / "pci_boot_memory.inc", (site, """
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_BOOT, 1, first, first+1, LEDGER_BOTTOM_UP, &pfn))
        boot_stop("probe_injection");
    int reserved ="""))
            patch(boot, (lan, start + lan), (usb, start + usb))
        else:
            probe = Path("tests/support/fixtures/ppc_dma_pool.inc").resolve()
            include = '#include "pci_boot_memory.inc"'
            heap = "kmalloc_init(P2V(heap_pfn * PAGE_SIZE), PLATFORM_KHEAP_ARENA_BYTES);"
            span = "void probe_span(const char *, u32, u32, u32);"
            patch(boot, (include, f'#include "{probe}"\n{include}'),
                  (usb, 'recycle_usb(); ' + usb + ' check_running(lan_started);'))
            patch(Path("sys/kern/init/kernel_start.c"),
                  (heap, '{ ' + span + ' probe_span("heap", heap_pfn, PLATFORM_KHEAP_ARENA_BYTES / PAGE_SIZE, '
                         'PLATFORM_KHEAP_ARENA_BYTES); ' + heap + ' }'))
            patch(PM / "pci_boot_memory.inc", ("if (!reserved", "check_reservation(); if (!reserved"))
            patch(Path("sys/kern/init/boot_root.c"), ("u8 *dst =", span + ' probe_span("root", pfn, pages, length); u8 *dst ='))
            patch(PM / "display_provider.c", ("bind_client();", span +
                  ' probe_span("shadow", pfn, pages, bytes + offset); bind_client();'))
            init = "r = pm_gmac_dma_init(s.boot, &dma);"
            prepare = "r = gem->ring_prepare(&s.g, &dma);"
            patch(PM / "lan_service.c",
                  (init, "extern void probe_rings(volatile u8 *, int); " + init +
                   " if (r == GEM_OK && !s.g.ring_prepare_step) probe_rings(dma.cpu, 1);"),
                  (prepare, prepare + "\n        if (r == GEM_OK) probe_rings(dma.cpu, 0);"))
            # The module can only call its imports. Use a test-only sync direction
            # to inspect each freshly cleared page in the resident probe.
            patch(Path("sys/dev/usb/ohci_dmamem.c"), ('    }\n    m->hcca =',
                  '        usbp_dma_sync(d, 0, d->size, -1);\n    }\n    m->hcca ='))
            sync = "void usbp_dma_sync(struct usb_dma *d, u32 off, u32 len, int dir)\n{"
            patch(PM / "usb_platform.c", (sync, sync +
                  "\n    if (dir == -1) { extern void probe_usb(void *); probe_usb(d->va); return; }"))
        make(*PPC_MAKE, "IMAGE=kboot-link-sh", f"KB_OUT={out}", "all", "private-iso")
    finally:
        for path, source in saved.items():
            path.write_text(source)

    def verify(text):
        fatal = re.search(r"FATAL: (\w+)[\r\n]", text)
        if fault and "DMA start" in text:
            raise Failure("driver started with occupied GEM pool")
        if fatal:
            if fault and fatal[1] == "gem_dma_reserve":
                print(fatal[0].strip())
                return None
            raise Failure(fatal[1])
        if "DMA running" not in text:
            return "DMA boot result"
        for marker in ("DMA reserved", "DMA heap pfn=", "DMA root pfn=", "DMA shadow pfn="):
            if fault or marker not in text:
                raise Failure("unexpected boot or missing " + marker)
        if not re.search(r"\[usb\] ohci \d+:\d+\.\d+ ports=", text):
            raise Failure("missing OHCI start")
        print(*re.findall(r"DMA (?:heap|root|shadow) pfn=.*", text), sep="\n", flush=True)

    devices = ["-nic", "none", "-usb", "-device", "usb-kbd", "-device", "sungem,mac=52:54:00:12:34:56"]
    with guest(out / "boot.iso", "7450", Path("evidence") / "link-sh" / case,
               devices=devices, deadline=time.monotonic()+100) as vm:
        vm.wait(verify)


if __name__ == "__main__" and sys.argv[-1] == "verify":
    try:
        observe(False)
        observe(True)
    except Failure as exc:
        print(exc)
        sys.exit(1)
