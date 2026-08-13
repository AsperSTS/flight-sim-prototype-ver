"""
Meteorologia visible: nubes, lluvia, relampagos y viento.

Todo se deriva del estado REAL del entorno (`Environment`), no de un
generador decorativo independiente. Si el viento sopla del oeste a 22 m/s,
la lluvia cae inclinada hacia el este con esa velocidad y las nubes se
desplazan en esa direccion. Lo que se ve es lo que la fisica esta haciendo.

Tres capas, de lejos a cerca:
  1. NUBES     geometria del mundo, a su altitud, con paralaje real.
  2. LLUVIA    particulas cerca de la camara, en su propio marco.
  3. RELAMPAGO destello a pantalla completa + descarga dibujada.
"""

import math
import random

import numpy as np
import pygame

from ..core.vecmath import clamp


class CloudLayer:
    """Capa de nubes como anillos alambricos a una altitud fija.

    Una nube volumetrica seria impensable aqui. Lo que si funciona: discos
    irregulares dibujados en el mundo, a la altitud real de la base de
    nubes. Al tener posicion 3D verdadera, dan paralaje correcto: pasan por
    debajo cuando vuelas alto y por encima cuando vuelas bajo. Eso es lo que
    el ojo interpreta como "nubes", mas que el detalle de su forma.
    """

    def __init__(self, seed=41, count=90):
        rng = random.Random(seed)
        self.blobs = []
        for _ in range(count):
            n = rng.uniform(-42000, 42000)
            e = rng.uniform(-42000, 42000)
            r = rng.uniform(700, 2600)
            lobes = rng.randint(3, 5)
            shape = []
            for k in range(lobes):
                a = 2 * math.pi * k / lobes + rng.uniform(-0.4, 0.4)
                shape.append((rng.uniform(0.35, 1.0) * r * math.cos(a),
                              rng.uniform(0.35, 1.0) * r * math.sin(a),
                              rng.uniform(0.45, 0.95) * r))
            self.blobs.append((n, e, shape))
        self.drift = np.zeros(2)
        self._shape_key = None
        self._verts = None
        self._edges = None
        self._centers = None
        self._per_blob = 0

    # ------------------------------------------------------------------
    def update(self, dt, wind_ned):
        """Las nubes van con el viento. Literalmente: son el viento visible."""
        self.drift += wind_ned[:2] * dt

    # ------------------------------------------------------------------
    def draw(self, r, rect, ac_pos, base_alt, cover, tod=None):
        """`cover` 0..1 sale del preajuste meteorologico.

        Dibujado en BLOQUE. La version ingenua recorria 90 nubes x 4 lobulos
        x 9 puntos llamando a `draw_polyline_world` una vez por lobulo: 3 240
        segmentos con 360 transformaciones separadas, 11 ms por cuadro. Aqui
        se construye un unico array de vertices y otro de aristas y se pasan
        de golpe al recortador, que ya es vectorizado. Mismo dibujo, una
        decima parte del coste.
        """
        if cover <= 0.02:
            return
        from .daynight import sky_column
        if tod is not None:
            sky = sky_column(tod, max(-ac_pos[2], 0.0), bands=6)
            top = tuple(min(255, int(c * 1.25 + 26)) for c in sky[2])
            bot = tuple(int(c * 0.55) for c in sky[-1])
        else:
            top, bot = (150, 158, 170), (60, 66, 78)
        col = bot if (-ac_pos[2]) > base_alt else top

        n_show = int(len(self.blobs) * clamp(cover, 0.0, 1.0))
        if n_show < 1:
            return
        cache_key = (n_show, round(base_alt))
        if cache_key != self._shape_key:
            self._build_arrays(n_show, base_alt)
            self._shape_key = cache_key

        # Solo las nubes cercanas: mas alla no se distinguen del cielo
        cn = self._centers[:, 0] + self.drift[0]
        ce = self._centers[:, 1] + self.drift[1]
        near = ((np.abs(cn - ac_pos[0]) < 26000.0)
                & (np.abs(ce - ac_pos[1]) < 26000.0))
        if not near.any():
            return
        sel = np.nonzero(near)[0]
        verts = self._verts[sel].reshape(-1, 3)
        verts[:, 0] += self.drift[0]
        verts[:, 1] += self.drift[1]
        base = (np.arange(len(sel)) * self._per_blob)[:, None]
        edges = (self._edges[None, :, :] + base[:, :, None]).reshape(-1, 2)
        pcam = r.to_camera(verts)
        r.draw_edges(pcam, edges.astype(np.int32), col, 1)

    def _build_arrays(self, n_show, base_alt):
        """Precalcula vertices y aristas de las nubes visibles."""
        N = 7                       # puntos por lobulo
        vs, es = [], []
        per = 0
        for bi, (bn, be, shape) in enumerate(self.blobs[:n_show]):
            pts = []
            for (dn, de, rad) in shape:
                k0 = len(pts)
                for k in range(N):
                    a = 2 * math.pi * k / N
                    pts.append((bn + dn + rad * math.cos(a),
                                be + de + rad * math.sin(a),
                                -base_alt))
                if bi == 0:
                    for k in range(N):
                        es.append((k0 + k, k0 + (k + 1) % N))
            vs.append(pts)
            per = len(pts)
        # Todas las nubes tienen el mismo numero de lobulos? No: se rellena
        # al maximo repitiendo el ultimo punto, para poder usar un array.
        per = max(len(p) for p in vs)
        arr = np.zeros((len(vs), per, 3), dtype=np.float32)
        for i, pts in enumerate(vs):
            arr[i, :len(pts)] = pts
            if len(pts) < per:
                arr[i, len(pts):] = pts[-1]
        self._verts = arr
        self._per_blob = per
        # Aristas de un blob generico: anillos de N puntos
        gen = []
        for k0 in range(0, per, N):
            for k in range(N):
                if k0 + k < per and k0 + (k + 1) % N < per:
                    gen.append((k0 + k, k0 + (k + 1) % N))
        self._edges = np.array(gen, dtype=np.int32)
        self._centers = np.array([[b[0], b[1]] for b in self.blobs[:n_show]],
                                 dtype=np.float64)


class RainField:
    """Lluvia como segmentos en el marco de la camara.

    Las gotas no se simulan en el mundo: se generan en una caja pequena
    alrededor de la camara y se reciclan al salir. Simular lluvia real en
    40 km cubicos para dibujar 300 gotas visibles seria absurdo.

    Lo que si es real es su VELOCIDAD: caen a su velocidad terminal (~9 m/s
    para una gota de 2 mm) y son arrastradas por el viento. Desde un avion
    a 200 m/s, eso significa que las rayas de lluvia son casi horizontales,
    que es exactamente lo que se ve por la cabina.
    """

    TERMINAL = 9.0        # velocidad terminal de una gota de 2 mm [m/s]

    def __init__(self, count=240, box=70.0, seed=7):
        self.box = box
        rng = np.random.default_rng(seed)
        self.p = rng.uniform(-box, box, (count, 3))
        self.p[:, 2] *= 0.6
        self.rng = rng

    def update(self, dt, vel_ned, wind_ned, intensity):
        if intensity <= 0.02:
            return
        # Movimiento de la gota RESPECTO A LA CAMARA: la gota se mueve con
        # el viento y cae; la camara se mueve con el avion. La diferencia es
        # lo que se ve, y por eso a alta velocidad la lluvia parece venir
        # de frente.
        rel = wind_ned - vel_ned
        rel = rel + np.array([0.0, 0.0, self.TERMINAL])
        self.p += rel * dt
        # Reciclado toroidal: lo que sale por un lado entra por el otro
        b = self.box
        self.p = np.where(self.p > b, self.p - 2 * b, self.p)
        self.p = np.where(self.p < -b, self.p + 2 * b, self.p)
        self._rel = rel

    def draw(self, r, rect, intensity, vel_ned, wind_ned, tod=None):
        if intensity <= 0.02:
            return
        n = int(len(self.p) * clamp(intensity, 0.0, 1.0))
        if n < 1:
            return
        rel = getattr(self, "_rel", np.array([0.0, 0.0, self.TERMINAL]))
        # Longitud de la raya = cuanto recorre la gota en el tiempo de
        # exposicion del ojo (~1/25 s). A 200 m/s son 8 m de raya.
        streak = rel * (1.0 / 25.0)

        a = r.origin + self.p[:n]
        b = a + streak
        pa = r.to_camera(a)
        pb = r.to_camera(b)
        ok = (pa[:, 2] > 0.4) & (pb[:, 2] > 0.4)
        if not ok.any():
            return
        sa = r.project(pa[ok])
        sb = r.project(pb[ok])
        inside = ((sa[:, 0] > rect.left) & (sa[:, 0] < rect.right) &
                  (sa[:, 1] > rect.top) & (sa[:, 1] < rect.bottom))
        sa, sb = sa[inside], sb[inside]
        day = tod.daylight() if tod is not None else 1.0
        v = int(70 + 110 * day)
        col = (v, v + 8, v + 18)
        surf = r.surf
        line = pygame.draw.line
        for i in range(len(sa)):
            line(surf, col, sa[i], sb[i], 1)


class Lightning:
    """Relampagos: destello global + descarga ramificada.

    El destello se dibuja como una capa translucida sobre toda la escena,
    porque un rayo ilumina literalmente todo el cielo. La descarga es una
    poligonal recursiva con desplazamiento del punto medio, que es como se
    generan los rayos en cualquier motor grafico y da la forma correcta.
    """

    def __init__(self, seed=13):
        self.rng = random.Random(seed)
        self.flash = 0.0          # intensidad actual del destello 0..1
        self.timer = 6.0
        self.bolt = None
        self.bolt_t = 0.0

    def update(self, dt, intensity, rect):
        self.flash = max(0.0, self.flash - dt * 3.4)
        self.bolt_t = max(0.0, self.bolt_t - dt)
        if intensity <= 0.25:
            self.bolt = None
            return
        self.timer -= dt * intensity
        if self.timer <= 0.0:
            # Intervalo aleatorio: los rayos no son periodicos
            self.timer = self.rng.uniform(2.5, 11.0) / max(intensity, 0.3)
            self.flash = self.rng.uniform(0.45, 1.0)
            self.bolt_t = 0.16
            self.bolt = self._make_bolt(rect)

    def _make_bolt(self, rect):
        """Poligonal por desplazamiento del punto medio."""
        x0 = self.rng.uniform(rect.left + 40, rect.right - 40)
        pts = [(x0, rect.top - 10), (x0 + self.rng.uniform(-160, 160),
                                     rect.top + rect.h * self.rng.uniform(0.35, 0.7))]
        for _ in range(5):
            out = [pts[0]]
            for a, b in zip(pts, pts[1:]):
                mx = (a[0] + b[0]) * 0.5 + self.rng.uniform(-1, 1) * abs(b[1] - a[1]) * 0.22
                my = (a[1] + b[1]) * 0.5
                out.append((mx, my))
                out.append(b)
            pts = out
        return pts

    def draw(self, s, rect, tod=None):
        if self.bolt and self.bolt_t > 0.0:
            for w, c in ((5, (90, 100, 140)), (2, (220, 230, 255))):
                pygame.draw.lines(s, c, False, self.bolt, w)
        if self.flash > 0.01:
            ov = pygame.Surface(rect.size, pygame.SRCALPHA)
            ov.fill((190, 205, 255, int(self.flash * 74)))
            s.blit(ov, rect.topleft)


class WindMarks:
    """Marcas que flotan CON el aire: hacen visible el viento.

    Son la contrapartida de la lluvia. La lluvia se recicla alrededor de la
    camara y sirve de efecto; estas marcas estan ancladas al AIRE: se mueven
    exactamente con el vector viento y nada mas. Al volar entre ellas se ve
    de un vistazo hacia donde y a que velocidad se desplaza la masa de aire,
    que es la magnitud de la que depende toda la aerodinamica y que en un
    simulador normal es completamente invisible.

    Es la respuesta visual a la pregunta "por que mi rumbo no coincide con
    mi trayectoria".
    """

    def __init__(self, count=110, box=260.0, seed=23):
        self.box = box
        # OFF por defecto: son informativas pero se leen como suciedad en
        # pantalla. El campo de viento de F7 da la misma informacion mejor,
        # bajo demanda y sin ensuciar el vuelo normal.
        self.enabled = False
        rng = np.random.default_rng(seed)
        self.p = rng.uniform(-box, box, (count, 3))
        self.phase = rng.uniform(0.0, 6.28, count)

    def update(self, dt, wind_ned, cam_pos):
        if not self.enabled:
            return
        # Se mueven con el aire, sin mas. Esta es toda la fisica.
        self.p += wind_ned * dt
        # Reciclado toroidal alrededor de la camara: siempre hay marcas
        # cerca, pero cada una sigue el viento mientras esta a la vista.
        rel = self.p - cam_pos
        b = self.box
        self.p = np.where(rel > b, self.p - 2 * b, self.p)
        self.p = np.where(rel < -b, self.p + 2 * b, self.p)

    def draw(self, r, rect, wind_ned, tod=None):
        if not self.enabled:
            return
        speed = float(np.linalg.norm(wind_ned))
        if speed < 0.5:
            return
        # Cada marca es un trazo corto en la direccion del viento. Su
        # longitud es proporcional a la velocidad del aire: se lee la
        # intensidad del viento sin ningun numero.
        seg = wind_ned * 0.55
        a = self.p
        b = a + seg
        pa = r.to_camera(a)
        pb = r.to_camera(b)
        ok = (pa[:, 2] > 1.0) & (pb[:, 2] > 1.0)
        if not ok.any():
            return
        sa = r.project(pa[ok])
        sb = r.project(pb[ok])
        zz = pa[ok][:, 2]
        inside = ((sa[:, 0] > rect.left) & (sa[:, 0] < rect.right) &
                  (sa[:, 1] > rect.top) & (sa[:, 1] < rect.bottom))
        sa, sb, zz = sa[inside], sb[inside], zz[inside]
        day = tod.daylight() if tod is not None else 1.0
        base = 40 + 70 * day
        surf = r.surf
        line = pygame.draw.line
        for i in range(len(sa)):
            f = clamp(1.0 - zz[i] / 260.0, 0.12, 1.0)
            v = int(base * f)
            line(surf, (0, v, int(v * 1.25)), sa[i], sb[i], 1)


# ==========================================================================
class WeatherFX:
    """Agrupa las tres capas y las alimenta del entorno real."""

    def __init__(self):
        self.clouds = CloudLayer()
        self.rain = RainField()
        self.lightning = Lightning()
        self.wind_marks = WindMarks()
        self.enabled = True
        # OFF por defecto: el usuario las percibia como suciedad en pantalla
        self.show_clouds = False

    def update(self, dt, env, tel, rect):
        if not self.enabled:
            return
        w = tel.wind_ned
        self.clouds.update(dt, w)
        self.rain.update(dt, tel.v_ned, w, env.rain)
        self.lightning.update(dt, env.storm, rect)
        self._wind = w
        self._wind_dt = dt

    def draw_world(self, r, rect, env, ac_pos, tod):
        """Capas que viven en el mundo. Van con la escena 3D."""
        if not self.enabled:
            return
        if self.show_clouds:
            self.clouds.draw(r, rect, ac_pos, env.cloud_base,
                             env.cloud_cover, tod)
        self.wind_marks.update(getattr(self, "_wind_dt", 0.0),
                               getattr(self, "_wind", np.zeros(3)), r.origin)
        self.wind_marks.draw(r, rect, getattr(self, "_wind", np.zeros(3)), tod)

    def draw_screen(self, s, r, rect, env, tel, tod):
        """Capas pegadas a la camara. Van sobre la escena, bajo el HUD."""
        if not self.enabled:
            return
        self.rain.draw(r, rect, env.rain, tel.v_ned, tel.wind_ned, tod)
        self.lightning.draw(s, rect, tod)


# ==========================================================================
def draw_wind_indicator(s, rect, fonts, tel, u, cx=None, cy=None):
    """Rosa de viento: de donde sopla y como te esta empujando.

    Dos flechas sobre el mismo circulo:
      - La flecha larga: direccion y fuerza del viento, en el marco del
        avion (arriba = tu morro). Si apunta hacia abajo, tienes viento
        en cola.
      - La marca lateral: la DERIVA, o sea cuanto te esta desplazando de
        tu rumbo. Es la consecuencia practica del viento y lo que un piloto
        necesita corregir.
    """
    from .theme import AMBER, BONE, CYAN, PHOS, PHOS_DIM, PHOS_LOW, STEEL, VOID
    w = tel.wind_ned
    speed = float(math.hypot(w[0], w[1]))
    R = 34
    cx = cx if cx is not None else rect.right - R - 26
    cy = cy if cy is not None else rect.top + R + 96

    pygame.draw.circle(s, VOID, (cx, cy), R)
    pygame.draw.circle(s, PHOS_LOW, (cx, cy), R, 1)
    lbl = fonts.micro.render("VIENTO", True, PHOS_DIM)
    s.blit(lbl, (cx - lbl.get_width() // 2, cy - R - 13))

    if speed > 0.4:
        # Direccion HACIA la que sopla, relativa al morro
        ang = math.atan2(w[1], w[0]) - tel.yaw
        L = clamp(speed / 26.0, 0.22, 1.0) * (R - 7)
        tipx, tipy = cx + L * math.sin(ang), cy - L * math.cos(ang)
        pygame.draw.line(s, CYAN, (cx - L * math.sin(ang) * 0.35,
                                   cy + L * math.cos(ang) * 0.35),
                         (tipx, tipy), 2)
        # Punta de flecha
        for da in (2.5, -2.5):
            pygame.draw.line(s, CYAN, (tipx, tipy),
                             (tipx + 8 * math.sin(ang + da),
                              tipy - 8 * math.cos(ang + da)), 2)

    # Deriva: angulo entre el morro y la trayectoria sobre el suelo
    v = tel.v_ned
    vh = math.hypot(v[0], v[1])
    drift = 0.0
    if vh > 8.0:
        drift = math.degrees(math.atan2(v[1], v[0]) - tel.yaw)
        drift = (drift + 180.0) % 360.0 - 180.0
        dx = clamp(drift / 14.0, -1.0, 1.0) * (R - 5)
        pygame.draw.line(s, AMBER, (cx + dx, cy - 5), (cx + dx, cy + 5), 2)
    pygame.draw.line(s, PHOS_LOW, (cx, cy - 4), (cx, cy + 4), 1)

    sv, su = u.fmt_spd(speed, 0)
    txt = fonts.micro.render(f"{sv.strip()}{su}", True, CYAN)
    s.blit(txt, (cx - txt.get_width() // 2, cy + R + 3))
    if abs(drift) > 0.6:
        dt_ = fonts.micro.render(f"DERIVA {drift:+.0f}", True, AMBER)
        s.blit(dt_, (cx - dt_.get_width() // 2, cy + R + 14))


# ==========================================================================
class WindField:
    """Rejilla 3D de flechas que muestran el viento local. Tecla F7.

    Cada flecha se evalua en el MISMO campo de viento que usa la fisica
    (`Environment.air_velocity`), no en una copia decorativa. Su longitud es
    proporcional a la velocidad y su direccion es la del aire. Si ves las
    flechas apuntar hacia ti, tienes viento en cara; si el avion deriva, ves
    por que.

    La rejilla esta anclada al mundo (multiplos del espaciado), no al avion:
    asi las flechas se quedan quietas en el aire y el avion las atraviesa,
    que es lo que permite percibir la velocidad y el gradiente vertical.
    """

    def __init__(self, n=5, spacing=100.0):
        self.n = n
        self.spacing = spacing
        self.enabled = False
        self._key = None
        self._verts = None
        self._edges = None

    def draw(self, r, rect, env, ac_pos, tod=None):
        if not self.enabled:
            return
        from .theme import CYAN, CYAN_DIM
        n, sp = self.n, self.spacing
        off = (np.arange(n) - (n - 1) / 2.0) * sp
        # Anclaje al mundo: las flechas no viajan con el avion
        base = np.round(ac_pos / sp) * sp

        # La rejilla solo cambia cuando el avion cruza a otra celda. Entre
        # medias es geometria identica: recalcular 125 alturas de terreno y
        # 500 vertices por cuadro costaba 19 ms. Cacheada, cero.
        key = (base[0], base[1], base[2], n, sp)
        if key == self._key:
            pcam = r.to_camera(self._verts)
            r.draw_edges(pcam, self._edges, CYAN, 1, fade=2400.0)
            return

        pts, edges = [], []
        k = 0
        for dn in off:
            for de in off:
                for dd in off:
                    p0 = np.array([base[0] + dn, base[1] + de, base[2] + dd])
                    if -p0[2] < env.terrain.height(p0[0], p0[1]):
                        continue
                    # El MISMO campo que siente el avion. dt=0 para no
                    # perturbar el estado del filtro de turbulencia.
                    w = env.wind.mean_wind(max(-p0[2], 0.0))
                    speed = float(np.linalg.norm(w))
                    if speed < 0.3:
                        continue
                    d = w / speed
                    L = clamp(speed * 2.2, 4.0, 55.0)
                    tip = p0 + d * L
                    pts.append(p0); pts.append(tip)
                    edges.append((k, k + 1))
                    # Punta de flecha: dos barbas
                    ref = np.array([0.0, 0.0, 1.0]) if abs(d[2]) < 0.9 \
                        else np.array([1.0, 0.0, 0.0])
                    s1 = np.cross(d, ref)
                    s1 /= max(np.linalg.norm(s1), 1e-6)
                    hl = L * 0.26
                    pts.append(tip - d * hl + s1 * hl * 0.5)
                    pts.append(tip - d * hl - s1 * hl * 0.5)
                    edges.append((k + 1, k + 2))
                    edges.append((k + 1, k + 3))
                    k += 4
        if not edges:
            self._key = key
            self._verts = np.zeros((0, 3))
            self._edges = np.zeros((0, 2), dtype=np.int32)
            return
        self._key = key
        self._verts = np.array(pts, dtype=float)
        self._edges = np.array(edges, dtype=np.int32)
        pcam = r.to_camera(self._verts)
        r.draw_edges(pcam, self._edges, CYAN, 1, fade=2400.0)
