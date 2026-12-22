"""Convert a file or HTTP response to static OSRI v2 or indexed pixels for host_agent."""
import io
import struct
import sys
import urllib.error
import urllib.request
import zlib

import numpy as np
from PIL import Image

from img2osri import (EVENTS_OFF, H, PIXELS_OFF, PLANE, W, expand,
                      quantized_colors, resize_image as fit, rgb444)


def quantize(image, count=16):
    colors = quantized_colors(image, count)
    palette = Image.new('P', (1, 1))
    palette.putpalette(bytes(v for c in colors for v in expand(c)))
    indexed = image.quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG)
    return colors, np.asarray(indexed)


def convert_osri(path):
    colors, indices = quantize(fit(path))
    planes = b''.join(np.packbits((indices >> p) & 1).tobytes() for p in range(4))
    header = struct.pack('<4sHHHHBBHIIIIIIHHHHIIII', b'OSRI', 2, 64, W, H, 4, 1, 0,
                         EVENTS_OFF, 64, PIXELS_OFF, PLANE * 4, EVENTS_OFF, 0,
                         8, 0, 1, 0, 0, 0, 0, 0)
    data = bytearray(header + struct.pack('<16H', *colors) + planes)
    struct.pack_into('<I', data, 48, zlib.crc32(data))
    return bytes(data)


def convert_idx8(path, w, h, colors):
    image = fit(path, w, h)
    table = bytearray(colors * 3)
    if colors == 16:
        entries, pixels = quantize(image, 14)
        slots = [*range(1, 7), *range(8, 16)]
        for slot, color in zip(slots, entries):
            table[3 * slot:3 * slot + 3] = bytes(expand(color))
        pixels = np.array(slots, dtype=np.uint8)[pixels]
    else:
        palette = image.quantize(colors=240, method=Image.Quantize.MEDIANCUT)
        raw = bytes(palette.getpalette()[:720])
        table[48:48 + len(raw)] = raw
        indexed = image.quantize(palette=palette, dither=Image.Dither.FLOYDSTEINBERG)
        pixels = np.asarray(indexed) + 16
    return bytes(table) + pixels.tobytes()


def main(argv):
    source = argv[1]
    if source.startswith(('http://', 'https://')):
        try:
            with urllib.request.urlopen(source, timeout=25) as response:
                if response.status != 200:
                    return 404, b''
                stream = io.BytesIO(response.read())
        except urllib.error.HTTPError:
            return 404, b''
    else:
        try:
            stream = open(source, 'rb')
        except OSError:
            return 404, b''
    with stream:
        try:
            if len(argv) > 2:
                return 200, convert_idx8(stream, *map(int, argv[2:]))
            return 200, convert_osri(stream)
        except (OSError, ValueError, SyntaxError, Image.DecompressionBombError):
            return 422, b''


if __name__ == '__main__':
    status, body = main(sys.argv)
    sys.stdout.buffer.write(('%d\n' % status).encode() + body)
