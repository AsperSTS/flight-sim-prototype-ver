"""
Malla alambrica del Su-57.

Dimensiones reales del aparato: 20,1 m de largo, 14,1 m de envergadura.
El origen esta en el centro de gravedad; el morro queda en x = +9,9 m.

Depurar geometria en perspectiva es imposible. Para calibrarla se usan
vistas ortogonales (planta, perfil, frontal) sobre una rejilla metrica:
ver docs/vol-11-render-3d.md.
"""

import math
import numpy as np

from ..view.geometry import Mesh, _ring


# Estaciones del fuselaje: (x, semianchura, z_superior(neg), z_inferior(pos)).
# El Su-57 es muy plano y ancho en el centro (fuselaje sustentador) y se
# estrecha en cola dejando entre los dos motores el "aguijon" caracteristico.
_STATIONS = [
    (9.90, 0.05, -0.04, 0.04),     # punta del morro
    (8.90, 0.34, -0.28, 0.24),
    (7.60, 0.70, -0.54, 0.46),
    (6.20, 1.06, -0.82, 0.62),
    (4.60, 1.44, -0.92, 0.78),
    (2.80, 1.76, -0.90, 0.94),
    (1.00, 1.98, -0.78, 1.04),
    (-1.00, 2.06, -0.72, 1.04),    # seccion maxima
    (-3.20, 2.06, -0.72, 1.00),
    (-5.40, 1.98, -0.70, 0.92),
    (-7.60, 1.86, -0.64, 0.80),
    (-9.60, 1.74, -0.56, 0.70),
    (-11.00, 1.62, -0.48, 0.60),   # plano de las toberas
]


def build_su57() -> Mesh:
    m = Mesh()

    # ---------------- Fuselaje ---------------------------------------------
    rings = []
    for (x, w, zt, zb) in _STATIONS:
        r = m.add('fuselage', _ring(x, w, zt, zb), closed=True)
        rings.append(r)
    for a, b in zip(rings, rings[1:]):
        m.link_rings('fuselage', a, b)

    # Aristas longitudinales marcadas (chines): la linea que da la firma radar
    chine_r = [(x, w * 1.02, (zt + zb) * 0.5) for (x, w, zt, zb) in _STATIONS]
    chine_l = [(x, -w * 1.02, (zt + zb) * 0.5) for (x, w, zt, zb) in _STATIONS]
    m.add('detail', chine_r)
    m.add('detail', chine_l)

    # ---------------- Cabina ------------------------------------------------
    canopy = []
    for i in range(9):
        t = i / 8.0
        x = 7.1 - 4.1 * t
        h = 0.72 * math.sin(math.pi * min(1.0, t * 1.05 + 0.05))
        canopy.append((x, 0.0, -0.92 - h))
    top = m.add('canopy', canopy)
    for side in (1, -1):
        pts = []
        for i in range(9):
            t = i / 8.0
            x = 7.1 - 4.1 * t
            wdt = 0.62 * math.sin(math.pi * min(1.0, t * 1.05 + 0.08))
            pts.append((x, side * wdt, -0.86 - 0.30 * math.sin(math.pi * t)))
        s = m.add('canopy', pts)
        for a, b in zip(top, s):
            m.link('canopy', a, b)

    # ---------------- Extensiones de raiz (LERX) ----------------------------
    # Generan el vortice que sostiene la sustentacion a alfa alta.
    for side in (1, -1):
        pts = []
        for i in range(7):
            t = i / 6.0
            x = 6.9 - 4.3 * t
            y = side * (0.72 + 1.32 * t ** 1.6)
            pts.append((x, y, -0.10))
        pts.append((2.60, side * 2.06, -0.12))   # empalma con la raiz del ala
        m.add('lerx', pts)

    # ---------------- Alas --------------------------------------------------
    # Trapecio con 48 grados de flecha en el borde de ataque
    for side in (1, -1):
        root_le = (2.60, side * 2.06, -0.12)
        root_te = (-6.30, side * 2.06, -0.04)
        tip_le = (-3.10, side * 7.05, -0.34)
        tip_te = (-5.00, side * 7.05, -0.32)
        outline = m.add('wing', [root_le, tip_le, tip_te, root_te], closed=True)
        # Nervios interiores: dan sensacion de superficie sin usar texturas
        for k in (0.25, 0.5, 0.75):
            le = tuple(np.array(root_le) + (np.array(tip_le) - np.array(root_le)) * k)
            te = tuple(np.array(root_te) + (np.array(tip_te) - np.array(root_te)) * k)
            m.add('wing', [le, te])
        # Linea de charnela de los elevones (superficies de mando)
        hl = tuple(np.array(root_le) + (np.array(root_te) - np.array(root_le)) * 0.75)
        ht = tuple(np.array(tip_le) + (np.array(tip_te) - np.array(tip_le)) * 0.72)
        m.add('detail', [hl, ht])

    # ---------------- Estabilizadores horizontales todo-moviles -------------
    # No tienen charnela: la superficie entera gira. Por eso el avion
    # conserva control en cabeceo a angulos de ataque muy altos.
    for side in (1, -1):
        pts = [(-6.40, side * 2.10, 0.06), (-8.60, side * 5.15, -0.06),
               (-10.30, side * 5.15, -0.04), (-9.80, side * 2.10, 0.08)]
        m.add('stab', pts, closed=True)
        m.add('stab', [(-7.20, side * 2.10, 0.06), (-9.10, side * 5.15, -0.05)])

    # ---------------- Derivas verticales inclinadas 26 grados ---------------
    # La inclinacion desvia el eco radar lejos del emisor y ademas convierte
    # parte del timon en mando de cabeceo: por eso son todo-moviles tambien.
    cant = math.radians(26.0)
    for side in (1, -1):
        by, bz = 2.20, -0.62
        hgt = 2.55
        ty = by + hgt * math.sin(cant)
        tz = bz - hgt * math.cos(cant)
        pts = [(-5.60, side * by, bz), (-6.95, side * ty, tz),
               (-9.30, side * ty, tz), (-9.60, side * by, bz)]
        m.add('vtail', pts, closed=True)
        # Linea de charnela del timon
        m.add('detail', [(-8.70, side * by, bz), (-8.55, side * ty, tz)])

    # ---------------- Aguijon de cola entre motores -------------------------
    # Alberga los sensores de retrovision. Es la firma visual del Su-57.
    m.add('detail', [(-9.20, 0.0, 0.10), (-12.30, 0.0, 0.14)])
    for th in range(0, 360, 60):
        a, b = math.radians(th), math.radians(th + 60)
        m.add('detail', [(-12.30, 0.22 * math.cos(a), 0.14 + 0.22 * math.sin(a)),
                         (-12.30, 0.22 * math.cos(b), 0.14 + 0.22 * math.sin(b))])

    # ---------------- Toberas vectoriales -----------------------------------
    for side in (1, -1):
        prev_ring = None
        for xn, rad in ((-10.60, 0.62), (-11.55, 0.54)):
            ring = []
            for i in range(10):
                th = 2 * math.pi * i / 10
                ring.append((xn, side * 1.32 + rad * math.cos(th),
                             0.14 + rad * math.sin(th)))
            idx = m.add('nozzle', ring, closed=True)
            if prev_ring is not None:
                m.link_rings('nozzle', prev_ring, idx)
            prev_ring = idx

    # ---------------- Tomas de aire ----------------------------------------
    for side in (1, -1):
        m.add('intake', [(3.90, side * 1.50, 0.34), (4.25, side * 2.40, 0.28),
                         (2.55, side * 2.50, 0.88), (2.30, side * 1.60, 0.94)],
              closed=True)

    # ---------------- Tubo de pitot -----------------------------------------
    m.add('detail', [(9.90, 0.0, 0.0), (11.45, 0.0, -0.02)])

    return m.finalize()


def build_gear() -> Mesh:
    """Tren de aterrizaje: se dibuja solo cuando esta extendido."""
    m = Mesh()
    # Pata de morro
    m.add('gear', [(4.60, 0.0, 0.55), (4.60, 0.0, 2.05)])
    for i in range(8):
        th0 = 2 * math.pi * i / 8
        th1 = 2 * math.pi * (i + 1) / 8
        m.add('gear', [(4.60 + 0.34 * math.cos(th0), 0.0, 1.75 + 0.34 * math.sin(th0)),
                       (4.60 + 0.34 * math.cos(th1), 0.0, 1.75 + 0.34 * math.sin(th1))])
    # Patas principales
    for side in (1, -1):
        m.add('gear', [(-1.40, side * 1.20, 0.75), (-1.40, side * 2.30, 2.05)])
        for i in range(8):
            th0 = 2 * math.pi * i / 8
            th1 = 2 * math.pi * (i + 1) / 8
            m.add('gear', [(-1.40 + 0.42 * math.cos(th0), side * 2.30, 1.68 + 0.42 * math.sin(th0)),
                           (-1.40 + 0.42 * math.cos(th1), side * 2.30, 1.68 + 0.42 * math.sin(th1))])
    return m.finalize()


