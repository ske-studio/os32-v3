#!/usr/bin/env python3
"""Check pinned nano archives and link providers; record a verified CI build.

Build receipt hashes are specific to the build directory (DWARF paths). They
are integrity records, not signatures or a claim of byte-reproducible builds.
"""
import argparse
import hashlib
import json
import os
import pathlib
import subprocess
import sys
import tarfile
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
LEDGER = ROOT / "sdk/allocator/nano_inputs.json"
sys.path.insert(0, str(ROOT / 'sdk'))
import target_profile

LICENSE = ROOT / "sdk/allocator/nano.LICENSE"
class Mismatch(Exception):
    pass


def require(condition, message):
    if not condition:
        raise Mismatch(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def compare(actual, expected):
    for group in ("archives", "members"):
        require(actual[group] == expected[group], group + " SHA256 differs from ledger")


def sdk_inputs(ledger):
    """SDK-only integrity never changes the toolchain receipt/cache schema."""
    sdk = ledger["sdk_build"]
    for name, sha in sdk["sources"].items():
        require(digest((ROOT / name).read_bytes()) == sha, "SDK source differs: " + name)
    for name, sha in sdk["upstream"].items():
        require(ledger["toolchain"]["upstream"]["files"].get(name) == sha,
                "SDK upstream differs: " + name)
    require(all(name in ledger["toolchain"]["local"]["members"] for name in sdk["members"]),
            "SDK member absent from toolchain ledger")
    require(sdk["patches"] == [], "SDK source patch requires a new build mode")


class Nano:
    def __init__(self, target, prefix=None):
        self.profile = profile = target_profile.require(target, 'sdk')
        self.target = profile['prefix'].rstrip('-')
        self.abi = list(profile['nano_abi'])
        self.prefix = prefix or pathlib.Path(os.environ.get(profile['cross_dir'], ''))
        self.builder = ROOT / 'tools/ci' / profile['nano_builder']
        self.receipt = self.prefix / profile['nano_receipt']

    def select(self, ledger):
        require(ledger['schema'] == 3, 'unknown ledger schema')
        selected = ledger['targets'][self.target]
        require(selected['abi'] == self.abi, 'ledger ABI differs')
        tc = dict(ledger['toolchain'], target=self.target, abi=self.abi, local=selected['local'])
        return dict(toolchain=tc, sdk_build=ledger['sdk_build'])

    def command(self, tool, *args):
        return subprocess.check_output([str(self.prefix / 'bin' / (self.target + '-' + tool)),
                                        *map(str, args)], stderr=subprocess.PIPE)

    def libraries(self):
        names = ('-print-file-name=libc.a', '-print-libgcc-file-name')
        paths = [pathlib.Path(self.command('gcc', name).decode().strip()).resolve() for name in names]
        require(all(path.is_file() for path in paths), 'GCC library resolution failed')
        return paths

    def inventory(self, ledger):
        ledger = ledger["toolchain"]
        libc, _ = self.libraries()
        lib = libc.parent
        require(self.command("gcc", "-print-multi-directory").decode().strip() == ledger["multilib"],
                "multilib differs")
        checks = self.profile.get('nano_macros', {})
        if checks:
            macros = self.command("gcc", *self.abi, "-dM", "-E", "-x", "c", "/dev/null")
            require(all((key in macros) == present for key, present in checks.items()), "ABI differs")
        archives = {name: digest((lib / name).read_bytes())
                    for name in ledger["local"]["archives"]}
        members = {name: digest(self.command("ar", "p", lib / "libc.a", name))
                   for name in ledger["local"]["members"]}
        for name in ledger["absent"]:
            require(not (lib / name).exists(), "unexpected archive: " + name)
        require(self.command("gcc", "-dumpfullversion").decode().strip() == ledger["gcc"],
                "GCC version differs")
        require(self.command("gcc", "-dumpmachine").decode().strip() == ledger["target"],
                "GCC target differs")
        syms = self.command("nm", "-A", lib / "libc.a").decode()
        providers = {}
        for line in syms.splitlines():
            fields = line.split()
            if len(fields) == 3 and fields[1] in ("T", "B", "D", "C"):
                member = fields[0].rsplit(":", 2)[-2]
                providers.setdefault(fields[2], []).append(member)
        for symbol, member in ledger["symbols"].items():
            require(providers.get(symbol) == [member], "provider differs: " + symbol)
        require("__malloc_av_" not in providers, "dlmalloc present")
        # USER library search order, with a real -lc resolution.
        # Relocatable output is inspected only, never executed as a guest program.
        with tempfile.TemporaryDirectory(prefix="nano_link_") as work:
            work = pathlib.Path(work)
            c = work / "probe.c"
            symbols = list(ledger["symbols"])
            c.write_text("\n".join("extern char " + name + ";" for name in symbols)
                         + "\nvoid *probes[] = {" + ",".join("&" + name for name in symbols) + "};\n")
            self.command("gcc", *self.abi, "-c", c, "-o", work / "probe.o")
            self.command("ld", "-m", self.profile["elf_emulation"], "-r", "-L" + str(ROOT / self.profile["nano_lib"]),
                    "-L" + str(lib), work / "probe.o", "-lc", "-o", work / "probe.elf",
                    "-Map=" + str(work / "probe.map"))
            link_map = (work / "probe.map").read_text()
            for member in set(ledger["symbols"].values()):
                require(str(lib / "libc.a") + "(" + member + ")" in link_map,
                        "link target differs: " + member)
        return {"archives": archives, "members": members}

    def build_inputs(self, ledger, source, tarball, config):
        ledger = ledger["toolchain"]
        require(digest(tarball.read_bytes()) == ledger["upstream"]["sha256"], "tarball SHA256 differs")
        with tarfile.open(tarball) as tar:
            for name, sha in ledger["upstream"]["files"].items():
                data = tar.extractfile("newlib-" + ledger["upstream"]["version"] + "/" + name).read()
                if name == "newlib/libc/stdlib/nano-mallocr.c":
                    require(b"\n".join(data.splitlines()[:27]) + b"\n" == LICENSE.read_bytes(),
                            "nano license differs")
                require(digest(data) == sha, "upstream source differs: " + name)
                require((source / name).read_bytes() == data, "build source differs: " + name)
        invocation = next(line for line in config.read_text().splitlines() if line.startswith("  $ "))
        if self.profile.get('nano_dry_run'):
            prefix = next(flag.split('=', 1)[1] for flag in invocation.split() if flag.startswith('--prefix='))
            dry = subprocess.check_output(['bash', str(self.builder), '--dry-run', '--prefix', prefix], text=True)
            expected = next(line for line in dry.splitlines() if line.startswith('newlib configure ')).split()[2:]
            require(invocation.split()[2:] == expected, 'builder configure differs')
        for flag in ledger["configure"]:
            require(flag in invocation.split(), "configure flag missing: " + flag)
        require(not any(flag.startswith(("--disable-newlib-nano", "--enable-multilib"))
                        for flag in invocation.split()), "conflicting configure flags")
        makefile = config.with_name("Makefile").read_text()
        require("CFLAGS = " + ledger["cflags"] in makefile.splitlines(), "build CFLAGS differ")
        require("--target=" + ledger["target"] in invocation.split(), "configure target differs")
        require(ledger["patches"] == [], "patched build needs a new input ledger")
        return {"target": self.target, "abi": self.abi, "upstream": ledger["upstream"], "configure": ledger["configure"],
                "config_sha256": digest(config.read_bytes()),
                "builder_sha256": digest(self.builder.read_bytes())}

    def check(self, ledger):
        receipt = self.receipt
        inputs = ledger["toolchain"]
        expected = inputs["local"]
        if receipt.exists():
            expected = json.loads(receipt.read_text())
            require(expected["target"] == self.target and expected["abi"] == inputs["abi"], "receipt target/ABI differs")
            require(expected["upstream"] == inputs["upstream"], "receipt upstream differs")
            require(expected["configure"] == inputs["configure"], "receipt configure differs")
            require(expected["builder_sha256"] == digest(self.builder.read_bytes()),
                    "receipt builder differs; recover using --record-built --source --tarball --config "
                    "with preserved build inputs, or rebuild with " + str(self.builder) + " "
                    "(docs/08_build.md §8-5/8-6)")
        actual = self.inventory(ledger)
        try:
            compare(actual, expected)
        except Mismatch as exc:
            if not receipt.exists():
                raise Mismatch(str(exc) + "; receipt absent: pinned ledger is for the reference host only; "
                               "DWARF build paths may differ. Recover using --record-built --source --tarball "
                               "--config with preserved build inputs, or rebuild with " + str(self.builder) + " "
                               "(docs/08_build.md §8-5/8-6)") from exc
            raise
        return "build receipt" if receipt.exists() else "pinned local ledger"

    def cache_key(self, ledger):
        """Key construction inputs and inventory names, excluding local hash values."""
        tc = ledger["toolchain"]
        inputs = {key: tc[key] for key in ("upstream", "configure", "gcc", "target", "cflags", "patches", "abi", "multilib")}
        inputs["builder_sha256"] = digest(self.builder.read_bytes())
        inputs["members"] = sorted(tc["local"]["members"])
        inputs["archives"] = sorted(tc["local"]["archives"])
        return digest(json.dumps(inputs, sort_keys=True, separators=(",", ":")).encode())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", required=True, choices=target_profile.PROFILES)
    parser.add_argument("--cross-dir", type=pathlib.Path)
    parser.add_argument("--ledger", type=pathlib.Path, default=LEDGER)
    parser.add_argument("--cache-key", action="store_true")
    parser.add_argument("--record-built", action="store_true")
    parser.add_argument("--source", type=pathlib.Path)
    parser.add_argument("--tarball", type=pathlib.Path)
    parser.add_argument("--config", type=pathlib.Path)
    args = parser.parse_args()
    try:
        nano = Nano(args.target, args.cross_dir)
        ledger = nano.select(json.loads(args.ledger.read_text()))
        if args.cache_key:
            print(nano.cache_key(ledger))
            return 0
        if args.record_built:
            require(all((args.source, args.tarball, args.config)), "record-built needs source/tarball/config")
            receipt = nano.build_inputs(ledger, args.source, args.tarball, args.config)
            receipt.update(nano.inventory(ledger))
            nano.receipt.write_text(json.dumps(receipt, indent=2) + "\n")
        print("nano inputs PASS: " + nano.check(ledger))
        return 0
    except (Mismatch, OSError, ValueError, KeyError, StopIteration, subprocess.CalledProcessError) as exc:
        print("nano inputs FAIL: " + str(exc))
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
