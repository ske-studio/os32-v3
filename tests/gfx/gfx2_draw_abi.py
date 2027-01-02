"""Run the drawing ABI across independently compiled C and Rust boundaries."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile
import tomllib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tests.support.product import build, recipes
from sdk.os32_generations import KAPI_FN_TABLE_FIRST

FIXTURE = ROOT / "tests/support/fixtures/gfx2_draw_abi"


def generate_exports(work):
    definition = json.loads((FIXTURE / "exports.json").read_text())
    entries = definition["entries"]
    signatures = {
        "init": "*mut core::ffi::c_void",
        "copy_window": "u32, GXRect, i32, i32",
        "fill": "*mut GXSurface, GXRect, GXColor",
    }
    header = ['.section .shlib_hdr,"a"', '.globl __os32_shlib_header',
              '__os32_shlib_header:', f'.long 0x42494c53, {definition["version"]}, {len(entries)}',
              '.long __shlib_data_start, __shlib_data_pages, __shlib_text_pages, 0, 0']
    stubs = [f'const EXPORT_VERSION: u32 = {definition["version"]};',
             f'const EXPORT_COUNT: usize = {len(entries)};']
    for index, entry in enumerate(entries):
        symbol = entry["symbol"]
        signature = signatures[entry["signature"]]
        header.append(f'.long {symbol}')
        stubs.append(f'unsafe fn import_{symbol}(table: *const u32)'
                     f' -> unsafe extern "C" fn({signature}) -> i32 {{'
                     f' export_table::function(table, {index}) }}')
    (work / "probe_exports.rs").write_text("\n".join(stubs) + "\n")
    (work / "exports.c").write_text("asm(" + json.dumps("\n".join(header)) + ");\n")


def package_probes(config, cc, flags, rust, work):
    ppc = config == "powermac"
    target = "ppc-powermac" if ppc else "x86-pc98"
    flags = [cc, *flags, "-O2", "-ffreestanding", "-ffunction-sections",
             "-fdata-sections", "-fno-pie", "-Isys/include", "-Isys/kern/exec",
             "-Isdk/include/os32"]
    if ppc:
        flags.append("-Wno-attributes")
    archive = work / "libprobe.a"
    shutil.copyfile(rust, archive)
    products = [
        ("static", "ppc/app.ld" if ppc else "app.ld",
         [FIXTURE / "static_guest.c", FIXTURE / "receiver.c"],
         "sdk/mkos32x.py", ["--ring3"]),
    ]
    if not ppc:
        products.extend([
            ("libos32gui", "shlib.ld", [work / "exports.c", FIXTURE / "shlib.c", FIXTURE / "receiver.c"],
             "tools/mkshlib.py", ["--gui-probe", FIXTURE / "exports.json"]),
            ("child", "app.ld", [FIXTURE / "child.c"], "sdk/mkos32x.py", ["--ring3"]),
        ])
    for name, script, sources, packer, options in products:
        elf = work / (name + ".elf")
        raw = work / (name + ".raw")
        objects = []
        for src in sources:
            obj = work / (src.stem + ".o")
            subprocess.run([*flags, "-include", "os32_unit_stamp.h", "-c", src, "-o", obj], check=True)
            objects.append(obj)
        links = [(elf, raw, [])]
        if script == "shlib.ld":
            alt = raw.with_suffix(".alt.raw")
            links.append((elf.with_suffix(".alt.elf"), alt, ["--defsym=__os32_shlib_base=0x01000000"]))
            options.extend(["--alt", alt])
        for output, binary, flags_ld in links:
            subprocess.run([sys.executable, ROOT / "sdk/link_guard.py", "--target", target,
                            "--ar", cc.with_name(cc.name.replace("gcc", "ar")),
                            cc.with_name(cc.name.replace("gcc", "ld")), "--gc-sections",
                            *flags_ld, "-T", ROOT / "sdk/link" / script, *objects, archive,
                            f"-Map={output.with_suffix('.map')}", "-o", output], check=True)
            subprocess.run([cc.with_name(cc.name.replace("gcc", "objcopy")),
                            "-O", "binary", output, binary], check=True)
        subprocess.run([sys.executable, ROOT / packer, raw, work / (name + ".bin"),
                        "--elf", elf, "--api", "98",
                        *(["--target", target] if ppc else []), *options], check=True)
    link_map = (work / "static.map").read_text()
    for name in ("rust_copy", "rust_fill", "gfx2_draw_fill", "rust_extended", "gfx2_draw_extended"):
        if not re.search(r"^\s+0x[0-9a-f]+\s+" + name + "$", link_map, re.M):
            raise Failure(f"{config} static drawing map lacks {name}")


def loader_probe(work):
    from tests.fs.pc98_loop_mount import probe

    product = (ROOT / "sys/kern/exec/exec_image_map.inc").read_text()
    start = product.index("static const char *exec_image_reject_reason(")
    helpers = product[product.index("struct exec_import {"):product.index("\n}", product.index("static u32 exec_ring3_pages(")) + 2]
    (work / "image_reject.inc").write_text(helpers + product[start:product.index("\n}", start) + 2])
    images = []
    for symbol, image in [("child", "child.bin"), ("original", "libos32gui.bin")]:
        images.extend(['.section .rodata', f'.globl {symbol}_begin, {symbol}_end',
                       f'{symbol}_begin:', f'.incbin "{image}"', f'{symbol}_end:'])
    (work / "images.S").write_text("\n".join(images))
    probe(["-DGFX2_ABI_PROBE", "-Isys/kern/exec", "-Isys/hal/time", "-I" + str(work),
           "-Wa,-I" + str(work)], output=work,
          extra_sources=[work / "images.S", FIXTURE / "loader.c",
                         "sys/kern/exec/os32x_hdr.c"])
    print("PC-98 ext2 GUI dependency: missing entry=0, present entry/init/copy/fill=1")


def slot_positions(names):
    spec = json.loads((ROOT / "sdk/kapi.json").read_text())["api"]
    positions = {}
    for name in names:
        matches = [i for i, row in enumerate(spec) if row["name"] == name]
        if len(matches) != 1:
            raise Failure(f"expected one KAPI entry for {name}, found {len(matches)}")
        positions[name] = matches[0]
    return spec, positions


def verify_slots(config, cc, flags, work):
    ppc = config == "powermac"
    objects, _ = recipes(config)
    by_name = {Path(source).name: (obj, args) for obj, (source, args) in objects.items()}
    objdump = cc.with_name(cc.name.replace("gcc", "objdump"))
    image_dir = ROOT / "build/out" / ("ppc-powermac" if ppc else "")
    link_map = (image_dir / ("PPCKERN.map" if ppc else "kernel.map")).read_text()
    wrappers = by_name["kapi_generated.c"][0]
    relocations = subprocess.check_output([objdump, "-dr", wrappers], text=True)
    init = subprocess.check_output([objdump, "-r", by_name["exec.c"][0]], text=True)
    names = ("gfx2_display_enter", "gfx2_display_leave", "gfx2_palette_get", "gfx2_session_info",
             "osri_show", "gfx2_extended", "gfx2_ext_caps", "gfx2_check_actual", "gfx2_present_draw",
             "gfx2_surface_free_ref")
    spec, positions = slot_positions(names)
    for name in names:
        wrapper = "wrap_" + name
        target = "kapi_osri_show" if name == "osri_show" else name
        body = relocations.split("<" + wrapper + ">:", 1)[1].split("\n\n", 1)[0]
        if (not re.search(r"\s" + wrapper + "$", init, re.M) or
                not re.search(r"\s" + target + "$", body, re.M) or
                not re.search(r"^\s+0x[0-9a-f]+\s+" + target + "$", link_map, re.M)):
            raise Failure(f"{name} missing linked target {target}")
    if not ppc:
        _, args = objects["build/out/obj/sys/kern/init/kernel_start.o"]
        boot_obj = work / "boot.o"
        command = args.copy()
        command[command.index("-o") + 1] = str(boot_obj)
        subprocess.run(command, check=True)
        boot = subprocess.check_output([objdump, "-r", boot_obj], text=True)
        if len(re.findall(r"\sshlib_init$", boot, re.M)) != 1 or len(re.findall(
                r"^\s+0x[0-9a-f]+\s+shlib_init$", link_map, re.M)) != 1:
            raise Failure("PC-98 boot loader call")
    # Retain the K0a entries.
    (work / "slot_addresses.inc").write_text("".join(
        f"if (((void **)kapi)[KAPI_FN_TABLE_FIRST + {slot}] != (void *)wrap_{name}) return {code};\n"
        for code, (name, slot) in enumerate(positions.items(), 32)))
    symbols = ["console_printf", *["wrap_" + row["name"] for row in spec if row["name"] not in names]]
    (work / "other_slots.S").write_text("".join(f".globl {name}\n.set {name},0\n" for name in symbols))
    inputs = []
    sources = ["kapi_generated.c", "sys/hal/gfx/v2/extended.c", "sys/hal/gfx/v2/video_caps.c", "sys/hal/gfx/v2/ext_list.c",
               *[f"sys/hal/gfx/v2/{name}.c" for name in
                 ("extended_2d", "masked_rop", "composite", "sw_line", "sw_readback", "sw_rop",
                  "format", "surface", "video_ext", "video_plan", "video_upload", "video_blit", "video_sample", "overlay", "video_snapshot")],
               "shell_service.c", "ring3_str.c", "sys/hal/gfx/v2/backend_reg.c",
               "sys/hal/gfx/v2/session.c", "sys/hal/gfx/v2/display.c", "sys/hal/gfx/v2/submit.c", "sys/hal/gfx/v2/transfer_rows.c", "sys/hal/gfx/v2/plan_actual.c",
               "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/window_copy.c", "sys/hal/gfx/v2/sw_table.c",
               "sys/hal/gfx/v2/draw_bind.c", "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/layer_present.c", "sys/hal/gfx/v2/cursor_blend.c", "sys/hal/gfx/v2/draw_dirty.c",
               "sys/hal/gfx/v2/session_palette.c", "sys/hal/gfx/v2/check_op.c",
               "sys/hal/gfx/v2/v1_shim.c",
               "sys/hal/gfx/v2/a0_weak.c", "sys/hal/gfx/v2/palette_state.c", "sys/kern/kstring.c", "sys/hal/gfx/palette.c"]
    if ppc:
        sources.append("sys/arch/ppc/kapi_call.c")
    for suffix in sources:
        # The ABI probe uses the weak defaults for unexercised WM entries.
        # PowerMac links only the strong definitions in its kernel image.
        recipe = "sys/hal/gfx/v2/submit.c" if suffix.endswith("/a0_weak.c") else suffix
        src, args = next(value for value in objects.values() if value[0].endswith(recipe))
        command = [*args, "-ffunction-sections", "-fdata-sections"]
        if recipe != suffix:
            command[command.index(src)] = suffix
        obj = work / (Path(suffix).stem + ".o")
        command[command.index("-o") + 1] = str(obj)
        subprocess.run(command, check=True)
        if suffix == "kapi_generated.c":
            retained = work / "wrappers.o"
            roots = []
            for name in names:
                roots.extend(["-u", "wrap_" + name])
            subprocess.run([cc.with_name(cc.name.replace("gcc", "ld")), "-r",
                            "--gc-sections", *roots, obj, "-o", retained], check=True)
            obj = retained
        if suffix == "sys/hal/gfx/v2/surface.c":
            retained = work / "lookup.o"
            subprocess.run([cc.with_name(cc.name.replace("gcc", "ld")), "-r", "--gc-sections",
                            "-u", "gfx2_surf_get", "-u", "gfx2_surface_free_ref",
                            "-u", "gfx2_surface_free", "-u", "gfx2_find_alias", obj, "-o", retained], check=True)
            obj = retained
        inputs.append(obj)
    exec_src, args = objects[by_name["exec.c"][0]]
    command = args.copy()
    command[command.index(exec_src)] = str(FIXTURE / "slots.c")
    slot_obj = work / "slots.o"
    command[command.index("-o") + 1] = str(slot_obj)
    subprocess.run([*command, "-I" + str(work), "-Isys/hal/gfx/v2", "-Isys/kern/exec",
                    "-ffunction-sections", "-fdata-sections"], check=True)
    subprocess.run([cc, *flags, "-ffreestanding", "-nostdlib", "-Wl,--gc-sections",
                    work / "other_slots.S", slot_obj, ROOT / "tests/support/fixtures/input_policy/entry.S",
                    *inputs, "-lc", "-lgcc", "-Wl,--wrap=gfx2_adapter_get", "-o", work / "slots"], check=True)
    result = subprocess.run(["qemu-ppc" if ppc else "qemu-i386", work / "slots"], timeout=30)
    if result.returncode:
        raise Failure({1: "gfx2_surface_free_ref release", 4: "extended command length or code", 5: "gfx2_ext_caps code mismatch",
                       **{i: f"{name} address mismatch" for i, name in enumerate(names, 32)},
                       10: "WM table acquisition",
                       11: "WM normal shell text context", 12: "WM invalid normal context",
                       13: "WM unmarked context accepted", 14: "WM same-generation handler rejected",
                       15: "WM same-generation pump rejected", 16: "WM retired service accepted",
                       17: "WM stale generation accepted", 18: "gfx2_display_leave reservation",
                       19: "gfx2_palette_get palette sentinel", 20: "gfx2_session_info session sentinel",
                       21: "osri_show arguments, call count or return", 22: "gfx2_check_actual how sentinel",
                       23: "gfx2_present_draw invalid head", 24: "WM palette replacement through the legacy shim",
                       25: "WM palette replacement through dedicated apply",
                       26: "WM cursor layer"}.get(
                           result.returncode, f"slot call failed {result.returncode}"))
    print(f"{config} {', '.join(names)} and WM slots 2/19/23/24/25/26/27/31 verified")


def guard(fn):
    try:
        return fn()
    except Exception as error:
        print(f"gfx2 target maintenance: {error}", file=sys.stderr)
        raise SystemExit(2) from error


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def entries(root):
    # rglob skips unreadable directories. A partial inventory is never usable.
    for path in root.iterdir():
        mode = path.lstat().st_mode
        if stat.S_ISDIR(mode):
            yield path, "dir"
            yield from entries(path)
        elif stat.S_ISREG(mode):
            yield path, "file"
        else:
            yield path, "other"


def tool_key(env, prefix, cache):
    def output(*args):
        return subprocess.check_output(args, cwd=ROOT, env=env, text=True).strip()

    tools = {}
    binaries = set()
    for name in ("cargo", "rustc", prefix + "ar", prefix + "objcopy"):
        executable = shutil.which(name, path=env["PATH"])
        if not executable:
            return None
        path = Path(executable).resolve()
        if name in ("cargo", "rustc"):
            if path.name == "rustup":
                binaries.add(path)
                path = Path(output("rustup", "which", name)).resolve()
            elif path.name != name:
                return None
        binaries.add(path)
        tools[name] = [str(path), output(name, "--version")]
    sysroot = Path(output("rustc", "--print", "sysroot")).resolve()
    if any(Path(tools[name][0]).parent != sysroot / "bin" for name in ("cargo", "rustc")):
        return None
    # Only the installed toolchain is fixed for this tree. Re-read tree inputs
    # (including the wrapper and target specification) on every invocation.
    identity = hashlib.sha256(json.dumps([tools, str(sysroot), [
        (str(p), p.stat().st_ctime_ns) for p in sorted(binaries)]], sort_keys=True).encode()).hexdigest()
    if cache.exists():
        try:
            previous = json.loads(cache.read_text())
            if previous["identity"] == identity:
                return previous["digest"]
        except (ValueError, KeyError, TypeError):
            pass
    files = {str(p): digest(p) for p in binaries}
    for path, kind in entries(sysroot / "lib"):
        if kind == "file":
            files[str(path)] = digest(path)
        elif kind == "other":
            return None
    value = hashlib.sha256(json.dumps([identity, files], sort_keys=True).encode()).hexdigest()
    cache.write_text(json.dumps(dict(identity=identity, digest=value)))
    return value


def reuse_key(config, target_spec, env, args, cache):
    manifest = FIXTURE / "Cargo.toml"
    home = Path(env.get("CARGO_HOME", Path.home() / ".cargo"))
    configs = {home, *(p / ".cargo" for p in (ROOT, *ROOT.parents))}
    config_file = ROOT / ".cargo/config.toml"
    for directory in configs:
        for name in ("config", "config.toml"):
            path = directory / name
            if path != config_file and path.exists():
                return None
    if not config_file.is_file() or config_file.is_symlink():
        return None
    try:
        settings = tomllib.loads(config_file.read_text())
    except ValueError:
        return None
    if settings != {
            "unstable": {"trim-paths": True}, "profile": {"release": {"trim-paths": "all"}},
            "env": {"OS32_SOURCE_ROOT": {"value": ".", "relative": True}}}:
        return None
    if any(k.startswith(("CARGO_TARGET_", "CARGO_BUILD_", "CARGO_PROFILE_", "CARGO_UNSTABLE_",
                         "CARGO_SOURCE_", "CARGO_ENV_", "RUSTC_WORKSPACE_", "RUSTC_BOOTSTRAP"))
           or k in ("RUSTC", "RUSTFLAGS", "RUSTC_LOG", "CARGO_INCREMENTAL", "RUST_TARGET_PATH") for k in env):
        return None
    files = [manifest, FIXTURE / "Cargo.lock", config_file, target_spec, ROOT / "rust-toolchain.toml",
             ROOT / "sdk/rustc_stamp.py", ROOT / "sdk/target_profile.py", ROOT / "sdk/os32_generations.py"]
    if (any((p / "Cargo.toml").exists() for p in FIXTURE.parents)
            or not all(p.is_file() and not p.is_symlink() for p in files)):
        return None
    flags = env.get("CARGO_ENCODED_RUSTFLAGS", "").split("\x1f")
    for flag in flags:
        if flag.startswith("@"):
            path = Path(flag[1:])
            if not path.is_absolute():
                return None
            path = path.resolve()
            if not path.is_file():
                return None
            files.append(path)
            try:
                lines = path.read_text().splitlines()
            except UnicodeError:
                return None
            if not all(safe_flag(line) for line in lines):
                return None
        elif flag and not safe_flag(flag):
            return None
    fixed = tool_key(env, "powerpc-elf-" if config == "powermac" else "i386-elf-", cache)
    if fixed is None:
        return None
    settings = {k: v for k, v in env.items() if k.startswith(("OS32_", "RUST", "CARGO_", "CC_", "AR_"))
                and k != "OS32_VERIFY_OUT"}
    data = [fixed, config, str(ROOT), env["PATH"], settings, list(map(str, args)),
            {str(p): digest(p) for p in files}]
    return hashlib.sha256(json.dumps(data, sort_keys=True).encode()).hexdigest()


def safe_flag(flag):
    return re.fullmatch(r"-C(?:opt-level|debuginfo|codegen-units|overflow-checks|debug-assertions)=[a-z0-9]+", flag)


def inventory(target):
    result = {}
    for path, kind in entries(target):
        if path.name in (".cargo-lock", ".cargo-build-lock", ".cargo-artifact-lock"):
            continue
        name = str(path.relative_to(target))
        result[name] = digest(path) if kind == "file" else kind
    return result


def validate(target, files, rust):
    sys.path.insert(0, str(ROOT / "sdk"))
    try:
        from rustc_stamp import GEN
    finally:
        sys.path.pop(0)
    for name, value in files.items():
        path = target / name
        if path.suffix not in (".rlib", ".rmeta", ".a"):
            continue
        if path == rust:
            copies = list((rust.parent / "deps").glob("libgfx2_draw_abi-*.rlib"))
            if len(copies) != 1 or files[str(copies[0].relative_to(target))] != value:
                raise ValueError("fixture archive mismatch")
        else:
            stamp = json.loads(Path(str(path) + ".generations.json").read_text())
            if stamp["generations"] != GEN or stamp["sha256"] != value:
                raise ValueError(f"invalid generation stamp {name}")
    if not rust.is_file():
        raise ValueError("missing fixture archive")


def fixture_file(name):
    return any(part.startswith(("gfx2_draw_abi-", "gfx2-draw-abi-", "libgfx2_draw_abi-"))
               or part in ("libgfx2_draw_abi.rlib", "libgfx2_draw_abi.d") for part in Path(name).parts)


def standard_file(name, value):
    if value == "other":
        return False
    if value == "dir" and Path(name).name in ("release", "deps", ".fingerprint", "examples", "incremental",
                                               "build", "i686-os32-none", "powerpc-os32-none"):
        return True
    if Path(name).name in ("CACHEDIR.TAG", ".rustc_info.json"):
        return True
    return any(re.fullmatch(r"(?:lib)?(?:core|compiler_builtins)-[0-9a-f]+(?:\..*)?", part)
               for part in Path(name).parts)


def prepare_target(config, work, target_spec, mut_target):
    if mut_target is None:
        return work / "target"
    spec = "powerpc-os32-none.json" if config == "powermac" else "i686-os32-none.json"
    if target_spec != ROOT / "sdk/rust" / spec:
        return work / "target"
    manifest = FIXTURE / "Cargo.toml"
    try:
        package = tomllib.loads(manifest.read_text())
    except (FileNotFoundError, ValueError):
        return work / "target"
    if (set(package) != {"package", "lib"} or set(package["package"]) != {"name", "version", "edition", "publish"}
            or package["package"]["name"] != "gfx2-draw-abi"
            or (FIXTURE / "build.rs").exists() or (FIXTURE / "src").exists()
            or package["lib"] != {"path": "probe.rs", "crate-type": ["rlib"]}):
        return work / "target"
    mut_target.parent.mkdir(parents=True, exist_ok=True)
    return mut_target


def prepare_build(target, key, marker, args, env):
    record = None
    if marker.exists():
        try:
            record = json.loads(marker.read_text())
        except ValueError:
            pass
    marker.unlink(missing_ok=True)
    if (isinstance(record, dict) and record.get("key") == key and target.is_dir()
            and record.get("files") == inventory(target)):
        clean = subprocess.run(["cargo", "clean", "-p", "gfx2-draw-abi", *args],
                               cwd=ROOT, env=env, capture_output=True, text=True)
        if clean.returncode:
            raise ValueError(f"cargo clean ({clean.returncode}): {clean.stdout}{clean.stderr}")
        expected = {}
        for name, value in record["files"].items():
            if fixture_file(name):
                if name.endswith(".generations.json"):
                    (target / name).unlink(missing_ok=True)
            elif standard_file(name, value):
                expected[name] = value
            else:
                break
        else:
            if inventory(target) == expected:
                return
    if target.is_dir():
        shutil.rmtree(target)
    else:
        target.unlink(missing_ok=True)


def completed(target, key, marker, rust):
    files = inventory(target)
    validate(target, files, rust)
    marker.write_text(json.dumps(dict(key=key, files=files), sort_keys=True))


def verify(config, media_dir=None, *, mut_target=None):
    # The three surface pointers have identical ABI types. Check their public
    # role names separately from the live Rust -> C call.
    ext = (ROOT / "sdk/rust/os32api/src/gfx2_ext2d.rs").read_text()
    args = re.search(r"fn\s+gfx2_draw_extended\s*\(([^)]*)\)", ext)
    if not args or re.findall(r"(\w+)\s*:\s*\*mut\s+GXSurface\b", args[1]) != ["dst", "src", "aux"]:
        raise Failure("Rust extended surface role order")
    ppc = config == "powermac"
    arch = "powerpc" if ppc else "i386"
    rust_target = ("powerpc" if ppc else "i686") + "-os32-none"
    target = ROOT / "sdk/rust" / (rust_target + ".json")
    cross = Path(os.environ.get("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc")
                 if ppc else os.environ["CROSS_DIR"])
    cc = cross / "bin" / (arch + "-elf-gcc")
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        generate_exports(work)
        _, slots = slot_positions(["gfx2_submit"])
        (work / "probe_slots.rs").write_text(
            f"const KAPI_SLOT_GFX2_SUBMIT: usize = {slots['gfx2_submit']};\n"
            f"const KAPI_FN_TABLE_FIRST: usize = {KAPI_FN_TABLE_FIRST};\n")
        header = (ROOT / "sys/kern/exec/shell_service.h").read_text()
        constants = re.findall(r"^#define (SHELL_SERVICE_\w+) (0x[\da-fA-F]+|\d+)u$", header, re.M)
        (work / "shell_service.rs").write_text("".join(
            f"pub const {name}: u32 = {value};\n" for name, value in constants))
        (work / "kapi_err.rs").write_text("")
        env = dict(os.environ, OUT_DIR=directory,
                   PATH=str(cc.parent) + os.pathsep + os.environ["PATH"],
                   OS32_SDK_TARGET="ppc-powermac" if ppc else "x86-pc98",
                   RUSTC_WRAPPER=str(ROOT / "sdk/rustc_stamp.py"))
        args = ["--offline", "--release", "-Zjson-target-spec", "--manifest-path", FIXTURE / "Cargo.toml",
                "--target", target]
        std = ["-Zbuild-std=core", "-Zbuild-std-features=compiler-builtins-mem"]
        dest = guard(lambda: prepare_target(config, work, target, mut_target))
        key = None
        if dest == mut_target:
            marker = dest.with_suffix(".complete")
            key = guard(lambda: reuse_key(config, target, env, args + std, dest.with_suffix(".tools")))
            if key is None:
                guard(lambda: marker.unlink(missing_ok=True))
                dest = work / "target"
            else:
                guard(lambda: prepare_build(dest, key, marker, args + ["--target-dir", dest], env))
        subprocess.run(["cargo", "build", *args[:3], *std, *args[3:], "--target-dir", dest],
                       cwd=ROOT, env=env, check=True)
        rust = dest / rust_target / "release/libgfx2_draw_abi.rlib"
        if key is not None:
            guard(lambda: completed(dest, key, marker, rust))
        flags = ["-mcpu=750", "-mhard-float", "-mcall-sysv", "-mno-eabi", "-msdata=none", "-D__PPC__"] if ppc else ["-march=i386"]
        subprocess.run([cc, *flags, "-Os", "-std=gnu11", "-ffreestanding", "-nostdlib",
                        "-I.", "-DMPEG_CORE_PROBE",
                        *[f"userland/lib/gfx/v2/mpeg_{unit}.c" for unit in ("words", "idct")],
                        *([] if ppc else ["-Isdk/include", "userland/lib/gfx/v2/x86/mpeg_mc_fast.c",
                                          "userland/lib/gfx/v2/x86/mpeg_iq_fast.c"]),
                        "-Wl,--gc-sections", "-Wl,-e,_start", "-Isys/include", "-Isdk/include/os32",
                        "-Isys/kern/exec", ROOT / "tests/support/fixtures/input_policy/entry.S",
                        FIXTURE / "receiver.c", rust, "-lgcc", "-o", work / "probe"], cwd=ROOT, check=True)
        result = subprocess.run(["qemu-ppc" if ppc else "qemu-i386", work / "probe"], timeout=30)
        if result.returncode:
            raise Failure(f"FAIL drawing value ABI ({arch}, rc={result.returncode})")
        verify_slots(config, cc, flags, work)
        package_probes(config, cc, flags, rust, work)
        if not ppc:
            loader_probe(work)
        if media_dir is not None:
            from tests.support.fixtures.gfx2_draw_abi.media import create_media
            create_media(config, work, media_dir)


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[2] == "--guest-media":
        verify(sys.argv[1], Path(sys.argv[3]).resolve())
    elif "--gfx2-mut" in sys.argv:
        if len(sys.argv) != 4 or sys.argv[2:] != ["--gfx2-mut", "verify"] or sys.argv[1] not in ("pc98", "powermac"):
            sys.exit(2)
        path = ROOT / ".gfx2-mut/gfx2_draw_abi" / sys.argv[1]
        if Path.cwd() != ROOT or os.getenv("OS32_GFX2_MUT_TARGET") != str(path) or guard(path.resolve) != path:
            sys.exit(2)
        del sys.argv[2]
        main(build, lambda c: verify(c, mut_target=path))
    else:
        main(build, verify)
