"""固定の語と境界をまたぐ連接の表を復号して照合する。"""
import lzma
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main
from tools.kkc_read import Connection, Dictionary

FIXTURE = Path('tests/support/fixtures/kkc')


def verify(config):
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        tags = ['BOS/EOS,*', '名詞,一般', '名詞,数', '名詞,サ変接続',
                '動詞,自立,*,*,サ変', '接頭詞,*'] + ['助詞,*'] * 61
        (root / 'id.def').write_text(''.join(f'{i} {tag},*,*,*,*,*\n'
                                             for i, tag in enumerate(tags)))
        n = len(tags)
        cells = [[0] * n for _ in tags]
        cells[0][1:3] = [95, 93]
        cells[1][31:34] = [32, 96, 31]
        cells[1][63:] = [255, 512, 513, 4096]
        cells[-1] = [128] * n
        cells[-1][65] = 0
        with lzma.open(root / 'connection_single_column.txt.xz', 'wt') as out:
            print(n, file=out)
            for row in cells:
                print(*row, sep='\n', file=out)
        expected = {('あ', '亜', 1, 1, 513), ('あ', '阿', 2, 1, 514),
                    ('あ', 'あ', 2, 2, 90), ('あい', '愛', 3, 4, 1200),
                    ('あい', '愛', 2, 2, 4100), ('こーひー', '珈琲', 1, 2, 1000)}
        with lzma.open(root / 'dictionary_oss.c6500.tsv.xz', 'wt') as out:
            out.write((FIXTURE / 'words.tsv').read_text())
            for i in range(120):
                print('あう', 1, 1, i, f'会{i}', sep='\t', file=out)
                expected.add(('あう', f'会{i}', 1, 1, i))
        with lzma.open(root / 'dictionary_oss.keep.tsv.xz', 'wt') as out:
            print('あう', 1, 2, 7000, '合う', sep='\t', file=out)
            expected.add(('あう', '合う', 1, 2, 7000))
        paths = root / 'kkc.dic', root / 'kkc.con'
        outputs = []
        for _ in range(2):
            subprocess.run([sys.executable, '-B', 'tools/kkc_build.py', '-i', root,
                            '-o', *paths], check=True)
            outputs.append(tuple(path.read_bytes() for path in paths))
        if outputs[0] != outputs[1]:
            raise Failure('reproducibility')
        dic = Dictionary(outputs[0][0])
        words = list(dic.words())
        if sorted(words) != sorted(expected):
            raise Failure('word cost or identity')
        if any(len(k.encode()) > 6 * len(y) for y, k, *_ in words):
            raise Failure('surface length')
        if dic.bos != cells[0] or dict(dic.candidates())['あ'] != ['阿', '亜', 'あ']:
            raise Failure('exact order')
        con = Connection(outputs[0][1], dic.stamp)
        if [int.from_bytes(outputs[0][1][i:i + 2], 'little') for i in (12, 14, 16)] != [1, 2, 3000]:
            raise Failure('unknown word ids')
        if con.flags[:6] != bytes([0, 1, 5, 9, 17, 3]):
            raise Failure('flags')
        for i, row in enumerate(cells):
            for j, cost in enumerate(row):
                if con.cost(i, j) != (cost + 32) // 64 * 64:
                    raise Failure(f'connection {i},{j}')


if __name__ == '__main__':
    main(lambda config: None, verify)
