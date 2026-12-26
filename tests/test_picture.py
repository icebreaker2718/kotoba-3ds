"""tools/picture.py (screenshots without Pillow) against Pillow: the same pixels from every file, and its PNGs open.
    python3 tests/test_picture.py [a screenshot.qoi ...]"""
import io, os, random, struct, sys, time
from PIL import Image, ImageDraw
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import mine, picture  # noqa: E401,E402

fails = 0


def check(ok, what):
    global fails
    print(("ok   " if ok else "FAIL ") + what)
    fails += not ok


def as_file(img, kind, **k):
    b = io.BytesIO()
    img.save(b, kind, **k)
    return b.getvalue()


def refused(data):
    try:
        picture.read(data)
    except ValueError:
        return True
    return False


rnd = random.Random(3)
game = Image.new("RGB", (400, 480), (24, 60, 120))
d = ImageDraw.Draw(game)
for i in range(300):
    x, y = rnd.randrange(400), rnd.randrange(480)
    d.ellipse((x, y, x + rnd.randrange(60), y + rnd.randrange(60)), fill=tuple(rnd.randrange(256) for _ in range(3)))
noise = Image.frombytes("RGB", (321, 7), rnd.randbytes(321 * 7 * 3))  # rows a BMP pads

for name, img in (("a screen", game), ("noise", noise)):
    for kind, k in (("PNG", {}), ("PNG", {"optimize": True}), ("BMP", {})):
        got = picture.read(as_file(img, kind, **k))
        check(got.size == img.size and got.rgb == img.tobytes(), f"{name}, {kind} {k}")
    got = picture.read(as_file(img.convert("RGBA"), "PNG"))
    check(got.rgb == img.tobytes(), f"{name}, PNG with alpha")
    pic = picture.Picture(*img.size, img.tobytes())
    for scale in (1, 2, 3):
        for small in (False, True):
            t = time.time()
            png = pic.png(scale, small)
            back = Image.open(io.BytesIO(png))
            want = img.resize((img.width * scale, img.height * scale), Image.NEAREST)
            check(back.mode == "RGB" and back.tobytes() == want.tobytes(),
                  f"{name} x{scale} {'small' if small else 'quick'}: {len(png) // 1024} KB, {time.time() - t:.2f} s "
                  f"(Pillow's PNG {len(as_file(want, 'PNG', optimize=True)) // 1024})")
    check(picture.read(pic.png()).rgb == pic.rgb, f"{name}: reads its own PNG")

# any bytes are a QOI picture: random ones go through every kind of pixel
for i in range(20):
    w, h = rnd.randrange(1, 120), rnd.randrange(1, 60)
    data = b"qoif" + struct.pack(">IIBB", w, h, 3, 0) + rnd.randbytes(w * h * 5 + 40)
    try:
        want = Image.open(io.BytesIO(data)).convert("RGB")
    except Exception:
        print("     (this Pillow can't read QOI)")
        break
    if picture.read(data).rgb != want.tobytes():
        check(False, f"random QOI {i}")
        break
else:
    check(True, "20 random QOI pictures")

raw = rnd.randbytes(50 * 20 * 2)
check(picture.rgb565(50, 20, raw).rgb == Image.frombytes("RGB", (50, 20), raw, "raw", "BGR;16").tobytes(), "RGB565 upload")

big = b"qoif" + struct.pack(">IIBB", 60000, 60000, 3, 0) + bytes(100)
bad = [b"", b"qoif", b"BM", b"hello", big, as_file(game, "PNG")[:3000], as_file(game, "BMP")[:3000],
       b"qoif" + struct.pack(">IIBB", 400, 240, 3, 0) + bytes(100)]
check(all(refused(b) for b in bad), "damaged, huge and other files are refused (ValueError)")
whole = as_file(noise, "PNG")
for i in range(300):  # damaged anywhere: a picture or ValueError, nothing else
    b = bytearray(whole)
    b[rnd.randrange(len(b))] ^= 1 << rnd.randrange(8)
    refused(bytes(b))
check(True, "300 damaged PNGs")

for path in sys.argv[1:]:
    with open(path, "rb") as f:
        data = f.read()
    t = time.time()
    pic = picture.read(data)
    t1 = time.time()
    png = pic.png(2, True)
    img = mine.open_screenshot(data)
    print(f"{os.path.basename(path)}: {pic.size}, same {pic.rgb == img.tobytes()}, read {t1 - t:.2f} s, card PNG {len(png) // 1024} KB "
          f"in {time.time() - t1:.2f} s, WebP {len(mine.encode_picture(img, mine.DEFAULT_CONFIG)[0]) // 1024} KB")
print(f"{fails} FAILED" if fails else "ALL PASSED")
sys.exit(1 if fails else 0)
