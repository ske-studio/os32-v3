"""Convert a file or HTTP response to a static OSRI v2 for host_agent."""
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


def quantize(image):
    colors = quantized_colors(image)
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
            return 200, convert_osri(stream)
        except (OSError, ValueError, SyntaxError, Image.DecompressionBombError):
            return 422, b''


if __name__ == '__main__':
    status, body = main(sys.argv)
    sys.stdout.buffer.write(('%d\n' % status).encode() + body)
