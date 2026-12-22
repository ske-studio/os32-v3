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

        (root / 'a b.txt').write_text('text')
        request(root, prefix + '/file/a b.txt', 422, 'not an image')
        request(root, prefix + '/file/missing.png', 404, 'missing')
        request(root, prefix + '/file/../bars.png', 403, 'outside root')
        request(root, 'os32.conv.image CONVERT png /file/bars.png', 400, 'format')
        request(root, prefix + 'https://example.invalid/bars.png', 502, 'offline')


if __name__ == '__main__':
    main(lambda config: None, verify)
