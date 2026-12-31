"""PPC_GUI_SHLIB_DESIGN §8 G3. Install from the physical CD, then use USB input."""
from pathlib import Path
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC_MAKE, main, make, ppc_output
from tests.support.ppc_hdd_install import PROMPT, confirm_install, disk_drive, guest, observe
from tests.system.ext2_format_shell import command, compare, create_disk, create_seed, shared, snapshot


FP = Path("build/out/ppc-powermac/user/fp_probe.bin")


def build(config):
    make(*PPC_MAKE, "IMAGE=" + config, "iso", str(FP))


def capture(vm, name):
    path = vm.directory / (name + ".png")
    vm.command("screendump", vm.deadline, filename=str(path.resolve()), format="png")


def prompt(vm):
    vm.wait(lambda log: None if "Loading shell..." in log else "shell")
    observe(vm, "prompt", lambda screen: screen.endswith(PROMPT))


def start(vm, row):
    vm.key("esc", ("ctrl",), vm.deadline)
    for _ in range(row):
        vm.key("down", (), vm.deadline)
    vm.keys("\n", vm.deadline)


def output(vm, offset):
    # Read the existing console sink without consuming records from the terminal.
    # This short transcript fits in one ring. Ignore incomplete trailing records.
    end = vm.word("g_head", 0, vm.deadline)
    if end < offset:
        raise Failure("console sink wrapped or reset")
    if end == offset:
        return b""
    path = vm.directory / "sink.bin"
    vm.command("pmemsave", vm.deadline, val=vm.symbols["g_ring"] + offset,
               size=end - offset, filename=str(path.resolve()))
    data = path.read_bytes()
    text = bytearray()
    while data:
        if data[0] == 1:
            if len(data) < 3:
                break
            size = 3 + data[2]
            text.extend(data[3:size])
        elif data[0] == 4:
            size = 2
            text.extend(b"<exit>")
        else:
            size = {2: 1, 3: 3}[data[0]]
        data = data[size:]
    return bytes(text)


def terminal(vm, name, line, expected):
    offset = vm.word("g_head", 0, vm.deadline)
    vm.keys(line + "\n", vm.deadline)
    until = time.monotonic() + 10
    while True:
        time.sleep(.3)
        data = output(vm, offset)
        if expected in data or time.monotonic() >= until:
            capture(vm, name)
            (vm.directory / (name + ".txt")).write_bytes(data)
            if expected not in data:
                raise Failure(f"{line}: expected {expected!r}, got {data!r}")
            return


def pixels(vm):
    path = vm.directory / "screen.ppm"
    vm.command("screendump", vm.deadline, filename=str(path.resolve()))
    data = path.read_bytes().split(b"\n", 3)[3]
    return data[:800 * 500 * 3]  # above the taskbar and its clock


def wheel(vm):
    """GUI_SCROLL: one notch over the file list moves it; the pointer starts there."""
    start(vm, 1)
    time.sleep(2)
    vm.keys("\n", vm.deadline)  # /bin, longer than the window
    time.sleep(2)
    before = pixels(vm)
    time.sleep(1)
    if pixels(vm) != before:
        raise Failure("file list still changing")
    for down in (True, False):
        vm.command("input-send-event", vm.deadline,
                   events=[dict(type="btn", data=dict(down=down, button="wheel-down"))])
    started = time.monotonic()
    until = started + 10
    while True:
        remaining = until - time.monotonic()
        if remaining <= 0:
            raise Failure("wheel did not scroll the file list")
        time.sleep(min(.25, remaining))
        if pixels(vm) != before:
            elapsed = time.monotonic() - started
            (vm.directory / "screen.ppm").replace(vm.directory / "wheel.ppm")
            print(f"wheel scrolled in {elapsed:.2f} s", flush=True)
            break
    vm.key("esc", (), vm.deadline)
    time.sleep(1)


def lit(vm, name, x, y):
    """The 8x16 text cell at (x, y) shows a glyph: more than one colour in the real picture."""
    path = vm.directory / "cell.ppm"
    until = time.monotonic() + 10
    while True:
        vm.command("screendump", vm.deadline, filename=str(path.resolve()))
        _, size, _, data = path.read_bytes().split(b"\n", 3)
        width = int(size.split()[0])
        starts = [(row * width + col) * 3 for row in range(y, y + 16) for col in range(x, x + 8)]
        if len({data[n:n + 3] for n in starts}) > 1:
            return capture(vm, name)
        if time.monotonic() >= until:
            capture(vm, name)
            raise Failure(f"{name}: no glyph at ({x}, {y})")
        time.sleep(.3)


def text_edges(vm):
    """The last column and the last row of the text shell reach the screen."""
    cols, rows = (vm.word("terminal", n, vm.deadline) for n in (16, 20))
    vm.keys("seq 1 100\n", vm.deadline)
    observe(vm, "rows", lambda s: "\n100\n" in s and s.endswith(PROMPT))
    vm.keys("ls /bin\n", vm.deadline)  # longer than one line of any screen
    full = lambda s: [n for n, line in enumerate(s.splitlines()) if len(line) == cols]
    text = observe(vm, "edges", lambda s: s.endswith(PROMPT) and full(s))
    if len(text.splitlines()) != rows:
        raise Failure(f"text shell stopped at row {len(text.splitlines())} of {rows}")
    lit(vm, "last-column", (cols - 1) * 8, full(text)[0] * 16)
    lit(vm, "last-row", 0, (rows - 1) * 16)
    print(f"text edges: {cols} x {rows}", flush=True)


# t5a_display: 40 x 18 cells at (18, 36) of the first terminal window.
def terminal_corner(vm):
    """In sh, fill the window; the unfinished input line ends in the bottom-right cell."""
    terminal(vm, "fill", "ls /bin", b"wget.bin")
    vm.keys("x" * 36, vm.deadline)
    lit(vm, "corner", 18 + 39 * 8, 36 + 17 * 16)
    for _ in range(36):
        vm.key("backspace", (), vm.deadline)
    time.sleep(1)


def desktop(vm):
    vm.keys("os32gui\n", vm.deadline)
    vm.wait(lambda log: None if "[gshell] loop" in log else "gshell")
    time.sleep(2)
    capture(vm, "desktop")
    start(vm, 0)
    time.sleep(1)
    capture(vm, "programs")
    vm.keys("\n", vm.deadline)
    time.sleep(2)
    capture(vm, "terminal")
    terminal(vm, "shell", "sh", b"External Shell Started")
    terminal(vm, "version", "ver", b"PowerMac OS32")
    terminal_corner(vm)
    terminal(vm, "list", "ls", b"bin")
    terminal(vm, "tick", "tick", b"Timer ticks:")
    terminal(vm, "return", "exit", b"<exit>")
    terminal(vm, "again", "sh", b"External Shell Started")
    terminal(vm, "nested", "sh", b"External Shell Started")
    terminal(vm, "child", "tick", b"Timer ticks:")
    terminal(vm, "parent", "exit", b"<exit>")
    terminal(vm, "resumed", "tick", b"Timer ticks:")
    for line, expected in shared.commands("gui", unit=1):
        terminal(vm, "format", line, expected[0].encode())
    terminal(vm, "end", "exit", b"<exit>")
    vm.key("esc", (), vm.deadline)
    time.sleep(1)
    wheel(vm)
    start(vm, 5)
    vm.keys("\n", vm.deadline)
    observe(vm, "prompt", lambda screen: screen.endswith(PROMPT))
    capture(vm, "cui")


def pages(vm, name):
    capture(vm, name)
    free = vm.word("total_pages", 0, vm.deadline) - vm.word("used_pages", 0, vm.deadline)
    print(f"{name}: {free} free pages", flush=True)
    return free


def high_pixels(vm):
    path = vm.directory / "high.ppm"
    vm.command("screendump", vm.deadline, filename=str(path.resolve()))
    magic, size, limit, data = path.read_bytes().split(b"\n", 3)
    if (magic, size, limit, len(data)) != (b"P6", b"1920 1200", b"255", 1920 * 1200 * 3):
        raise Failure("expected a 1920x1200 RGB dump")
    return bytearray(data)


def parent_pixels(vm):
    data = high_pixels(vm)
    # t5a_display::boundary::windows and gshell::taskbar::clock_rect (HH:MM).
    for x, y, w, h in ((8, 8, 352, 352), (1870, 1178, 48, 20)):
        for row in range(y, y + h):
            pos = (row * 1920 + x) * 3
            data[pos:pos + 3*w] = bytes(3*w)
    return data


def high_desktop(vm, name):
    vm.keys("os32gui\n", vm.deadline)
    vm.wait(lambda log: None if "[gshell] loop" in log else "gshell")
    time.sleep(2)
    return pages(vm, name)


def high_session(vm):
    prompt(vm)
    command(vm, "mount /hd1 hd1p3 ext2", ())
    command(vm, "ls /hd1", ("gxfull",))
    text_edges(vm)
    pages(vm, "boot")
    initial = high_desktop(vm, "desktop")
    start(vm, 0)
    time.sleep(1)
    vm.keys("\n", vm.deadline)
    time.sleep(2)
    terminal(vm, "shell", "sh", b"External Shell Started")
    terminal(vm, "fpvec", "/hd1/fpvec.bin k", b"FP-exit=0")
    terminal_corner(vm)
    terminal(vm, "return", "exit", b"<exit>")
    time.sleep(1)
    before = pages(vm, "before")
    parent = parent_pixels(vm)
    vm.keys("/hd1/gxfull.bin\n", vm.deadline)
    time.sleep(2)
    pages(vm, "full")
    data = high_pixels(vm)
    pos = (100 * 1920 + 100) * 3
    color = data[pos:pos+3]
    if color == data[:3] or data[-3:] != color or data[-48:] != color * 16:
        raise Failure("gxfull bottom-right marker")
    vm.key("esc", (), vm.deadline)
    time.sleep(2)
    after = pages(vm, "after")
    if parent_pixels(vm) != parent or before != after:
        raise Failure("parent pixels or page count changed")
    vm.key("esc", (), vm.deadline)
    time.sleep(1)
    start(vm, 5)
    vm.keys("\n", vm.deadline)
    observe(vm, "prompt", lambda screen: screen.endswith(PROMPT))
    pages(vm, "cui")
    if high_desktop(vm, "again") != initial:
        raise Failure("desktop page count changed")
    print("kmalloc_peak_bytes", vm.word("kmalloc_peak_bytes", 0, vm.deadline))


def ime_session(vm, full):
    """PPC_USB_IME_DESIGN §4. Keep the line and its output as distinct PNGs."""
    def key(code, *mods):
        vm.key(code, mods, vm.deadline)

    def keys(text):
        vm.keys(text, vm.deadline)

    def shot(name):
        time.sleep(2)
        capture(vm, name)

    def japanese(prefix):
        key("spc", "shift")
        time.sleep(2)
        keys("nihongo")
        shot(prefix + "-preedit")
        key("spc")
        shot(prefix + "-candidate")
        key("ret")
        shot(prefix + "-commit")
        key("spc", "shift")

    # Each wide character occupies two cells containing the same JIS code.
    def cells(text):
        return "".join(chr(int.from_bytes(c.encode("euc_jp"), "big") & 0x7f7f) * 2
                       for c in text)

    def wait(name, predicate):
        display = observe(vm, name, predicate)
        capture(vm, name)
        return display.splitlines()[-1]

    keys("echo ")
    key("spc", "shift")
    keys("nihongo")
    wait("cui-preedit", lambda s: s.endswith(cells("にほんご")))
    key("spc")
    word = cells("日本語")
    wait("cui-candidate", lambda s: word in s.splitlines()[-1])
    key("ret")
    wait("cui-commit", lambda s: ("echo " + word) in s and s.endswith("]"))
    key("spc", "shift")
    key("ret")
    wait("cui-output", lambda s: s.endswith("echo " + word + "\n" + word + "\n" + PROMPT))
    if full:
        keys("echo ")
        key("spc", "shift")
        line = PROMPT + " echo "
        for code, text in (("muhenkan", "かたかな"), ("f7", "カタカナ")):
            keys("katakana")
            key(code)
            key("ret")
            line += cells(text)
            wait("cui-" + code, lambda s: line in s and s.endswith("]"))
        keys("kanji ")
        candidate = wait("cui-space", lambda s: "(01/" in s.splitlines()[-1])
        key("ret")
        committed = observe(vm, "cui-space-commit", lambda s: s.endswith("]") and line in s)
        capture(vm, "cui-space-commit")
        keys("kanji")
        key("henkan")
        wait("cui-henkan", lambda s: s.endswith(candidate))
        key("c", "ctrl")
        wait("cui-cancel", lambda s: s == committed)
        key("spc", "shift")
        key("ret")
        wait("cui-after-cancel", lambda s: s.endswith("\n" + PROMPT))

    keys("os32gui\n")
    vm.wait(lambda log: None if "[gshell] loop" in log else "gshell")
    time.sleep(2)
    for app, row in (("terminal", 0), ("editor", 2)):
        start(vm, 0)
        time.sleep(1)
        for _ in range(row):
            key("down")
        key("ret")
        time.sleep(2)
        shot(app)
        if app == "terminal":
            terminal(vm, "ime-shell", "sh", b"External Shell Started")
            keys("echo ")
        japanese(app)
        if app == "terminal":
            terminal(vm, "terminal-output", "", "日本語".encode())
            if full:
                keys("echo ")
        if full:
            key("spc", "shift")
            for code in ("spc", "henkan"):
                keys("kanji")
                key(code)
                shot(app + "-" + code)
                key("ret")
            key("spc", "shift")
        if app == "terminal":
            if full:
                key("ret")
                shot("terminal-kanji")
            terminal(vm, "ime-return", "exit", b"<exit>")


def exercise(product, cpu, machine, disk, evidence):
    with disk.open("xb") as image:
        image.truncate(128 * 1024**2)
    devices = [*disk_drive(disk), "-nic", "none", "-usb", "-device", "usb-kbd", "-device", "usb-mouse"]
    with guest(Path("images/os32_install.iso"), cpu, evidence / "cd", devices=devices,
               machine=machine, boot_file=r"PPC\LOADER.ELF", deadline=time.monotonic() + 600,
               elf=product.with_name(product.name + "-physical") / "PPCKERN.ELF") as vm:
        prompt(vm)
        confirm_install(vm, None, False, False, "2")
        observe(vm, "complete", lambda s: "=== Installation Complete ===" in s and s.endswith(PROMPT))
        capture(vm, "installed")
    before, target = disk.parent / "before.img", disk.parent / "target.img"
    create_disk(before, "gui", create_seed(disk.parent))
    snapshot(before, target)
    devices += ["-drive", f"file={target},format=raw,if=ide,index=1"]
    with guest(None, cpu, evidence / "hd", devices=devices, machine=machine,
               boot_device=r"hd:2,\LOADER.ELF", elf=product / "hdd/PRODUCT.ELF",
               deadline=time.monotonic() + 240) as vm:
        prompt(vm)
        text_edges(vm)
        desktop(vm)
    compare(before, target, "gui")
    with guest(None, cpu, evidence / "ime", devices=devices, machine=machine,
               boot_device=r"hd:2,\LOADER.ELF", elf=product / "hdd/PRODUCT.ELF",
               deadline=time.monotonic() + 300) as vm:
        prompt(vm)
        ime_session(vm, cpu == "7450")
    if cpu == "7400":
        folder = disk.parent / "high"
        folder.mkdir()
        vector = folder / "fpvec.bin"  # the guest keymap helper has no underscore
        vector.write_bytes(FP.read_bytes())
        seed = create_seed(folder, FP.parent / "diag/gxfull.bin", vector)
        high = folder / "test.img"
        create_disk(high, "gui", seed)
        devices[-1] = f"file={high},format=raw,if=ide,index=1"
        with guest(None, cpu, evidence / "high", devices=devices, machine=machine,
                   boot_device=r"hd:2,\LOADER.ELF", elf=product / "hdd/PRODUCT.ELF",
                   geometry="1920x1200x8", deadline=time.monotonic() + 240) as vm:
            high_session(vm)


def verify(config):
    build(config)
    for cpu, machine in (("7450", "mac99"), ("7400", "mac99,via=pmu")):
        with tempfile.TemporaryDirectory() as folder:
            exercise(ppc_output(config), cpu, machine, Path(folder) / "disk.img", Path("evidence") / cpu)


if __name__ == "__main__":
    main(build, verify)
