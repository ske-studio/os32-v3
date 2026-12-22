"""300 ID の表と固定語で Rust の変換を実行する。"""
import lzma
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main


def fixture(root):
    n = 300
    tags = ['BOS/EOS,*', '名詞,一般', '名詞,数', '名詞,サ変接続',
            '動詞,自立,*,*,サ変', '接頭詞,*'] + ['助詞,*'] * (n - 6)
    (root / 'id.def').write_text(''.join(f'{i} {tag},*,*,*,*,*\n'
                                         for i, tag in enumerate(tags)))
    with lzma.open(root / 'dictionary_oss.c6500.tsv.xz', 'wt') as out:
        out.write(Path('tests/support/fixtures/kkc/words.tsv').read_text())
        for i, c in enumerate('かきくけこさ', 1):
            print(c, i, i, 100, c, sep='\t', file=out)
        for i, c, k in ((290, 10, '得'), (1, 500, '上'), (1, 600, '飢'), (1, 650, '植')):
            print('うえ', i, i, c, k, sep='\t', file=out)
        print('かこ', 1, 1, 1400, '過去', sep='\t', file=out)
        for i in range(120):
            print('あう', 1, 1, i, f'会{i}', sep='\t', file=out)
        for i in range(60):
            print('おお', 1, 1, i, f'大大大{i}', sep='\t', file=out)
    with lzma.open(root / 'dictionary_oss.keep.tsv.xz', 'wt'):
        pass
    cells = bytearray(n * n)
    for i in range(7, n - 1):
        for j in (0, 31, 32, 63, 64, 127, 257, 299):
            cells[i*n+j] = (i + j) % 255 + 1
    cells[290] = 60
    cells[n+1] = 50
    cells[2*n+1] = 70
    with lzma.open(root / 'connection_single_column.txt.xz', 'wt') as out:
        print(n, file=out)
        for x in cells:
            print(x * 64, file=out)
    con = root / 'con'
    subprocess.run([sys.executable, '-B', 'tools/kkc_build.py', '-i', root,
                    '-o', root / 'dic', con], check=True)
    # 最頻値を既定にする生成器では出ない全例外の最終行も作る。
    data = bytearray(con.read_bytes())
    bits = 64 + 6*n
    ranks = bits + n*40
    data[ranks-40:ranks] = ((1 << n) - 1).to_bytes(40, 'little')
    struct.pack_into('<5H', data, ranks + (n-1)*10, 0, 64, 128, 192, 256)
    cells[-n:] = bytes(i % 255 + 1 for i in range(n))
    con.write_bytes(data + cells[-n:])
    (root / 'cells').write_bytes(cells)


def verify(config):
    with tempfile.TemporaryDirectory() as folder:
        fixture(Path(folder))
        subprocess.run(['cargo', 'test', '--offline', '--locked', '--lib',
                        '--manifest-path', 'lib/os32_kkc/Cargo.toml',
                        '--target-dir', folder], check=True,
                       env=dict(os.environ, KKC_FIXTURE=folder))


if __name__ == '__main__':
    main(lambda config: None, verify)
