"""
Infraestructura generica de mallas alambricas.

Aqui NO vive ningun avion concreto: solo el contenedor de vertices y
aristas, las primitivas de seccion y el volcado a listas de dibujo. La
malla de cada aparato vive junto a su fisica, en `su57.vehicles`.

Todo son lineas: nada de texturas. Cada grupo estructural lleva su propio
color para que se distinga en vuelo (ala, deriva, estabilizador, tobera...).
Ejes cuerpo: x hacia el morro, y hacia el ala derecha, z hacia la panza.
"""

import math
import numpy as np

# La paleta vive en theme.py: la malla y el panel deben usar exactamente los
# mismos colores para poder cruzar mundo 3D y leyenda de un vistazo.
from .theme import PART_COLORS


class Mesh:
    """Conjunto de vertices y aristas agrupadas por color."""

    def __init__(self):
        self._verts = []
        self.groups = {}     # nombre -> lista de pares de indices

    def add(self, group, points, closed=False, strip=True):
        """Anade una polilinea y devuelve los indices de sus vertices."""
        base = len(self._verts)
        self._verts.extend([np.asarray(p, dtype=float) for p in points])
        idx = list(range(base, base + len(points)))
        edges = self.groups.setdefault(group, [])
        if strip:
            for a, b in zip(idx, idx[1:]):
                edges.append((a, b))
            if closed and len(idx) > 2:
                edges.append((idx[-1], idx[0]))
        return idx

    def link(self, group, ia, ib):
        self.groups.setdefault(group, []).append((ia, ib))

    def link_rings(self, group, ring_a, ring_b):
        """Une dos secciones transversales (longitudinales del fuselaje)."""
        for a, b in zip(ring_a, ring_b):
            self.link(group, a, b)

    def finalize(self):
        self.vertices = np.array(self._verts, dtype=np.float32)
        return self


def _ring(x, half_w, z_top, z_bot, n=8):
    """Seccion transversal facetada del fuselaje (perfil furtivo, angulos vivos)."""
    pts = []
    for i in range(n):
        th = 2.0 * math.pi * i / n
        c, s = math.cos(th), math.sin(th)
        # Superelipse (exponente < 1): achata los lados y marca las aristas,
        # que es justo la geometria facetada de un avion furtivo.
        y = half_w * math.copysign(abs(c) ** 0.72, c)
        # s > 0 recorre la mitad superior (z_top es negativa: arriba)
        z = (z_top if s > 0 else z_bot) * (abs(s) ** 0.85)
        pts.append((x, y, z))
    return pts


def flat_edges(mesh: Mesh):
    """Convierte los grupos en (array_de_indices, color) para dibujar rapido."""
    out = []
    for name, edges in mesh.groups.items():
        if not edges:
            continue
        arr = np.array(edges, dtype=np.int32)
        out.append((arr, PART_COLORS.get(name, (180, 180, 180)), name))
    return out
