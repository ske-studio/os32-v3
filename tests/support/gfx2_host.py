"""Run a freestanding graphics contract against the candidate's product sources."""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from typing import NamedTuple

from tests.support.media import main
from tools.ops.kernel_includes import include_flags

ROOT = Path(__file__).resolve().parents[2]


def _compiler(gc_sections):
    return [
        "gcc", "-m32", "-march=i386", "-std=gnu11", "-O2", "-ffreestanding",
        "-fno-pie", "-no-pie", "-fno-stack-protector", "-nostdlib", "-static",
        *(["-ffunction-sections", "-Wl,--gc-sections"] if gc_sections else []),
    ]


def layer_sources(sources):
    paths = set(map(str, sources))
    gf = "sys/dev/video/geforce/"
    if paths.intersection((gf + "gf_v2_life.c", gf + "gf_v2_ops.c",
                           "tests/support/fixtures/gfx2/gfx2_pixel_gf_caps.c")):
        sources = [*sources, "tests/support/fixtures/gfx2/gf_v2_no3d.c"]
    root = "sys/hal/gfx/v2/"
    if gf + "edid.c" in paths and root + "edid_range.c" not in paths:
        sources = [*sources, root + "edid_range.c"]
    if not paths.intersection(root + name + ".c" for name in ("extended", "layer_head", "layer_present")):
        return sources
    units = ("overlay", "video_snapshot", "video_sample", "video_plan")
    if root + "extended.c" in paths:
        units += ("ext_list", "a0_weak")
    return [*sources, *(root + name + ".c" for name in units if root + name + ".c" not in paths)]


def run_host(fixture, sources, observations, *, gc_sections=False, cflags=(), capture_stdout=False):
    with tempfile.TemporaryDirectory() as temporary:
        exe = Path(temporary) / "probe"
        subprocess.run([
            *_compiler(gc_sections),
            *cflags, "-I.", "-Isys/hal/gfx/v2", *include_flags(ROOT),
            f"tests/support/fixtures/gfx2/{fixture}.c", *layer_sources(sources), "-o", exe,
        ], cwd=ROOT, check=True)
        result = subprocess.run(["qemu-i386", exe], timeout=30,
                                stdout=subprocess.PIPE if capture_stdout else None)
        if result.returncode:
            reason = observations.get(result.returncode, f"probe exit {result.returncode}")
            raise SystemExit(f"FAIL {reason}")
        return result.stdout


class Result(NamedTuple):
    kind: str
    code: int | None
    output: list[subprocess.CompletedProcess | OSError]


def _step(command, *, probe=False):
    try:
        return subprocess.run(command, cwd=ROOT, capture_output=True, timeout=30 if probe else None)
    except subprocess.TimeoutExpired as exc:
        return subprocess.CompletedProcess(command, None, exc.stdout, exc.stderr)
    except OSError as exc:
        return exc


def run_cases(fixture, cases, *, gc_sections=False, jobs=None):
    """Compile shared product units once, then return results in case order."""
    if jobs is None:
        jobs = int(os.environ.get("OS32_CHECK_JOBS", len(os.sched_getaffinity(0))))
    if type(jobs) is not int or jobs < 1:
        raise ValueError("jobs must be a positive integer")
    if not cases:
        return []

    cases = [(layer_sources(src), flags, marks) for src, flags, marks in cases]
    names = set()
    units = {}
    for sources, flags, marks in cases:
        for mark in marks:
            definition = re.fullmatch(r"-D([a-zA-Z_]\w*)(?:=.*)?", mark, re.ASCII)
            if not definition:
                raise ValueError(f"invalid case mark: {mark}")
            names.add(definition[1])
        for source in sources:
            units.setdefault((source, tuple(flags)), len(units))

    with tempfile.TemporaryDirectory() as temporary:
        directory = Path(temporary)
        header = directory / "marks.h"
        header.write_text("".join(f"#pragma GCC poison {name}\n" for name in sorted(names)))
        compiler = _compiler(gc_sections)
        includes = ["-I.", "-Isys/hal/gfx/v2", *include_flags(ROOT)]
        objects = {key: directory / f"u{i}.o" for key, i in units.items()}

        def compile_unit(key):
            source, flags = key
            return _step([*compiler, "-include", header, *flags, *includes, "-c", source, "-o", objects[key]])

        for _, flags, _ in cases:
            for i, flag in enumerate(flags):
                if flag.startswith("-imacros"):
                    raise ValueError("-imacros precedes the case mark guard")
                if flag.startswith(("-Wp,", "-Xpreprocessor", "@")):
                    raise ValueError(f"indirect compiler argument bypasses the case mark guard: {flag}")
                if flag.startswith("-D"):
                    definition = flags[i + 1] if flag == "-D" else flag[2:]
                    value = definition.partition("=")[2]
                    if names.intersection(re.findall(r"\w+", value)):
                        raise ValueError(f"case mark in macro value: {definition}")

        def run_case(item):
            i, (sources, flags, marks) = item
            obj = directory / f"f{i}.o"
            exe = directory / f"probe{i}"
            keys = [(source, tuple(flags)) for source in sources]
            steps = [_step([*compiler, *flags, *marks, *includes, "-c",
                            f"tests/support/fixtures/gfx2/{fixture}.c", "-o", obj])]
            steps.extend(compiled[key] for key in keys)
            for step in steps:
                if isinstance(step, OSError):
                    return Result("error", None, steps)
                if step.returncode:
                    return Result("build", step.returncode, steps)
            link = _step([*compiler, *flags, obj, *(objects[key] for key in keys), "-o", exe])
            steps.append(link)
            if isinstance(link, OSError):
                return Result("error", None, steps)
            if link.returncode:
                return Result("build", link.returncode, steps)
            probe = _step(["qemu-i386", exe], probe=True)
            steps.append(probe)
            if isinstance(probe, OSError):
                return Result("error", None, steps)
            return Result("timeout" if probe.returncode is None else "exit", probe.returncode, steps)

        with ThreadPoolExecutor(max_workers=min(jobs, 8, len(cases))) as pool:
            compiled = dict(zip(units, pool.map(compile_unit, units)))
            return list(pool.map(run_case, enumerate(cases)))


def settle(result, observations):
    for step in result.output:
        if isinstance(step, OSError):
            continue
        for data, stream in ((step.stdout, sys.stdout), (step.stderr, sys.stderr)):
            if data:
                stream.buffer.write(data)
                stream.buffer.flush()
    if result.kind in ("build", "error"):
        failed = next(step for step in result.output if isinstance(step, OSError) or step.returncode)
        if isinstance(failed, OSError):
            raise failed
        raise subprocess.CalledProcessError(result.code, failed.args)
    if result.kind == "timeout":
        raise subprocess.TimeoutExpired(result.output[-1].args, 30)
    if result.code:
        reason = observations.get(result.code, f"probe exit {result.code}")
        raise SystemExit(f"FAIL {reason}")


def host_check(fixture, sources, observations, *, gc_sections=False, cflags=()):
    def verify(config):
        run_host(fixture, sources, observations, gc_sections=gc_sections, cflags=cflags)

    main(lambda config: None, verify)


# Product units used by the public submission and mapping fixture.
BACKING_SOURCES = (
    "sys/kern/kstring.c",
    "sys/hal/gfx/v2/backend_reg.c",
    "sys/hal/gfx/v2/surface.c",
    "sys/hal/gfx/v2/sysmem.c",
    "sys/hal/gfx/v2/gart.c",
    "sys/hal/gfx/v2/lock.c",
    "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/layer_present.c", "sys/hal/gfx/v2/cursor_blend.c",
    "sys/hal/gfx/v2/submit.c", "sys/hal/gfx/v2/transfer_rows.c", "sys/hal/gfx/v2/plan_actual.c",
    "sys/hal/gfx/v2/extended_2d.c", "sys/hal/gfx/v2/masked_rop.c", "sys/hal/gfx/v2/composite.c",
    "sys/hal/gfx/v2/session_palette.c",
    "sys/hal/gfx/v2/check_op.c",
    "sys/hal/gfx/v2/format.c",
    "sys/hal/gfx/v2/fence.c", "sys/hal/gfx/v2/a0_weak.c",
    "sys/hal/gfx/v2/vram_heap.c",
    "sys/hal/gfx/v2/sw_alpha.c",
    "sys/hal/gfx/v2/sw_ckey.c",
    "sys/hal/gfx/v2/sw_copy.c",
    "sys/hal/gfx/v2/sw_fill.c",
    "sys/hal/gfx/v2/sw_hostdata.c",
    "sys/hal/gfx/v2/sw_line.c",
    "sys/hal/gfx/v2/sw_mono.c",
    "sys/hal/gfx/v2/sw_readback.c",
    "sys/hal/gfx/v2/sw_rop.c",
    "sys/hal/gfx/v2/sw_rop4.c",
    "sys/hal/gfx/v2/sw_stretch.c",
    "sys/hal/gfx/v2/sw_table.c",
    "lib/divdi3.c",
    "sys/hal/gfx/v2/display.c",
    "sys/hal/gfx/v2/v1_shim.c",
)
