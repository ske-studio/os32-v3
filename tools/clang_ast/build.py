import importlib.util
from concurrent.futures import ThreadPoolExecutor
import os, pathlib, re, shlex, shutil, subprocess, tempfile
MAKE_TARGETS = ["all"]
# Compile commands outlive dry_run; keep their generated inputs until exit.
_DRY_RUN_DIRS = []
ARG_DROP = {"-o", "-MF", "-MT", "-MQ", "-I", "-isystem", "-iquote", "-idirafter"}
FLAG_DROP = {"-c", "-MMD", "-MD", "-MP", "-M", "-MM"}
ARG_KEEP = {"-include", "-imacros", "-x"}
SEPARATORS = {"&&", "||", ";", "|", "then", "do", "else"}


def dependency_files(files):
    """Fall back to whole-tree checks for inputs outside compiler dependencies."""
    if files is None or any(pathlib.Path(f).suffix.lower() not in
                            {'.c', '.h', '.inc', '.asm', '.s'} for f in files):
        return None
    return files


def select_units(units, root, files):
    """Select changed sources and their includers using each build's flags.

    No dependency work is done for the ordinary whole-tree checks. Dependencies
    are read afresh, so header edits and include-search changes need no cache.
    Both raw make commands and units()'s source-free argv are accepted.
    """
    files = dependency_files(files)
    if files is None:
        return units
    from . import ParseError, cross_compiler, flags
    root = pathlib.Path(root).absolute()

    def path(name):
        return os.path.normpath(root / name)

    changed = {path(f) for f in files}
    if not changed:
        return []

    def affected(u):
        src = u['src']
        if not pathlib.Path(root, src).is_file() and src.endswith('/build_id.c'):
            src = 'build/out/build_id.c'
        if path(src) in changed:
            return True
        # dry_run generates the module's adapted copy from this source.
        if pathlib.Path(src).name == 'os32_sqlite_vfs.c' and path('lib/sqlite3/os32_sqlite_vfs.c') in changed:
            return True
        argv = [a for a in u['argv'] if a != u['src']]
        cc = cross_compiler(u.get('cc'))
        cmd = [cc, *argv] if cc else ['clang', *flags(argv, root, u.get('cc'))]
        proc = subprocess.run([*cmd, '-MM', '-MG', '-MT', 'unit', src],
                              cwd=root, capture_output=True, text=True)
        if proc.returncode:
            raise ParseError(f'{src}: dependency scan: {proc.stderr.strip()}')
        deps = shlex.split(proc.stdout.replace('\\\n', '').partition(':')[2])
        return any(path(dep.replace('$$', '$')) in changed for dep in deps)

    with ThreadPoolExecutor(max_workers=4) as pool:
        return [u for u, hit in zip(units, pool.map(affected, units)) if hit]


def _segments(line):
    try:
        toks = shlex.split(line, comments=False)
    except ValueError:
        toks = line.split()
    seg = []
    for t in toks:
        if t in SEPARATORS:
            if seg:
                yield seg
            seg = []
            continue
        if t.endswith(";") and len(t) > 1:
            seg.append(t[:-1])
            yield seg
            seg = []
            continue
        seg.append(t)
    if seg:
        yield seg


def _is_cross_cc(tok):
    b = os.path.basename(tok)
    return b.startswith("i386-elf-") and b.endswith("gcc")


def parse_compile_lines(text, declared_cc=None):
    """`make -n` の出力から i386-elf-gcc の -c の行を拾い、
    [{"src": 元の .c, "sig": 旗の組 (tuple), "cc": コンパイラ, "argv": 引数}] で返す。
    旗の組からは -I・依存生成・-c・-o と元のソースを外す (言語に効かないもの)。
    argv は依存生成・-c・-o だけを外した実際の引数 (前処理に使う)。"""
    units = []
    for line in text.splitlines():
        if declared_cc is None and "gcc" not in line:
            continue
        for seg in _segments(line):
            # SQLite's optional cache wrapper is not a compiler flag.
            if seg and os.path.basename(seg[0]) == 'ccache':
                seg = seg[1:]
                while seg and re.match(r'^[A-Za-z_][A-Za-z_0-9]*=', seg[0]):
                    seg = seg[1:]
            if not seg or not (seg[0] == declared_cc if declared_cc is not None else _is_cross_cc(seg[0])) or "-c" not in seg[1:]:
                continue
            sig = []
            srcs = []
            argv = []
            it = iter(seg[1:])
            for a in it:
                if a in ("-o", "-MF", "-MT", "-MQ"):
                    next(it, None)
                    continue
                if a not in FLAG_DROP:
                    argv.append(a)
                if a in ARG_DROP:
                    argv.append(next(it, ""))
                    continue
                if a in ARG_KEEP:
                    nx = next(it, "")
                    argv.append(nx)
                    sig.append(a)
                    sig.append(nx)
                    continue
                if a in FLAG_DROP or (a.startswith("-I") and len(a) > 2):
                    continue
                if not a.startswith("-") and a.endswith(".c"):
                    srcs.append(os.path.normpath(a))
                    continue
                sig.append(a)
            if len(srcs) != 1:
                continue
            units.append({"src": srcs[0], "sig": tuple(sig), "cc": seg[0], "argv": argv})
    return units

SAVED_SETTINGS = ("lgy98.flags",)
REAL_BUILD_OUT = "build/out"

JOBSERVER_RE = re.compile(r"^(-j\d*|--jobs(=\d+)?|--jobserver-(auth|fds)=.*)$")


def strip_jobserver(makeflags):
    """親の MAKEFLAGS から並列 make の引き継ぎ (-j…、--jobserver-auth=…、--jobserver-fds=…)
    だけを取り除き、残り (単文字旗の束の e など、` -- ` 以降の変数指定) はバイト列のまま返す。
    変数指定のエスケープの解釈は子の make 自身に任せる。"""
    mf = makeflags or ""
    if mf.startswith("-- "):
        return mf
    head, sep, tail = mf.partition(" -- ")
    kept = []
    skip_number = False
    for w in head.split():
        if skip_number and w.isdigit():
            skip_number = False
            continue
        skip_number = w in ('-j','--jobs')
        if not JOBSERVER_RE.match(w):
            kept.append(w)
    out = " ".join(kept)
    if sep:
        out = (out + " -- " if out else "-- ") + tail
    return out


def dry_run(root):
    """`make -n -B all`。親の make の旗と変数指定 (C_STD=…、-e など) は MAKEFLAGS のまま
    子に渡し、ジョブサーバの引き継ぎだけを切る (strip_jobserver)。BUILD_OUT は一時
    ディレクトリに向ける — config.mk の `$(shell mkdir -p $(BUILD_OUT) …)` は -n でも
    走るので、そのままだと実物の木 (写しの木なら symlink の先) に build/out を作り得る
    (コマンドラインの BUILD_OUT が MAKEFLAGS から来た指定より勝つ)。旗を変える保存設定
    (SAVED_SETTINGS、例: make kernel-lgy98 が残す lgy98.flags) は実物の build/out から
    一時の BUILD_OUT に写す。"""
    env = dict(os.environ)
    mf = strip_jobserver(env.get("MAKEFLAGS", ""))
    for k in ("MAKEFLAGS", "MFLAGS", "MAKE_TERMOUT", "MAKE_TERMERR"):
        env.pop(k, None)
    if mf:
        env["MAKEFLAGS"] = mf
    workspace = tempfile.TemporaryDirectory(prefix="c_dialect_out_")
    _DRY_RUN_DIRS.append(workspace)
    tmp = workspace.name
    out_dir = os.path.join(tmp, "out")
    os.makedirs(out_dir)
    from gen_memmap import write_layout_header
    write_layout_header(root, os.path.join(out_dir, "memmap_layout.h"))
    # Pair values do not affect C syntax/types. Generate a syntax-only header
    # without requiring built images (also used by cross-free CI).
    generator = pathlib.Path(root, "tools/gen_hwdev_pair.py")
    if generator.is_file():
        spec = importlib.util.spec_from_file_location("hwdev_pair_dry_run", generator)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        module.write_header(0, 0, pathlib.Path(out_dir, "hwdev/hwdev_pair.h"))
    for name in SAVED_SETTINGS:
        src = pathlib.Path(root, REAL_BUILD_OUT, name)
        if src.is_file():
            shutil.copyfile(str(src), os.path.join(out_dir, name))
    cmd = (["make", "ARCH=x86", "PLATFORM=pc98", "--no-print-directory", "-n", "-B"] + MAKE_TARGETS
           + ["BUILD_OUT=" + os.path.join(tmp, "out")])
    cmd += ["-f", "Makefile"]
    if env.get("OS32_CLANG_CROSS_FREE") == "1":
        # Supply only external link inputs, keeping all C prerequisites and
        # recipes in the real make graph. Never apply these to a build.
        inputs = pathlib.Path(tmp, "cross-free.mk")
        inputs.write_text("$(CROSS_DIR)/i386-elf/lib/libc.a: ;\n")
        cmd += ["-f", str(inputs)]
        if shutil.which("i386-elf-gcc", path=env.get("PATH")) is None:
            # Link flags query libgcc even under -n. This shim refuses every
            # other invocation, so an accidental compilation fails closed.
            compiler = pathlib.Path(tmp, "i386-elf-gcc")
            compiler.write_text(
                '#!/bin/sh\n'
                'if [ "$#" = 1 ] && [ "$1" = -print-libgcc-file-name ]; then\n'
                '    echo "${0%/*}/libgcc.a"\n'
                'else\n'
                '    echo "cross-free dry-run: unexpected GCC invocation" >&2\n'
                '    exit 1\n'
                'fi\n')
            compiler.chmod(0o700)
            env["PATH"] = tmp + os.pathsep + env.get("PATH", os.defpath)
    selection = pathlib.Path(tmp, "modules.mk")
    names = pathlib.Path(tmp, "modules.list")
    selection.write_text(f"$(file >{names},$(filter-out sqlite,$(MOD_BUILT)))\n")
    cmd += ["-f", str(selection)]
    r = subprocess.run(cmd, cwd=str(root), capture_output=True, text=True, env=env, stdin=subprocess.DEVNULL)
    # make -n does not run the paired modules' C/header generator.
    # Keep these derived inputs beside the layout header for later AST reads.
    generator = pathlib.Path(root, "tools/gen_sqlite_imports.py")
    if not r.returncode and generator.is_file():
        spec = importlib.util.spec_from_file_location("sqlite_dry_run", generator)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        module.ROOT = pathlib.Path(root)
        module.generate(pathlib.Path(out_dir, "sqlite-proto"),
                        pathlib.Path(root, "tools/prototypes/sqlite_imports.def"))
        for component in names.read_text().split():
            definition = pathlib.Path(root, "tools/prototypes/" + component + "_imports.def")
            if definition.is_file():
                module.generate(pathlib.Path(out_dir, component), definition, module=component)
    return r.returncode, r.stdout, r.stderr
