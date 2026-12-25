"""Mozc の元データから全読みの候補順を独立に求める。"""
import ctypes as ct
import lzma
from pathlib import Path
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


def source_candidates():
    source = Path('assets/mozc')
    with lzma.open(source / 'connection_single_column.txt.xz', 'rt') as f:
        bos = [int(next(f)) for _ in range(int(next(f)))]
    costs = {}
    for part in ('keep', 'c6500'):
        with lzma.open(source / f'dictionary_oss.{part}.tsv.xz', 'rt', encoding='utf-8') as f:
            for line in f:
                y, left, _, raw, k, *_ = line.rstrip('\n').split('\t')
                if part != 'keep' and int(raw) > 6000:
                    continue
                if not 1 <= len(y) <= 12 or len(k.encode()) > 31:
                    continue
                if any(c != 'ー' and not 'ぁ' <= c <= 'ゖ' for c in y):
                    continue
                try:
                    (y + k).encode('cp932')
                except UnicodeEncodeError:
                    continue
                score = min(60000, int(raw) + bos[int(left)] + (20000 if y == k else 0))
                words = costs.setdefault(y, {})
                words[k] = min(score, words.get(k, 60000))
    return {y: sorted(words, key=lambda k: (words[k], k))[:32]
            for y, words in costs.items()}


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
    expected = source_candidates()
    if {y for y, _ in Dictionary(data).candidates()} != expected.keys():
        raise Failure('reading set')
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
    print(len(expected), 'source readings')


def verify(config):
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        subprocess.run(['rustc', '--edition=2021', '-C', 'panic=abort', '-O',
                        '--cfg', 'test', '--crate-type', 'cdylib', 'lib/os32_kkc/src/lib.rs',
                        '-o', root / 'lib.so'], check=True)
        subprocess.run([sys.executable, '-B', 'tools/kkc_build.py', '-o',
                        root / 'dic', root / 'con'], check=True)
        compare(root)


if __name__ == '__main__':
    main(lambda config: None, verify)
