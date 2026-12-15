"""Generate repeatable RGBA8 inputs for the optional native PNG benchmark."""

import random
import struct
import sys
import zlib
from pathlib import Path


def chunk(kind, data):
    crc = zlib.crc32(kind + data)
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', crc)


def generate(directory):
    width, height = 256, 128
    header = struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0)
    directory.mkdir(parents=True, exist_ok=True)
    for name, pixel in [('flat', bytes(4)), ('solid', b'\x0a\x56\x9c\xff'), ('noise', None)]:
        # Filter None isolates the cost of long matches versus stored blocks.
        raw = b''.join(b'\0' + (pixel * width if pixel else random.Random(y).randbytes(4 * width))
                       for y in range(height))
        stream = zlib.compress(raw, 6)
        with (directory / (name + '.png')).open('wb') as file:
            file.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header))
            for start in range(0, len(stream), 8192):
                file.write(chunk(b'IDAT', stream[start:start + 8192]))
            file.write(chunk(b'IEND', b''))


if __name__ == '__main__':
    generate(Path(sys.argv[1]))
