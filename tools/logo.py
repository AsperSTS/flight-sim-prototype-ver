#!/usr/bin/env python3
"""Genera el icono de la aplicacion.

Es una marca generica de aviacion de combate, no el plano de un modelo
concreto: un caza de tres cuartos visto desde arriba, con ala en flecha,
LERX, doble deriva horizontal y dos toberas, sobre cristal de cabina y guia
de mira. Sin texto y sin nombre de aeronave: tiene que leerse a 32 px en un
Dock y servir para cualquier simulador de jets.

    ./tools/logo.py            regenera los iconos en raylib/resources/ui/

Salidas:
    logo.png        512x512
    logo-1024.png  1024x1024
    logo-2048.png  2048x2048
    logo.ico        Windows (16..256)
    logo.icns       macOS (bundle)
"""

import math
import pathlib
import struct
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw, ImageFilter

RAIZ = pathlib.Path(__file__).resolve().parent.parent
SALIDA = RAIZ / "raylib" / "resources" / "ui"

# Tintas del tema (view/theme.hpp). Se copian aqui porque este script corre
# fuera del programa.
VOID = (4, 6, 10)
INK = (11, 15, 20)
PHOS = (140, 255, 216)
PHOS_MID = (87, 217, 178)
PHOS_DIM = (44, 138, 116)
PHOS_LOW = (18, 58, 49)
BONE = (233, 242, 244)

# Formas del caza, mitad de estribor, en unidades arbitrarias: x hacia el
# morro, y hacia fuera. Se dibujan como piezas que se suman (fuselaje, ala,
# deriva) en vez de un unico contorno: un poligono solo, con alas y cola,
# acaba pareciendo un ancla porque las aristas interiores no existen.
FUSELAJE = [
    (9.30, 0.00), (9.00, 0.18), (8.20, 0.34), (6.00, 0.60),
    (3.60, 0.84), (1.00, 0.98), (-2.00, 1.00), (-5.50, 0.92),
    (-7.20, 0.88), (-8.60, 0.80), (-8.60, 0.16), (-7.50, 0.00),
]
ALA = [(1.40, 0.90), (-3.20, 6.10), (-4.40, 6.10), (-1.20, 0.90)]
DERIVA = [(-4.90, 0.85), (-6.50, 3.50), (-7.50, 3.50), (-6.10, 0.85)]

# Extension de la silueta en x: del morro a la punta de tobera. Solo sirve
# para escalar; no coincide con ningun avion real.
SPAN_UNITS = 18.10


def espejo(mitad):
    """Cierra un contorno de estribor contra su reflejo de babor."""
    return mitad + [(x, -y) for x, y in reversed(mitad)]


def puntos(mitad, cx, cy, alto):
    k = alto / SPAN_UNITS
    return [(cx + y * k, cy - x * k) for x, y in espejo(mitad)]


def caja(x0, x1, y_centro, medio, cx, cy, k):
    """Rectangulo en coordenadas de avion (x morro adelante, y lateral) a
    coordenadas de pantalla. El morro apunta arriba, asi que x crece hacia
    ARRIBA y hay que invertirlo."""
    sx0, sx1 = cx + (y_centro - medio) * k, cx + (y_centro + medio) * k
    sy0, sy1 = cy - x1 * k, cy - x0 * k
    return (sx0, sy0, sx1, sy1)


def mascara_caza(S, cx, cy, alto):
    k = alto / SPAN_UNITS
    m = Image.new("L", (S, S), 0)
    d = ImageDraw.Draw(m)
    for forma in (FUSELAJE, ALA, DERIVA):
        d.polygon(puntos(forma, cx, cy, alto), fill=255)
    return m


def degradado(tam, arriba, abajo):
    grad = Image.new("RGB", (1, tam[1]))
    px = grad.load()
    for y in range(tam[1]):
        t = y / max(1, tam[1] - 1)
        px[0, y] = tuple(round(a + (b - a) * t) for a, b in zip(arriba, abajo))
    return grad.resize(tam, Image.BILINEAR)


def composicion(S=2048):
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))

    # --- Fondo: squircle de cristal con degradado vertical ------------------
    fondo = degradado((S, S), INK, VOID).convert("RGBA")
    mascara = Image.new("L", (S, S), 0)
    ImageDraw.Draw(mascara).rounded_rectangle(
        (0, 0, S - 1, S - 1), radius=int(S * 0.225), fill=255)
    img.paste(fondo, (0, 0), mascara)

    borde = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    ImageDraw.Draw(borde).rounded_rectangle(
        (S * 0.012, S * 0.012, S * 0.988, S * 0.988),
        radius=int(S * 0.215), outline=(255, 255, 255, 26), width=3)
    img.alpha_composite(Image.composite(borde, Image.new("RGBA", (S, S)), mascara))

    cx, cy, alto, r = S * 0.5, S * 0.492, S * 0.60, S * 0.352
    k = alto / SPAN_UNITS
    d = ImageDraw.Draw(img)

    caza = mascara_caza(S, cx, cy, alto)

    # --- Halo: la misma silueta desenfocada --------------------------------
    halo = Image.new("RGBA", (S, S), PHOS_LOW + (255,))
    halo.putalpha(caza.filter(ImageFilter.GaussianBlur(S * 0.038)))
    img.alpha_composite(halo)

    # --- Reticula: anillo y doce marcas ------------------------------------
    anillo = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    da = ImageDraw.Draw(anillo)
    da.ellipse((cx - r, cy - r, cx + r, cy + r), outline=PHOS_DIM + (64,),
               width=max(2, int(S * 0.0015)))
    for i in range(12):
        a = math.tau * i / 12
        largo = r * (0.075 if i % 3 == 0 else 0.045)
        da.line((cx + math.cos(a) * r, cy + math.sin(a) * r,
                 cx + math.cos(a) * (r + largo), cy + math.sin(a) * (r + largo)),
                fill=PHOS_DIM + (100,), width=max(2, int(S * 0.0015)))
    img.alpha_composite(anillo)

    # --- Silueta rellena ---------------------------------------------------
    img.paste(degradado((S, S), PHOS, PHOS_MID).convert("RGBA"), (0, 0), caza)

    # --- Detalles que identifican la pieza ---------------------------------
    # Eje de morro a tobera, como un plano tecnico.
    d.line([(cx, cy - 9.3 * k), (cx, cy + 7.6 * k)],
           fill=VOID + (110,), width=max(2, int(S * 0.0018)))

    # Cabina: rendija oscura con hairline. Es el detalle que mantiene la
    # lectura de avion cuando el icono baja a 32 px.
    d.ellipse(caja(2.6, 5.4, 0.0, 0.29, cx, cy, k), fill=INK + (240,),
              outline=BONE + (140,), width=max(2, int(S * 0.0016)))

    # Toberas: el fuselaje termina en dos patas y cada una lleva su salida
    # oscura. Sin el agujero, la cola parece un martillo.
    for signo in (-1, 1):
        yc = signo * 0.48
        d.ellipse(caja(-8.55, -7.95, yc, 0.30, cx, cy, k), fill=INK + (235,))

    return img


def marco(img, lado):
    return img.resize((lado, lado), Image.LANCZOS)


def escribir_ico(maestro, ruta, tamanos):
    """ICO con PNG dentro (Vista y posteriores lo aceptan). Pillow solo
    genera un .ico desde un unico master; escribir la cabecera a mano deja
    cada tamano generado a partir del master grande, sin escalar en cadena."""
    import io

    frames = []
    for lado in tamanos:
        buf = io.BytesIO()
        marco(maestro, lado).save(buf, format="PNG", optimize=True)
        frames.append((lado, buf.getvalue()))

    cabecera = struct.pack("<HHH", 0, 1, len(frames))
    desplazamiento = 6 + 16 * len(frames)
    entradas, datos = b"", b""
    for lado, png in frames:
        borde = 0 if lado >= 256 else lado
        entradas += struct.pack("<BBBBHHII", borde, borde, 0, 0, 1, 32,
                                len(png), desplazamiento)
        desplazamiento += len(png)
        datos += png
    ruta.write_bytes(cabecera + entradas + datos)


def main():
    SALIDA.mkdir(parents=True, exist_ok=True)
    maestro = composicion(2048)

    maestro.save(SALIDA / "logo-2048.png", optimize=True)
    marco(maestro, 1024).save(SALIDA / "logo-1024.png", optimize=True)
    marco(maestro, 512).save(SALIDA / "logo.png", optimize=True)

    escribir_ico(maestro, SALIDA / "logo.ico", [16, 24, 32, 48, 64, 128, 256])

    # .icns: iconutil exige un .iconset con nombres exactos.
    with tempfile.TemporaryDirectory() as tmp:
        iconset = pathlib.Path(tmp) / "logo.iconset"
        iconset.mkdir()
        for px in (16, 32, 128, 256, 512):
            for escala, sufijo in ((1, ""), (2, "@2x")):
                marco(maestro, px * escala).save(
                    iconset / f"icon_{px}x{px}{sufijo}.png")
        subprocess.run(["iconutil", "-c", "icns", str(iconset),
                        "-o", str(SALIDA / "logo.icns")], check=True)

    for ruta in sorted(SALIDA.glob("logo*")):
        print(f"  {ruta.relative_to(RAIZ)}  {ruta.stat().st_size // 1024} KB")


if __name__ == "__main__":
    sys.exit(main())
