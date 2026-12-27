"""LAN_BULK_DESIGN 追記 (2026-12-19) E0・N1・N3、確定 (E0b・E0k の取り下げ)。
Observe the boot caller and the registered services in private mac99 images."""
from contextlib import contextmanager
from pathlib import Path
import re
import subprocess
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
            ("    } while (now - start < 2ULL * info->tb_hz);",
             '    } while (now - start < 2ULL * info->tb_hz);\n    b04_report("ready");\n    meter.alive = 1;'),
            ("        root_ready = start_media_root(info);",
             '        root_ready = start_media_root(info);\n        b04_report("root");'),
            ("    if (!root_ready) return;",
             '    idle_work_run();\n    b04_report("handoff");\n    if (!root_ready) return;'),
            ("        (void)pm_hostfs_boot(info->tb_hz, hostfs_rc, lan.enabled);", r'''        int host_rc = pm_hostfs_boot(info->tb_hz, hostfs_rc, lan.enabled);
        kprintf(7, "B04 host %d %d\r\n", host_rc, vfs_is_mounted("/host"));'''),
            ("        pm_usb_boot(info->tb_hz);",
             r'''        kprintf(7, "B04 usb_entry %u\r\n", meter.usb);
        pm_usb_boot(info->tb_hz);
        meter.usb_complete++;
        kprintf(7, "B04 usb_done %u\r\n", meter.usb);'''),
            ("        soft_opna_register();", '''        soft_opna_register();
        b04_report("initialized");
        idle_work_run();
        b04_report("operating");'''),
            ("    if (root_ready) {\n        int checking", '''    if (!root_ready) {
        b04_report("waiting");
        meter.waiting = 1;
    }
    if (root_ready) {
        int checking'''),
        ]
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
        patch(Path("sys/fs/serialfs/sfs_link_io.c"), [("void sfs_link_poll(void)\n{",
                                         "void sfs_link_poll(void)\n{\n    meter.order = meter.order * 10 + 2;")])
        if case == "missing":
            patch(Path("sys/net/link.c"), [
                ("int link_dispatch_fg(u32 rx_limit)\n{",
                 'int link_dispatch_fg(u32 rx_limit)\n{\n'
                 '    static int observed;\n'
                 '    if (meter.waiting && !observed) { observed = 1; kprintf(7, "B04 link 1\\r\\n"); }')])
        patch(Path("sys/dev/usb/usb_shell.c"), [("static void shell_idle(void)\n{", "static void shell_idle(void)\n{\n    meter.usb++;"),
                                   ("    service();", "    meter.service++; if (meter.in_tick_usb) meter.dec_service++;\n    service();")])
        patch(Path("sys/kern/irq/tick.c"), [("            slots[slot].fn();",
              "            meter.in_tick_usb = slot == 0;\n            slots[slot].fn();\n            meter.in_tick_usb = 0;")])
        patch(Path("sys/kern/io_work.c"), [("    running = 0;\n    return calls;",
              '''    running = 0;
    meter.dispatch++;
    if (meter.waiting == 1 && meter.dispatch == 2) { b04_report("media"); meter.waiting = 2; }
    return calls;''')])
        yield
    finally:
        for path, source in originals.items():
            path.write_text(source)
        header.unlink()


def check(condition, label):
    if not condition:
        raise Failure(label)


def without_port_logs(text):
    # A USB root-port interrupt can print in the middle of a meter line.
    text = re.sub(r"\[usb\] root \d+:\d+\.\d+ port=\d+ connected=[01]\r?\n", "", text)
    return text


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
        options = ["KB_ROOT_GEM="] if case == "no_gem" else []
        if case == "device":
            cfg = Path("device-system.cfg")
            cfg.write_text('{"USBDIAG":1}\n')
            options.append(f"PPC_SYSTEM_CFG={cfg}")
            options.append("KB_ROOT_USB=$(addprefix $(KB_OUT)/,usb.mod ohci.mod)")
            # The HDD packager requires usbkbd.mod. Boot the RAM root alone.
            make(*PPC_MAKE, f"IMAGE={image}", *options, "kernel")
            out = ppc_output(config)
            subprocess.run([sys.executable, "-B", "tools/ppc/boot_media.py",
                            out / "PPCKERN.ELF", out / "boot.iso"], check=True)
        else:
            make(*PPC_MAKE, f"IMAGE={image}", *options, "all", "private-iso")
    directory = Path("evidence") / config / case
    devices = ["-nic", "none", "-usb", "-device", "usb-kbd"]
    if case != "device":
        devices.extend(["-device", "sungem,mac=52:54:00:12:34:56"])
    iso = ppc_output(config) / "boot.iso"
    check_prompt = case in ("last", "full")
    with guest(iso, "7450", directory, devices=devices, interactive=check_prompt,
               deadline=time.monotonic()+100) as vm:
        sent_escape = False
        gem_failed_at = None

        def verify(text):
            nonlocal sent_escape, gem_failed_at
            text = without_port_logs(text)
            records = collect_records(text)
            stages = dict(records)

            def row(name, length):
                return stages.get(name, []) if len(stages.get(name, [])) == length else []
            full = case == "full"
            start = case not in ("device", "full")
            lan = start and case not in ("failed", "missing", "no_gem")
            if case in ("missing", "no_gem") and "[gem] module rc=" in text:
                if "LAN OFF" not in text and "B04 meter ready" not in text:
                    if gem_failed_at is None:
                        gem_failed_at = time.monotonic()
                    check(time.monotonic() - gem_failed_at < 5, "GEM load failure ignored")
                    return "LAN OFF"
                check(re.search(r"\[gem\] module rc=[1-9]\d* .*?LAN OFF code=-2", text, re.S),
                      "GEM load failure ignored")
            if registration := row("registration", 2):
                check(registration == ([-13, 4] if full else [0, 4 if case == "last" else 2]),
                      "missing early registration")
            if before := row("before", 11):
                check(before[:5] == [0, 0, 0, int(not full), 1], "pre-start poll")
            if root := row("root", 11):
                check(root[:3] == [0, 0, 0] and root[6:] == [0] * 5, "LAN before root completion")
            if ready := row("ready", 11):
                check(ready[6] == int(start), "unexpected LAN start")
                check((ready[0] > 0) == lan and ready[1:3] == [0, 0], "READY poll ownership")
                if case in ("missing", "no_gem"):
                    check("[gem] module rc=" in text and ready[0] == ready[7] == 0, "GEM load failure ignored")
                check(not full or ready[7] == 0, "DMA after FULL")
            if handoff := row("handoff", 11):
                check(handoff[:5] == [0, int(lan), 0, int(not full), 1]
                      and handoff[9:] == [1, int(lan)], "late LAN ownership")
            if case == "missing":
                if not row("media", 11):
                    return "media wait"
                check(row("waiting", 11), "missing media wait entry")
                check(not any(name in stages for name in ("host", "usb_entry")), "services without root")
                check(stages["media"][1:5] == [0, 0, 2, 2], "media dispatch")
                check("link" not in stages, "foreground link dispatch without root")
            elif case == "no_gem":
                if "Loading shell..." not in text:
                    return "local shell"
            else:
                if not row("operating", 11) or "Loading shell..." not in text:
                    return "local shell"
                available = case not in ("last", "full")
                check(stages.get("host") == ([0, 1] if available else [-13, 0]), "host publication")
                order = [name for name, _ in records
                         if name in ("handoff", "host", "usb_entry", "usb_done", "initialized")]
                check(order == ["handoff", "host", "usb_entry", "usb_done", "initialized"],
                      "host and USB initialization order")
                check(row("usb_entry", 1) == [0] and row("usb_done", 1) == [0],
                      "USB poll before initialization complete")
                # USB_PARTS_DESIGN §5. Even without the keyboard class the HC starts.
                window = text.partition("B04 usb_entry")[2].partition("B04 usb_done")[0]
                parts = re.findall(r"\[usb\] (\w+) rc=(-?\d+) pair=[0-9a-fA-F]{8}", window)
                missing = {"xgip", "usbstor", "usbmouse", "hidpad"} if config == "powermac" else {"xgip"}
                if case == "device":
                    missing.add("usbkbd")
                check([name for name, _ in parts] == ["usb", "ohci", "xgip", "usbkbd", "usbstor", "usbmouse", "hidpad"]
                      and re.search(r"\[usb\] ohci \d+:\d+\.\d+ ports=", window.partition("[usb] hidpad rc=")[2])
                      and all((int(rc) != 0) == (name in missing)
                              for name, rc in parts), "USB module order or status")
                if case == "device" and "unsupported class=03 subclass=01 protocol=01" not in text:
                    return "unsupported keyboard"
                work = stages["operating"]
                check(work[1:6] == [int(lan), int(available), int(not full), 1,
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
            check([name for name, _ in records if name in ("before", "root", "ready", "handoff")]
                  == ["before", "root", "ready", "handoff"] and row("root", 11), "root and LAN order")
            print(config, case, stages, flush=True)
            return None
        vm.wait(verify)


if __name__ == "__main__":
    try:
        config, phase = sys.argv[1:]
        if phase == "verify":
            for case in (("normal", "last", "full", "failed", "device")
                         if config == "powermac" else ("missing", "no_gem")):
                observe(config, case)
    except Failure as exc:
        print(exc)
        sys.exit(1)
