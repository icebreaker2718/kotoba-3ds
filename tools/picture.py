"""The 3DS's screenshots without Pillow: just what a card needs. Reads the plugin's QOI (and older versions' BMP and
RGB565) and PNG, doubles the picture's size, writes PNG. With Pillow installed it isn't used: Pillow's WebP pictures are
smaller."""
import struct
import zlib

MAX_SIDE = 1024  # the plugin's screenshots are 400x480 at most
PNG_START = b"\x89PNG\r\n\x1a\n"


def check_size(w, h):
    """Anything on the network can send ocr_server.py an image: no memory is taken for a size no screenshot has."""
    if not (0 < w <= MAX_SIDE and 0 < h <= MAX_SIDE):
        raise ValueError(f"{w}x{h} is not a 3DS screenshot's size")


def pillow_missing():
    """Why Pillow can't be used, or "" when it can."""
    try:
        from PIL import Image  # noqa: F401
        return ""
    except ImportError as e:
        return str(e) or "it can't be loaded"


class Picture:
    """An RGB picture, with the few of Pillow's names the tools use on one."""

    def __init__(self, width, height, rgb):
        check_size(width, height)
        if len(rgb) != width * height * 3:
            raise ValueError("the screenshot is cut short")
        self.width, self.height, self.rgb = width, height, bytes(rgb)
        self.size = (width, height)

    def save(self, path):
        with open(path, "wb") as f:
            f.write(self.png())

    def png(self, scale=1, small=False):
        """As a PNG file, every pixel `scale` times as wide and high. small: takes longer (a fraction of a second)."""
        if small:
            return min(self._png(scale, True), self._png(scale, False), key=len)  # flat pictures: the plain way wins
        return self._png(scale, False)

    def _png(self, scale, small):
        w, bpp = self.width * scale, 3
        stride, n = self.width * 3, w * 3
        out, prev = bytearray(), bytes(n)
        for y in range(self.height):
            row = self.rgb[y * stride:(y + 1) * stride]
            if scale > 1:
                wide = bytearray(n)
                for c in range(3):
                    for k in range(scale):
                        wide[c + 3 * k::3 * scale] = row[c::3]
                row = bytes(wide)
            if small:  # the PNG filter whose differences are smallest, as Pillow's own choice goes
                left = bytes(bpp) + row[:-bpp]
                sub = bytes([(a - b) & 255 for a, b in zip(row, left)])
                up = bytes([(a - b) & 255 for a, b in zip(row, prev)])
                kind, best = min(((0, row), (1, sub), (2, up)), key=lambda f: sum(_SIZE[b] for b in f[1]))
                out.append(kind)
                out += best
                out += (b"\x02" + bytes(n)) * (scale - 1)  # the same row again
            else:
                out += (b"\x00" + row) * scale
            prev = row
        chunk = lambda name, d: struct.pack(">I", len(d)) + name + d + struct.pack(">I", zlib.crc32(name + d))
        return (PNG_START + chunk(b"IHDR", struct.pack(">IIBBBBB", w, self.height * scale, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(bytes(out), 9 if small else 6)) + chunk(b"IEND", b""))


_SIZE = [min(b, 256 - b) for b in range(256)]


def read(data):
    """A screenshot file as a Picture. ValueError when it isn't one."""
    try:
        if data[:4] == b"qoif":
            return _qoi(data)
        if data[:2] == b"BM":
            return _bmp(data)
        if data[:8] == PNG_START:
            return _png(data)
    except (IndexError, struct.error, zlib.error):
        raise ValueError("the screenshot is damaged") from None
    raise ValueError("not a screenshot the 3DS saves")


def rgb565(w, h, data):
    """The upload of older plugin versions: 16 bits a pixel."""
    check_size(w, h)
    if len(data) < w * h * 2:
        raise ValueError("the screenshot is cut short")
    out = bytearray(w * h * 3)
    v = struct.unpack(f"<{w * h}H", data[:w * h * 2])
    out[0::3] = bytes([(p >> 11) * 255 // 31 for p in v])
    out[1::3] = bytes([((p >> 5) & 63) * 255 // 63 for p in v])
    out[2::3] = bytes([(p & 31) * 255 // 31 for p in v])
    return Picture(w, h, out)


def _qoi(data):
    w, h = struct.unpack(">II", data[4:12])
    check_size(w, h)
    return Picture(w, h, qoi_pixels(data, w, h))


def qoi_pixels(data, w, h):
    out = bytearray(w * h * 3)
    index = [(0, 0, 0, 0)] * 64
    r, g, b, a = 0, 0, 0, 255
    p, o, n = 14, 0, w * h * 3
    while o < n:
        op = data[p]; p += 1
        if op == 0xFE:
            r, g, b = data[p], data[p + 1], data[p + 2]; p += 3
        elif op == 0xFF:
            r, g, b, a = data[p], data[p + 1], data[p + 2], data[p + 3]; p += 4
        elif op >> 6 == 0:
            r, g, b, a = index[op]
        elif op >> 6 == 1:
            r = (r + ((op >> 4) & 3) - 2) & 255; g = (g + ((op >> 2) & 3) - 2) & 255; b = (b + (op & 3) - 2) & 255
        elif op >> 6 == 2:
            dg = (op & 63) - 32; x = data[p]; p += 1
            r = (r + dg + (x >> 4) - 8) & 255; g = (g + dg) & 255; b = (b + dg + (x & 15) - 8) & 255
        else:
            for _ in range((op & 63) + 1):
                if o >= n:
                    break
                out[o:o + 3] = bytes((r, g, b)); o += 3
            continue
        index[(r * 3 + g * 5 + b * 7 + a * 11) % 64] = (r, g, b, a)
        out[o:o + 3] = bytes((r, g, b)); o += 3
    return bytes(out)


def _bmp(data):
    start, _, w, h, _, bits, packed = struct.unpack("<IIiiHHI", data[10:34])
    check_size(w, abs(h))
    if bits not in (24, 32) or (packed and not (packed == 3 and bits == 32)):
        raise ValueError(f"a BMP of {bits} bits isn't one the 3DS saves")
    step, stride = bits // 8, (w * bits // 8 + 3) & ~3
    out = bytearray()
    for y in range(abs(h)):
        at = start + stride * (y if h < 0 else h - 1 - y)  # usually bottom row first
        row, rgb = data[at:at + w * step], bytearray(w * 3)
        if len(row) < w * step:
            raise ValueError("the screenshot is cut short")
        rgb[0::3], rgb[1::3], rgb[2::3] = row[2::step], row[1::step], row[0::step]
        out += rgb
    return Picture(w, abs(h), out)


def _png(data):
    """8 bits a colour, RGB or RGBA, not interlaced: what png() and Pillow write for a screenshot."""
    w, h, bits, kind, _, _, laced = struct.unpack(">IIBBBBB", data[16:29])
    check_size(w, h)
    if bits != 8 or kind not in (2, 6) or laced:
        raise ValueError("not a PNG these tools write")
    p, packed = 8, b""
    while p + 8 <= len(data):
        n, name = struct.unpack(">I4s", data[p:p + 8])
        if name == b"IDAT":
            packed += data[p + 8:p + 8 + n]
        p += 12 + n
    bpp = 3 if kind == 2 else 4
    n = w * bpp
    raw = zlib.decompressobj().decompress(packed, (n + 1) * h)
    if len(raw) < (n + 1) * h:
        raise ValueError("the screenshot is cut short")
    out, prev = bytearray(), bytearray(n)
    for y in range(h):
        f, row = raw[y * (n + 1)], bytearray(raw[y * (n + 1) + 1:(y + 1) * (n + 1)])
        if f == 1:
            for i in range(bpp, n):
                row[i] = (row[i] + row[i - bpp]) & 255
        elif f == 2:
            row = bytearray([(a + b) & 255 for a, b in zip(row, prev)])
        elif f == 3:
            for i in range(n):
                row[i] = (row[i] + (((row[i - bpp] if i >= bpp else 0) + prev[i]) >> 1)) & 255
        elif f == 4:
            for i in range(n):
                a, c = (row[i - bpp], prev[i - bpp]) if i >= bpp else (0, 0)
                b = prev[i]
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                row[i] = (row[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        elif f:
            raise ValueError("the screenshot is damaged")
        prev = row
        if bpp == 4:
            rgb = bytearray(w * 3)
            rgb[0::3], rgb[1::3], rgb[2::3] = row[0::4], row[1::4], row[2::4]
            row = rgb
        out += row
    return Picture(w, h, out)
