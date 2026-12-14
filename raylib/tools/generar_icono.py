#!/usr/bin/env python3
"""Genera el icono del juego: un caza visto desde arriba, en el verde fosforo
del HUD sobre un cuadrado oscuro con anillo de radar.

Salidas en resources/ui/: logo.png (512), logo-1024.png, logo-2048.png,
logo.ico (16..256 px, para el .exe) y logo.icns (para el .app).
Se ejecuta con el entorno conda py314 (necesita Pillow):

    python raylib/tools/generar_icono.py
"""
import math
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

RES = Path(__file__).resolve().parent.parent / "resources" / "ui"
S = 2048                      # lienzo de trabajo; todo se define en 1024 y escala x2
K = S / 1024.0
MINT_TOP = (150, 250, 222)
MINT_BOT = (96, 224, 190)

# Mitad derecha del caza (x lateral, y hacia atras), nariz arriba. En unidades
# de un lienzo de 1024 con el eje en x=512.
HALF = [
    (512, 138), (522, 180), (531, 245), (536, 330), (541, 400),
    (562, 452), (566, 492),            # hombro de la toma de aire
    (818, 676), (822, 722),            # ala: borde de ataque y punta
    (604, 736), (598, 770),            # raiz de salida del ala
    (708, 836), (712, 872),            # estabilizador
    (584, 858), (572, 910),            # cola
    (541, 912), (512, 880),            # toberas
]


def pts(mirror=False):
    p = [(512 + (512 - x if mirror else x - 512), y) for x, y in HALF]
    return [(x * K, y * K) for x, y in p]


def silhouette():
    right = pts()
    left = list(reversed(pts(mirror=True)))
    return right + left


def rounded_mask(size, radius):
    m = Image.new("L", (size, size), 0)
    ImageDraw.Draw(m).rounded_rectangle((0, 0, size - 1, size - 1), radius, fill=255)
    return m


def lienzo():
    # fondo: gradiente vertical casi negro
    bg = Image.new("RGB", (S, S))
    d = ImageDraw.Draw(bg)
    for y in range(S):
        t = y / (S - 1)
        d.line([(0, y), (S, y)], fill=(int(12 - 6 * t), int(17 - 8 * t), int(22 - 10 * t)))
    # halo frio detras del avion
    halo = Image.new("L", (S, S), 0)
    ImageDraw.Draw(halo).ellipse((S * .22, S * .18, S * .78, S * .82), fill=70)
    halo = halo.filter(ImageFilter.GaussianBlur(S * .08))
    bg = Image.composite(Image.new("RGB", (S, S), (24, 70, 62)), bg, halo)
    d = ImageDraw.Draw(bg)

    # anillo de radar con marcas cada 30 grados
    c = S / 2
    r = S * 0.352
    ring = (34, 58, 56)
    d.ellipse((c - r, c - r, c + r, c + r), outline=ring, width=int(3 * K))
    for a in range(0, 360, 30):
        ca, sa = math.cos(math.radians(a)), math.sin(math.radians(a))
        l0, l1 = (r - 14 * K, r + 14 * K) if a % 90 == 0 else (r - 6 * K, r + 6 * K)
        d.line([(c + ca * l0, c + sa * l0), (c + ca * l1, c + sa * l1)], fill=ring, width=int(3 * K))

    sil = silhouette()
    # resplandor
    glow = Image.new("L", (S, S), 0)
    ImageDraw.Draw(glow).polygon(sil, fill=255)
    glow = glow.filter(ImageFilter.GaussianBlur(S * .02))
    bg = Image.composite(Image.new("RGB", (S, S), (38, 150, 124)), bg,
                         glow.point(lambda v: int(v * 0.55)))
    # cuerpo con degradado vertical
    mask = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mask).polygon(sil, fill=255)
    grad = Image.new("RGB", (S, S))
    gd = ImageDraw.Draw(grad)
    y0, y1 = 138 * K, 912 * K
    for y in range(S):
        t = min(1.0, max(0.0, (y - y0) / (y1 - y0)))
        gd.line([(0, y), (S, y)], fill=tuple(int(MINT_TOP[i] + (MINT_BOT[i] - MINT_TOP[i]) * t) for i in range(3)))
    bg = Image.composite(grad, bg, mask)
    d = ImageDraw.Draw(bg)

    dark = (18, 24, 28)
    # cupula, columna central y toberas
    d.ellipse((498 * K, 290 * K, 526 * K, 400 * K), fill=dark)
    d.line([(512 * K, 150 * K), (512 * K, 880 * K)], fill=(70, 150, 132), width=int(2.5 * K))
    # lineas de panel de las alas: dan lectura de caza a tamanos grandes
    for sgn in (1, -1):
        d.line([(512 * K + sgn * 70 * K, 500 * K), (512 * K + sgn * 270 * K, 660 * K)],
               fill=(70, 150, 132), width=int(2.5 * K))
    for sx in (-1, 1):
        d.ellipse((512 * K + sx * 18 * K - 12 * K, 884 * K, 512 * K + sx * 18 * K + 12 * K, 908 * K), fill=dark)
    return bg


def main():
    img = lienzo()
    full = img.resize((1024, 1024), Image.LANCZOS)
    full.putalpha(rounded_mask(1024, 230))
    full.save(RES / "logo-1024.png")
    img.resize((2048, 2048), Image.LANCZOS).convert("RGBA")
    big = img.convert("RGBA")
    big.putalpha(rounded_mask(S, 460))
    big.save(RES / "logo-2048.png")
    full.resize((512, 512), Image.LANCZOS).save(RES / "logo.png")
    # .ico multiresolucion para el .exe
    full.save(RES / "logo.ico", sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64),
                                       (128, 128), (256, 256)])
    # .icns: la plantilla de Apple deja ~10% de margen alrededor del cuadrado
    pad = Image.new("RGBA", (1024, 1024), (0, 0, 0, 0))
    inner = img.resize((824, 824), Image.LANCZOS).convert("RGBA")
    inner.putalpha(rounded_mask(824, 185))
    pad.paste(inner, (100, 100))
    if shutil.which("iconutil"):
        with tempfile.TemporaryDirectory() as t:
            iconset = Path(t) / "logo.iconset"
            iconset.mkdir()
            for base in (16, 32, 128, 256, 512):
                pad.resize((base, base), Image.LANCZOS).save(iconset / f"icon_{base}x{base}.png")
                pad.resize((base * 2, base * 2), Image.LANCZOS).save(iconset / f"icon_{base}x{base}@2x.png")
            subprocess.run(["iconutil", "-c", "icns", str(iconset), "-o", str(RES / "logo.icns")], check=True)
    else:
        print("iconutil no existe (no es macOS): logo.icns sin tocar", file=sys.stderr)
    print("Iconos escritos en", RES)


if __name__ == "__main__":
    main()
