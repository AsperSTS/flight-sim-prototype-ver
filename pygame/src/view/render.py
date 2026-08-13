"""
Motor de render alambrico: proyeccion perspectiva, recorte y dibujo de lineas.

No hay texturas ni relleno: todo el mundo se describe con segmentos de recta
coloreados. Lo caro (transformar miles de vertices) se hace con numpy en
bloque; solo el trazado final pasa por pygame.
"""

import math
import numpy as np
import pygame

from .daynight import light_terrain, sun_disc_color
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
        self.fov_min = math.radians(22.0)   # zoom de puntería
        self.fov_max = math.radians(105.0)  # visión periférica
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

    def zoom_fov(self, delta):
        """Ajusta el campo de vision. Menos FOV = mas zoom.

        Se escala de forma multiplicativa (no sumando grados) para que un
        paso de rueda cambie lo mismo en proporcion tanto a 25 como a 100
        grados. Sumar grados hace que el zoom cerrado sea inusable.
        """
        self.fov = clamp(self.fov * (1.0 + delta * 0.09),
                         self.fov_min, self.fov_max)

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

    GRID_N = 36                 # celdas por lado de la malla de terreno
    FILL_STEP = 3               # una cara rellena cada 3x3 celdas

    def __init__(self, terrain):
        self.terrain = terrain
        self._cache_key = None
        self._verts = None
        self._edges = None
        self._bands = []
        self._light_key = None
        self._lit = []
        self._quads = None
        self._normals = None
        self._quad_band = None
        self._quad_h = None
        self._far_key = None
        self._far_cached = (24, 34, 30)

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

        # --- Caras rellenas ------------------------------------------------
        # Sin superficie solida, el suelo y el cielo son indistinguibles en
        # cuanto el avion se inclina: solo hay lineas sobre negro y se pierde
        # por completo la referencia de horizonte. Rellenar las celdas es lo
        # que convierte una rejilla flotante en un mundo.
        # Las caras usan un paso GRUESO (una de cada FILL_STEP celdas) y las
        # lineas el paso fino. Rellenar las 1156 celdas costaba 18 ms por
        # cuadro; con caras 3x3 son 130 poligonos y baja a 6 ms. El detalle
        # que se pierde lo aporta la rejilla, que va encima.
        f = self.FILL_STEP
        ci = idx[::f, ::f]
        quads = np.stack([ci[:-1, :-1].ravel(), ci[:-1, 1:].ravel(),
                          ci[1:, 1:].ravel(), ci[1:, :-1].ravel()], axis=1)
        self._quads = quads.astype(np.int32)

        # Normal de cada cara por diferencias finitas de la altura.
        # En NED la z es hacia abajo, asi que la normal "hacia arriba" tiene
        # componente z negativa.
        Hc = HH[::f, ::f]
        ds = step * f
        dh_dn = (Hc[1:, :-1] - Hc[:-1, :-1]) / ds
        dh_de = (Hc[:-1, 1:] - Hc[:-1, :-1]) / ds
        one = np.ones_like(dh_dn)
        nrm = np.stack([-dh_dn.ravel(), -dh_de.ravel(), -one.ravel()], axis=1)
        nrm /= np.linalg.norm(nrm, axis=1, keepdims=True)
        self._normals = nrm
        # Altura media de cada cara, para elegir su banda de color
        self._quad_h = 0.25 * (Hc[:-1, :-1] + Hc[:-1, 1:]
                               + Hc[1:, 1:] + Hc[1:, :-1]).ravel()
        self._quad_band = terrain_band_colors(self._quad_h)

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

    def draw(self, r: Renderer, ac_pos, altitude, tod=None, solid=True):
        verts, edges = self.build_grid(ac_pos[0], ac_pos[1], max(altitude, 0.0))
        pcam = r.to_camera(verts)
        fade = clamp(4000.0 + altitude * 4.0, 4000.0, 90000.0)
        if solid:
            self._draw_far_plane(r, ac_pos, tod)
            self._draw_solid(r, pcam, tod, fade)
        # La rejilla va encima de las caras: da la referencia de escala y
        # de velocidad que un relleno liso no puede dar.
        lit = self._lit_bands(tod)
        for b, sub in enumerate(self._bands):
            if len(sub):
                r.draw_edges(pcam, sub, lit[b], 1, fade=fade)

    def _draw_far_plane(self, r, ac_pos, tod):
        """Suelo lejano: el semiplano bajo la linea del horizonte.

        La malla detallada cubre unos kilometros, pero desde 1 500 m el
        horizonte real esta a 140 km. Sin rellenar ese hueco, mas alla de la
        malla se ve cielo y el suelo parece una isla flotante.

        Se calcula ANALITICAMENTE en vez de proyectar un disco enorme. Un
        punto de pantalla (sx, sy) corresponde a la direccion de camara
        d = ((sx-cx)/f, -(sy-cy)/f, 1). Mirando hacia el suelo si d.u < 0,
        con u la vertical del mundo expresada en ejes camara. La linea del
        horizonte es d.u = 0, que en pantalla es una recta:

            (sx-cx)*ux - (sy-cy)*uy + f*uz = 0

        Es exacto para un plano infinito, cuesta cuatro multiplicaciones y
        no tiene los problemas del disco proyectado, que a 160 km generaba
        coordenadas de millones de pixeles y una franja gris espuria
        cruzando la pantalla.
        """
        rect = r.view_rect
        # Vertical del mundo (hacia arriba) en ejes camara
        u = r.M @ np.array([0.0, 0.0, -1.0])
        ux, uy, uz = float(u[0]), float(u[1]), float(u[2])
        f, cx, cy = r.focal, r.cx, r.cy
        L, R = rect.left, rect.right
        T, B = rect.top, rect.bottom

        def below(sx, sy):
            """True si ese pixel mira hacia el suelo."""
            return ((sx - cx) * ux - (sy - cy) * uy + f * uz) < 0.0

        # Recta del horizonte evaluada en los bordes izquierdo y derecho
        pts = []
        if abs(uy) > 1e-6:
            yL = cy + ((L - cx) * ux + f * uz) / uy
            yR = cy + ((R - cx) * ux + f * uz) / uy
            # Esquinas que caen del lado del suelo, en orden alrededor
            corners = [(L, T), (R, T), (R, B), (L, B)]
            poly = [(L, yL), (R, yR)]
            for c in corners:
                if below(*c):
                    poly.append(c)
            if len(poly) < 3:
                return
            # Ordenar por angulo alrededor del centroide para que el
            # poligono no se cruce sobre si mismo
            mx = sum(p[0] for p in poly) / len(poly)
            my = sum(p[1] for p in poly) / len(poly)
            poly.sort(key=lambda p: math.atan2(p[1] - my, p[0] - mx))
            pts = poly
        else:
            # Horizonte vertical (avion de costado): partir por x
            if abs(ux) < 1e-6:
                if not below(cx, cy):
                    return
                pts = [(L, T), (R, T), (R, B), (L, B)]
            else:
                xh = cx - f * uz / ux
                if below(L, cy):
                    pts = [(L, T), (xh, T), (xh, B), (L, B)]
                else:
                    pts = [(xh, T), (R, T), (R, B), (xh, B)]

        # Acotar a un margen razonable: la recta puede salir muy lejos
        m = 3.0 * max(rect.w, rect.h)
        pts = [(clamp(x, cx - m, cx + m), clamp(y, cy - m, cy + m))
               for (x, y) in pts]
        pygame.draw.polygon(r.surf, self._far_color(tod), pts)

    def _far_color(self, tod):
        """Color del suelo lejano: bruma tenida por la luz del momento."""
        if tod is None:
            return (24, 34, 30)
        key = int(tod.hour * 60)
        if key == getattr(self, "_far_key", None):
            return self._far_cached
        from .daynight import sky_column
        base = np.array(sky_column(tod, 0.0, 8)[-1], dtype=float)
        # Algo mas oscuro y verdoso que el cielo: sigue siendo tierra
        col = tuple(int(clamp(v, 0, 255))
                    for v in base * np.array([0.62, 0.70, 0.58]))
        self._far_key = key
        self._far_cached = col
        return col

    def draw_features(self, r, tod=None):
        """Pista, marcas y torres. Se dibujan tambien sobre el terreno
        de cubos, por eso viven en su propio metodo."""

    def _draw_horizon(self, r, ac_pos, altitude, tod):
        """Suelo lejano hasta el horizonte geometrico.

        La malla detallada solo cubre unos kilometros, pero el horizonte
        real esta mucho mas lejos: a 1 500 m de altura, a 138 km. Entre el
        borde de la malla y esa linea se veia el cielo, con un corte recto
        muy visible al inclinar el avion.

        Se rellena con un disco enorme a la altura media del terreno,
        pintado con el color de la bruma del horizonte para que se funda con
        el cielo. Va DEBAJO de todo lo demas, asi que la malla detallada lo
        tapa donde hay detalle.

        Distancia al horizonte:  d = sqrt(2 R h)  con R el radio terrestre.
        """
        h_ground = 140.0                       # altura media del escenario
        eye = max(altitude - h_ground, 1.0)
        d_hor = math.sqrt(2.0 * 6.371e6 * eye)
        d_hor = clamp(d_hor, 6000.0, 400000.0)

        n = 40
        ang = np.linspace(0.0, 2.0 * math.pi, n, endpoint=False)
        ring = np.stack([ac_pos[0] + d_hor * np.cos(ang),
                         ac_pos[1] + d_hor * np.sin(ang),
                         np.full(n, -h_ground)], axis=1)
        pc = r.to_camera(ring)

        # Color: la bruma del horizonte, un punto mas oscura que el cielo
        if tod is not None:
            from .daynight import sky_column
            col = sky_column(tod, altitude, bands=8)[-1]
            col = tuple(int(c * 0.62) for c in col)
        else:
            col = (18, 24, 30)

        # Recorte contra el plano cercano: el anillo rodea a la camara, asi
        # que siempre hay parte delante y parte detras.
        pts = []
        for i in range(n):
            a, b = pc[i], pc[(i + 1) % n]
            if a[2] > NEAR:
                pts.append(a)
            if (a[2] > NEAR) != (b[2] > NEAR):
                tt = (NEAR - a[2]) / (b[2] - a[2])
                pts.append(a + (b - a) * tt)
        if len(pts) < 3:
            return
        arr = np.array(pts)
        scr = r.project(arr)
        rect = r.view_rect
        if (scr[:, 1].min() > rect.bottom or scr[:, 1].max() < rect.top):
            return
        # ACOTAR LAS COORDENADAS. El anillo esta a decenas de km, asi que al
        # proyectarlo salen vertices a cientos de miles de pixeles. pygame
        # rasteriza el poligono ENTERO antes de recortarlo contra la ventana:
        # medido, 98 ms por cuadro (10 fps) solo por este poligono.
        #
        # Como el poligono es convexo y solo interesa la parte visible,
        # llevar los vertices al borde de la ventana da exactamente el mismo
        # resultado en pantalla por una fraccion del coste.
        m = 40
        np.clip(scr[:, 0], rect.left - m, rect.right + m, out=scr[:, 0])
        np.clip(scr[:, 1], rect.top - m, rect.bottom + m, out=scr[:, 1])
        try:
            pygame.draw.polygon(r.surf, col, scr)
        except (ValueError, TypeError):
            pass

    def _draw_solid(self, r, pcam, tod, fade):
        """Rellena las celdas del terreno con sombreado difuso.

        Es el "shader" de suelo. Por cada celda:
            color = color_de_banda * (ambiente + difuso * max(0, N.L))
        con N la normal de la celda y L la direccion al sol. Eso es la ley
        de Lambert, la misma que usa cualquier motor 3D; aqui se evalua por
        celda en vez de por pixel, que en Python es la diferencia entre
        60 fps y 2.

        Se dibuja de lejos a cerca (algoritmo del pintor) porque no hay
        buffer de profundidad: lo ultimo que se pinta queda encima.
        """
        q = self._quads
        if q is None or len(q) == 0:
            return
        z = pcam[:, 2]
        zq = z[q]                                  # profundidad de las 4 esquinas
        # Solo celdas completamente delante del plano cercano. Recortar
        # poligonos parciales costaria mas de lo que aporta: el borde de la
        # malla queda fuera de la vista casi siempre.
        vis = (zq > NEAR).all(axis=1)
        if not vis.any():
            return
        qi = np.nonzero(vis)[0]
        zmid = zq[qi].mean(axis=1)
        # ORDEN ESTABLE. `argsort` usa quicksort por defecto, que NO es
        # estable: dos caras a la misma distancia pueden intercambiarse de
        # un cuadro al siguiente, y como se pintan una encima de otra el
        # suelo PARPADEA. Es el equivalente del z-fighting en un pintor.
        # 'stable' (mergesort) garantiza que a igual profundidad se conserva
        # el orden de la malla, que no cambia entre cuadros.
        order = np.argsort(-zmid, kind='stable')   # de lejos a cerca
        qi = qi[order]
        zmid = zmid[order]

        # --- Iluminacion (vectorizada para todas las celdas a la vez) -----
        if tod is not None:
            sun = tod.sun_dir
            day = tod.daylight()
            # Ley de Lambert: N.L, con N la normal de la cara (apunta hacia
            # arriba, z negativa en NED) y L el vector unitario HACIA el sol
            # (sun_dir ya lo es). Con el sol en la vertical el producto vale
            # 1; rasante, 0. El signo menos que habia aqui invertia la ley y
            # dejaba todo el terreno en sombra permanente.
            ndotl = np.clip(self._normals[qi] @ sun, 0.0, 1.0)
            warm = np.array(sun_disc_color(tod), dtype=float) / 255.0
            warm = 0.5 + 0.5 * warm
            ambient = 0.16 + 0.10 * day
            shade = (ambient + 0.85 * day * ndotl)[:, None] * warm[None, :]
            # Componente nocturna azulada: el suelo nunca es negro absoluto
            shade = shade + (1.0 - day) * 0.10 * np.array([0.5, 0.7, 1.3])
        else:
            shade = np.full((len(qi), 3), 0.6)

        base = np.array([band_color(b) for b in self._quad_band[qi]], dtype=float)
        lit = base * shade * 1.15

        # NIEBLA ATMOSFERICA. Lo lejano no se oscurece: se funde con el color
        # de la bruma, que es lo que hace la atmosfera de verdad (dispersion
        # de Mie). Atenuar hacia negro dejaba un escalon visible donde
        # terminaba la malla y empezaba el plano lejano; fundiendo hacia el
        # mismo color, la union es invisible.
        fogf = np.clip(zmid / fade, 0.0, 1.0)[:, None] ** 0.75
        far = np.array(self._far_color(tod), dtype=float)
        cols = np.clip(lit * (1.0 - fogf) + far * fogf, 0, 255).astype(np.int16)

        # Proyeccion de las cuatro esquinas de cada celda
        pts = r.project(pcam)
        poly = pts[q[qi]]                          # (N, 4, 2)

        # Descarte por ventana, VECTORIZADO. Hacerlo dentro del bucle
        # costaba 23 ms por cuadro; en bloque con numpy son microsegundos y
        # ademas recorta el bucle a las celdas que de verdad se ven.
        rect = r.view_rect
        xmin = poly[:, :, 0].min(axis=1)
        xmax = poly[:, :, 0].max(axis=1)
        ymin = poly[:, :, 1].min(axis=1)
        ymax = poly[:, :, 1].max(axis=1)
        keep = ((xmax > rect.left) & (xmin < rect.right)
                & (ymax > rect.top) & (ymin < rect.bottom))
        # Celdas que ocupan menos de un pixel: no aportan nada y son las mas
        # numerosas (las del horizonte). Se dejan a la rejilla de lineas.
        keep &= ((xmax - xmin) > 2.0) | ((ymax - ymin) > 2.0)
        if not keep.any():
            return
        poly = poly[keep]
        cols = cols[keep]

        surf = r.surf
        draw = pygame.draw.polygon
        for k in range(len(poly)):
            draw(surf, cols[k], poly[k])

    def _lit_bands(self, tod):
        key = int(tod.hour * 60) if tod is not None else -1
        if key != self._light_key:
            if tod is None:
                self._lit = [band_color(b) for b in range(band_count())]
            else:
                self._lit = [light_terrain(band_color(b), tod)
                             for b in range(band_count())]
            self._light_key = key
        return self._lit

        self.draw_features(r, tod)

    def draw_features(self, r, tod=None):
        """Pista, marcas y torres. Se dibujan tambien sobre el terreno
        de cubos, por eso viven en su propio metodo."""

    def _draw_horizon(self, r, ac_pos, altitude, tod):
        """Suelo lejano hasta el horizonte geometrico.

        La malla detallada solo cubre unos kilometros, pero el horizonte
        real esta mucho mas lejos: a 1 500 m de altura, a 138 km. Entre el
        borde de la malla y esa linea se veia el cielo, con un corte recto
        muy visible al inclinar el avion.

        Se rellena con un disco enorme a la altura media del terreno,
        pintado con el color de la bruma del horizonte para que se funda con
        el cielo. Va DEBAJO de todo lo demas, asi que la malla detallada lo
        tapa donde hay detalle.

        Distancia al horizonte:  d = sqrt(2 R h)  con R el radio terrestre.
        """
        h_ground = 140.0                       # altura media del escenario
        eye = max(altitude - h_ground, 1.0)
        d_hor = math.sqrt(2.0 * 6.371e6 * eye)
        d_hor = clamp(d_hor, 6000.0, 400000.0)

        n = 40
        ang = np.linspace(0.0, 2.0 * math.pi, n, endpoint=False)
        ring = np.stack([ac_pos[0] + d_hor * np.cos(ang),
                         ac_pos[1] + d_hor * np.sin(ang),
                         np.full(n, -h_ground)], axis=1)
        pc = r.to_camera(ring)

        # Color: la bruma del horizonte, un punto mas oscura que el cielo
        if tod is not None:
            from .daynight import sky_column
            col = sky_column(tod, altitude, bands=8)[-1]
            col = tuple(int(c * 0.62) for c in col)
        else:
            col = (18, 24, 30)

        # Recorte contra el plano cercano: el anillo rodea a la camara, asi
        # que siempre hay parte delante y parte detras.
        pts = []
        for i in range(n):
            a, b = pc[i], pc[(i + 1) % n]
            if a[2] > NEAR:
                pts.append(a)
            if (a[2] > NEAR) != (b[2] > NEAR):
                tt = (NEAR - a[2]) / (b[2] - a[2])
                pts.append(a + (b - a) * tt)
        if len(pts) < 3:
            return
        arr = np.array(pts)
        scr = r.project(arr)
        rect = r.view_rect
        if (scr[:, 1].min() > rect.bottom or scr[:, 1].max() < rect.top):
            return
        # ACOTAR LAS COORDENADAS. El anillo esta a decenas de km, asi que al
        # proyectarlo salen vertices a cientos de miles de pixeles. pygame
        # rasteriza el poligono ENTERO antes de recortarlo contra la ventana:
        # medido, 98 ms por cuadro (10 fps) solo por este poligono.
        #
        # Como el poligono es convexo y solo interesa la parte visible,
        # llevar los vertices al borde de la ventana da exactamente el mismo
        # resultado en pantalla por una fraccion del coste.
        m = 40
        np.clip(scr[:, 0], rect.left - m, rect.right + m, out=scr[:, 0])
        np.clip(scr[:, 1], rect.top - m, rect.bottom + m, out=scr[:, 1])
        try:
            pygame.draw.polygon(r.surf, col, scr)
        except (ValueError, TypeError):
            pass

    def _draw_solid(self, r, pcam, tod, fade):
        """Rellena las celdas del terreno con sombreado difuso.

        Es el "shader" de suelo. Por cada celda:
            color = color_de_banda * (ambiente + difuso * max(0, N.L))
        con N la normal de la celda y L la direccion al sol. Eso es la ley
        de Lambert, la misma que usa cualquier motor 3D; aqui se evalua por
        celda en vez de por pixel, que en Python es la diferencia entre
        60 fps y 2.

        Se dibuja de lejos a cerca (algoritmo del pintor) porque no hay
        buffer de profundidad: lo ultimo que se pinta queda encima.
        """
        q = self._quads
        if q is None or len(q) == 0:
            return
        z = pcam[:, 2]
        zq = z[q]                                  # profundidad de las 4 esquinas
        # Solo celdas completamente delante del plano cercano. Recortar
        # poligonos parciales costaria mas de lo que aporta: el borde de la
        # malla queda fuera de la vista casi siempre.
        vis = (zq > NEAR).all(axis=1)
        if not vis.any():
            return
        qi = np.nonzero(vis)[0]
        zmid = zq[qi].mean(axis=1)
        # ORDEN ESTABLE. `argsort` usa quicksort por defecto, que NO es
        # estable: dos caras a la misma distancia pueden intercambiarse de
        # un cuadro al siguiente, y como se pintan una encima de otra el
        # suelo PARPADEA. Es el equivalente del z-fighting en un pintor.
        # 'stable' (mergesort) garantiza que a igual profundidad se conserva
        # el orden de la malla, que no cambia entre cuadros.
        order = np.argsort(-zmid, kind='stable')   # de lejos a cerca
        qi = qi[order]
        zmid = zmid[order]

        # --- Iluminacion (vectorizada para todas las celdas a la vez) -----
        if tod is not None:
            sun = tod.sun_dir
            day = tod.daylight()
            # Ley de Lambert: N.L, con N la normal de la cara (apunta hacia
            # arriba, z negativa en NED) y L el vector unitario HACIA el sol
            # (sun_dir ya lo es). Con el sol en la vertical el producto vale
            # 1; rasante, 0. El signo menos que habia aqui invertia la ley y
            # dejaba todo el terreno en sombra permanente.
            ndotl = np.clip(self._normals[qi] @ sun, 0.0, 1.0)
            warm = np.array(sun_disc_color(tod), dtype=float) / 255.0
            warm = 0.5 + 0.5 * warm
            ambient = 0.16 + 0.10 * day
            shade = (ambient + 0.85 * day * ndotl)[:, None] * warm[None, :]
            # Componente nocturna azulada: el suelo nunca es negro absoluto
            shade = shade + (1.0 - day) * 0.10 * np.array([0.5, 0.7, 1.3])
        else:
            shade = np.full((len(qi), 3), 0.6)

        base = np.array([band_color(b) for b in self._quad_band[qi]], dtype=float)
        lit = base * shade * 1.15

        # NIEBLA ATMOSFERICA. Lo lejano no se oscurece: se funde con el color
        # de la bruma, que es lo que hace la atmosfera de verdad (dispersion
        # de Mie). Atenuar hacia negro dejaba un escalon visible donde
        # terminaba la malla y empezaba el plano lejano; fundiendo hacia el
        # mismo color, la union es invisible.
        fogf = np.clip(zmid / fade, 0.0, 1.0)[:, None] ** 0.75
        far = np.array(self._far_color(tod), dtype=float)
        cols = np.clip(lit * (1.0 - fogf) + far * fogf, 0, 255).astype(np.int16)

        # Proyeccion de las cuatro esquinas de cada celda
        pts = r.project(pcam)
        poly = pts[q[qi]]                          # (N, 4, 2)

        # Descarte por ventana, VECTORIZADO. Hacerlo dentro del bucle
        # costaba 23 ms por cuadro; en bloque con numpy son microsegundos y
        # ademas recorta el bucle a las celdas que de verdad se ven.
        rect = r.view_rect
        xmin = poly[:, :, 0].min(axis=1)
        xmax = poly[:, :, 0].max(axis=1)
        ymin = poly[:, :, 1].min(axis=1)
        ymax = poly[:, :, 1].max(axis=1)
        keep = ((xmax > rect.left) & (xmin < rect.right)
                & (ymax > rect.top) & (ymin < rect.bottom))
        # Celdas que ocupan menos de un pixel: no aportan nada y son las mas
        # numerosas (las del horizonte). Se dejan a la rejilla de lineas.
        keep &= ((xmax - xmin) > 2.0) | ((ymax - ymin) > 2.0)
        if not keep.any():
            return
        poly = poly[keep]
        cols = cols[keep]

        surf = r.surf
        draw = pygame.draw.polygon
        for k in range(len(poly)):
            draw(surf, cols[k], poly[k])

    def _lit_bands(self, tod):
        key = int(tod.hour * 60) if tod is not None else -1
        if key != self._light_key:
            if tod is None:
                self._lit = [band_color(b) for b in range(band_count())]
            else:
                self._lit = [light_terrain(band_color(b), tod)
                             for b in range(band_count())]
            self._light_key = key
        return self._lit

        # --- Pista ---------------------------------------------------------
        t = self.terrain
        L, W = t.RUNWAY_LEN, t.RUNWAY_HALF_W
        h = t.height(0.0, 0.0) + 0.15
        rw = [(-200.0, -W, -h), (L, -W, -h), (L, W, -h), (-200.0, W, -h)]
        rw_col = light_terrain(RUNWAY, tod) if tod is not None else RUNWAY
        st_col = light_terrain(STRUCTURE, tod) if tod is not None else STRUCTURE
        r.draw_polyline_world(rw, rw_col, 2, closed=True)
        # Eje de pista a trazos: da referencia de deriva en el aterrizaje
        x = -150.0
        while x < L:
            r.draw_polyline_world([(x, 0.0, -h), (x + 45.0, 0.0, -h)], rw_col, 1)
            x += 90.0
        # Umbral en barras
        for k in range(-3, 4):
            r.draw_polyline_world([(0.0, k * 7.0, -h), (60.0, k * 7.0, -h)], rw_col, 1)
        # Marcas laterales cada 500 m: sirven para medir la carrera de despegue
        for d in range(500, int(L), 500):
            for sgn in (-1, 1):
                r.draw_polyline_world([(d, sgn * W, -h), (d, sgn * (W + 18), -h)],
                                      st_col, 1)

        # --- Torres de referencia: dan escala y sensacion de velocidad -----
        for (tn, te) in ((1500.0, 900.0), (-900.0, -1200.0), (2600.0, -1800.0),
                         (-2400.0, 1600.0), (4200.0, 2400.0), (-5200.0, -3400.0)):
            gh = t.height(tn, te)
            top = -gh - 90.0
            r.draw_polyline_world([(tn, te, -gh), (tn, te, top)], st_col, 1)
            r.draw_polyline_world([(tn - 22, te - 22, top), (tn + 22, te - 22, top),
                                   (tn + 22, te + 22, top), (tn - 22, te + 22, top)],
                                  st_col, 1, closed=True)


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
