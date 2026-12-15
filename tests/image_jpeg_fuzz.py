"""Seeded JPEGs with exact spatial samples, without a reference decoder."""

import random
import struct


# DC and the three frequency-4 terms have basis values exactly +/- 1/8.
# Quantizers divisible by eight give integer samples; no IDCT or tolerance
# is needed in the oracle. Positions are in JPEG zigzag order.
POSITIONS = (0, 10, 14, 39)
SIGNS = (1, -1, -1, 1) * 2


def segment(marker, data):
    return struct.pack('>BBH', 255, marker, len(data) + 2) + data


def huffman(rng, table, symbols):
    # Six short codes, then a variable length group beyond the 8-bit prefix.
    rng.shuffle(symbols)
    length = rng.randint(9, 16)
    counts = bytearray(16)
    counts[2], counts[length - 1] = 6, len(symbols) - 6
    codes = {s: f'{i:03b}' if i < 6 else f'{(6 << (length - 3)) + i - 6:0{length}b}'
             for i, s in enumerate(symbols)}
    return bytes([table]) + counts + bytes(symbols), codes


def amplitude(value):
    size = abs(value).bit_length()
    if value < 0:
        value += (1 << size) - 1
    return f'{value:0{size}b}' if size else ''


def ac_bits(block, codes, approx):
    # In a refinement scan, skip already nonzero coefficients when counting
    # zeros. Their correction bits follow the next symbol and its sign bit.
    bits = corrections = ''
    run = 0
    for index in range(1, 40):
        value = block.get(index, 0)
        magnitude = abs(value) >> (approx & 15)
        if approx == 0x10 and magnitude > 1:
            corrections += str(magnitude & 1)
        elif magnitude:
            extra = amplitude(magnitude if value > 0 else -magnitude)
            bits += codes[run * 16 + len(extra)] + extra + corrections
            run, corrections = 0, ''
        else:
            run += 1
            if run == 16:
                bits += codes[0xf0] + corrections
                run, corrections = 0, ''
    return bits + codes[0] + corrections


def scan(ids, units, first, last, approx, interval, dc, ac):
    header = bytes([len(ids)]) + b''.join(bytes([i, 0]) for i in ids)
    data = bytearray(segment(0xda, header + bytes([first, last, approx])))
    step = interval or len(units)
    for start in range(0, len(units), step):
        if start:
            data.extend((255, 0xd0 + (start // step - 1) % 8))
        previous = dict.fromkeys(ids, 0)
        group = units[start:start + step]
        bits = ''
        if first == 41:
            # The empty upper band fits one progressive EOB run per interval.
            run = len(group)
            bits = ac[(run.bit_length() - 1) << 4] + bin(run)[3:]
        else:
            for unit in group:
                for component, block in unit:
                    if first == 0:
                        if approx == 0x10:
                            bits += str(block[0] & 1)
                        else:
                            value = block[0] >> approx
                            extra = amplitude(value - previous[component])
                            bits += dc[len(extra)] + extra
                            previous[component] = value
                    if last:
                        bits += ac_bits(block, ac, approx)
        bits += '1' * (-len(bits) % 8)
        raw = int(bits, 2).to_bytes(len(bits) // 8, 'big')
        data += raw.replace(b'\xff', b'\xff\0')
    return bytes(data)


def clip(value):
    return max(0, min(value, 255))


def plane(rng, width, height, quant, subsampled):
    blocks, rows = [], []
    for y in range(0, height, 8):
        band = [[] for _ in range(min(8, height - y))]
        for _ in range(0, width, 8):
            # Multiples of 16 keep both stages of centered 2:1 interpolation
            # exact. Other planes exercise small, negative and clipped terms.
            if subsampled:
                terms = [16 * rng.randint(-4, 4)] + [16 * rng.randint(-1, 1) for _ in range(3)]
            else:
                terms = [rng.randint(-96, 96)] + [rng.choice((0, 1, -1, rng.randint(-32, 32)))
                                                for _ in range(3)]
            blocks.append(dict(zip(POSITIONS, terms)))
            dc, v, h, both = (t * q for t, q in zip(terms, quant))
            for row, sy in zip(band, SIGNS):
                row.extend(clip(128 + dc + v * sy + h * sx + both * sx * sy) for sx in SIGNS)
        rows.extend(row[:width] for row in band)
    return blocks, rows


def expand(row):
    return [(3 * value + row[other]) // 4 for i, value in enumerate(row)
            for other in (max(i - 1, 0), min(i + 1, len(row) - 1))]


def rgb(y, cb, cr):
    # Full-range JFIF colour matrix, rounded at Q16 precision.
    u, v = cb - 128, cr - 128
    return (clip(y + (91881 * v + 32768) // 65536),
            clip(y - (22554 * u + 46802 * v + 32767) // 65536),
            clip(y + (116130 * u + 32768) // 65536))


def case(seed):
    rng = random.Random(seed)
    progressive = seed % 2
    mode = seed // 2 % 6
    ids = (b'\x01', b'RGB', b'\x01\x02\x03')[min(mode, 2)]
    h, v = (2 if mode in (3, 5) else 1), (2 if mode >= 4 else 1)
    width, height = rng.randint(5 if h == 2 else 1, 48), rng.randint(1, 32)
    interval = rng.choice((0, 1, 2, 3, 5))
    orientation = rng.randint(1, 8)
    exif = b'Exif\0\0' + struct.pack('>2sHIHHHIHHI', b'MM', 42, 8, 1, 0x112, 3, 1, orientation, 0, 0)
    prefix = b'\xff\xd8' + segment(0xe1, exif)
    quant = [1 if h * v > 1 else rng.randint(1, 4) for _ in POSITIONS]
    table = bytearray(rng.randint(1, 255) for _ in range(64))
    for pos, q in zip(POSITIONS, quant):
        table[pos] = q * 8
    dqt = segment(0xdb, b'\0' + table)
    frame = struct.pack('>BHHB', 8, height, width, len(ids))
    frame += b''.join(bytes([i, h * 16 + v if i == ids[0] else 0x11, 0]) for i in ids)
    sof = segment(0xc2 if progressive else 0xc0, frame)
    dct, dc = huffman(rng, 0, list(range(9)))
    symbols = [r * 16 + s for r in range(16) for s in range(1, 7)] + [0, 0xf0]
    if progressive:
        symbols += [r * 16 for r in range(1, 5)]
    act, ac = huffman(rng, 0x10, symbols)
    tables = segment(0xc4, dct + act) + segment(0xdd, struct.pack('>H', interval))

    planes, units = [], {}
    for i in ids:
        dx, dy = (1, 1) if i == ids[0] else (h, v)
        blocks, rows = plane(rng, (width + dx - 1) // dx, (height + dy - 1) // dy,
                             quant, dx * dy > 1)
        units[i] = [(i, block) for block in blocks]
        if dx == 2:
            rows = [expand(row)[:width] for row in rows]
        if dy == 2:
            rows = list(zip(*(expand(col) for col in zip(*rows))))[:height]
        planes.append(rows)

    # Interleave equal-resolution components; also cover separate scans and
    # partial blocks for subsampled planes, where scan lengths differ.
    groups = [ids] if h * v == 1 and rng.randrange(2) else [bytes([i]) for i in ids]
    scans = []
    for group in groups:
        mcus = list(zip(*(units[i] for i in group)))
        scans.append(scan(group, mcus, 0, 0 if progressive else 63, progressive, interval, dc, ac))
    if progressive:
        for i in ids:
            mcus = list(zip(units[i]))
            for first, last, approx in ((1, 40, 1), (41, 63, 0), (0, 0, 0x10), (1, 40, 0x10)):
                scans.append(scan([i], mcus, first, last, approx, interval, dc, ac))

    pixels = []
    for rows in zip(*planes):
        row = []
        for samples in zip(*rows):
            colour = samples * 3 if mode == 0 else samples if mode == 1 else rgb(*samples)
            row.append(bytes((*colour, 255)))
        pixels.append(row)
    if orientation >= 5:
        pixels = list(zip(*pixels))
        width, height = height, width
    if orientation in (3, 4, 7, 8):
        pixels.reverse()
    if orientation in (2, 3, 6, 7):
        pixels = [row[::-1] for row in pixels]
    expected = b''.join(b''.join(row) for row in pixels)

    header = prefix + dqt + sof + tables
    data = b''.join(scans)
    valid = header + data + b'\xff\xd9'
    # Arbitrary entropy flips may still be valid. Each of these has a
    # definite refusal oracle, including faults late in progressive decoding.
    fault = seed % 7
    if fault == 0:
        damaged = valid[:rng.randrange(1, len(valid))]
    elif fault == 1:
        damaged = bytearray(valid)
        damaged[len(prefix) + 5 + rng.randrange(64)] = 0  # zero quantizer
    elif fault == 2:
        damaged = bytearray(valid)
        damaged[len(prefix + dqt + sof) + 5] = 3  # oversubscribed Huffman tree
    elif fault == 3:
        damaged = valid[:-2] + scans[-1] + valid[-2:]  # duplicate scan
    elif fault == 4 and b'\xff\xd0' in data:
        damaged = header + data.replace(b'\xff\xd0', b'\xff\xd1', 1) + valid[-2:]
    elif fault == 5:
        damaged = bytearray(valid)
        damaged[-2 - len(scans[-1]) + 6 + 2 * scans[-1][4]] = 64  # spectral end
    else:
        damaged = valid[:-2 - len(scans[-1])] + scans[-1][:5 + 2 * scans[-1][4] + 3] + valid[-2:]
    return struct.pack('=4I', width, height, len(valid), len(damaged)) + expected + valid + damaged


if __name__ == '__main__':
    from image_fuzz import run
    run('JPEG', case)
