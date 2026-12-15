#!/usr/bin/env python3
"""ttf-strip.py - empty the outlines of glyphs rmgui can never draw.

usage: python3 tools/ttf-strip.py <in.ttf> <out.ttf>

rmgui's text path (rmgui/core/font.h, font_internal.h rmgui__font_slot) maps
every codepoint onto its repertoire: U+0020..U+007E, U+0080..U+017F,
U+2010..U+2015, U+2018..U+201F, U+2022, U+2026 and U+FFFD, everything else
drawing as U+FFFD (a box when the face has none); it applies no GSUB.
So the only outlines rmgui's face reader (rmgui/core/text/ttf.c) can
rasterize for a face are those of

  - glyph 0 (.notdef),
  - every glyph ANY cmap subtable (formats 0, 4, 6, 12, 13; every platform)
    maps a repertoire value to (a superset of the subtable the reader picks),
  - the components of those glyphs, transitively (composite glyphs).

This tool keeps those glyphs' glyf bytes verbatim and empties every other
glyph (its loca entry equals the next one: zero-length data). Everything
else is kept as is:

  - every glyph id: maxp.numGlyphs, loca's length and format (short or long,
    head.indexToLocFormat) are unchanged;
  - every table, in the same directory order and the same physical order,
    each 4-byte aligned; every table other than glyf, loca and head is
    byte-identical (cmap, hmtx, kern, GPOS, GSUB included), so glyph ids,
    advances and kerning are unchanged;
  - head differs only in checkSumAdjustment.

Every table checksum and head.checkSumAdjustment are recomputed. A kept
glyph renders exactly as before because its bytes are unchanged; a dropped
glyph is unreachable, so pixels are identical by construction. Stripping a
stripped face reproduces it byte for byte. OFL.txt names no Reserved Font
Name, so the name table stays.

Re-run from the Noto sources: the faces are the static instances in Debian
fonts-noto-core 20201225-2 (/usr/share/fonts/truetype/noto/), or the
unstripped files in this repository's history before this tool:

  for f in NotoSans-Regular NotoSans-Bold NotoSans-Italic NotoSerif-Regular \\
           NotoSerif-Italic NotoSansMono-Regular NotoSansMono-Bold; do
      python3 tools/ttf-strip.py /usr/share/fonts/truetype/noto/$f.ttf \\
          assets/fonts/$f.ttf
  done

Changing rmgui's repertoire requires re-running it from the sources, never
from the stripped files.
"""
import struct
import sys

REPERTOIRE = (
    list(range(0x20, 0x7F)) + list(range(0x80, 0x180)) +
    list(range(0x2010, 0x2016)) + list(range(0x2018, 0x2020)) +
    [0x2022, 0x2026, 0xFFFD])

# Composite glyph component flags (OpenType glyf).
ARG_1_AND_2_ARE_WORDS = 0x0001
WE_HAVE_A_SCALE = 0x0008
MORE_COMPONENTS = 0x0020
WE_HAVE_AN_X_AND_Y_SCALE = 0x0040
WE_HAVE_A_TWO_BY_TWO = 0x0080


def u16(data, at):
    return struct.unpack_from('>H', data, at)[0]


def u32(data, at):
    return struct.unpack_from('>I', data, at)[0]


def checksum(data):
    padded = data + b'\0' * (-len(data) % 4)
    return sum(struct.unpack('>%dI' % (len(padded) // 4), padded)) & 0xFFFFFFFF


def parse_tables(font):
    """The table directory: [(tag, offset, length)] in directory order."""
    if u32(font, 0) != 0x00010000:
        sys.exit('ttf-strip: not a TrueType-outline sfnt')
    count = u16(font, 4)
    tables = []
    for i in range(count):
        tag, _, offset, length = struct.unpack_from('>4sIII', font, 12 + 16 * i)
        tables.append((tag, offset, length))
    return tables


def cmap_lookup(cmap, codepoints):
    """Glyph ids every Unicode-capable subtable maps `codepoints` to."""
    wanted = set(codepoints)
    glyphs = set()
    seen = set()
    for i in range(u16(cmap, 2)):
        at = u32(cmap, 4 + 8 * i + 4)
        if at in seen:
            continue
        seen.add(at)
        form = u16(cmap, at)
        if form == 0:
            for c in wanted:
                if c < 256:
                    glyphs.add(cmap[at + 6 + c])
        elif form == 4:
            segs = u16(cmap, at + 6) // 2
            ends = at + 14
            starts = ends + 2 * segs + 2
            deltas = starts + 2 * segs
            ranges = deltas + 2 * segs
            for s in range(segs):
                end, start = u16(cmap, ends + 2 * s), u16(cmap, starts + 2 * s)
                delta, rng = u16(cmap, deltas + 2 * s), u16(cmap, ranges + 2 * s)
                for c in wanted:
                    if not start <= c <= end:
                        continue
                    if rng == 0:
                        glyphs.add((c + delta) & 0xFFFF)
                        continue
                    g = u16(cmap, ranges + 2 * s + rng + 2 * (c - start))
                    if g != 0:
                        glyphs.add((g + delta) & 0xFFFF)
        elif form == 6:
            first, n = u16(cmap, at + 6), u16(cmap, at + 8)
            for c in wanted:
                if first <= c < first + n:
                    glyphs.add(u16(cmap, at + 10 + 2 * (c - first)))
        elif form in (12, 13):
            for g in range(u32(cmap, at + 12)):
                start, end, gid = struct.unpack_from('>III', cmap, at + 16 + 12 * g)
                for c in wanted:
                    if start <= c <= end:
                        glyphs.add(gid if form == 13 else gid + c - start)
        elif form != 14:
            sys.exit('ttf-strip: cmap subtable format %d is not handled' % form)
    return glyphs


def components(glyph):
    """Glyph ids a composite glyph's records name; none for a simple one."""
    if len(glyph) < 10 or struct.unpack_from('>h', glyph, 0)[0] >= 0:
        return []
    found = []
    at = 10
    while True:
        flags, gid = u16(glyph, at), u16(glyph, at + 2)
        found.append(gid)
        at += 4 + (4 if flags & ARG_1_AND_2_ARE_WORDS else 2)
        if flags & WE_HAVE_A_SCALE:
            at += 2
        elif flags & WE_HAVE_AN_X_AND_Y_SCALE:
            at += 4
        elif flags & WE_HAVE_A_TWO_BY_TWO:
            at += 8
        if not flags & MORE_COMPONENTS:
            return found


def strip(font):
    tables = parse_tables(font)
    data = {tag: font[offset:offset + length] for tag, offset, length in tables}
    head = data[b'head']
    long_loca = struct.unpack_from('>h', head, 50)[0] == 1
    glyph_count = u16(data[b'maxp'], 4)
    loca = data[b'loca']
    if long_loca:
        offsets = list(struct.unpack_from('>%dI' % (glyph_count + 1), loca))
    else:
        offsets = [2 * o for o in
                   struct.unpack_from('>%dH' % (glyph_count + 1), loca)]
    glyf = data[b'glyf']

    keep = {0} | cmap_lookup(data[b'cmap'], REPERTOIRE)
    pending = list(keep)
    while pending:
        gid = pending.pop()
        for part in components(glyf[offsets[gid]:offsets[gid + 1]]):
            if part not in keep:
                keep.add(part)
                pending.append(part)
    if max(keep) >= glyph_count:
        sys.exit('ttf-strip: a kept glyph id is beyond maxp.numGlyphs')

    new_glyf = bytearray()
    new_offsets = []
    for gid in range(glyph_count):
        new_offsets.append(len(new_glyf))
        if gid in keep:
            new_glyf += glyf[offsets[gid]:offsets[gid + 1]]
    new_offsets.append(len(new_glyf))
    if long_loca:
        new_loca = struct.pack('>%dI' % len(new_offsets), *new_offsets)
    else:
        new_loca = struct.pack('>%dH' % len(new_offsets),
                               *(o // 2 for o in new_offsets))
    data[b'glyf'] = bytes(new_glyf)
    data[b'loca'] = new_loca
    data[b'head'] = head[:8] + b'\0\0\0\0' + head[12:]

    # Same physical order as the source, each table 4-byte aligned.
    directory_end = 12 + 16 * len(tables)
    order = sorted(tables, key=lambda t: t[1])
    placed = {}
    at = directory_end + (-directory_end % 4)
    for tag, _, _ in order:
        placed[tag] = at
        at += len(data[tag]) + (-len(data[tag]) % 4)
    out = bytearray(font[:12])
    for tag, _, _ in tables:
        out += struct.pack('>4sIII', tag, checksum(data[tag]), placed[tag],
                           len(data[tag]))
    for tag, _, _ in order:
        out += b'\0' * (placed[tag] - len(out))
        out += data[tag]
    out += b'\0' * (-len(out) % 4)
    adjustment = (0xB1B0AFBA - checksum(bytes(out))) & 0xFFFFFFFF
    struct.pack_into('>I', out, placed[b'head'] + 8, adjustment)
    return bytes(out), len(keep), glyph_count


def main():
    if len(sys.argv) != 3:
        sys.exit('usage: ttf-strip.py <in.ttf> <out.ttf>')
    with open(sys.argv[1], 'rb') as f:
        font = f.read()
    out, kept, total = strip(font)
    with open(sys.argv[2], 'wb') as f:
        f.write(out)
    print('%s: kept %d of %d glyph outlines, %d -> %d bytes' %
          (sys.argv[2], kept, total, len(font), len(out)))


if __name__ == '__main__':
    main()
