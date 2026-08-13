"""
Terreno como malla suave con textura procedural.

Sustituye al terreno de cubos. Los bloques de 100-400 m se leian como un
cubo de Rubik gigante: a esa escala la cuantizacion no estiliza, deforma.
Una malla que sigue la altura real cuesta lo mismo (el mismo numero de
caras) y describe montanas de verdad.

--------------------------------------------------------------------------
QUE SIGNIFICA "TEXTURA" AQUI
--------------------------------------------------------------------------
No hay imagenes. La textura es una FUNCION que da color a cada cara a
partir de lo que esa cara es. Cuatro entradas, todas geometricas:

  1. ALTURA      -> bioma base (mar, playa, pradera, bosque, roca, nieve)
  2. PENDIENTE   -> en una ladera vertical no crece hierba ni cuaja nieve:
                    asoma la roca. Esto solo ya rompe las bandas planas.
  3. RUIDO       -> moteado de alta frecuencia. Es lo que evita que 300
                    caras contiguas tengan exactamente el mismo RGB, que es
                    lo que hacia que pareciera plastico.
  4. ORIENTACION -> las laderas al norte reciben menos sol y retienen mas
                    nieve. Da variedad entre las dos caras de una cresta.

El resultado tiene el aspecto de estar texturizado sin que exista ninguna
textura, y ademas es informacion real: el color dice donde hay pendiente.
"""

import math

import numpy as np
import pygame

from ..core.vecmath import clamp

# --- Biomas: (altura maxima, color en llano, color en pendiente) ---------
# El segundo color es el que asoma cuando la ladera es fuerte. Que un
# bioma tenga DOS colores es lo que hace que una montana no sea un plano
# de color con sombreado.
BIOMES = [
    (-3.0,    (14, 46, 84),    (18, 54, 96)),      # mar profundo
    (18.0,    (32, 84, 128),   (40, 96, 140)),     # bajio
    (60.0,    (206, 192, 148), (176, 160, 122)),   # playa
    (330.0,   (86, 132, 58),   (110, 108, 74)),    # pradera / tierra
    (900.0,   (52, 98, 46),    (98, 96, 70)),      # bosque / roca
    (1650.0,  (86, 100, 56),   (112, 104, 82)),    # matorral alpino
    (2500.0,  (118, 106, 82),  (132, 122, 108)),   # roca
    (3200.0,  (146, 138, 128), (158, 150, 142)),   # roca desnuda
    (10000.0, (240, 244, 250), (188, 190, 196)),   # nieve / hielo azulado
]
_LIM = np.array([b[0] for b in BIOMES])
_FLAT = np.array([b[1] for b in BIOMES], dtype=np.float32)
_STEEP = np.array([b[2] for b in BIOMES], dtype=np.float32)


class TerrainMesh:
    """Malla adaptativa que sigue la altura real del terreno."""

    def __init__(self, terrain, cell=95.0, radius=30):
        self.terrain = terrain
        self.cell_base = cell
        self.cell = cell
        self.radius = radius
        self.shading = True
        self.texture = True
        self._key = None
        self._quads = None
        self._normals = None
        self._colors = None
        self._centers = None
        self.face_count = 0
        self.drawn = 0

    # ------------------------------------------------------------------
    def set_radius(self, blocks):
        self.radius = int(clamp(blocks, 8, 56))
        self._key = None

    @property
    def view_distance(self) -> float:
        return self.radius * self.cell

    def cell_for(self, altitude):
        """Nivel de detalle: celdas mas grandes cuanto mas alto se vuela.
        Potencias de dos para que el cambio de nivel sea un salto limpio."""
        k = 2.0 ** round(math.log2(1.0 + max(altitude, 0.0) / 1400.0))
        return self.cell_base * clamp(k, 1.0, 32.0)

    # ------------------------------------------------------------------
    def build(self, cn_m, ce_m, altitude=0.0):
        self.cell = c = self.cell_for(altitude)
        ci = math.floor(cn_m / c)
        cj = math.floor(ce_m / c)
        key = (ci, cj, self.radius, c)
        if key == self._key:
            return
        self._key = key

        R = self.radius
        ii = np.arange(ci - R, ci + R + 2)
        jj = np.arange(cj - R, cj + R + 2)
        II, JJ = np.meshgrid(ii, jj, indexing='ij')
        NN = II * c
        EE = JJ * c
        H = self.terrain.height_grid(NN, EE)

        # --- Quads que siguen la altura real (sin cuantizar) --------------
        v00 = np.stack([NN[:-1, :-1], EE[:-1, :-1], -H[:-1, :-1]], axis=-1)
        v10 = np.stack([NN[1:, :-1], EE[1:, :-1], -H[1:, :-1]], axis=-1)
        v11 = np.stack([NN[1:, 1:], EE[1:, 1:], -H[1:, 1:]], axis=-1)
        v01 = np.stack([NN[:-1, 1:], EE[:-1, 1:], -H[:-1, 1:]], axis=-1)
        quads = np.stack([v00, v10, v11, v01], axis=2).reshape(-1, 4, 3)

        # --- Normal real por celda ---------------------------------------
        dh_dn = (H[1:, :-1] - H[:-1, :-1]) / c
        dh_de = (H[:-1, 1:] - H[:-1, :-1]) / c
        inv = 1.0 / np.sqrt(1.0 + dh_dn ** 2 + dh_de ** 2)
        nrm = np.stack([-dh_dn * inv, -dh_de * inv, -inv], axis=-1)
        self._normals = nrm.reshape(-1, 3)

        # Pendiente en [0,1]: 0 llano, 1 pared vertical
        slope = np.sqrt(np.clip(1.0 - inv ** 2, 0.0, 1.0)).ravel()
        hmid = (0.25 * (H[:-1, :-1] + H[1:, :-1]
                        + H[1:, 1:] + H[:-1, 1:])).ravel()

        self._quads = quads.astype(np.float32)
        self._centers = quads.mean(axis=1).astype(np.float32)
        self._colors = self._texture(hmid, slope,
                                     self._centers[:, 0], self._centers[:, 1],
                                     self._normals)
        self.face_count = len(quads)

    # ------------------------------------------------------------------
    def _texture(self, h, slope, n, e, nrm):
        """El "shader" de superficie. Ver la cabecera del modulo."""
        idx = np.clip(np.searchsorted(_LIM, h, side='left'), 0, len(_FLAT) - 1)
        flat = _FLAT[idx]
        steep = _STEEP[idx]

        if not self.texture:
            return np.clip(flat, 0, 255)

        # --- 2. Pendiente: la roca asoma donde no se sostiene el suelo ----
        # Umbral suave alrededor de 0.45 (unos 27 grados), que es el angulo
        # de reposo tipico de un suelo suelto.
        rock = np.clip((slope - 0.32) / 0.34, 0.0, 1.0)[:, None]
        col = flat * (1.0 - rock) + steep * rock

        # --- 3. Moteado de alta frecuencia --------------------------------
        # Dos frecuencias incomensurables: una da manchas grandes (parcelas,
        # cambios de vegetacion) y otra grano fino. Sin esto, cientos de
        # caras contiguas comparten RGB exacto y el terreno parece plastico.
        big = np.sin(n * 0.0031 + 1.7) * np.cos(e * 0.0027 - 0.4)
        fine = np.sin(n * 0.017 - 2.1) * np.cos(e * 0.019 + 1.1)
        mottle = (1.0 + 0.13 * big + 0.07 * fine)[:, None]
        col = col * mottle

        # --- 4. Orientacion: las laderas al norte guardan mas nieve -------
        # nrm[:,0] es la componente norte de la normal.
        north_face = np.clip(-nrm[:, 0], 0.0, 1.0)
        snow_line = np.clip((h - 2400.0) / 900.0, 0.0, 1.0)
        extra = (snow_line * north_face * 0.55 * (1.0 - slope))[:, None]
        col = col * (1.0 - extra) + np.array([238.0, 242.0, 248.0]) * extra

        return np.clip(col, 0, 255)

    # ------------------------------------------------------------------
    def draw(self, r, rect, ac_pos, tod=None):
        self.build(ac_pos[0], ac_pos[1], max(-ac_pos[2], 0.0))
        if self.face_count == 0:
            return
        cam = r.origin

        # Backface culling
        to_cam = cam[None, :] - self._centers
        facing = np.einsum('ij,ij->i', self._normals, to_cam) > 0.0
        idx = np.nonzero(facing)[0]
        if len(idx) == 0:
            self.drawn = 0
            return

        d = np.linalg.norm(self._centers[idx] - cam[None, :], axis=1)
        far = self.view_distance
        keep = d < far
        idx, d = idx[keep], d[keep]
        if len(idx) == 0:
            self.drawn = 0
            return
        order = np.argsort(-d, kind='stable')     # pintor, de lejos a cerca
        idx, d = idx[order], d[order]

        # --- Iluminacion --------------------------------------------------
        base = self._colors[idx]
        if self.shading and tod is not None:
            from .daynight import sun_disc_color
            day = tod.daylight()
            ndotl = np.clip(self._normals[idx] @ tod.sun_dir, 0.0, 1.0)
            warm = np.array(sun_disc_color(tod), dtype=float) / 255.0
            warm = 0.55 + 0.45 * warm
            # Oclusion ambiental: una cara inclinada ve menos cielo
            sky = 0.62 + 0.38 * np.abs(self._normals[idx][:, 2])
            amb = (0.22 + 0.16 * day) * sky
            shade = (amb + 0.78 * day * ndotl)[:, None] * warm[None, :]
            shade = shade + (1.0 - day) * 0.12 * np.array([0.5, 0.7, 1.3])
        else:
            shade = np.full((len(idx), 3), 0.85)

        # Perspectiva aerea: lo lejano se tine del color del horizonte. Es
        # lo que da sensacion de distancia y disimula el borde del mundo.
        fog = np.clip(1.0 - (d / far) ** 3.0, 0.0, 1.0)[:, None]
        if tod is not None:
            from .daynight import sky_column
            hz = np.array(sky_column(tod, max(-ac_pos[2], 0.0), 8)[-1], float)
        else:
            hz = np.array([120.0, 140.0, 170.0])
        cols = (base * shade * fog + hz[None, :] * (1.0 - fog) * 0.9)
        cols = np.clip(cols, 0, 255).astype(np.int16)

        # --- Proyeccion y descarte ----------------------------------------
        pcam = r.to_camera(self._quads[idx].reshape(-1, 3))
        z = pcam[:, 2].reshape(-1, 4)
        vis = (z > 0.5).all(axis=1)
        if not vis.any():
            self.drawn = 0
            return
        pts = r.project(pcam).reshape(-1, 4, 2)[vis]
        cols = cols[vis]

        xmin = pts[:, :, 0].min(axis=1); xmax = pts[:, :, 0].max(axis=1)
        ymin = pts[:, :, 1].min(axis=1); ymax = pts[:, :, 1].max(axis=1)
        keep = ((xmax > rect.left) & (xmin < rect.right)
                & (ymax > rect.top) & (ymin < rect.bottom)
                & ((xmax - xmin) > 1.2) & ((ymax - ymin) > 0.7))
        pts, cols = pts[keep], cols[keep]

        surf = r.surf
        draw = pygame.draw.polygon
        for k in range(len(pts)):
            draw(surf, cols[k], pts[k])
        self.drawn = len(pts)
