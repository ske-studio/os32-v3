"""LAN_BULK_DESIGN 追記 (2026-12-19) E0・N1・N3、確定 (E0b・E0k の取り下げ)。
Observe the boot caller and the registered services in private mac99 images."""
from contextlib import contextmanager
from pathlib import Path
import re
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC_MAKE, make, ppc_output
from tests.support.ppc_fixture import PM, edit
from tests.support.ppc_vm import guest


@contextmanager
def instrument(case):
    originals = {}
    header = Path("b04_probe.h").resolve()
    header.write_text("""
struct b04_counts {
    unsigned direct, lan, usb, callbacks, dispatch, order, starts, dma;
    unsigned in_callback, in_tick_usb, dec_service, alive, owner, waiting;
    unsigned service, usb_complete;
};
extern struct b04_counts meter;
void b04_report(const char *stage);
""")

    def patch(path, changes):
        originals[path] = path.read_text()
        source = f'#include "{header}"\n' + originals[path]
        for site, replacement in changes:
            source = edit(source, site, replacement)
        path.write_text(source)

    # wall_time_start registers time_sync_poll before the machine callback.
    fill = {"full": 3, "last": 2}.get(case, 0)
    fillers = "".join(f"static void filler{i}(void) {{}}\n" for i in range(fill))
    registrations = "".join(f"idle_work_register(filler{i});\n" for i in range(fill))
    definitions = r"""
struct b04_counts meter;
void b04_report(const char *stage)
{
    kprintf(7, "B04 meter %s %u %u %u %u %u %u %u %u %u %u %u\r\n",
            stage, meter.direct, meter.lan, meter.usb, meter.callbacks,
            meter.dispatch, meter.order, meter.starts, meter.dma,
            meter.dec_service, meter.alive, meter.owner);
    meter.direct = meter.lan = meter.usb = 0;
    meter.callbacks = meter.dispatch = meter.order = 0;
}
"""
    try:
        changes = [
            ("void platform_boot_services(void)", definitions + fillers + "void platform_boot_services(void)"),
            ("    int work_rc = 0;", registrations + "    int work_rc = 0;"),
            ("    int lan_started = 0;", r'''
    kprintf(7, "B04 registration %d %u\r\n", work_rc, idle_work_compat_count());
    idle_work_run();
    b04_report("before");
    int lan_started = 0;'''),
            ("    pm_report_alive(now, start, tick0, info);",
             '    b04_report("ready");\n    pm_report_alive(now, start, tick0, info);\n    meter.alive = 1;'),
            ('    kprintf(KBOOT_ATTR, "FB full_rc=', '    idle_work_run();\n    b04_report("handoff");\n    kprintf(KBOOT_ATTR, "FB full_rc='),
            ("        (void)pm_hostfs_boot(info->tb_hz);", r'''        int host_rc = pm_hostfs_boot(info->tb_hz);
        kprintf(7, "B04 host %d %d\r\n", host_rc, vfs_is_mounted("/host"));'''),
            ("        pm_usb_boot(info->tb_hz);",
             r'''        kprintf(7, "B04 usb_entry %u\r\n", meter.usb);
        pm_usb_boot(info->tb_hz);
        meter.usb_complete++;
        kprintf(7, "B04 usb_done %u\r\n", meter.usb);'''),
            ("        pm_input_boot();", '''        b04_report("initialized");
        idle_work_run();
        b04_report("operating");
        pm_input_boot();'''),
            ("    if (root_ready) {", '''    if (!root_ready) {
        b04_report("waiting");
        meter.waiting = 1;
    }
    if (root_ready) {'''),
        ]
        if case == "log":
            changes.append(("lan_log_rc = pm_lan_log_register();", "lan_log_rc = LAN_ENODEV;"))
        if case == "missing":
            changes.append(("if (!info->root_frame_bytes) {", "if (1) {"))
        patch(PM / "ppc_kernel.c", changes)
        patch(PM / "link_platform.c", [
            ("lan_enabled = true;", "lan_enabled = true; meter.owner = meter.alive ? 1 : 2;"),
            ("    running = 1;", "    running = 1; meter.callbacks++; meter.order = meter.order * 10 + 1;"),
            ("        pm_lan_poll(ppc_read_tb64());", """        meter.in_callback = 1;
        pm_lan_poll(ppc_read_tb64());
        meter.in_callback = 0;""")])
        changes = [
            ("    enum service_state before", '''    if (meter.in_callback) meter.lan++;
    else if (++meter.direct == 1 && meter.waiting) b04_report("residual");
    enum service_state before'''),
            ("    const struct pm_gmac_rh_sample *q = pm_gmac_rh_sample();\n    if (q->clock_rc)",
             "    meter.starts++;\n" + ("    return LAN_ENODEV;\n" if case == "failed" else "") +
             "    const struct pm_gmac_rh_sample *q = pm_gmac_rh_sample();\n    if (q->clock_rc)"),
            ("r = pm_gmac_dma_init(s.boot, &dma);", "meter.dma++; r = pm_gmac_dma_init(s.boot, &dma);")]
        patch(PM / "lan_service.c", changes)
        patch(PM / "hostfs_link_io.c", [("void pm_hfs_link_poll(void)\n{",
                                         "void pm_hfs_link_poll(void)\n{\n    meter.order = meter.order * 10 + 2;")])
        if case == "missing":
            # After a real FG dispatch releases ticking, keep EE enabled and
            # let DEC run. Report from FG so IRQ logging cannot affect timing.
            patch(Path("sys/net/link.c"), [
                ("void link_irq_rescue_tick(void)\n{", """volatile unsigned b04_rescue_age;
static volatile int b04_watch;
void b04_watch_rescue(void) { b04_rescue_age = 0; b04_watch = 1; }
void link_irq_rescue_tick(void)
{
    if (b04_watch) {
        b04_rescue_age = 1 + link_platform_now() - link_last_fg_jiffy();
        b04_watch = 0;
    }""")])
            patch(Path("sys/net/nic.c"), [
                ("    int result = rx_service(1, slice);", """    unsigned before_fg = link_last_fg_jiffy();
    int result = rx_service(1, slice);
    static int observed;
    if (!observed && bound && _irq_enabled() && link_last_fg_jiffy() != before_fg) {
        extern volatile unsigned b04_rescue_age;
        extern void b04_watch_rescue(void);
        observed = 1;
        unsigned start = link_last_fg_jiffy();
        b04_watch_rescue();
        while (!b04_rescue_age && link_platform_now() - start < 100) {}
        kprintf(7, "B04 link %u %u\\r\\n", start, b04_rescue_age);
    }""")])
        patch(PM / "usb_boot.c", [("void pm_usb_poll(void)\n{", "void pm_usb_poll(void)\n{\n    meter.usb++;"),
                                   ("    usb_service();", "    meter.service++; if (meter.in_tick_usb) meter.dec_service++;\n    usb_service();")])
        patch(Path("sys/kern/irq/tick.c"), [("            slots[slot].fn();",
              "            meter.in_tick_usb = slot == 0;\n            slots[slot].fn();\n            meter.in_tick_usb = 0;")])
        patch(Path("sys/kern/io_work.c"), [("    running = 0;\n    return calls;",
              '''    running = 0;
    meter.dispatch++;
    if (meter.waiting && meter.dispatch == 2) { b04_report("media"); meter.waiting = 0; }
    return calls;''')])
        yield
    finally:
        for path, source in originals.items():
            path.write_text(source)
        header.unlink()


def check(condition, label):
    if not condition:
        raise Failure(label)


def collect_records(text):
    records = []
    after_handoff = False
    for meter, name, values in re.findall(r"^B04 (meter )?(\w+) ([-\d ]+)\r*\n", text, re.M):
        counts = list(map(int, values.split()))
        if meter:
            check(len(counts) == 11, f"incomplete meter report at {name}")
            if after_handoff:
                check(counts[0] == 0, f"direct LAN poll at {name}")
            if name == "handoff":
                after_handoff = True
        records.append((name, counts))
    return records


def observe(config, case):
    image = "powermac" if config == "powermac" else "kboot-link-sh"
    with instrument(case):
        make(*PPC_MAKE, f"IMAGE={image}", "all", "private-iso")
    directory = Path("evidence") / config / case
    devices = ["-nic", "none", "-usb", "-device", "usb-kbd"]
    if case != "device":
        devices.extend(["-device", "sungem,mac=52:54:00:12:34:56"])
    iso = ppc_output(config) / "boot.iso"
    check_prompt = case in ("last", "full")
    with guest(iso, "7450", directory, devices=devices, interactive=check_prompt,
               deadline=time.monotonic()+100) as vm:
        sent_escape = False

        def verify(text):
            nonlocal sent_escape
            records = collect_records(text)
            stages = dict(records)

            def row(name, length):
                return stages.get(name, []) if len(stages.get(name, [])) == length else []
            full = case == "full"
            start = case not in ("device", "log", "full")
            lan = start and case != "failed"
            if registration := row("registration", 2):
                check(registration == ([-13, 4] if full else [0, 4 if case == "last" else 2]),
                      "missing early registration")
            if before := row("before", 11):
                check(before[:5] == [0, 0, 0, int(not full), 1], "pre-start poll")
            if ready := row("ready", 11):
                check(ready[6] == int(start), "unexpected LAN start")
                check((ready[0] > 0) == lan and ready[1:3] == [0, 0], "READY poll ownership")
                check(not full or ready[7] == 0, "DMA after FULL")
            if handoff := row("handoff", 11):
                check(handoff[:5] == [0, int(lan), 0, int(not full), 1]
                      and handoff[9:] == [1, int(lan)], "late LAN ownership")
            if case == "missing":
                if not row("media", 11):
                    return "media wait"
                check(row("waiting", 11), "missing media wait entry")
                check(stages["media"][1:5] == [2, 0, 2, 2], "media dispatch")
                if not row("link", 2):
                    return "foreground link and DEC rescue"
                fg, age_plus_one = stages["link"]
                check(fg > 0 and 11 <= age_plus_one <= 101, "link rescue age")
            else:
                if not row("operating", 11) or "Loading /sys/shell.bin" not in text:
                    return "local shell"
                available = case not in ("last", "full")
                check(stages.get("host") == ([0, 1] if available else [-13, 0]), "host publication")
                order = [name for name, _ in records
                         if name in ("handoff", "host", "usb_entry", "usb_done", "initialized")]
                check(order == ["handoff", "host", "usb_entry", "usb_done", "initialized"],
                      "host and USB initialization order")
                check(row("usb_entry", 1) == [0] and row("usb_done", 1) == [0],
                      "USB poll before initialization complete")
                work = stages["operating"]
                check(work[1:6] == [int(lan), int(not full), int(not full), 1,
                                    12 if available else 0 if full else 1], "service order")
                check(vm.word("meter", 60, vm.deadline) == 1, "USB initialization incomplete")
                if check_prompt:
                    screen = vm.screen(vm.deadline)
                    if not re.search(r"(?m)^OS32:[^\n]*\$", screen):
                        if not sent_escape and "Waiting for commands via serial" in screen:
                            vm.uart.write(b"\x1b")
                            sent_escape = True
                        return "local shell prompt"
                    dec = vm.word("meter", 40, vm.deadline)
                    while not dec:
                        time.sleep(.01)
                        dec = vm.word("meter", 40, vm.deadline)
                    total = vm.word("meter", 56, vm.deadline)
                    check(total >= dec, "USB service count")
                    print(case, "USB complete=1 service", total, "DEC", dec, flush=True)
            check(all(row(stage, n) for stage, n in (("registration", 2), ("before", 11),
                                                      ("ready", 11), ("handoff", 11))), "missing boot evidence")
            print(config, case, stages, flush=True)
            return None
        vm.wait(verify)


if __name__ == "__main__":
    try:
        config, phase = sys.argv[1:]
        if phase == "verify":
            for case in (("normal", "last", "full", "failed", "log", "device")
                         if config == "powermac" else ("missing",)):
                observe(config, case)
    except Failure as exc:
        print(exc)
        sys.exit(1)
