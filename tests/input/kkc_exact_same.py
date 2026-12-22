"""段 A の SQL と表なしの Rust を配布語彙で照合する。"""
import ctypes as ct
import itertools
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main
from tools.kkc_read import Dictionary

Block = ct.CFUNCTYPE(ct.c_void_p, ct.c_void_p, ct.c_uint)


class Setup(ct.Structure):
    _fields_ = [('head', ct.c_void_p), ('hb', ct.c_uint), ('conn', ct.c_void_p),
                ('cb', ct.c_uint), ('block', Block), ('io', ct.c_void_p)]


def compare(root):
    lib = ct.CDLL(str(root / 'lib.so'))
    data = (root / 'dic').read_bytes()
    head = int.from_bytes(data[20:24], 'little')
    buf = ct.create_string_buffer(data)
    setup = Setup(ct.addressof(buf), head, None, 0,
                  Block(lambda _, i: ct.addressof(buf) + head + 1024 * i), None)
    work = ct.create_string_buffer(lib.kkc_work_bytes())
    if lib.kkc_open(work, len(work), ct.byref(setup)):
        raise Failure('open')
    out = ct.create_string_buffer(32)
    with sqlite3.connect(root / 'm.db') as db:
        rows = db.execute('SELECT yomi,kanji FROM dict ORDER BY yomi,cost,kanji')
        expected = {y: [k for _, k in group][:32]
                    for y, group in itertools.groupby(rows, lambda x: x[0])
                    if all('ぁ' <= c <= 'ゖ' or c == 'ー' for c in y)}
    # 11〜12 字は段 A の長さ制限外。参照読み手で別に照合する。
    extra = {}
    for y, words in Dictionary(data).candidates():
        if len(y) > 10:
            extra[y] = words
        elif y not in expected:
            raise Failure(f'unexpected reading {y}')
    expected.update(extra)
    for y, words in expected.items():
        key = y.encode()
        n = lib.kkc_exact(work, key, len(key))
        got = []
        for i in range(n):
            if lib.kkc_text(work, i, out, len(out)) <= 0:
                raise Failure('text')
            got.append(out.value.decode())
        if got != words:
            raise Failure(f'exact order {y} {got} != {words}')
    print(len(expected) - len(extra), 'SQL readings,', len(extra), 'extra')


def verify(config):
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        subprocess.run(['rustc', '--edition=2021', '-C', 'panic=abort', '-O',
                        '--cfg', 'test', '--crate-type', 'cdylib', 'lib/os32_kkc/src/lib.rs',
                        '-o', root / 'lib.so'], check=True)
        subprocess.run([sys.executable, '-B', 'tools/kkc_build.py', '-o',
                        root / 'dic', root / 'con'], check=True)
        subprocess.run([sys.executable, '-B', 'tools/fep_to_sqlite.py',
                        '-o', root / 'm.db'], check=True)
        compare(root)


if __name__ == '__main__':
    main(lambda config: None, verify)
