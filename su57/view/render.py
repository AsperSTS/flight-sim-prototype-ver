"""
Motor de render alambrico: proyeccion perspectiva, recorte y dibujo de lineas.

No hay texturas ni relleno: todo el mundo se describe con segmentos de recta
coloreados. Lo caro (transformar miles de vertices) se hace con numpy en
bloque; solo el trazado final pasa por pygame.
"""

import math
import numpy as np
import pygame

from .sky import band_color, band_count, terrain_band_colors
from .theme import RUNWAY, STRUCTURE, TERRAIN
from ..core.vecmath import clamp, quat_from_euler, quat_to_dcm

NEAR = 0.35          # plano de recorte cercano [m]


# ===========================================================================
class Camera:
    """Camara con tres modos: cabina, persecucion y orbita libre."""

    COCKPIT, CHASE, ORBIT, FLYBY = 0, 1, 2, 3
    NAMES = ("CABINA", "PERSECUCION", "ORBITA", "PASADA")

    def __init__(self):
        self.mode = self.CHASE
        self.pos = np.zeros(3)
        self.dcm = np.eye(3)
        self.fov = math.radians(65.0)
        # Mirilla / vista libre controlada con el trackpad
        self.look_yaw = 0.0
        self.look_pitch = 0.0
        self.orbit_yaw = math.radians(150.0)
        self.orbit_pitch = math.radians(-18.0)
        self.orbit_dist = 58.0
        self.chase_dist = 54.0
        self._smooth_pos = np.zeros(3)
        self._init = False
        self.eye_offset = np.array([5.35, 0.0, -0.72])   # ojo del piloto

    def cycle(self):
        self.mode = (self.mode + 1) % 4

    def mouse_look(self, dx, dy):
        s = 0.0032
        self.look_yaw = clamp(self.look_yaw + dx * s, -2.7, 2.7)
        self.look_pitch = clamp(self.look_pitch + dy * s, -1.35, 1.45)
        self.orbit_yaw += dx * s
        self.orbit_pitch = clamp(self.orbit_pitch + dy * s, -1.45, 1.45)

    def center_look(self):
        self.look_yaw = 0.0
        self.look_pitch = 0.0

    def zoom(self, delta):
        self.orbit_dist = clamp(self.orbit_dist * (1.0 - delta * 0.12), 12.0, 400.0)
        self.chase_dist = clamp(self.chase_dist * (1.0 - delta * 0.12), 12.0, 250.0)

    def update(self, dt, ac_pos, ac_quat, vel_ned):
        C = quat_to_dcm(ac_quat)      # NED -> cuerpo
        Ct = C.T
        if not self._init:
            self._smooth_pos = ac_pos.copy()
            self._init = True

        if self.mode == self.COCKPIT:
            self.pos = ac_pos + Ct @ self.eye_offset
            # La mirilla se mueve respecto al avion: el piloto gira la cabeza
            look = quat_from_euler(0.0, self.look_pitch, self.look_yaw)
            self.dcm = quat_to_dcm(look) @ C

        elif self.mode == self.CHASE:
            # Camara detras del avion, suavizada para que no vibre
            offset = Ct @ np.array([-self.chase_dist, 0.0, -self.chase_dist * 0.17])
            target = ac_pos + offset
            k = 1.0 - math.exp(-dt * 6.0)
            self._smooth_pos += (target - self._smooth_pos) * k
            self.pos = self._smooth_pos.copy()
            self.dcm = self._look_at(ac_pos - self.pos, Ct @ np.array([0.0, 0.0, -1.0]))

        elif self.mode == self.ORBIT:
            cy, sy = math.cos(self.orbit_yaw), math.sin(self.orbit_yaw)
            cp, sp = math.cos(self.orbit_pitch), math.sin(self.orbit_pitch)
            off = np.array([cy * cp, sy * cp, sp]) * self.orbit_dist
            self.pos = ac_pos - off
            self.dcm = self._look_at(ac_pos - self.pos, np.array([0.0, 0.0, -1.0]))

        else:   # FLYBY: camara fija en el suelo que sigue al avion
            if not hasattr(self, '_flyby') or np.linalg.norm(ac_pos - self._flyby) > 1400.0:
                fwd = vel_ned / max(np.linalg.norm(vel_ned), 1.0)
                self._flyby = ac_pos + fwd * 700.0 + np.array([0.0, 220.0, 40.0])
            self.pos = self._flyby.copy()
            self.dcm = self._look_at(ac_pos - self.pos, np.array([0.0, 0.0, -1.0]))

    @staticmethod
    def _look_at(fwd_ned, up_hint):
        f = fwd_ned / max(np.linalg.norm(fwd_ned), 1e-6)
        up = up_hint / max(np.linalg.norm(up_hint), 1e-6)
        if abs(float(f @ up)) > 0.985:
            up = np.array([0.0, 0.0, -1.0]) if abs(f[2]) < 0.9 else np.array([1.0, 0.0, 0.0])
        right = np.cross(f, up)
        right /= max(np.linalg.norm(right), 1e-6)
        true_up = np.cross(right, f)
        # Filas: eje x del cuerpo (adelante), y (derecha), z (abajo)
        return np.array([f, right, -true_up])


# ===========================================================================
class Renderer:
    def __init__(self, surface):
        self.surf = surface
        self.resize(surface.get_width(), surface.get_height())
        self.view_rect = pygame.Rect(0, 0, self.w, self.h)

    def resize(self, w, h):
        self.w, self.h = w, h
        self.cx, self.cy = w * 0.5, h * 0.5

    def set_viewport(self, x, y, w, h):
        """La escena 3D ocupa solo la parte derecha: la izquierda es la leyenda."""
        self.view_rect = pygame.Rect(x, y, w, h)
        self.cx = x + w * 0.5
        self.cy = y + h * 0.5
        self.vw, self.vh = w, h

    def begin(self, camera: Camera):
        self.cam = camera
        C = camera.dcm                      # filas: adelante, derecha, abajo
        # Matriz mundo(NED) -> camara(x derecha, y arriba, z adelante)
        self.M = np.array([C[1], -C[2], C[0]])
        self.focal = (self.vw * 0.5) / math.tan(camera.fov * 0.5)
        self.origin = camera.pos

    # ------------------------------------------------------------------
    def to_camera(self, pts_ned: np.ndarray) -> np.ndarray:
        """Transforma puntos del mundo al espacio de camara (Nx3)."""
        return (pts_ned - self.origin) @ self.M.T

    def project(self, pcam: np.ndarray) -> np.ndarray:
        """Proyeccion perspectiva a pixeles. Asume z > 0."""
        z = np.maximum(pcam[:, 2], 1e-4)
        sx = self.cx + self.focal * pcam[:, 0] / z
        sy = self.cy - self.focal * pcam[:, 1] / z
        return np.stack([sx, sy], axis=1)

    # ------------------------------------------------------------------
    def draw_edges(self, pcam: np.ndarray, edges: np.ndarray, color,
                   width=1, fade=None):
        """Dibuja aristas recortando contra el plano cercano.

        El recorte es imprescindible: un vertice detras de la camara se
        proyecta invertido y produce lineas que cruzan toda la pantalla.
        """
        if len(edges) == 0:
            return
        a = pcam[edges[:, 0]]
        b = pcam[edges[:, 1]]
        za, zb = a[:, 2], b[:, 2]
        keep = (za > NEAR) | (zb > NEAR)
        if not keep.any():
            return
        a, b, za, zb = a[keep], b[keep], za[keep], zb[keep]

        # Interpola los extremos que quedan detras del plano cercano
        need_a = za <= NEAR
        if need_a.any():
            t = (NEAR - za[need_a]) / (zb[need_a] - za[need_a])
            a[need_a] = a[need_a] + (b[need_a] - a[need_a]) * t[:, None]
        need_b = zb <= NEAR
        if need_b.any():
            t = (NEAR - zb[need_b]) / (za[need_b] - zb[need_b])
            b[need_b] = b[need_b] + (a[need_b] - b[need_b]) * t[:, None]

        pa = self.project(a)
        pb = self.project(b)

        # Descarta lo que queda claramente fuera de la ventana
        r = self.view_rect
        inside = ~(((pa[:, 0] < r.left) & (pb[:, 0] < r.left)) |
                   ((pa[:, 0] > r.right) & (pb[:, 0] > r.right)) |
                   ((pa[:, 1] < r.top) & (pb[:, 1] < r.top)) |
                   ((pa[:, 1] > r.bottom) & (pb[:, 1] > r.bottom)))
        pa, pb = pa[inside], pb[inside]
        if len(pa) == 0:
            return

        surf = self.surf
        draw = pygame.draw.line
        if fade is None:
            col = color
            for i in range(len(pa)):
                draw(surf, col, pa[i], pb[i], width)
        else:
            # Atenuacion por distancia: da profundidad sin sombreado
            zmid = (a[:, 2] + b[:, 2])[inside] * 0.5
            f = np.clip(1.0 - zmid / fade, 0.10, 1.0)
            for i in range(len(pa)):
                k = f[i]
                col = (int(color[0] * k), int(color[1] * k), int(color[2] * k))
                draw(surf, col, pa[i], pb[i], width)

    # ------------------------------------------------------------------
    def draw_polyline_world(self, pts_ned, color, width=1, closed=False):
        pcam = self.to_camera(np.asarray(pts_ned, dtype=float))
        n = len(pcam)
        e = [(i, i + 1) for i in range(n - 1)]
        if closed and n > 2:
            e.append((n - 1, 0))
        self.draw_edges(pcam, np.array(e, dtype=np.int32), color, width)

    def world_to_screen(self, p_ned):
        """Devuelve (x, y, visible) para un unico punto del mundo."""
        pc = (np.asarray(p_ned, dtype=float) - self.origin) @ self.M.T
        if pc[2] <= NEAR:
            return 0.0, 0.0, False
        return (self.cx + self.focal * pc[0] / pc[2],
                self.cy - self.focal * pc[1] / pc[2], True)


# ===========================================================================
class WorldRenderer:
    """Genera y dibuja el terreno, la pista y las referencias del mundo."""

    GRID_N = 34                 # celdas por lado de la malla de terreno

    def __init__(self, terrain):
        self.terrain = terrain
        self._cache_key = None
        self._verts = None
        self._edges = None
        self._bands = []

    def build_grid(self, center_n, center_e, altitude):
        """Malla adaptativa: se agranda con la altura para no gastar lineas.

        A 10 km de altura no tiene sentido dibujar celdas de 100 m: se
        veria una sopa de pixeles y costaria carisimo. El espaciado crece
        con la altitud y la malla se ancla a multiplos del propio espaciado
        para que no 'nade' bajo el avion.
        """
        step = clamp(120.0 * (1.0 + altitude / 900.0), 120.0, 5000.0)
        step = 2.0 ** round(math.log2(step / 120.0)) * 120.0
        cn = round(center_n / step) * step
        ce = round(center_e / step) * step
        key = (cn, ce, step)
        if key == self._cache_key:
            return self._verts, self._edges

        n = self.GRID_N
        half = n * step * 0.5
        ns = np.linspace(cn - half, cn + half, n + 1)
        es = np.linspace(ce - half, ce + half, n + 1)
        NN, EE = np.meshgrid(ns, es, indexing='ij')
        HH = self.terrain.height_grid(NN, EE)
        verts = np.stack([NN.ravel(), EE.ravel(), -HH.ravel()], axis=1)

        idx = np.arange((n + 1) * (n + 1)).reshape(n + 1, n + 1)
        e1 = np.stack([idx[:, :-1].ravel(), idx[:, 1:].ravel()], axis=1)
        e2 = np.stack([idx[:-1, :].ravel(), idx[1:, :].ravel()], axis=1)
        edges = np.concatenate([e1, e2]).astype(np.int32)

        # "Textura" del suelo: cada arista se colorea segun la altura media
        # de sus dos extremos. No es decoracion, es informacion: se ve donde
        # estan las montanas sin necesidad de sombreado ni de caras rellenas.
        hh = HH.ravel()
        emid = (hh[edges[:, 0]] + hh[edges[:, 1]]) * 0.5
        bands = terrain_band_colors(emid)
        self._bands = [edges[bands == b] for b in range(band_count())]

        self._cache_key = key
        self._verts, self._edges = verts, edges
        return verts, edges

    def draw(self, r: Renderer, ac_pos, altitude):
        verts, edges = self.build_grid(ac_pos[0], ac_pos[1], max(altitude, 0.0))
        pcam = r.to_camera(verts)
        fade = clamp(4000.0 + altitude * 4.0, 4000.0, 90000.0)
        for b, sub in enumerate(self._bands):
            if len(sub):
                r.draw_edges(pcam, sub, band_color(b), 1, fade=fade)

        # --- Pista ---------------------------------------------------------
        t = self.terrain
        L, W = t.RUNWAY_LEN, t.RUNWAY_HALF_W
        h = t.height(0.0, 0.0) + 0.15
        rw = [(-200.0, -W, -h), (L, -W, -h), (L, W, -h), (-200.0, W, -h)]
        r.draw_polyline_world(rw, RUNWAY, 2, closed=True)
        # Eje de pista a trazos: da referencia de deriva en el aterrizaje
        x = -150.0
        while x < L:
            r.draw_polyline_world([(x, 0.0, -h), (x + 45.0, 0.0, -h)], RUNWAY, 1)
            x += 90.0
        # Umbral en barras
        for k in range(-3, 4):
            r.draw_polyline_world([(0.0, k * 7.0, -h), (60.0, k * 7.0, -h)], RUNWAY, 1)
        # Marcas laterales cada 500 m: sirven para medir la carrera de despegue
        for d in range(500, int(L), 500):
            for sgn in (-1, 1):
                r.draw_polyline_world([(d, sgn * W, -h), (d, sgn * (W + 18), -h)],
                                      STRUCTURE, 1)

        # --- Torres de referencia: dan escala y sensacion de velocidad -----
        for (tn, te) in ((1500.0, 900.0), (-900.0, -1200.0), (2600.0, -1800.0),
                         (-2400.0, 1600.0), (4200.0, 2400.0), (-5200.0, -3400.0)):
            gh = t.height(tn, te)
            top = -gh - 90.0
            r.draw_polyline_world([(tn, te, -gh), (tn, te, top)], STRUCTURE, 1)
            r.draw_polyline_world([(tn - 22, te - 22, top), (tn + 22, te - 22, top),
                                   (tn + 22, te + 22, top), (tn - 22, te + 22, top)],
                                  STRUCTURE, 1, closed=True)


# ===========================================================================
class AircraftRenderer:
    """Dibuja la malla del avion y sus vectores de fuerza."""

    def __init__(self, mesh, gear_mesh):
        from .geometry import flat_edges
        self.mesh = mesh
        self.gear = gear_mesh
        self.groups = flat_edges(mesh)
        self.gear_groups = flat_edges(gear_mesh)

    def draw(self, r: Renderer, pos_ned, quat, gear_ext, hide=False, tint=1.0):
        if hide:
            return
        Ct = quat_to_dcm(quat).T
        world = self.mesh.vertices @ Ct.T + pos_ned
        pcam = r.to_camera(world)
        for edges, color, name in self.groups:
            c = (int(color[0] * tint), int(color[1] * tint), int(color[2] * tint))
            r.draw_edges(pcam, edges, c, 1)
        if gear_ext > 0.4:
            gw = self.gear.vertices @ Ct.T + pos_ned
            gcam = r.to_camera(gw)
            for edges, color, name in self.gear_groups:
                r.draw_edges(gcam, edges, color, 1)
