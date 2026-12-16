"""D8 §5 R1-2/R1-3/R1-4: check retired drawing API consumers and implementations."""
import ast
import json
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main
from tests.support.tracked import paths

FIELDS = """
gfx_init gfx_init_200 gfx_shutdown gfx_present gfx_hardware_scroll gfx_present_rect
gfx_set_palette gfx_get_palette gfx_get_framebuffer gfx_add_dirty_rect gfx_present_dirty
gfx_present_nosync gfx_present_raster gfx_screen_info gfx_hw_fill_rect gfx_hw_blit
gfx_stats gfx_lease_palette gfx_screen_owner gfx_surface_lease gfx_osri_show
gfx_hw_submit gfx_hw_get
""".split()
# R1-3 keeps HWDEV prototypes and other providers used by host tests.
RETIRED_BODY = re.compile(
    r"\b(gfx_init_200|gfx_kapi_init_200|gfx_hw_fill_rect|gfx_hw_blit)\b"
    r"\s*\([^();{}]*\)\s*\{")
RETIRED_NAME = re.compile(
    r"\b(?:restore_raw_parent|gfx_present_restore|pc98_session_read_scan|session_read_scan)\b")
GENERATED = set(map(Path, (
    "sys/dev/hwdev/generated/hwdev_contract.h",
    "sdk/include/os32/os32_kapi_generated.h", "sdk/include/os32/os32_kapi_slots.h",
    "sdk/rust/os32api/src/kapi_generated.rs", "sys/kapi/kapi_generated.c",
    "sys/kern/exec/exec_kapi_init.inc", "sys/include/kapi_call_generated.h",
)))
PROBE = Path("userland/ppc/surfprob.c")
FIELD = r"(?:" + "|".join(FIELDS) + r")\b"
REFERENCE = re.compile(
    r"(?:(?:->|\.|\b(?:offset_of!|(?:__builtin_)?offsetof)\s*\(\s*(?:\w+::)*KernelAPI\s*,)\s*"
    + FIELD + r"|\bwrap_" + FIELD + r"|\bKAPI_SLOT_(?:" + "|".join(n.upper() for n in FIELDS) + r")\b)")
RUST_USE = re.compile(r"\bgfx\s*::|\b(?:os32api|crate|self|super)\s*::\s*gfx\b|\buse\s+[^;]*\bgfx\b")
COMMENTS = re.compile(r'("(?:\\.|[^"\\])*")|//[^\n]*|/\*.*?\*/', re.S)


def source(path):
    return COMMENTS.sub(lambda m: m[1] or " ", path.read_text(errors="surrogateescape"))


# Snapshot of R1-1 header declarations and ASM globals, retained after R1-2.
SYMBOLS = """
asm_blit_transparent_core asm_copy_plane_rect asm_fill_plane_rect asm_gfx_clear
asm_gfx_draw_sprite_core asm_gfx_hline asm_gfx_line asm_kcg_draw_font gfx_api gfx_arc
gfx_attach_port gfx_bezier2 gfx_bezier3 gfx_bezier3_thick gfx_bezier3_to_edges gfx_blit
gfx_blit_affine gfx_blit_colorkey gfx_blit_rotated gfx_blit_transparent gfx_circle
gfx_circle_thick gfx_clear gfx_clear_rect gfx_cmd_drop gfx_cmd_enqueue_copy gfx_cmd_enqueue_fill
gfx_cmd_enqueue_mono gfx_cmd_enqueue_put gfx_cmd_get gfx_copy_rect gfx_create_sprite
gfx_create_surface gfx_deg_to_idx gfx_direct gfx_dirty_suppress gfx_draw_font gfx_draw_sprite
gfx_edge_add gfx_edge_table_create gfx_edge_table_free gfx_edges_clear gfx_ellipse gfx_fb
gfx_fill_circle gfx_fill_ellipse gfx_fill_rect gfx_fill_tri gfx_flush gfx_free_sprite
gfx_free_surface gfx_gen gfx_get_pixel gfx_hline gfx_icos gfx_isin gfx_line gfx_load_vdp gfx_lost
gfx_p_get gfx_p_put gfx_packed gfx_pixel gfx_pixel_nodirty gfx_present gfx_present_raster_only
gfx_present_with_raster gfx_printf gfx_putchar gfx_puts gfx_raster_add gfx_raster_clear gfx_ready
gfx_rect gfx_restore_rect gfx_save_rect gfx_scanline_fill gfx_screenshot gfx_span_raw
gfx_sprite_init gfx_sprite_restore_bg gfx_sprite_save_bg gfx_surface_clear gfx_surface_fill_rect
gfx_surface_init gfx_surface_pixel gfx_vline kcg_draw_ank kcg_draw_kanji kcg_draw_utf8 kcg_scale
kcg_set_scale lcons_clear lcons_clear_line lcons_draw_box lcons_fill_rect lcons_init
lcons_int_to_str lcons_put_int lcons_put_string lcons_put_utf8_char lcons_put_utf8_string
lcons_putc lcons_putkanji lcons_reset_attr_map lcons_set_attr_map lcons_set_cursor
lcons_show_cursor lcons_sync_vram
""".split()
WRAPPER = re.compile(r"\b(?:libos32gfx_\w+|" + "|".join(SYMBOLS) + r")\b")


def assembled_roots(path):
    # Follow the literal sequence used by the host probe's -u loop.
    for fn in ast.walk(ast.parse(path.read_bytes())):
        if not isinstance(fn, ast.FunctionDef):
            continue
        sequences = {stmt.targets[0].id: stmt.value.elts for stmt in fn.body
                     if isinstance(stmt, ast.Assign) and isinstance(stmt.targets[0], ast.Name)
                     and isinstance(stmt.value, (ast.Tuple, ast.List))}
        for loop in ast.walk(fn):
            if not isinstance(loop, ast.For) or not isinstance(loop.target, ast.Name):
                continue
            if isinstance(loop.iter, ast.Name):
                values = sequences.get(loop.iter.id, [])
            else:
                values = getattr(loop.iter, "elts", [])
            for args in ast.walk(loop):
                if not isinstance(args, (ast.List, ast.Tuple)):
                    continue
                for flag, expr in zip(args.elts, args.elts[1:]):
                    if (isinstance(flag, ast.Constant) and flag.value == "-u"
                            and ast.unparse(expr) == f"'wrap_' + {loop.target.id}"):
                        yield from ("wrap_" + v.value for v in values
                                    if isinstance(v, ast.Constant) and isinstance(v.value, str))


def c_references(path, code):
    local = set(re.findall(r"\bstatic\s+(?:\w+\s+)+\**(\w+)\s*\([^;{}]*\)\s*\{", code))
    return WRAPPER.sub(lambda m: "" if m[0] in local else m[0], code)


def inputs():
    for name in paths(Path.cwd()):
        path = Path(name)
        if name not in ("Makefile", "tools/mkshlib.py") and not name.startswith((
                "boot/", "userland/", "sdk/", "sys/", "lib/", "tests/support/", "tests/gfx/", "tests/fs/", "build/")):
            continue
        if not path.is_file() or name.startswith("lib/os32_opna/upstream/"):
            continue
        if path.suffix in (".c", ".h", ".rs", ".inc", ".asm", ".S", ".def", ".mk", ".ld", ".py") or (
                path.name == "Makefile" or path.name.endswith(("imports.json", "exports.json"))):
            yield path


def name_is_retired(path):
    return path.parent == Path("userland/lib/gfx") and path.name in {
        "libos32gfx.c", "libos32gfx_core.c", "libos32gfx.h", "gfx_font.h", "lconsole.h",
        "libgfx_attach_internal.h", "libgfx_internal.h", "gfx_direct_internal.h",
    }


def verify_map(name, symbols):
    # Global symbols from nm or a GNU ld map of the user image.
    match = WRAPPER.search(symbols)
    if match:
        raise Failure(f"{name}: retired map symbol {match[0]}")
    if not re.search(r"\bgfx2_draw_enter\b", symbols):
        raise Failure(f"{name}: missing gfx2_draw_enter")


def verify_products(ppc_out, ppc_user):
    # Run after both product builds. PC-98 has no saved gshell or GUI link map.
    for elf in (Path("userland/gshell.elf"), Path("userland/libos32gui.elf")):
        verify_map(elf, subprocess.check_output(["nm", "-g", "--defined-only", elf], text=True))
    link_map = ppc_user / "gshell.map"
    verify_map(link_map, link_map.read_text())
    for path in GENERATED | {Path("sys/include/ppc_kapi_adapter_generated.h")}:
        if path.parts[:3] == ("sys", "dev", "hwdev") or path.suffix == ".rs":
            continue
        verify_definition(ppc_out / "gen" / path, source(ppc_out / "gen" / path))
    for root in (Path("build/sdk"), ppc_user):
        for path in root.rglob("*"):
            if path.name in ("libos32gfx.a", "libos32gfx.h", "gfx_font.h", "lconsole.h"):
                raise Failure(f"{path}: retired distribution file")
        if not any(root.rglob("libos32gfx2.a")):
            raise Failure(f"{root}: missing gfx2 library")


def verify_definition(path, text):
    match = re.search(r"\b" + FIELD, text) or REFERENCE.search(text)
    if match:
        raise Failure(f"{path}: retired definition {match[0]}")


def verify(config):
    verify_map("fixture", "0x00400000 gfx2_draw_enter")
    for name in ("build/libs.mk", "build/programs.mk", "build/ppc-user.mk", "build/sdk.mk"):
        if re.search(r"libos32gfx\.a|\b(?:ASM_)?GFX_(?:SRC|OBJ)\b|userland/lib/gfx/(?:asm|draw|text|geom)/",
                     Path(name).read_text()):
            raise Failure(f"{name}: retired library input")
    for entry in json.loads(Path("sdk/kapi.json").read_text())["api"]:
        if entry["name"] in FIELDS:
            raise Failure("retired API " + entry["name"])
    failures = []
    for path in inputs():
        if name_is_retired(path):
            raise Failure(f"{path}: retired library input")
        text = source(path)
        if path in GENERATED:
            verify_definition(path, text)
            continue
        if path.suffix == ".py":
            # Linker roots in host probes, including -u passed as a separate argument.
            code = " ".join(re.findall(r"""['"](wrap_gfx_\w+|libos32gfx_\w+)['"]""", text))
            if "wrap_" in text and "-u" in text:
                code += " " + " ".join(assembled_roots(path))
        else:
            code = re.sub(r'"(?:\\.|[^"\\])*"', '""', text)
        if path.parts[0] in ("boot", "sys", "lib", "sdk", "userland") and path.suffix in (".c", ".h", ".inc"):
            retired = RETIRED_NAME.search(code)
            if retired:
                failures.append(f"{path}: retired name {retired[0]}")
            body = RETIRED_BODY.search(code)
            if body:
                failures.append(f"{path}: retired implementation {body[1]}")
        # Rust shlib tables include assembler directives inside global_asm!.
        links = re.findall(r"""(?:\.long\s+|(?:-u|--undefined)[\s,'"=]+)(\w+)""", text)
        if path.suffix in (".rs", ".json") and path.parts[0] != "sys":
            links += re.findall(r'"(\w+)"', text)
        code += " " + " ".join(links)
        match = REFERENCE.search(code)
        if not match and path.suffix == ".rs":
            match = (re.search(r"\bmod\s+gfx\b", code) or RUST_USE.search(code)
                     or re.search(r"\b" + FIELD + r"\s*:(?!:)", code))
        if not match:
            # Bare calls inside the kernel resolve to providers. A host fixture
            # including the core also calls its internal gfx_present directly.
            if path.parts[0] in ("sys", "build", "Makefile") and path != Path("sys/hal/gfx/v2/format.c"):
                code = " ".join(links)
            elif '#include "sys/hal/gfx/gfx_core.c"' in text:
                code = re.sub(r"\bgfx_present\s*\(", "(", code)
            elif path.suffix in (".c", ".h", ".inc"):
                code = c_references(path, code) + " " + " ".join(links)
            # KAPI members such as kcg_set_scale are independent of C symbols.
            match = WRAPPER.search(re.sub(r"(?:->|\.)\s*\w+", "", code))
        if match:
            failures.append(f"{path}: retired reference {match[0]}")
    if failures:
        raise Failure("\n".join(sorted(failures)))
    if not re.search(r"->gfx2_screen_surface\s*\([^;]*\bGFX2_ROLE_CLIENT\b", source(PROBE)):
        raise Failure("surfprob missing CLIENT screen acquisition")


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "--products":
        verify_products(Path(sys.argv[2]), Path(sys.argv[3]))
    else:
        main(lambda config: None, verify)
