"""
Radar circular de situacion, al estilo del minimapa de un GTA.

Convenio: el radar rota con el avion, de modo que ARRIBA es siempre "hacia
donde apunto". Es lo que hace util un minimapa: no tienes que traducir
mentalmente entre el mapa y lo que ves. La aguja de norte gira para que no
pierdas la referencia absoluta.

Preparado para lo que viene: `Contact` es generico y ya distingue amigo,
enemigo, neutral y punto de referencia. Cuando existan IA y misiles, solo
hay que empujar contactos a la lista.
"""

import math
from dataclasses import dataclass

import numpy as np
import pygame

from ..core.vecmath import clamp
from .theme import (AMBER, BONE, CYAN, INK, PHOS, PHOS_DIM, PHOS_LOW,
                    PHOS_MID, RED, STEEL, VOID)

# Escalas seleccionables [m de radio]
SCALES = (1500.0, 4000.0, 12000.0, 40000.0)


@dataclass
class Contact:
    """Cualquier cosa que deba aparecer en el radar."""
    north: float
    east: float
    altitude: float = 0.0
    kind: str = "waypoint"       # friend | hostile | neutral | waypoint | ground
    label: str = ""
    heading: float = 0.0         # rad, para dibujar el rumbo de aeronaves


KIND_COLOR = {
    "friend": CYAN,
    "hostile": RED,
    "neutral": AMBER,
    "waypoint": PHOS_MID,
    "ground": STEEL,
}


class Radar:
    def __init__(self, radius=92):
        self.radius = radius
        self.scale_idx = 1
        self.contacts = []           # se rellena desde fuera cada cuadro

    # ------------------------------------------------------------------
    @property
    def range_m(self) -> float:
        return SCALES[self.scale_idx]

    def cycle_scale(self, delta=1):
        self.scale_idx = (self.scale_idx + delta) % len(SCALES)

    # ------------------------------------------------------------------
    def draw(self, s, rect, tel, pos_ned, terrain, contacts=None):
        R = self.radius
        cx = rect.left + R + 22
        cy = rect.bottom - R - 58
        rng = self.range_m
        k = R / rng                      # pixeles por metro
        psi = tel.yaw                    # el radar gira con el avion

        # --- Fondo y marco -------------------------------------------------
        pygame.draw.circle(s, VOID, (cx, cy), R)
        self._terrain_ring(s, cx, cy, R, k, pos_ned, psi, terrain)
        pygame.draw.circle(s, PHOS_LOW, (cx, cy), int(R * 0.33), 1)
        pygame.draw.circle(s, PHOS_LOW, (cx, cy), int(R * 0.66), 1)
        pygame.draw.circle(s, PHOS_DIM, (cx, cy), R, 2)

        # Retorno del recorte previo (el terreno usa clip circular)
        self._runway(s, cx, cy, R, k, pos_ned, psi, terrain)

        if contacts is not None:
            self.contacts = contacts
        self._contacts(s, cx, cy, R, k, pos_ned, psi)

        # --- Avion propio, siempre en el centro y apuntando arriba ---------
        pygame.draw.polygon(s, BONE, [(cx, cy - 9), (cx - 6, cy + 7),
                                      (cx, cy + 3), (cx + 6, cy + 7)])

        # --- Vector velocidad sobre el suelo -------------------------------
        v = tel.v_ned
        vh = math.hypot(v[0], v[1])
        if vh > 4.0:
            # Direccion de la traza, rotada al marco del radar
            trk = math.atan2(v[1], v[0]) - psi
            L = clamp(vh * 12.0 * k, 12.0, R * 0.8)
            pygame.draw.line(s, PHOS, (cx, cy),
                             (cx + L * math.sin(trk), cy - L * math.cos(trk)), 2)

        self._compass(s, cx, cy, R, psi)
        self._readout(s, cx, cy, R, tel, rng)

    # ------------------------------------------------------------------
    def _terrain_ring(self, s, cx, cy, R, k, pos, psi, terrain):
        """Relieve dentro del radar: rejilla coloreada por altura.

        Se muestrea el terreno en una rejilla polar sencilla y se pintan
        celdas. Es informacion util (montanas = peligro) y da la sensacion
        de mapa sin necesitar un mapa.
        """
        from .sky import band_color, terrain_band_colors
        N = 15
        step = (2.0 * self.range_m) / N
        cell = max(2, int(R * 2 / N))
        # Rejilla alineada al MUNDO, girada al dibujar: asi el relieve no
        # "resbala" cuando el avion gira.
        offs = (np.arange(N) - (N - 1) / 2.0) * step
        gn, ge = np.meshgrid(pos[0] + offs, pos[1] + offs, indexing='ij')
        hh = terrain.height_grid(gn, ge)
        bands = terrain_band_colors(hh)
        c, sn = math.cos(-psi), math.sin(-psi)
        for i in range(N):
            for j in range(N):
                dn = gn[i, j] - pos[0]
                de = ge[i, j] - pos[1]
                # Rotar al marco del radar (arriba = morro)
                x = de * c - dn * sn
                y = de * sn + dn * c
                px, py = cx + x * k, cy - y * k
                if (px - cx) ** 2 + (py - cy) ** 2 > (R - 3) ** 2:
                    continue
                col = band_color(int(bands[i, j]))
                pygame.draw.rect(s, [v // 3 for v in col],
                                 (px - cell // 2, py - cell // 2, cell, cell))

    # ------------------------------------------------------------------
    def _runway(self, s, cx, cy, R, k, pos, psi, terrain):
        """La pista, a escala y en su sitio."""
        L, W = terrain.RUNWAY_LEN, terrain.RUNWAY_HALF_W
        corners = [(-200.0, -W), (L, -W), (L, W), (-200.0, W)]
        pts = []
        for (n, e) in corners:
            p = self._to_radar(n, e, pos, psi, k, cx, cy)
            pts.append(p)
        # Se dibuja aunque salga del circulo: pygame recorta al clip
        clip = s.get_clip()
        s.set_clip(pygame.Rect(cx - R, cy - R, 2 * R, 2 * R))
        if max(abs(p[0] - cx) for p in pts) < R * 4:
            pygame.draw.polygon(s, PHOS_MID, pts, 1)
        s.set_clip(clip)

    def _to_radar(self, n, e, pos, psi, k, cx, cy):
        dn, de = n - pos[0], e - pos[1]
        c, sn = math.cos(-psi), math.sin(-psi)
        x = de * c - dn * sn
        y = de * sn + dn * c
        return (cx + x * k, cy - y * k)

    # ------------------------------------------------------------------
    def _contacts(self, s, cx, cy, R, k, pos, psi):
        for ct in self.contacts:
            px, py = self._to_radar(ct.north, ct.east, pos, psi, k, cx, cy)
            d = math.hypot(px - cx, py - cy)
            col = KIND_COLOR.get(ct.kind, PHOS)
            if d > R - 6:
                # Fuera de alcance: se ancla al borde, mas pequeno. Que un
                # contacto desaparezca sin avisar es peor que aproximarlo.
                if d < 1e-6:
                    continue
                f = (R - 6) / d
                px, py = cx + (px - cx) * f, cy + (py - cy) * f
                pygame.draw.circle(s, [v // 2 for v in col], (int(px), int(py)), 2)
                continue
            if ct.kind in ("friend", "hostile", "neutral"):
                pygame.draw.circle(s, col, (int(px), int(py)), 4, 1)
                hd = ct.heading - psi
                pygame.draw.line(s, col, (px, py),
                                 (px + 8 * math.sin(hd), py - 8 * math.cos(hd)), 1)
            else:
                pygame.draw.rect(s, col, (int(px) - 2, int(py) - 2, 4, 4), 1)

    # ------------------------------------------------------------------
    def _compass(self, s, cx, cy, R, psi):
        """Aguja de norte + marcas cardinales girando con el rumbo."""
        for ang, lbl in ((0, "N"), (90, "E"), (180, "S"), (270, "O")):
            a = math.radians(ang) - psi
            x = cx + (R - 12) * math.sin(a)
            y = cy - (R - 12) * math.cos(a)
            col = RED if lbl == "N" else PHOS_DIM
            f = pygame.font.get_default_font()
            surf = _tiny().render(lbl, True, col)
            s.blit(surf, (x - surf.get_width() / 2, y - surf.get_height() / 2))
        # Marca fija de proa, arriba
        pygame.draw.polygon(s, BONE, [(cx, cy - R - 1), (cx - 5, cy - R - 10),
                                      (cx + 5, cy - R - 10)])

    # ------------------------------------------------------------------
    def _readout(self, s, cx, cy, R, tel, rng):
        f = _tiny()
        txt = f"{rng/1000:.1f} KM"
        surf = f.render(txt, True, PHOS_MID)
        s.blit(surf, (cx - surf.get_width() / 2, cy + R + 6))
        hdg = (math.degrees(tel.yaw) + 360) % 360
        h = f.render(f"{hdg:03.0f}", True, VOID)
        pygame.draw.rect(s, PHOS, (cx - h.get_width() // 2 - 5, cy - R - 26,
                                   h.get_width() + 10, 14))
        s.blit(h, (cx - h.get_width() // 2, cy - R - 25))


_TINY = None


def _tiny():
    global _TINY
    if _TINY is None:
        from .theme import font
        _TINY = font(10)
    return _TINY


# ---------------------------------------------------------------------------
def world_contacts(terrain):
    """Contactos fijos del escenario. Punto de enganche para la IA futura."""
    out = [Contact(0.0, 0.0, 0.0, "waypoint", "PISTA")]
    for (n, e) in ((1500.0, 900.0), (-900.0, -1200.0), (2600.0, -1800.0),
                   (-2400.0, 1600.0), (4200.0, 2400.0), (-5200.0, -3400.0)):
        out.append(Contact(n, e, terrain.height(n, e), "ground", "TORRE"))
    return out
