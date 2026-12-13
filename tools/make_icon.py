"""Génère assets/encre.png et assets/encre.ico (Pillow requis)."""
import io
import struct
from pathlib import Path
from PIL import Image, ImageDraw

S = 1024
root = Path(__file__).resolve().parent.parent / "assets"
root.mkdir(exist_ok=True)

# Dégradé diagonal bleu -> sarcelle : même famille que Nid, Mue et Plume.
grad = Image.new("RGBA", (S, S))
a, b = (45, 104, 220), (20, 160, 150)
px = grad.load()
for y in range(S):
    for x in range(S):
        t = (x + y) / (2 * S)
        px[x, y] = tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3)) + (255,)
mask = Image.new("L", (S, S), 0)
ImageDraw.Draw(mask).rounded_rectangle((40, 40, S - 40, S - 40), radius=230, fill=255)
icon = Image.new("RGBA", (S, S))
icon.paste(grad, (0, 0), mask)

d = ImageDraw.Draw(icon)
white = (255, 255, 255, 255)
soft = (255, 255, 255, 150)
ink = (24, 70, 170, 255)
# Une feuille remplie : lignes de texte, une case cochée, une signature.
L, T, R, B = 250, 175, 774, 850
d.rounded_rectangle((L, T, R, B), radius=56, fill=white)
for i, w in enumerate((380, 300, 340)):
    y = 285 + i * 78
    d.rounded_rectangle((330, y, 330 + w, y + 30), radius=15, fill=(205, 220, 240, 255))
# Case cochée
d.rounded_rectangle((330, 535, 420, 625), radius=18, outline=ink, width=18)
d.line((345, 580, 372, 610, 440, 520), fill=ink, width=28, joint="curve")
d.rounded_rectangle((460, 562, 690, 592), radius=15, fill=(205, 220, 240, 255))
# Signature
import math
pts = []
for i in range(60):
    u = i / 59
    x = 330 + u * 370
    y = 745 + math.sin(u * 11) * 42 * (1.05 - u * 0.7)
    pts.append((x, y))
d.line(pts, fill=ink, width=20, joint="curve")
icon.resize((256, 256), Image.LANCZOS).save(root / "encre.png")


def dib(img):
    """Entrée ICO au format bitmap (BGRA + masque) : celui qu'attendent la barre des tâches
    et l'Explorateur pour les petites tailles. Pillow n'écrit que du PNG."""
    w, h = img.size
    header = struct.pack("<IiiHHIIiiII", 40, w, h * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    px = img.load()
    rows = []
    for y in range(h - 1, -1, -1):  # de bas en haut
        rows.append(b"".join(struct.pack("BBBB", px[x, y][2], px[x, y][1], px[x, y][0], px[x, y][3]) for x in range(w)))
    stride = ((w + 31) // 32) * 4
    mask = bytearray()
    for y in range(h - 1, -1, -1):
        bits = bytearray(stride)
        for x in range(w):
            if px[x, y][3] == 0:
                bits[x // 8] |= 0x80 >> (x % 8)
        mask += bits
    return header + b"".join(rows) + bytes(mask)


sizes = [16, 20, 24, 32, 40, 48, 64, 96, 256]
entries = []
for s in sizes:
    img = icon.resize((s, s), Image.LANCZOS)
    if s == 256:
        buf = io.BytesIO()
        img.save(buf, "PNG")
        entries.append((s, buf.getvalue()))
    else:
        entries.append((s, dib(img)))
out = struct.pack("<HHH", 0, 1, len(entries))
offset = 6 + 16 * len(entries)
for s, data in entries:
    out += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(data), offset)
    offset += len(data)
(root / "encre.ico").write_bytes(out + b"".join(d for _, d in entries))
print("ok")
