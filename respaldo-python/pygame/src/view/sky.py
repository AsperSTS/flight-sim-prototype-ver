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
from .daynight import (TimeOfDay, light_terrain, sky_column, star_visibility,
                       sun_disc_color)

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
    def visibility(self, altitude: float, tod=None) -> float:
        """Cuanto se ven las estrellas. Ver daynight.star_visibility()."""
        if tod is None:
            thin = 1.0 - math.exp(-max(altitude, 0.0) / 9000.0)
            return clamp(thin ** 0.7, 0.0, 1.0)
        return star_visibility(tod, altitude)

    # ------------------------------------------------------------------
    def draw(self, surf, r, rect, altitude, tod=None):
        vis = self.visibility(altitude, tod)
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

        # El sol y la luna
        self._sun(surf, r, rect, altitude, tod)
        self._moon(surf, r, rect, tod)

    def _sun(self, surf, r, rect, altitude, tod=None):
        """Disco solar con halo. El color sale de la extincion atmosferica:
        blanco en el cenit, rojo en el horizonte. Es el mismo calculo que
        pinta el cielo, evaluado en la direccion del sol."""
        d = tod.sun_dir if tod is not None else self.sun_dir
        pc = d @ r.M.T
        if pc[2] <= 1e-3:
            return
        x = int(r.cx + r.focal * pc[0] / pc[2])
        y = int(r.cy - r.focal * pc[1] / pc[2])
        if not rect.collidepoint(x, y):
            return
        core = np.array(sun_disc_color(tod), dtype=float) if tod is not None \
            else np.array([240.0, 232.0, 200.0])
        if core.max() < 6:
            return                       # sol bajo el horizonte
        # El halo crece cuando el sol esta bajo (mas aire que dispersar)
        spread = 1.0 + 2.4 * (1.0 - clamp(core.max() / 255.0, 0.0, 1.0))
        for f, rad in ((0.06, 34), (0.14, 22), (0.42, 13), (1.00, 6)):
            rr = int(rad * spread) if f < 0.5 else rad
            pygame.draw.circle(surf, tuple(int(c * f) for c in core), (x, y), rr)


    def _moon(self, surf, r, rect, tod=None):
        """Disco lunar con su fase dibujada como un mordisco de sombra."""
        if tod is None:
            return
        d = tod.moon_dir
        pc = d @ r.M.T
        if pc[2] <= 1e-3:
            return
        x = int(r.cx + r.focal * pc[0] / pc[2])
        y = int(r.cy - r.focal * pc[1] / pc[2])
        if not rect.collidepoint(x, y):
            return
        # De dia se ve palida; de noche, brillante. Es lo que pasa de verdad:
        # la luna esta ahi a mediodia, solo que el cielo brilla mas que ella.
        night = 1.0 - tod.daylight()
        v = int(120 + 110 * night)
        rad = 9
        pygame.draw.circle(surf, (int(v * 0.30), int(v * 0.32), int(v * 0.36)),
                           (x, y), rad + 5)
        pygame.draw.circle(surf, (v, v, min(255, int(v * 1.04))), (x, y), rad)
        # Fase: se tapa una parte con un circulo desplazado. El
        # desplazamiento va de -2r (llena) a 0 (nueva); acotarlo a 0.75r
        # evita el caso degenerado en que la sombra se come el disco entero
        # y la luna parece un agujero.
        ph = tod.moon_phase
        off = (0.5 - abs(ph - 0.5)) * 4.0        # 0 en nueva, 1 en llena
        shift = int(rad * (2.0 - 1.25 * clamp(off, 0.0, 1.0)))
        if ph > 0.5:
            shift = -shift
        if abs(shift) < rad * 1.9:
            sky = (6, 9, 16) if night > 0.5 else (54, 84, 142)
            pygame.draw.circle(surf, sky, (x + shift, y), rad)


class SkyGradient:
    """Degradado de cielo cacheado.

    Se recalcula solo cuando la altitud cambia de banda, no cada cuadro: son
    ~40 rectangulos y a 60 fps serian 2400 llamadas por segundo para dibujar
    casi siempre lo mismo.
    """

    def __init__(self):
        self._key = None
        self._surf = None

    def surface(self, w, h, altitude, tod=None):
        """Degradado del cenit al horizonte, cacheado.

        La clave incluye la hora redondeada a 3 minutos: el cielo se
        recalcula cuando el sol se ha movido lo bastante para notarse, no
        60 veces por segundo.
        """
        hkey = int(tod.hour * 20) if tod is not None else 0
        key = (w, h, int(altitude / 400.0), hkey)
        if key == self._key:
            return self._surf
        s = pygame.Surface((w, h))
        if tod is None:
            cols = [(2, 4, 6)] * 72
        else:
            cols = sky_column(tod, altitude, bands=72)
        bands = len(cols)
        bh = h / bands
        for i, col in enumerate(cols):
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
