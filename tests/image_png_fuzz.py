"""Stream independently encoded PNGs and their source RGBA pixels to test-image_png."""

import random
import struct
import zlib


# Cycle through the legal formats and both interlace modes even in short runs.
FORMATS = ([(0, d) for d in (1, 2, 4, 8, 16)] + [(3, d) for d in (1, 2, 4, 8)] +
           [(c, d) for c in (2, 4, 6) for d in (8, 16)])
ADAM7 = ((0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4),
         (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2))


def chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))


def source(rng, width, height, colour, depth):
    """Keep sub-byte samples unpacked until after the oracle and pass selection."""
    stride = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[colour] * (2 if depth == 16 else 1)
    count = width * height
    period = rng.choice((1, width, rng.randint(1, 32), count, count))
    tile = [rng.randbytes(stride) if depth >= 8 else bytes([rng.randrange(1 << depth)])
            for _ in range(period)]
    pixels = [tile[i % period] for i in range(count)]
    metadata = b''
    key = None
    if colour == 3:
        palette = rng.randbytes(3 << depth)
        alpha = rng.randbytes(rng.randint(1, 1 << depth))
        metadata = chunk(b'PLTE', palette) + chunk(b'tRNS', alpha)
        alpha = alpha.ljust(1 << depth, b'\xff')
    elif colour in (0, 2) and rng.choice((True, False)):
        key = rng.choice(pixels)
        metadata = chunk(b'tRNS', key if depth == 16 else b''.join(bytes([0, v]) for v in key))

    def rgba(pixel):
        if colour == 3:
            i = pixel[0]
            return palette[3 * i:3 * i + 3] + bytes([alpha[i]])
        if depth == 16:
            values = pixel[::2]
        elif depth < 8:
            values = bytes([pixel[0] * 255 // ((1 << depth) - 1)])
        else:
            values = pixel
        rgb = values[:1] * 3 if colour in (0, 4) else values[:3]
        if colour in (4, 6):
            return rgb + values[-1:]
        return rgb + (b'\0' if pixel == key else b'\xff')

    expected = b''.join(map(rgba, pixels))
    return pixels, expected, metadata


def filter_row(row, previous, stride, kind):
    if kind == 0:
        return row
    out = bytearray(len(row))
    for i, value in enumerate(row):
        a = row[i - stride] if i >= stride else 0
        b = previous[i] if previous else 0
        if kind == 1:
            predictor = a
        elif kind == 2:
            predictor = b
        elif kind == 3:
            predictor = (a + b) // 2
        else:
            c = previous[i - stride] if previous and i >= stride else 0
            p = a + b - c
            predictor = min((a, b, c), key=lambda v: abs(p - v))
        out[i] = (value - predictor) & 255
    return out


def scanlines(rng, pixels, width, height, depth, interlaced):
    raw = bytearray()
    for x, y, dx, dy in ADAM7 if interlaced else ((0, 0, 1, 1),):
        if x >= width:
            continue
        previous = None
        for j in range(y, height, dy):
            row = b''.join(pixels[j * width + x:(j + 1) * width:dx])
            if depth < 8:
                packed = bytearray((len(row) * depth + 7) // 8)
                for i, sample in enumerate(row):
                    bit = i * depth
                    packed[bit // 8] |= sample << (8 - depth - bit % 8)
                row = packed
            kind = rng.randrange(5)
            raw.append(kind)
            raw.extend(filter_row(row, previous, len(pixels[0]), kind))
            previous = row
    return raw


def case(seed):
    rng = random.Random(seed)
    colour, depth = FORMATS[seed % len(FORMATS)]
    interlaced = (seed // len(FORMATS)) % 2
    if seed % 16 == 14:
        width = rng.choice((256, 1024, 4096)) + rng.randint(-1, 1)
        height = rng.randint(2, 6)
    else:
        width, height = rng.randint(1, 80), rng.randint(1, 24)
    pixels, expected, metadata = source(rng, width, height, colour, depth)
    raw = scanlines(rng, pixels, width, height, depth, interlaced)
    header = struct.pack('>IIBBBBB', width, height, depth, colour, 0, 0, interlaced)
    prefix = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', header) + metadata
    level = rng.choice((0, 1, 6, 9))
    strategy = rng.choice((zlib.Z_DEFAULT_STRATEGY, zlib.Z_FIXED))

    def compress(data):
        encoder = zlib.compressobj(level, strategy=strategy)
        return encoder.compress(data) + encoder.flush()

    def frame(data):
        # Repeated cuts and cuts at either endpoint produce empty IDATs.
        cuts = [0] + sorted(rng.randint(0, len(data)) for _ in range(rng.randrange(9))) + [len(data)]
        chunks = (chunk(b'IDAT', data[a:b]) for a, b in zip(cuts, cuts[1:]))
        return prefix + b''.join(chunks) + chunk(b'IEND', b'')

    stream = compress(raw)
    valid = frame(stream)
    # Each damaged image has a definite refusal oracle, not just a no-crash check.
    fault = seed % 7
    if fault == 0:
        damaged = valid[:rng.randrange(1, len(valid))]
    elif fault == 1:
        damaged = bytearray(valid)
        damaged[len(prefix) + 8] ^= 1 << rng.randrange(8)  # payload or CRC of an empty IDAT
    elif fault == 2:
        damaged = frame(stream[:-1] + bytes([stream[-1] ^ (1 << rng.randrange(8))]))
    elif fault == 3:
        damaged = frame(stream[:-rng.randint(1, 4)])
    else:
        if fault == 4:
            raw[0] = rng.randint(5, 255)
        elif fault == 5:
            raw.pop()
        else:
            raw.append(rng.randrange(256))
        damaged = frame(compress(raw))
    return struct.pack('=4I', width, height, len(valid), len(damaged)) + expected + valid + damaged


if __name__ == '__main__':
    from image_fuzz import run
    run('PNG', case)
