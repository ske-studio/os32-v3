"""Exercise the real host_agent child and decode its static OSRI response."""
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import time

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools'), str(ROOT)]
import host_agent as h
from host_conv_image import convert_osri
from osri_enc2_decode import decode
from tests.support.media import main


def pixels(data):
    assert len(data) == 128096, 'osri load length'
    try:
        palettes, _, indices, _ = decode(data)
    except ValueError as exc:
        raise AssertionError('osri load: %s' % exc) from exc
    return palettes[np.arange(400)[:, None], indices] * 17


def request(root, line, status, label):
    agent = h.HostAgent(b'abcdef', quiet=True, file_root=root, allow_net=False)
    agent.established = True
    agent.peer = b'ghijkl'
    agent.sess = agent.epoch = 1
    out = h.ListSink()
    agent._on_request(1, 0, line.encode(), out)
    if status == 502:
        assert not agent.pending, label
    while agent.pending:
        time.sleep(0.01)
        agent.tick(out)
    entry = agent.ledger[1]
    assert entry['resp'][0] == status, (label, entry['resp'])
    if status != 200:
        assert entry['resp'][1] == 0, label
    return entry['body']


def verify(config):
    with TemporaryDirectory() as directory:
        root = Path(directory)
        listing = request(root, 'LIST', 200, 'conv LIST')
        assert b'os32.conv.image 1 13 builtin\n' in listing, 'conv LIST'
        # gfx2_px_default_color(0..15), in B/R/G bit order.
        colors = [[(119 if i < 8 else 255) if i & bit else 0 for bit in (2, 4, 1)]
                  for i in range(16)]
        bars = np.repeat(np.array(colors, dtype=np.uint8), 40, axis=0)
        Image.fromarray(np.tile(bars, (400, 1, 1))).save(root / 'bars.png')
        prefix = 'os32.conv.image CONVERT osri '
        data = request(root, prefix + '/file/bars.png', 200, 'convert')
        assert np.all(pixels(data) == bars), 'color bars'

        for size, width, height in [((100, 50), 100, 50), ((1280, 400), 640, 200)]:
            path = root / 'red.png'
            Image.new('RGB', size, 'red').save(path)
            expected = np.zeros((400, 640, 3), dtype=np.uint8)
            x, y = (640 - width) // 2, (400 - height) // 2
            expected[y:y + height, x:x + width, 0] = 255
            assert np.array_equal(pixels(convert_osri(path)), expected), 'fit'

        idx = 'os32.conv.image CONVERT idx8 '
        for spec in ('0 9 16', '10 2049 256', '10 10 32', 'x 2 16', '1 1'):
            request(root, idx + spec + ' /file/bars.png', 400, 'dimensions')
        Image.new('RGB', (3, 1), (255, 119, 34)).save(root / 'a b.png')
        for count in (16, 256):
            spec = idx + f'7 3 {count} '
            data = request(root, spec + '/file/a b.png', 200, 'idx8')
            assert len(data) == 3 * count + 21, 'idx8 length'
            table = np.frombuffer(data, np.uint8, 3 * count).reshape(count, 3)
            rows = np.frombuffer(data, np.uint8, offset=3 * count).reshape(3, 7)
            reserved = [0, 7] if count == 16 else list(range(16))
            assert not np.isin(rows, reserved).any(), 'idx8 lease'
            expected = np.zeros((3, 7, 3), dtype=np.uint8)
            expected[1, 2:5] = (255, 119, 34)
            assert np.array_equal(table[rows], expected), 'idx8 pixels'

        (root / 'a b.txt').write_text('text')
        request(root, prefix + '/file/a b.txt', 422, 'not an image')
        request(root, prefix + '/file/missing.png', 404, 'missing')
        request(root, prefix + '/file/../bars.png', 403, 'outside root')
        request(root, 'os32.conv.image CONVERT png /file/bars.png', 400, 'format')
        request(root, prefix + 'https://example.invalid/bars.png', 502, 'offline')


if __name__ == '__main__':
    main(lambda config: None, verify)
