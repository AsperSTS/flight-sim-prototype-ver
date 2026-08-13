"""
Vegetacion y estructuras del escenario.

Los pinos no se colocan a mano ni se guardan en una lista: se GENERAN a
partir de la posicion, con una funcion de hash determinista. Eso significa
que el bosque es infinito, ocupa cero memoria y siempre es el mismo arbol
en el mismo sitio, sin necesidad de sembrar el mundo entero al arrancar.

Es la misma idea que usa cualquier motor con vegetacion procedural: el
mundo no se almacena, se recalcula donde hace falta.
"""

import math

import numpy as np
import pygame

from ..core.vecmath import clamp

TRUNK = (58, 42, 30)
PINE = (26, 70, 38)
PINE_LIT = (44, 104, 54)
CARRIER = (86, 92, 100)
CARRIER_DECK = (52, 56, 62)
CARRIER_LINE = (206, 210, 216)


def _hash2(I, J, salt=0):
    """Ruido determinista en [0,1) a partir de coordenadas enteras.

    Escrito para arrays de numpy, no escalares. La version con
    `np.vectorize` costaba 47 ms por cuadro: `vectorize` NO vectoriza, es
    un bucle Python con otra cara. Con enteros de 64 bits y operaciones de
    array el mismo calculo son microsegundos.
    """
    I = np.asarray(I, dtype=np.int64)
    J = np.asarray(J, dtype=np.int64)
    h = (I * 73856093) ^ (J * 19349663) ^ np.int64(salt * 83492791)
    h = (h ^ (h >> 13)) * 1274126177
    return ((h ^ (h >> 16)) & 0xFFFFFF) / 16777216.0


class PineForest:
    """Bosque de pinos generado sobre la marcha alrededor del avion."""

    SPACING = 260.0          # separacion media entre arboles [m]
    MIN_ALT = 30.0           # no crecen en la playa
    MAX_ALT = 1500.0         # ni por encima del limite arboreo

    def __init__(self, terrain):
        self.terrain = terrain
        self.enabled = True
        # Alcance del bosque. Con 4 200 m salian ~1 600 pinos y 6 400
        # segmentos: 47 ms por cuadro solo en arboles. A 2 400 m son
        # ~300 pinos, se ven igual de densos y cuestan 3 ms.
        self.range = 2400.0
        self.max_trees = 420

    def draw(self, r, rect, ac_pos, tod=None):
        if not self.enabled:
            return
        alt = -ac_pos[2]
        # Desde muy alto un pino ocupa menos de un pixel: no vale la pena
        if alt > 3000.0:
            return
        rng = self.range * clamp(1.0 - alt / 3000.0, 0.15, 1.0)
        sp = self.SPACING
        i0 = int((ac_pos[0] - rng) // sp)
        i1 = int((ac_pos[0] + rng) // sp)
        j0 = int((ac_pos[1] - rng) // sp)
        j1 = int((ac_pos[1] + rng) // sp)
        if (i1 - i0) * (j1 - j0) > 3000:
            return

        # Muestreo en bloque de todas las alturas candidatas
        ii = np.arange(i0, i1 + 1)
        jj = np.arange(j0, j1 + 1)
        if len(ii) == 0 or len(jj) == 0:
            return
        II, JJ = np.meshgrid(ii, jj, indexing='ij')
        # Desorden pseudoaleatorio: sin el, el bosque seria una cuadricula
        ox = _hash2(II, JJ, 1) * sp * 0.8
        oy = _hash2(II, JJ, 2) * sp * 0.8
        NN = II * sp + ox
        EE = JJ * sp + oy
        HH = self.terrain.height_grid(NN, EE)
        dens = _hash2(II, JJ, 3)

        # Un pino existe si la altura es adecuada y el dado lo permite.
        # La densidad cae con la altitud: menos arboles cerca de la cumbre.
        band = ((HH > self.MIN_ALT) & (HH < self.MAX_ALT))
        prob = 0.85 * np.clip(1.0 - (HH - 300.0) / 1400.0, 0.15, 1.0)
        ok = band & (dens < prob)
        if not ok.any():
            return

        n = NN[ok]; e = EE[ok]; h = HH[ok]
        # Tope duro: si aun asi salen demasiados, se quedan los mas
        # cercanos. Un limite fijo hace que el coste sea PREDECIBLE, que en
        # tiempo real vale mas que dibujarlo todo.
        if len(n) > self.max_trees:
            d2 = (n - ac_pos[0]) ** 2 + (e - ac_pos[1]) ** 2
            keep = np.argpartition(d2, self.max_trees)[:self.max_trees]
            n, e, h = n[keep], e[keep], h[keep]
            II_ok, JJ_ok = II[ok][keep], JJ[ok][keep]
        else:
            II_ok, JJ_ok = II[ok], JJ[ok]
        sizes = 14.0 + 16.0 * _hash2(II_ok, JJ_ok, 4)

        # Cada pino: tronco + tres aristas de copa. 4 segmentos.
        base = np.stack([n, e, -h], axis=1)
        top = np.stack([n, e, -(h + sizes)], axis=1)
        verts = [base, top]
        rad = sizes * 0.30
        for k in range(3):
            a = 2 * math.pi * k / 3
            verts.append(np.stack([n + rad * math.cos(a),
                                   e + rad * math.sin(a),
                                   -(h + sizes * 0.30)], axis=1))
        V = np.concatenate(verts, axis=0)
        m = len(n)
        idx = np.arange(m)
        edges = [np.stack([idx, idx + m], axis=1)]          # tronco
        for k in range(3):
            edges.append(np.stack([idx + m, idx + m * (2 + k)], axis=1))
        E = np.concatenate(edges).astype(np.int32)

        col = PINE_LIT if (tod is None or tod.daylight() > 0.5) else PINE
        pcam = r.to_camera(V)
        r.draw_edges(pcam, E, col, 1, fade=rng * 1.4)


class Carrier:
    """Portaaviones. Cubierta, isla y marcas de aterrizaje."""

    def __init__(self, terrain):
        self.t = terrain

    def draw(self, r, tod=None):
        T = self.t
        L, W, D = T.CARRIER_LEN, T.CARRIER_HALF_W, T.CARRIER_DECK
        z = -D
        # Casco: cubierta + costados hasta la linea de flotacion
        deck = [(-60.0, -W, z), (L, -W, z), (L, W, z), (-60.0, W, z)]
        r.draw_polyline_world(deck, CARRIER_LINE, 2, closed=True)
        for sgn in (-1, 1):
            r.draw_polyline_world([(-60.0, sgn * W, z), (-60.0, sgn * W, 0.0),
                                   (L, sgn * W, 0.0), (L, sgn * W, z)],
                                  CARRIER, 1)
        r.draw_polyline_world([(L, -W, 0.0), (L + 30.0, 0.0, 0.0),
                               (L, W, 0.0)], CARRIER, 1)

        # Pista angulada 9 grados, como en un portaaviones real
        ang = math.radians(9.0)
        for off in (-9.0, 9.0):
            a = (-40.0, off, z - 0.2)
            b = (L - 40.0, off - (L - 40.0) * math.tan(ang), z - 0.2)
            r.draw_polyline_world([a, b], CARRIER_LINE, 1)
        # Cables de frenado
        for x in (70.0, 88.0, 106.0, 124.0):
            y = -x * math.tan(ang)
            r.draw_polyline_world([(x, y - 16.0, z - 0.2),
                                   (x, y + 16.0, z - 0.2)], CARRIER_LINE, 1)
        # Isla, a estribor
        ix, iy = 150.0, W - 12.0
        for dz in (0.0, -14.0):
            r.draw_polyline_world([(ix, iy - 8, z + dz), (ix + 46, iy - 8, z + dz),
                                   (ix + 46, iy + 8, z + dz), (ix, iy + 8, z + dz)],
                                  CARRIER, 1, closed=True)
        for cx, cy in ((ix, iy - 8), (ix + 46, iy - 8), (ix + 46, iy + 8), (ix, iy + 8)):
            r.draw_polyline_world([(cx, cy, z), (cx, cy, z - 14.0)], CARRIER, 1)
        r.draw_polyline_world([(ix + 20, iy, z - 14.0), (ix + 20, iy, z - 30.0)],
                              CARRIER, 1)
