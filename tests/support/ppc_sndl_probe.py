"""Test-only HDD kernels and shell-boundary observations for sound exec."""
from pathlib import Path
import shutil
import struct

from tests.support.media import PPC_MAKE, make
from tests.support.ppc_hdd_install import Elf
from tests.system.ppc_sndl_image import BASE, LINK_BASE, H, LIB, PAGE, require


def injected(product, directory, stage):
    # Link a separate HDD kernel with just shlib.o replaced. Keep the
    # distribution pair of the normal kernel and its matching loader.
    hdd = directory / "hdd"
    hdd.mkdir(parents=True)
    shutil.copy(product / "hdd/LOADER.ELF", hdd)
    shutil.copy(product / "root-manifest.json", directory)
    source = Path("sys/kern/mm/shlib.c").read_text()
    owner = "as->owner" if stage == "private" else "LEDGER_OWNER_SHLIB"
    call = f"pgalloc_alloc_phys({owner}, 1)"
    require(source.count(call) == 1, "sound allocation site")
    source = "volatile unsigned snd_failure;\n" + source.replace(
        call, f'(image->pages == sound_frames && i == 1 && !snd_failure ? (snd_failure = {owner}, 0) : {call})')
    (hdd / "shlib.c").write_text(source)
    rules = hdd / "probe.mk"
    rules.write_text(r"""
$(TEST)/PRODUCT.ELF: $(TEST)/shlib.c
	$(KB_CC) $(KB_FLAGS) -Isys/kern/mm -c $< -o $(TEST)/shlib.o
	@set -e; pair=$$(python3 -B tools/ppc/product_media.py pair "$(KB_ELF)"); \
	$(KB_CC) $(KB_MACHINE) -no-pie -Wl,--gc-sections,--no-undefined,-z,noexecstack \
	-Wl,--defsym,kboot_tick=tick_count,--defsym,pm_distribution_pair=$$pair $(KB_KEEP_PAIR) \
	-Wl,-T,$(HD_DIR)/kernel.ld $(HD_OBJECTS) $(subst $(KB_OUT)/sys/kern/mm/shlib.o,$(TEST)/shlib.o,$(HD_SHARED)) $(KB_EXTRA) -o $@
""")
    make(*PPC_MAKE, "IMAGE=powermac", "-f", "Makefile", "-f", str(rules),
         "TEST=" + str(hdd), str(hdd / "PRODUCT.ELF"))
    return directory


def initial_values(read, private, text):
    elf = H.Elf32(LIB.with_suffix(".elf"))
    bss = elf.section(".bss")
    bias = BASE - LINK_BASE
    start = bias + bss["addr"]
    end = start + bss["size"]
    for name in ("sound_api", "held", "running"):
        addr = bias + elf.symbols[name]
        require(start <= addr < end and read(addr & -4) == 0, f"private {name}")
    # Sample both ends of each BSS page and of each extra zero-filled page.
    limit = BASE + (text + private) * PAGE
    require(end <= limit and start // PAGE != (end - 1) // PAGE, "sound BSS extent")
    for page in range(start & -PAGE, limit, PAGE):
        last = min(end, page + PAGE) if page < end else page + PAGE
        for addr in (max(start, page), last - 4):
            require(read(addr) == 0, f"private BSS {addr:x}")


class Ledger:
    def __init__(self, vm, deadline, library):
        self.read = lambda name, offset=0: vm.word(name, offset, deadline)
        elf = Elf(vm.elf.read_bytes(), "ppc-powermac")
        size, = [s["size"] for table in elf.symtabs.values() for s in table if s["name"] == "open_files"]
        self.stride = size // 25  # VFS_MAX_OPEN_FILES
        self.count = sum(struct.unpack_from(">2I", library, 80))
        self.left = self.read("exec_as_leftover_pages")
        self.fds = self.open_files()
        self.before = self.pages()

    def open_files(self):
        return [self.read("open_files", i * self.stride) for i in range(25)]

    def pages(self):
        # pgalloc.h: ledger_owner.pages at +12, 64 records of 24 bytes.
        return [self.read("ledger_owners", 24 * i + 12) for i in range(64)]

    def new_spaces(self, pages):
        return [i for i, n in enumerate(pages) if n and not self.before[i]
                and self.read("ledger_owners", 24 * i) >> 24 == 1]

    def active(self):
        owners = self.new_spaces(self.pages())
        require(len(owners) == 1, "live app AS")
        self.owner = owners[0]

    def returned(self, failure=None):
        require(self.read("exec_as_leftover_pages") == self.left, "sound private page leak")
        require(self.open_files() == self.fds, "sound fd leak")
        pages = self.pages()
        if failure:
            owner = self.read("snd_failure")
            if failure == "original":
                require(owner == 4, "original injection")
                require(not self.new_spaces(pages), "unexpected AS")
            else:
                require(owner > 4 and not pages[owner], "failed AS pages")
        else:
            require(not pages[self.owner], "returned AS pages")
        loaded = failure != "original"
        require(self.read("sound", 16) == loaded, "sound publication")
        frames = tuple(self.read("sound_frames", 4 * i) for i in range(self.count))
        require(pages[4] == self.before[4] + (self.count if loaded else 0), "SHLIB pages")
        if loaded:
            require(len(set(frames)) == self.count and all(frames), "sound originals")
        else:
            require(not any(frames), "stale sound originals")
        return frames if loaded else None
