"""
Terreno de cubos con eliminacion de caras ocultas.

La idea es la de Minecraft: el mundo es una rejilla de columnas y cada
columna tiene una altura. Lo que se dibuja NO es el cubo entero, sino solo
las caras que pueden verse. Eso reduce el trabajo en un orden de magnitud y
es lo que hace viable un mundo de bloques.

--------------------------------------------------------------------------
LAS TRES ELIMINACIONES, EN ORDEN DE RENTABILIDAD
--------------------------------------------------------------------------

1. CARAS INTERIORES (face culling por vecino).
   Una cara lateral solo existe si el vecino es MAS BAJO. Si dos columnas
   tienen la misma altura, la pared entre ellas esta tapada por ambos lados
   y no hay que dibujarla nunca. En un terreno suave esto elimina el 80-90 %
   de las caras laterales, porque los vecinos casi siempre estan al mismo
   nivel o a uno de diferencia.

   Ademas la cara inferior de una columna NUNCA se ve (esta apoyada en el
   terreno de abajo) y las caras laterales solo hay que dibujarlas desde la
   altura del vecino hasta la propia, no desde el fondo del mundo.

2. CARAS DE ESPALDAS (backface culling).
   Una cara cuya normal se aleja de la camara esta mirando al otro lado.
   Se descarta con un producto escalar:  N · (P - camara) > 0  ->  fuera.
   Elimina otro ~50 % de lo que queda.

3. DISTANCIA DE RENDERIZADO.
   Como en Minecraft: solo se construyen las columnas dentro de un radio.
   El radio es configurable y es la palanca principal de rendimiento.

--------------------------------------------------------------------------
SOBRE LOS TRIANGULOS
--------------------------------------------------------------------------
En una GPU cada cara se parte en dos triangulos porque el hardware solo
sabe rasterizar triangulos. Aqui rasteriza `pygame.draw.polygon`, que acepta
cualquier poligono convexo, asi que partir en dos duplicaria el numero de
llamadas sin ganar nada. Se dibuja el quad entero y se documenta la razon:
la optimizacion correcta depende de la maquina que rasteriza.
"""

import math

import numpy as np
import pygame

from ..core.vecmath import clamp

# Paleta por altura (m sobre el nivel del mar) -> color base del bloque
# Recalibradas para un relieve de 0 a 7 400 m. Con los limites antiguos
# (el ultimo escalon en 680 m) TODO lo que pasaba de esa altura caia en la
# banda de nieve: el volcan entero salia blanco y la cordillera tambien.
# Un mapa de color solo informa si sus umbrales cubren el rango real.
VOXEL_BANDS = [
    (-5.0,    (18, 52, 92)),      # mar
    (25.0,    (34, 80, 128)),     # bajio
    (70.0,    (198, 184, 136)),   # playa
    (400.0,   (72, 122, 54)),     # pradera costera
    (950.0,   (46, 92, 44)),      # bosque de pinos
    (1700.0,  (92, 96, 56)),      # ladera alta, matorral
    (2600.0,  (116, 98, 74)),     # roca
    (3300.0,  (138, 130, 122)),   # roca desnuda
    (10000.0, (236, 240, 246)),   # nieve permanente
]
_LIMITS = np.array([b[0] for b in VOXEL_BANDS])
_COLORS = np.array([b[1] for b in VOXEL_BANDS], dtype=float)


class VoxelTerrain:
    """Malla de cubos generada a partir de `Terrain.height_grid`.

    El terreno fisico NO cambia: la colision, el efecto suelo y el tren
    siguen usando `Terrain.height()`, que es continuo. Esto es solo la
    representacion. Asi el avion no rebota contra escalones invisibles.
    """

    def __init__(self, terrain, block=95.0, radius=30):
        self.terrain = terrain
        self.block_base = block     # arista del cubo a nivel del suelo [m]
        self.block = block          # arista efectiva (crece con la altura)
        self.radius = radius        # distancia de renderizado en bloques
        self.shading = True
        self._key = None
        self._faces = None          # (N, 4, 3) vertices de cada cara
        self._normals = None        # (N, 3)
        self._colors = None         # (N, 3)
        self._centers = None        # (N, 3)
        self.face_count = 0
        self.drawn = 0

    # ------------------------------------------------------------------
    def set_radius(self, blocks):
        self.radius = int(clamp(blocks, 6, 48))
        self._key = None            # fuerza reconstruccion

    @property
    def view_distance(self) -> float:
        return self.radius * self.block

    def block_for(self, altitude: float) -> float:
        """Tamano de bloque segun la altitud. Nivel de detalle adaptativo.

        Con bloques fijos de 140 m y radio 24 se cubren 3.4 km. Desde
        1 500 m de altura el horizonte esta a 138 km, asi que el mundo se
        veia como un parche diminuto flotando en el vacio.

        La solucion es la de cualquier motor con LOD: subir el tamano del
        bloque con la altura. El numero de caras se mantiene constante (y
        con el, el coste), pero la superficie cubierta crece con el
        cuadrado. Se usan potencias de dos para que el cambio de nivel sea
        un salto limpio y no un temblor continuo.
        """
        # Con 700 en el divisor los bloques crecian muy rapido y a 1 800 m
        # ya median 280 m: escalones enormes que tapaban el relieve real
        # de la montana. Con 1400 el detalle aguanta mucho mas.
        k = 2.0 ** round(math.log2(1.0 + max(altitude, 0.0) / 1400.0))
        return self.block_base * clamp(k, 1.0, 32.0)

    # ------------------------------------------------------------------
    def build(self, center_n, center_e, altitude=0.0):
        """Construye las caras visibles alrededor de un punto.

        Se reconstruye solo cuando el avion cruza a otro bloque, no cada
        cuadro: a 250 m/s con bloques de 190 m son ~1.3 reconstrucciones
        por segundo en vez de 60.
        """
        self.block = b = self.block_for(altitude)
        cn = math.floor(center_n / b)
        ce = math.floor(center_e / b)
        key = (cn, ce, self.radius, b)
        if key == self._key:
            return
        self._key = key

        R = self.radius
        # Rejilla de columnas, con un anillo extra para conocer los vecinos
        ii = np.arange(cn - R - 1, cn + R + 2)
        jj = np.arange(ce - R - 1, ce + R + 2)
        II, JJ = np.meshgrid(ii, jj, indexing='ij')
        NN = II * b
        EE = JJ * b
        H = self.terrain.height_grid(NN + b * 0.5, EE + b * 0.5)
        # Cuantizacion a bloques: convierte el relieve continuo en escalones
        Hq = np.floor(H / b) * b

        top = Hq[1:-1, 1:-1]
        n0 = NN[1:-1, 1:-1]
        e0 = EE[1:-1, 1:-1]
        i0 = II[1:-1, 1:-1]
        j0 = JJ[1:-1, 1:-1]

        # --- Pendiente de cada columna, por diferencias finitas -----------
        dh_dn = (Hq[2:, 1:-1] - Hq[:-2, 1:-1]) / (2.0 * b)
        dh_de = (Hq[1:-1, 2:] - Hq[1:-1, :-2]) / (2.0 * b)
        nz = 1.0 / np.sqrt(1.0 + dh_dn ** 2 + dh_de ** 2)
        top_normals = np.stack([-dh_dn * nz, -dh_de * nz, -nz], axis=-1)
        slope_top = np.sqrt(np.clip(1.0 - nz ** 2, 0.0, 1.0))

        faces, normals, heights, slopes, ib, jb = [], [], [], [], [], []

        # --- Caras superiores: una por columna ----------------------------
        m = top.size
        z = -top.ravel()
        x0 = n0.ravel(); y0 = e0.ravel()
        quad = np.stack([
            np.stack([x0, y0, z], axis=1),
            np.stack([x0 + b, y0, z], axis=1),
            np.stack([x0 + b, y0 + b, z], axis=1),
            np.stack([x0, y0 + b, z], axis=1)], axis=1)
        faces.append(quad)
        normals.append(top_normals.reshape(-1, 3))
        heights.append(top.ravel())
        slopes.append(slope_top.ravel())
        ib.append(i0.ravel()); jb.append(j0.ravel())

        # --- Caras laterales: solo donde el vecino es MAS BAJO -------------
        neigh = ((1, 0, (1.0, 0.0, 0.0)), (-1, 0, (-1.0, 0.0, 0.0)),
                 (0, 1, (0.0, 1.0, 0.0)), (0, -1, (0.0, -1.0, 0.0)))
        for (dn, de, nrm) in neigh:
            other = Hq[1 + dn:Hq.shape[0] - 1 + dn, 1 + de:Hq.shape[1] - 1 + de]
            sel = (top - other) > b * 0.5
            if not sel.any():
                continue
            zt = -top[sel]; zb = -other[sel]
            xs = n0[sel]; ys = e0[sel]
            if dn == 1:
                q = np.stack([np.stack([xs + b, ys, zt], 1),
                              np.stack([xs + b, ys + b, zt], 1),
                              np.stack([xs + b, ys + b, zb], 1),
                              np.stack([xs + b, ys, zb], 1)], axis=1)
            elif dn == -1:
                q = np.stack([np.stack([xs, ys + b, zt], 1),
                              np.stack([xs, ys, zt], 1),
                              np.stack([xs, ys, zb], 1),
                              np.stack([xs, ys + b, zb], 1)], axis=1)
            elif de == 1:
                q = np.stack([np.stack([xs + b, ys + b, zt], 1),
                              np.stack([xs, ys + b, zt], 1),
                              np.stack([xs, ys + b, zb], 1),
                              np.stack([xs + b, ys + b, zb], 1)], axis=1)
            else:
                q = np.stack([np.stack([xs, ys, zt], 1),
                              np.stack([xs + b, ys, zt], 1),
                              np.stack([xs + b, ys, zb], 1),
                              np.stack([xs, ys, zb], 1)], axis=1)
            k = q.shape[0]
            faces.append(q)
            normals.append(np.tile(np.array(nrm, dtype=float), (k, 1)))
            heights.append(top[sel])
            # Un muro es vertical por definicion: pendiente maxima. Eso hace
            # que la textura le aplique roca, que es justo lo que se ve en
            # un acantilado real.
            slopes.append(np.ones(k))
            ib.append(i0[sel]); jb.append(j0[sel])

        self._faces = np.concatenate(faces).astype(np.float32)
        self._normals = np.concatenate(normals).astype(np.float32)
        self._quad_h = np.concatenate(heights)
        self._slope = np.concatenate(slopes)
        I = np.concatenate(ib); J = np.concatenate(jb)
        base = _band_colors(self._quad_h)
        self._colors = texture(base, I, J, self._quad_h, self._slope)
        self._centers = self._faces.mean(axis=1)
        self.face_count = len(self._faces)

    def draw(self, r, rect, ac_pos, tod=None, wire=False):
        self.build(ac_pos[0], ac_pos[1], max(-ac_pos[2], 0.0))
        if self.face_count == 0:
            return
        cam = r.origin

        # --- 2. Backface culling ------------------------------------------
        # Una cara mira a la camara si su normal apunta hacia ella.
        to_cam = cam[None, :] - self._centers
        facing = np.einsum('ij,ij->i', self._normals, to_cam) > 0.0
        if not facing.any():
            self.drawn = 0
            return

        idx = np.nonzero(facing)[0]
        # Distancia para ordenar y atenuar
        d = np.linalg.norm(self._centers[idx] - cam[None, :], axis=1)
        far = self.view_distance
        keep = d < far
        idx, d = idx[keep], d[keep]
        if len(idx) == 0:
            self.drawn = 0
            return

        # Pintor: de lejos a cerca, con orden ESTABLE para que no parpadee
        order = np.argsort(-d, kind='stable')
        idx, d = idx[order], d[order]

        # --- Sombreado ----------------------------------------------------
        base = self._colors[idx]
        if self.shading and tod is not None:
            from .daynight import sun_disc_color
            day = tod.daylight()
            ndotl = np.clip(self._normals[idx] @ tod.sun_dir, 0.0, 1.0)
            warm = np.array(sun_disc_color(tod), dtype=float) / 255.0
            warm = 0.55 + 0.45 * warm
            # Oclusion ambiental barata: las caras laterales (normal
            # horizontal) reciben menos cielo que las superiores, porque
            # tienen la mitad del hemisferio tapado por el propio terreno.
            sky_access = 0.55 + 0.45 * np.abs(self._normals[idx][:, 2])
            amb = (0.20 + 0.14 * day) * sky_access
            shade = (amb + 0.80 * day * ndotl)[:, None] * warm[None, :]
            shade = shade + (1.0 - day) * 0.11 * np.array([0.5, 0.7, 1.3])
        else:
            shade = np.full((len(idx), 3), 0.75)

        # Niebla de distancia: funde el borde del mundo con el cielo, que es
        # lo que evita ver el corte de la distancia de renderizado.
        # La niebla solo debe actuar en el ULTIMO tramo, para disimular el
        # corte de la distancia de renderizado. Con exponente 2.2 empezaba
        # a mitad de camino y dejaba todo el terreno lavado de gris: parecia
        # que se volaba dentro de una nube.
        fog = np.clip(1.0 - (d / far) ** 6.0, 0.0, 1.0)[:, None]
        if tod is not None:
            from .daynight import sky_column
            horizon = np.array(sky_column(tod, max(-ac_pos[2], 0.0), 8)[-1],
                               dtype=float)
        else:
            horizon = np.array([40.0, 50.0, 66.0])
        cols = base * shade * fog + horizon[None, :] * (1.0 - fog) * 0.7
        cols = np.clip(cols, 0, 255).astype(np.int16)

        # --- Proyeccion ---------------------------------------------------
        quads = self._faces[idx].reshape(-1, 3)
        pcam = r.to_camera(quads)
        z = pcam[:, 2].reshape(-1, 4)
        vis = (z > 0.4).all(axis=1)          # caras enteras delante
        if not vis.any():
            self.drawn = 0
            return
        pts = r.project(pcam).reshape(-1, 4, 2)[vis]
        cols = cols[vis]

        # Descarte por ventana, vectorizado
        xmin = pts[:, :, 0].min(axis=1); xmax = pts[:, :, 0].max(axis=1)
        ymin = pts[:, :, 1].min(axis=1); ymax = pts[:, :, 1].max(axis=1)
        keep = ((xmax > rect.left) & (xmin < rect.right)
                & (ymax > rect.top) & (ymin < rect.bottom)
                & ((xmax - xmin) > 1.5) & ((ymax - ymin) > 0.8))
        pts, cols = pts[keep], cols[keep]

        surf = r.surf
        draw = pygame.draw.polygon
        if wire:
            for k in range(len(pts)):
                draw(surf, cols[k], pts[k], 1)
        else:
            for k in range(len(pts)):
                draw(surf, cols[k], pts[k])
        self.drawn = len(pts)


def _band_colors(heights):
    """Color base por altura. Vectorizado."""
    i = np.searchsorted(_LIMITS, heights, side='left')
    i = np.clip(i, 0, len(_COLORS) - 1)
    return _COLORS[i]


def _hash01(I, J, salt=0):
    """Ruido determinista en [0,1) a partir de indices enteros."""
    I = np.asarray(I, dtype=np.int64)
    J = np.asarray(J, dtype=np.int64)
    h = (I * 374761393) ^ (J * 668265263) ^ np.int64(salt * 2246822519)
    h = (h ^ (h >> 13)) * 1274126177
    return ((h ^ (h >> 16)) & 0xFFFFFF) / 16777216.0


def texture(base, I, J, height, slope):
    """"Textura" procedural: variacion de color por bloque.

    No hay mapas de bits. La textura se calcula: cada bloque toma su color
    de banda y lo modula con tres senales, todas deterministas a partir de
    sus coordenadas enteras (asi el mismo bloque tiene siempre el mismo
    aspecto y no parpadea al moverse).

      1. GRANO   ruido por bloque, +-14 %. Rompe el color plano. Es lo que
                 convierte una mancha uniforme en algo que parece material.
      2. VETAS   ruido de mas baja frecuencia (indices divididos por 4),
                 que agrupa bloques vecinos en parches: claros de bosque,
                 vetas de roca, bancos de arena.
      3. PENDIENTE  donde el terreno cae fuerte no se sostiene la
                 vegetacion ni la nieve: aflora la roca. Es la regla que
                 usan de verdad los generadores de terreno, y es lo que
                 hace que una montana tenga paredes grises y cumbres
                 blancas en vez de estar pintada a franjas horizontales.
    """
    grain = 0.86 + 0.28 * _hash01(I, J, 11)
    veins = 0.90 + 0.20 * _hash01(I // 4, J // 4, 23)
    col = base * (grain * veins)[:, None]

    # Roca aflorando en las pendientes fuertes
    rock = np.array([126.0, 118.0, 110.0])
    f = np.clip((slope - 0.35) / 0.55, 0.0, 1.0)[:, None]
    col = col * (1.0 - f) + rock[None, :] * f * (0.85 + 0.3 * grain)[:, None]

    # Nieve: solo en cumbres Y en pendiente suave (en una pared no cuaja)
    snow = np.clip((height - 2900.0) / 900.0, 0.0, 1.0)
    snow = snow * np.clip(1.0 - (slope - 0.5) / 0.5, 0.0, 1.0)
    col = col * (1.0 - snow[:, None]) + \
        np.array([238.0, 243.0, 250.0])[None, :] * snow[:, None]
    return col
