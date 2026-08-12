"""
Cielo, estrellas, sol y coloreado del terreno.

Todo sigue siendo alambrico o color plano: ni una sola textura de mapa de
bits. La "textura" del suelo se consigue coloreando cada arista de la rejilla
segun la altura del terreno, que es informacion real y ademas util (se ve de
un vistazo donde estan las montanas).

Las estrellas son fisicamente honestas en un punto: se ven mejor cuanto mas
alto vuelas. A 15 km queda tan poca atmosfera encima que el cielo es casi
negro y las estrellas se ven de dia. Los pilotos del U-2 y del SR-71 lo
describian exactamente asi.
"""

import math
import numpy as np
import pygame

from ..core.vecmath import clamp

# --- Bandas de altura del terreno ----------------------------------------
# (altura maxima [m], color). Se recorren de abajo arriba.
TERRAIN_BANDS = [
    (30.0,   (0, 58, 92)),      # casi nivel del mar: azulado
    (140.0,  (0, 88, 54)),      # llanura
    (240.0,  (0, 120, 52)),     # verde
    (360.0,  (40, 120, 40)),
    (480.0,  (90, 110, 40)),    # se seca al subir
    (620.0,  (120, 96, 42)),    # roca
    (780.0,  (130, 110, 80)),
    (10000.0, (190, 200, 205)), # nieve
]
_BAND_LIMITS = np.array([b[0] for b in TERRAIN_BANDS])
_BAND_COLORS = [b[1] for b in TERRAIN_BANDS]


class Starfield:
    """Esfera celeste con estrellas fijas.

    Las estrellas estan "infinitamente lejos": solo importa su DIRECCION, no
    su posicion. Por eso no se traslada con la camara, solo se rota. Es la
    misma aproximacion que usa cualquier motor 3D para un skybox.
    """

    def __init__(self, count=2600, seed=20260812):
        rng = np.random.default_rng(seed)
        # Direcciones uniformes sobre la esfera. Muestrear el COSENO de la
        # latitud (y no la latitud) es lo que evita que se amontonen en los
        # polos: el area de una banda esferica es proporcional a d(cos lat).
        z = rng.uniform(-1.0, 1.0, count)
        theta = rng.uniform(0.0, 2 * math.pi, count)
        r = np.sqrt(np.maximum(0.0, 1.0 - z * z))
        dirs = np.stack([r * np.cos(theta), r * np.sin(theta), z], axis=1)
        # Solo el hemisferio superior: en NED, z negativa es hacia arriba.
        # Sin este filtro se verian estrellas "bajo tierra" a traves de la
        # rejilla del terreno, que es alambrica y no tapa nada.
        keep = dirs[:, 2] < 0.04
        self.dirs = dirs[keep]
        n = len(self.dirs)
        # Magnitud: pocas brillantes, muchas debiles (como el cielo real).
        # rng.power(k) con k<1 sesga hacia valores bajos.
        m = rng.power(0.35, n)
        self.bright = 0.30 + 0.70 * m
        self.size = np.where(self.bright > 0.86, 2, 1)

        # Un sol fijo: da referencia de orientacion y un punto de fuga calido
        el, az = math.radians(34.0), math.radians(118.0)
        self.sun_dir = np.array([math.cos(el) * math.cos(az),
                                 math.cos(el) * math.sin(az),
                                 -math.sin(el)])

    # ------------------------------------------------------------------
    def visibility(self, altitude: float, night: float = 0.0) -> float:
        """Cuanto se ven las estrellas: 0 en tierra de dia, 1 en la alta cota.

        La dispersion de Rayleigh que produce el azul del cielo depende de la
        masa de aire por encima, que cae exponencialmente. A 8 km ya has
        dejado atras dos tercios de la atmosfera.
        """
        thin = 1.0 - math.exp(-max(altitude, 0.0) / 9000.0)
        return clamp(max(thin ** 0.7, night), 0.0, 1.0)

    # ------------------------------------------------------------------
    def draw(self, surf, r, rect, altitude, night=0.0):
        vis = self.visibility(altitude, night)
        if vis < 0.03:
            return
        # Solo rotacion: las estrellas no tienen paralaje
        pcam = self.dirs @ r.M.T
        front = pcam[:, 2] > 1e-3
        if not front.any():
            return
        p = pcam[front]
        b = self.bright[front]
        sz = self.size[front]
        sx = r.cx + r.focal * p[:, 0] / p[:, 2]
        sy = r.cy - r.focal * p[:, 1] / p[:, 2]
        inside = ((sx >= rect.left) & (sx < rect.right) &
                  (sy >= rect.top) & (sy < rect.bottom))
        sx, sy, b, sz = sx[inside], sy[inside], b[inside], sz[inside]

        # Escribir pixeles sueltos es mucho mas rapido que dibujar circulos
        arr = pygame.surfarray.pixels3d(surf)
        h, w = arr.shape[1], arr.shape[0]
        xi = sx.astype(np.int32)
        yi = sy.astype(np.int32)
        val = (b * vis * 235).astype(np.int32)
        for k in range(len(xi)):
            x, y, v = xi[k], yi[k], val[k]
            if v < 12:
                continue
            c = (min(v, 255), min(v, 255), min(int(v * 1.05), 255))
            arr[x, y] = c
            if sz[k] > 1 and 0 < x < w - 1 and 0 < y < h - 1:
                d = (v // 3, v // 3, v // 3)
                arr[x + 1, y] = d
                arr[x - 1, y] = d
                arr[x, y + 1] = d
                arr[x, y - 1] = d
        del arr

        # El sol, con halo
        self._sun(surf, r, rect, altitude)

    def _sun(self, surf, r, rect, altitude):
        pc = self.sun_dir @ r.M.T
        if pc[2] <= 1e-3:
            return
        x = int(r.cx + r.focal * pc[0] / pc[2])
        y = int(r.cy - r.focal * pc[1] / pc[2])
        if not rect.collidepoint(x, y):
            return
        halo = clamp(1.0 - altitude / 30000.0, 0.25, 1.0)
        for rad, col in ((26, (26, 24, 14)), (16, (52, 46, 22)),
                         (9, (120, 108, 50)), (5, (230, 220, 160))):
            pygame.draw.circle(surf, [int(c * halo) for c in col], (x, y), rad)


class SkyGradient:
    """Degradado de cielo cacheado.

    Se recalcula solo cuando la altitud cambia de banda, no cada cuadro: son
    ~40 rectangulos y a 60 fps serian 2400 llamadas por segundo para dibujar
    casi siempre lo mismo.
    """

    def __init__(self):
        self._key = None
        self._surf = None

    def surface(self, w, h, altitude):
        key = (w, h, int(altitude / 500.0))
        if key == self._key:
            return self._surf
        s = pygame.Surface((w, h))
        # A 22 km la atmosfera ya no dispersa: el cielo es negro
        k = (1.0 - clamp(altitude / 22000.0, 0.0, 1.0)) ** 1.4
        bands = 64
        bh = h / bands
        for i in range(bands):
            f = i / (bands - 1)
            # El horizonte (abajo) es mas claro que el cenit (arriba)
            v = k * (f ** 1.8)
            col = (int(2 + 10 * v), int(4 + 24 * v), int(6 + 40 * v))
            pygame.draw.rect(s, col, (0, int(i * bh), w, int(bh) + 1))
        self._key = key
        self._surf = s
        return s


def terrain_band_colors(heights: np.ndarray):
    """Indice de banda de color para cada altura. Vectorizado."""
    return np.searchsorted(_BAND_LIMITS, heights, side='left').clip(0, len(_BAND_COLORS) - 1)


def band_color(index: int):
    return _BAND_COLORS[index]


def band_count():
    return len(_BAND_COLORS)
