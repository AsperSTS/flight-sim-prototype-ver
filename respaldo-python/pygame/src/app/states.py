"""
Maquina de estados de la aplicacion: CARGA -> MENU -> (AJUSTES) -> VUELO.

Cada estado es una clase con `handle(evento)`, `update(dt)` y `draw(surf)`.
El bucle principal solo pregunta cual esta activo. Anadir pantallas nuevas
(seleccion de jet, informe de mision, editor de escenario) es crear una
clase mas, sin tocar nada de lo existente.
"""

import math
import time

import pygame

from ..core.vecmath import clamp
from ..view.theme import (AMBER, BONE, CYAN, INK, PHOS, PHOS_DIM, PHOS_LOW,
                          PHOS_MID, RED, STEEL, STEEL_DIM, VOID, block_label,
                          rule, seg_bar)

LOADING, MENU, SETTINGS, FLIGHT = range(4)


# ==========================================================================
class LoadingScreen:
    """Pantalla de carga. Construye de verdad lo que dice que construye.

    Las tareas se ejecutan de una en una entre cuadros, para que la barra
    avance de forma honesta en lugar de ser una animacion decorativa
    mientras el proceso esta bloqueado.
    """

    def __init__(self, fonts, tasks):
        self.f = fonts
        self.tasks = tasks          # [(etiqueta, funcion), ...]
        self.done = 0
        self.current = tasks[0][0] if tasks else ""
        self.finished = False
        self.t0 = time.time()
        self._min_time = 1.1        # que se lea, aunque cargue al instante

    def update(self, dt):
        if self.done < len(self.tasks):
            label, fn = self.tasks[self.done]
            self.current = label
            fn()
            self.done += 1
        elif time.time() - self.t0 > self._min_time:
            self.finished = True

    def handle(self, ev):
        pass

    def draw(self, s):
        w, h = s.get_size()
        s.fill(VOID)
        cx, cy = w // 2, h // 2

        title = self.f.huge.render("SUKHOI 57", True, PHOS)
        s.blit(title, (cx - title.get_width() // 2, cy - 130))
        sub = self.f.small.render("SIMULADOR DE DINAMICA DE VUELO", True, PHOS_MID)
        s.blit(sub, (cx - sub.get_width() // 2, cy - 92))

        # Barra de progreso segmentada
        bw = 460
        frac = self.done / max(len(self.tasks), 1)
        seg_bar(s, cx - bw // 2, cy - 30, bw, frac, PHOS, 1.01, segments=46, h=8)

        pct = self.f.bold.render(f"{frac*100:3.0f} %", True, BONE)
        s.blit(pct, (cx - pct.get_width() // 2, cy - 8))

        cur = self.f.small.render(self.current.upper(), True, STEEL)
        s.blit(cur, (cx - cur.get_width() // 2, cy + 16))

        # Lista de tareas completadas, como un arranque de sistema
        y = cy + 48
        start = max(0, self.done - 7)
        for i in range(start, min(self.done + 1, len(self.tasks))):
            ok = i < self.done
            mark = "[ OK ]" if ok else "[ .. ]"
            col = PHOS_DIM if ok else AMBER
            line = self.f.tiny.render(f"{mark}  {self.tasks[i][0].upper()}", True, col)
            s.blit(line, (cx - 210, y))
            y += 14

        if self.finished:
            blink = (pygame.time.get_ticks() // 400) % 2 == 0
            if blink:
                r = self.f.bold.render("LISTO", True, PHOS)
                s.blit(r, (cx - r.get_width() // 2, cy + 150))


# ==========================================================================
class Menu:
    """Menu de inicio: tres opciones, nada mas."""

    ITEMS = [
        ("INICIO EN PISTA", "Arranque en cabecera de pista. Motores al ralenti,\n"
                            "tren fuera, flaps. Para practicar el despegue."),
        ("INICIO EN EL AIRE", "En vuelo a 3 000 m y 430 kt, configuracion limpia.\n"
                              "Para ir directo a la fisica."),
        ("AJUSTES", "Meteorologia, ayudas de pilotaje y opciones de\n"
                    "visualizacion."),
    ]
    START_RUNWAY, START_AIR, OPEN_SETTINGS = 0, 1, 2

    def __init__(self, fonts, profile):
        self.f = fonts
        self.profile = profile
        self.sel = 1                 # por defecto: en el aire
        self.action = None
        self._t = 0.0
        # El jet girando: reutiliza el mismo renderer que el vuelo, con
        # una camara orbital falsa. Cero codigo de dibujo nuevo.
        from ..view.render import AircraftRenderer, Camera, Renderer
        self._ac = AircraftRenderer(profile.build_mesh(), profile.build_gear())
        self._cam = Camera()
        self._cam.mode = Camera.ORBIT
        self._cam.orbit_dist = 23.0
        self._cam.orbit_pitch = math.radians(-24.0)
        self._rend = None

    def update(self, dt):
        self._t += dt
        self._cam.orbit_yaw = 0.45 * self._t      # una vuelta cada 14 s

    def handle(self, ev):
        if ev.type != pygame.KEYDOWN:
            return
        if ev.key in (pygame.K_UP, pygame.K_w):
            self.sel = (self.sel - 1) % len(self.ITEMS)
        elif ev.key in (pygame.K_DOWN, pygame.K_s):
            self.sel = (self.sel + 1) % len(self.ITEMS)
        elif ev.key in (pygame.K_RETURN, pygame.K_KP_ENTER, pygame.K_SPACE):
            self.action = self.sel
        elif pygame.K_1 <= ev.key <= pygame.K_3:
            self.sel = ev.key - pygame.K_1
            self.action = self.sel

    def draw(self, s):
        w, h = s.get_size()
        s.fill(VOID)
        cx = w // 2

        # --- Cabecera ------------------------------------------------------
        pygame.draw.rect(s, PHOS, (0, 0, w, 4))
        t = self.f.huge.render("SUKHOI 57", True, PHOS)
        s.blit(t, (cx - t.get_width() // 2, 74))
        d = self.f.title.render(self.profile.designation, True, BONE)
        s.blit(d, (cx - d.get_width() // 2, 116))
        sub = self.f.small.render("SIMULADOR DE DINAMICA DE VUELO", True, PHOS_MID)
        s.blit(sub, (cx - sub.get_width() // 2, 144))
        rule(s, cx - 250, cx + 250, 168, PHOS_LOW)

        # --- Opciones ------------------------------------------------------
        y = 214
        for i, (label, desc) in enumerate(self.ITEMS):
            act = (i == self.sel)
            bw, bh = 470, 46
            x = cx - bw // 2
            if act:
                pygame.draw.rect(s, PHOS, (x, y, bw, bh))
                pygame.draw.rect(s, VOID, (x + 4, y + 4, 5, bh - 8))
                col_l, col_d = VOID, (0, 60, 26)
            else:
                pygame.draw.rect(s, INK, (x, y, bw, bh))
                pygame.draw.rect(s, PHOS_LOW, (x, y, bw, bh), 1)
                col_l, col_d = STEEL, STEEL_DIM
            num = self.f.small.render(f"{i+1}", True, col_d)
            s.blit(num, (x + 18, y + 6))
            lbl = self.f.big.render(label, True, col_l)
            s.blit(lbl, (x + 40, y + 4))
            hint = self.f.micro.render(desc.split("\n")[0], True, col_d)
            s.blit(hint, (x + 40, y + 28))
            y += bh + 12

        # --- Descripcion completa de la opcion activa ----------------------
        y += 12
        rule(s, cx - 250, cx + 250, y, PHOS_LOW)
        y += 12
        for line in self.ITEMS[self.sel][1].split("\n"):
            ln = self.f.small.render(line, True, PHOS_DIM)
            s.blit(ln, (cx - 235, y))
            y += 15

        # --- Ficha del jet ---------------------------------------------
        y += 22
        y = block_label(s, self.f.head, cx - 235, y, "AP", "JET", PHOS, 470)
        cfg = self.profile.config
        rows = [
            ("MASA EN VACIO", f"{cfg.empty_mass:,.0f} kg"),
            ("COMBUSTIBLE INTERNO", f"{cfg.fuel_capacity:,.0f} kg"),
            ("SUPERFICIE ALAR", f"{cfg.wing_area:.1f} m2"),
            ("ENVERGADURA", f"{cfg.span:.2f} m"),
            ("EMPUJE CON POSTCOMBUSTION",
             f"{cfg.thrust_ab * cfg.engines / 1000:.0f} kN"),
            ("LIMITE ESTRUCTURAL", f"+{cfg.n_limit_pos:.0f} / {cfg.n_limit_neg:.0f} g"),
        ]
        for k, v in rows:
            s.blit(self.f.small.render(k, True, STEEL), (cx - 235, y))
            vs = self.f.bold.render(v, True, CYAN)
            s.blit(vs, (cx + 235 - vs.get_width(), y - 1))
            y += 15
        y += 8
        for note in self.profile.notes:
            s.blit(self.f.micro.render("· " + note.upper(), True, PHOS_DIM),
                   (cx - 235, y))
            y += 12

        # --- Jet girando, a la derecha ---------------------------------
        self._draw_aircraft(s, w, h)

        # --- Pie -----------------------------------------------------------
        foot = self.f.tiny.render(
            "FLECHAS / W S  MOVER      ENTRAR  SELECCIONAR      ESC  SALIR",
            True, STEEL_DIM)
        s.blit(foot, (cx - foot.get_width() // 2, h - 34))

    def _draw_aircraft(self, s, w, h):
        """Vista orbital del jet, con el mismo motor que el simulador."""
        import numpy as np
        from ..view.render import Renderer
        pw, ph = 470, 380
        px, py = w - pw - 60, h - ph - 110
        if pw < 200 or px < 60:
            return
        if self._rend is None or self._rend.surf is not s:
            self._rend = Renderer(s)
        self._rend.resize(w, h)
        self._rend.set_viewport(px, py, pw, ph)

        rect = self._rend.view_rect
        clip = s.get_clip()
        s.set_clip(rect)
        pygame.draw.rect(s, VOID, rect)

        origin = np.zeros(3)
        quat = np.array([1.0, 0.0, 0.0, 0.0])
        self._cam.update(1 / 60.0, origin, quat, np.array([1.0, 0.0, 0.0]))
        self._rend.begin(self._cam)
        self._ac.draw(self._rend, origin, quat, gear_ext=0.0)
        s.set_clip(clip)

        pygame.draw.rect(s, PHOS_LOW, rect, 1)
        tag = self.f.micro.render(
            f"{self.profile.name.upper()}  ·  {self.profile.kind.upper()}",
            True, PHOS_DIM)
        s.blit(tag, (rect.left + 8, rect.bottom - 16))


# ==========================================================================
class Settings:
    """Ajustes. Cada opcion escribe directamente en el simulador."""

    def __init__(self, fonts, sim):
        self.f = fonts
        self.sim = sim
        self.sel = 0
        self.close = False
        self.rows = self._build()

    def _build(self):
        """Cada fila: (etiqueta, getter, setter ciclico, ayuda)."""
        sim = self.sim
        env = sim.env
        from ..view import units as U
        from ..view.daynight import TimeOfDay

        def cycle_units(d):
            i = (U.index_of(sim.units) + d) % len(U.ALL)
            sim.units = U.by_index(i)

        def cycle_hour(d):
            # Salta entre tramos horarios con nombre, no hora a hora
            best, bd = 0, 99.0
            for k, (_, h) in enumerate(TimeOfDay.PRESETS):
                dd = min(abs(sim.tod.hour - h), 24.0 - abs(sim.tod.hour - h))
                if dd < bd:
                    bd, best = dd, k
            sim.tod.set_preset(best + d)

        def cycle_gtol(d):
            steps = [1.0, 1.5, 2.0, 3.0]
            i = min(range(len(steps)),
                    key=lambda k: abs(steps[k] - sim.g_tolerance))
            sim.g_tolerance = steps[(i + d) % len(steps)]

        def gtol_name():
            return {1.0: "REAL", 1.5: "ENTRENADO",
                    2.0: "TRAJE ANTI-G", 3.0: "ACROBACIA"}.get(
                        sim.g_tolerance, f"x{sim.g_tolerance:g}")

        def cycle_clock(d):
            rates = [0.0, 0.05, 0.25, 1.0]
            i = min(range(len(rates)), key=lambda k: abs(rates[k] - sim.tod.rate))
            sim.tod.rate = rates[(i + d) % len(rates)]

        def active_terrain():
            return sim.mesh if sim.terrain_mode == 1 else sim.voxel

        def cycle_dist(d):
            steps = [12, 20, 30, 40, 52]
            a = active_terrain()
            i = min(range(len(steps)), key=lambda k: abs(steps[k] - a.radius))
            v = steps[(i + d) % len(steps)]
            sim.mesh.set_radius(v)
            sim.voxel.set_radius(v)

        def dist_name():
            a = active_terrain()
            return f"{a.radius} CELDAS  ·  {a.view_distance/1000:.0f} km"

        def cycle_terrain(d):
            sim.terrain_mode = (sim.terrain_mode + d) % 3

        return [
            ("DISTANCIA DE RENDERIZADO",
             dist_name,
             cycle_dist,
             "Como en Minecraft: menos bloques = mas fps."),
            ("TERRENO",
             lambda: ("REJILLA", "MALLA SUAVE", "CUBOS")[sim.terrain_mode],
             cycle_terrain,
             "Malla suave con textura procedural, cubos o alambre."),
            ("ESCALA DE RENDER",
             lambda: f"{sim.render_scale*100:.0f} %",
             lambda d: setattr(sim, "render_scale",
                               [0.5, 0.6, 0.72, 0.85, 1.0][
                                   ([0.5, 0.6, 0.72, 0.85, 1.0].index(
                                       min([0.5, 0.6, 0.72, 0.85, 1.0],
                                           key=lambda v: abs(v - sim.render_scale)))
                                    + d) % 5]),
             "Baja la resolucion de la escena 3D. El HUD no se toca."),
            ("VEGETACION",
             lambda: "PINOS" if sim.forest.enabled else "SIN ARBOLES",
             lambda d: setattr(sim.forest, "enabled", not sim.forest.enabled),
             "Bosque procedural: se genera, no se almacena."),
            ("TEXTURA PROCEDURAL",
             lambda: "ACTIVA" if sim.mesh.texture else "COLOR PLANO",
             lambda d: setattr(sim.mesh, "texture", not sim.mesh.texture),
             "Color por altura, pendiente, ruido y orientacion."),
            ("SOMBREADO",
             lambda: "ACTIVO" if sim.mesh.shading else "PLANO",
             lambda d: (setattr(sim.mesh, "shading", not sim.mesh.shading),
                        setattr(sim.voxel, "shading", sim.mesh.shading)),
             "Luz difusa del sol y oclusion ambiental por cara."),
            ("NUBES",
             lambda: "VISIBLES" if sim.fx.show_clouds else "OCULTAS",
             lambda d: setattr(sim.fx, "show_clouds", not sim.fx.show_clouds),
             "Desactivadas por defecto."),
            ("MARCAS DE VIENTO",
             lambda: "VISIBLES" if sim.fx.wind_marks.enabled else "OCULTAS",
             lambda d: setattr(sim.fx.wind_marks, "enabled",
                               not sim.fx.wind_marks.enabled),
             "Trazos que flotan con el aire. F7 da lo mismo, mejor."),
            ("UNIDADES",
             lambda: sim.units.name,
             cycle_units,
             "Nudos y pies, metrico, o millas por hora."),
            ("HORA DEL DIA",
             lambda: sim.tod.preset_name(),
             cycle_hour,
             "El sol se calcula con astronomia real: latitud y fecha."),
            ("AVANCE DEL RELOJ",
             lambda: ("PARADO" if sim.tod.rate == 0
                      else f"x{sim.tod.rate*3600:.0f} REAL"),
             cycle_clock,
             "Deja correr el tiempo para ver amanecer o anochecer."),
            ("TOLERANCIA A LA G",
             gtol_name,
             cycle_gtol,
             "Sube el umbral del desvanecimiento. Para ensayar la cobra."),
            ("METEOROLOGIA",
             lambda: env.weather_name(),
             lambda d: env.set_weather(env.weather + d),
             "Viento, turbulencia, termicas y temperatura van juntos."),
            ("FLY-BY-WIRE",
             lambda: "CONECTADO" if sim.fbw.enabled else "DIRECTO",
             lambda d: setattr(sim.fbw, "enabled", not sim.fbw.enabled),
             "Sin el, el avion es inestable y diverge en ~2 s."),
            ("EMPUJE VECTORIAL",
             lambda: "ACTIVO" if sim.tvc.enabled else "BLOQUEADO",
             lambda d: setattr(sim.tvc, "enabled", not sim.tvc.enabled),
             "Toberas +-16 gr. Control cuando el ala ya no muerde."),
            ("LIMITADOR DE ALFA",
             lambda: ("NORMAL  28 gr", "SUPERMANIOBRA  42 gr",
                      "DESCONECTADO")[sim.fbw.maneuver_mode],
             lambda d: setattr(sim.fbw, "maneuver_mode",
                               (sim.fbw.maneuver_mode + d) % 3),
             "Desconectado permite la cobra. Tambien libera la G."),
            ("VECTORES DE FUERZA",
             lambda: "VISIBLES" if sim.show_forces else "OCULTOS",
             lambda d: setattr(sim, "show_forces", not sim.show_forces),
             "Dibuja L, D, T, W, Fc y la resultante en 3D."),
            ("TRAZA DE TRAYECTORIA",
             lambda: "VISIBLE" if sim.show_trail else "OCULTA",
             lambda d: setattr(sim, "show_trail", not sim.show_trail),
             "Estela de los ultimos 84 segundos de vuelo."),
            ("RADAR",
             lambda: "VISIBLE" if sim.show_radar else "OCULTO",
             lambda d: setattr(sim, "show_radar", not sim.show_radar),
             "Minimapa circular orientado al morro."),
            ("ESTRELLAS Y CIELO",
             lambda: "ACTIVO" if sim.show_sky else "PLANO",
             lambda d: setattr(sim, "show_sky", not sim.show_sky),
             "Se ven mejor cuanto mas alto vuelas. Es fisica real."),
            ("EFECTOS METEOROLOGICOS",
             lambda: "ACTIVOS" if sim.show_weather else "APAGADOS",
             lambda d: setattr(sim, "show_weather", not sim.show_weather),
             "Nubes, lluvia y relampagos segun la meteorologia."),
            ("MARCAS DE VIENTO",
             lambda: "VISIBLES" if sim.fx.wind_marks.enabled else "OCULTAS",
             lambda d: setattr(sim.fx.wind_marks, "enabled",
                               not sim.fx.wind_marks.enabled),
             "Particulas que flotan con el aire: hacen visible el viento."),
            ("EFECTO DE TUBO CRT",
             lambda: "ACTIVO" if sim.show_crt else "LIMPIO",
             lambda d: setattr(sim, "show_crt", not sim.show_crt),
             "Lineas de barrido y vinetado."),
        ]

    def update(self, dt):
        pass

    def handle(self, ev):
        if ev.type != pygame.KEYDOWN:
            return
        if ev.key in (pygame.K_ESCAPE, pygame.K_BACKSPACE):
            self.close = True
        elif ev.key in (pygame.K_UP, pygame.K_w):
            self.sel = (self.sel - 1) % len(self.rows)
        elif ev.key in (pygame.K_DOWN, pygame.K_s):
            self.sel = (self.sel + 1) % len(self.rows)
        elif ev.key in (pygame.K_RIGHT, pygame.K_d, pygame.K_RETURN, pygame.K_SPACE):
            self.rows[self.sel][2](+1)
        elif ev.key in (pygame.K_LEFT, pygame.K_a):
            self.rows[self.sel][2](-1)

    def draw(self, s):
        w, h = s.get_size()
        s.fill(VOID)
        cx = w // 2
        pygame.draw.rect(s, PHOS, (0, 0, w, 4))
        t = self.f.big.render("AJUSTES", True, PHOS)
        s.blit(t, (cx - t.get_width() // 2, 54))
        rule(s, cx - 300, cx + 300, 84, PHOS_LOW)

        y = 116
        for i, (label, get, _set, help_txt) in enumerate(self.rows):
            act = (i == self.sel)
            bw = 600
            x = cx - bw // 2
            if act:
                pygame.draw.rect(s, INK, (x - 8, y - 5, bw + 16, 28))
                pygame.draw.rect(s, PHOS, (x - 8, y - 5, 4, 28))
            col = BONE if act else STEEL
            s.blit(self.f.norm.render(label, True, col), (x + 6, y))
            val = self.f.bold.render(str(get()), True, PHOS if act else PHOS_DIM)
            s.blit(val, (x + bw - val.get_width(), y - 1))
            if act:
                s.blit(self.f.micro.render(help_txt.upper(), True, PHOS_DIM),
                       (x + 6, y + 13))
                y += 13
            y += 30

        foot = self.f.tiny.render(
            "FLECHAS  MOVER Y CAMBIAR      ESC  VOLVER",
            True, STEEL_DIM)
        s.blit(foot, (cx - foot.get_width() // 2, h - 34))
