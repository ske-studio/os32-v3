"""D8 §5 R1-1: surviving consumers must build without the retired drawing API."""
import ast
from pathlib import Path
import re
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
LIB = Path("userland/lib/gfx")
OLD = {LIB / name for name in (
    "libos32gfx.c", "libos32gfx_core.c", "text/gfx_font.c", "text/gfx_kcg.c", "text/lconsole.c",
    *(f"draw/gfx_{n}.c" for n in "blt cmd copy draw dump raster rotate sprite surface".split()),
    *(f"geom/gfx_{n}.c" for n in "bezier circle fill math".split()),
    *(f"asm/asm_{n}.asm" for n in "blit draw sprite".split()),
)}
GENERATED = set(map(Path, (
    "sys/dev/hwdev/generated/hwdev_contract.h",
    "sdk/include/os32/os32_kapi_generated.h", "sdk/include/os32/os32_kapi_slots.h",
    "sdk/rust/os32api/src/kapi_generated.rs", "sys/kapi/kapi_generated.c",
    "sys/kern/exec/exec_kapi_init.inc", "sys/include/kapi_call_generated.h",
)))
OLD_RUST = {Path("sdk/rust/os32api/src/lib.rs")}
PROBE = Path("userland/ppc/surfprob.c")
FIELD = r"(?:" + "|".join(FIELDS) + r")\b"
REFERENCE = re.compile(
    r"(?:(?:->|\.|\b(?:offset_of!|(?:__builtin_)?offsetof)\s*\(\s*(?:\w+::)*KernelAPI\s*,)\s*"
    + FIELD + r"|\bwrap_" + FIELD + r"|\bKAPI_SLOT_(?:" + "|".join(n.upper() for n in FIELDS) + r")\b)")
RUST_USE = re.compile(r"\bgfx\s*::|\b(?:os32api|crate|self|super)\s*::\s*gfx\b|\buse\s+[^;]*\bgfx\b")
COMMENTS = re.compile(r'("(?:\\.|[^"\\])*")|//[^\n]*|/\*.*?\*/', re.S)


def source(path):
    text = COMMENTS.sub(lambda m: m[1] or " ", path.read_text(errors="surrogateescape"))
    if path in OLD_RUST:
        module = re.search(r"\bmod\s+gfx\s*\{", text)
        if module:
            depth = 1
            for token in re.finditer(r'"(?:\\.|[^"\\])*"|[{}]', text[module.end():]):
                depth += (token[0] == "{") - (token[0] == "}")
                if not depth:
                    return text[:module.start()] + text[module.end() + token.end():]
            raise Failure("unterminated Rust mod gfx")
    return text


HEADERS = {LIB / name for name in (
    "libos32gfx.h", "gfx_font.h", "lconsole.h", "libgfx_attach_internal.h",
    "libgfx_internal.h", "gfx_direct_internal.h",
)}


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
    if path in HEADERS:
        code = re.sub(r"\bstruct\s+gfx_attach_port\b", "", code)
        code = re.sub(r"(?m)^\s*extern\s+[^;={}]+;", "", code)
        code = re.sub(r"(?m)^(?!return\b)(?:\w+[ \t]+)+\**\w+\s*\([^;{}()]*\)\s*;", "", code)
        if path == LIB / "libgfx_internal.h":
            # Existing packed pixel helpers use the private framebuffer and ASM span.
            code = code.replace("#define gfx_packed 1", "")
            code = re.sub(r"static inline \w+ gfx_(?:span_raw|p_put|p_get)\([^)]*\)\s*\{.*?^\}",
                          lambda m: re.sub(r"\bgfx_fb(?=\.)|if \(gfx_packed\)|"
                          r"asm_gfx_hline\(gfx_fb\.planes, base, x, x2, color\);", "", m[0]),
                          code, flags=re.M | re.S)
    local = set(re.findall(r"\bstatic\s+(?:\w+\s+)+\**(\w+)\s*\([^;{}]*\)\s*\{", code))
    return WRAPPER.sub(lambda m: "" if m[0] in local else m[0], code)


def inputs():
    for name in paths(Path.cwd()):
        path = Path(name)
        if name not in ("Makefile", "tools/mkshlib.py") and not name.startswith((
                "userland/", "sdk/", "sys/", "lib/", "tests/support/", "tests/gfx/", "tests/fs/", "build/")):
            continue
        if path in OLD or path in GENERATED or name.startswith("lib/os32_opna/upstream/"):
            continue
        if path.suffix in (".c", ".h", ".rs", ".inc", ".asm", ".S", ".def", ".mk", ".ld", ".py") or (
                path.name == "Makefile" or path.name.endswith(("imports.json", "exports.json"))):
            yield path


def verify(config):
    failures = []
    for path in inputs():
        text = source(path)
        if path.suffix == ".py":
            # Linker roots in host probes, including -u passed as a separate argument.
            code = " ".join(re.findall(r"""['"](wrap_gfx_\w+|libos32gfx_\w+)['"]""", text))
            if "wrap_" in text and "-u" in text:
                code += " " + " ".join(assembled_roots(path))
        else:
            code = re.sub(r'"(?:\\.|[^"\\])*"', '""', text)
        # Rust shlib tables include assembler directives inside global_asm!.
        links = re.findall(r"""(?:\.long\s+|(?:-u|--undefined)[\s,'"=]+)(\w+)""", text)
        if path.suffix in (".rs", ".json") and path.parts[0] != "sys":
            links += re.findall(r'"(\w+)"', text)
        code += " " + " ".join(links)
        match = REFERENCE.search(code)
        if not match and path.suffix == ".rs":
            match = RUST_USE.search(code) or re.search(r"\b" + FIELD + r"\s*:(?!:)", code)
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
    main(lambda config: None, verify)
