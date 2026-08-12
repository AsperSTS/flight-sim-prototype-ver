"""
Bucle principal: entrada, integracion a paso fijo y dibujo.

La fisica corre a 240 Hz pase lo que pase con los fotogramas. Si el dibujo
se ralentiza se ejecutan mas subpasos, nunca un paso mas largo: un dt grande
en un avion inestable con 250 gr/s de alabeo hace explotar la integracion.
"""

import math
import sys
import numpy as np
import pygame

from .. import vehicles
from ..core.dynamics import Controls, FlightDynamics
from ..core.environment import Environment
from ..view.hud import HUD, Legend, draw_force_vectors
from ..view.radar import Radar, world_contacts
from ..view.render import AircraftRenderer, Camera, Renderer, WorldRenderer
from ..view.sky import SkyGradient, Starfield
from ..view.theme import (AMBER, BONE, CYAN, INK, PHOS, PHOS_DIM, PHOS_LOW, PHOS_MID,
                    RED, STEEL, VOID, Fonts, PART_COLORS, block_label,
                    make_scanlines, make_vignette, rule)
from ..core.vecmath import clamp, move_toward

PHYS_HZ = 240.0
PHYS_DT = 1.0 / PHYS_HZ


HELP = [
    ("10", "VUELO", None),
    (None, "W / S", "CABECEO: MORRO ABAJO / ARRIBA"),
    (None, "A / D", "ALABEO IZQUIERDA / DERECHA"),
    (None, "Q / E", "GUINADA  ·  PEDALES"),
    (None, "MAYUS / CTRL", "MAS / MENOS GAS"),
    (None, "TAB", "POSTCOMBUSTION  ·  MANTENER"),
    ("20", "SISTEMAS", None),
    (None, "G", "TREN DE ATERRIZAJE"),
    (None, "B", "AEROFRENOS  ·  MANTENER"),
    (None, "V", "FLAPS"),
    (None, "ESPACIO", "FRENOS DE RUEDA"),
    (None, "F", "FLY-BY-WIRE  ON / OFF"),
    (None, "X", "SUPERMANIOBRA  ·  LIBERA ALFA"),
    (None, "T", "EMPUJE VECTORIAL  ON / OFF"),
    (None, "K", "FALLO DEL MOTOR IZQUIERDO"),
    ("30", "VISTA Y ANALISIS", None),
    (None, "TRACKPAD", "MOVER LA MIRILLA / LA VISTA"),
    (None, "C", "CAMBIAR CAMARA"),
    (None, "RUEDA", "ACERCAR / ALEJAR"),
    (None, "Z", "CENTRAR LA VISTA"),
    (None, "H", "VECTORES DE FUERZA"),
    (None, "J", "TRAZA DE LA TRAYECTORIA"),
    (None, "1 - 4", "PAGINAS DE LA LEYENDA"),
    ("40", "SIMULACION", None),
    (None, "P", "PAUSA"),
    (None, "[  /  ]", "CAMARA LENTA / TIEMPO NORMAL"),
    (None, "R", "REINICIAR EN EL AIRE"),
    (None, "MAYUS + R", "REINICIAR EN PISTA"),
    (None, "N", "CAMBIAR METEOROLOGIA"),
    (None, "F1", "ESTA AYUDA"),
    (None, "ESC", "SALIR"),
]


class Simulator:
    def __init__(self, screen, fonts, vehicle=vehicles.DEFAULT):
        """El simulador se construye alrededor de un PERFIL de vehiculo.

        Nada de aqui menciona al Su-57: pide su aerodinamica, su motor, su
        malla y su ley de mando al perfil. Cambiar de aparato es cambiar el
        argumento `vehicle`.
        """
        self.screen = screen
        self.fonts = fonts
        self.clock = pygame.time.Clock()
        self.profile = vehicles.get(vehicle)
        self.cfg = self.profile.config

        self.env = Environment()
        self.dyn = FlightDynamics(self.env, profile=self.profile)
        self.fbw = self.profile.control_law(self.cfg)
        self.tvc = self.profile.tvc()
        self.controls = Controls()

        self.cam = Camera()
        self.r = Renderer(screen)
        self.world = WorldRenderer(self.env.terrain)
        self.ac = AircraftRenderer(self.profile.build_mesh(),
                                   self.profile.build_gear())
        self.legend = Legend(self.fonts, screen.get_height())
        self.hud = HUD(self.fonts)
        self.radar = Radar()
        self.stars = Starfield()
        self.sky = SkyGradient()
        self.contacts = world_contacts(self.env.terrain)

        self.paused = False
        self.time_scale = 1.0
        self.show_forces = True
        self.show_trail = True
        self.show_help = False
        self.show_radar = True
        self.show_sky = True
        self.show_crt = True
        self.trail = []
        self._trail_acc = 0.0
        self.running = True
        self.msg = ""
        self.msg_t = 0.0
        self.exit_to_menu = False

        self._layout(*screen.get_size())

    # ------------------------------------------------------------------
    def start(self, on_runway: bool):
        """Coloca el aparato en la situacion inicial elegida en el menu."""
        self.dyn.reset(in_air=not on_runway)
        self.fbw.reset()
        self.trail.clear()
        c = self.controls
        c.pitch = c.roll = c.yaw = 0.0
        c.speedbrake = c.brakes = 0.0
        c.afterburner = False
        if on_runway:
            c.gear, c.flaps, c.throttle = 1.0, 1.0, 0.0
        else:
            c.gear, c.flaps, c.throttle = 0.0, 0.0, 0.65
        # Telemetria coherente ANTES del primer paso: si no, la ley de mando
        # arranca con datos de la situacion anterior y pega un tiron.
        self.tvc.reset()
        self.dyn.prime(c, self.tvc)

    # ------------------------------------------------------------------
    def _layout(self, w, h):
        self.W, self.H = w, h
        self.r.resize(w, h)
        vw, vh = w - self.legend.W - 1, h
        self.r.set_viewport(self.legend.W + 1, 0, vw, vh)
        self.legend.h = h
        # Las capas de tubo se precalculan al cambiar de tamano, nunca
        # por cuadro: son cientos de primitivas con canal alfa.
        self._scan = make_scanlines(vw, vh)
        self._vig = make_vignette(vw, vh)

    def notify(self, text):
        self.msg = text
        self.msg_t = 2.6

    # ------------------------------------------------------------------
    def handle_event(self, ev):
        """Un evento. El bucle y la ventana son responsabilidad de App."""
        if True:
            if ev.type == pygame.MOUSEMOTION:
                # El trackpad mueve la mirilla. Con boton pulsado, mas fino.
                dx, dy = ev.rel
                if pygame.mouse.get_pressed()[0]:
                    dx *= 0.35
                    dy *= 0.35
                self.cam.mouse_look(dx, dy)
            elif ev.type == pygame.MOUSEWHEEL:
                self.cam.zoom(ev.y)
            elif ev.type == pygame.KEYDOWN:
                self._keydown(ev)

    def _keydown(self, ev):
        k = ev.key
        mods = pygame.key.get_mods()
        c = self.controls
        if k == pygame.K_ESCAPE:
            self.exit_to_menu = True
        elif k == pygame.K_F1:
            self.show_help = not self.show_help
        elif k == pygame.K_p:
            self.paused = not self.paused
            self.notify("PAUSA" if self.paused else "REANUDADO")
        elif k == pygame.K_LEFTBRACKET:
            self.time_scale = max(0.05, self.time_scale * 0.5)
            self.notify(f"Tiempo x{self.time_scale:.2f}")
        elif k == pygame.K_RIGHTBRACKET:
            self.time_scale = min(1.0, self.time_scale * 2.0)
            self.notify(f"Tiempo x{self.time_scale:.2f}")
        elif k == pygame.K_c:
            self.cam.cycle()
        elif k == pygame.K_z:
            self.cam.center_look()
        elif k == pygame.K_h:
            self.show_forces = not self.show_forces
            self.notify(f"Vectores de fuerza {'ON' if self.show_forces else 'OFF'}")
        elif k == pygame.K_j:
            self.show_trail = not self.show_trail
            if not self.show_trail:
                self.trail.clear()
        elif k == pygame.K_g:
            c.gear = 0.0 if c.gear > 0.5 else 1.0
            self.notify("TREN ABAJO" if c.gear > 0.5 else "TREN ARRIBA")
        elif k == pygame.K_v:
            c.flaps = 0.0 if c.flaps > 0.5 else 1.0
            self.notify("FLAPS " + ("FUERA" if c.flaps > 0.5 else "DENTRO"))
        elif k == pygame.K_f:
            self.fbw.enabled = not self.fbw.enabled
            self.fbw.reset()
            self.notify("FBW CONECTADO" if self.fbw.enabled
                        else "FBW FUERA · avion inestable, buena suerte")
        elif k == pygame.K_x:
            self.fbw.supermaneuver = not self.fbw.supermaneuver
            self.notify("SUPERMANIOBRA " + ("ON" if self.fbw.supermaneuver else "OFF"))
        elif k == pygame.K_t:
            self.tvc.enabled = not self.tvc.enabled
            self.notify("EMPUJE VECTORIAL " + ("ON" if self.tvc.enabled else "OFF"))
        elif k == pygame.K_k:
            self.dyn.prop.failed[0] = not self.dyn.prop.failed[0]
            self.notify("MOTOR IZQUIERDO " +
                        ("PARADO" if self.dyn.prop.failed[0] else "RECUPERADO"))
        elif k == pygame.K_m:
            self.show_radar = not self.show_radar
            self.notify("RADAR " + ("ON" if self.show_radar else "OFF"))
        elif k == pygame.K_COMMA:
            self.radar.cycle_scale(-1)
            self.notify(f"ALCANCE RADAR {self.radar.range_m/1000:.1f} km")
        elif k == pygame.K_PERIOD:
            self.radar.cycle_scale(+1)
            self.notify(f"ALCANCE RADAR {self.radar.range_m/1000:.1f} km")
        elif k == pygame.K_n:
            self.env.cycle_weather()
            self.notify(f"METEOROLOGIA: {self.env.weather_name()}")
        elif k == pygame.K_r:
            self.dyn.reset(in_air=not (mods & pygame.KMOD_SHIFT))
            self.fbw.reset()
            self.trail.clear()
            if mods & pygame.KMOD_SHIFT:
                c.gear, c.flaps, c.throttle = 1.0, 1.0, 0.0
                self.notify("REINICIO EN PISTA")
            else:
                c.gear, c.flaps, c.throttle = 0.0, 0.0, 0.65
                self.notify("REINICIO EN VUELO")
        elif pygame.K_1 <= k <= pygame.K_4:
            self.legend.page = k - pygame.K_1

    # ------------------------------------------------------------------
    def read_inputs(self, dt):
        """Palanca virtual con inercia: las teclas no son un interruptor."""
        keys = pygame.key.get_pressed()
        c = self.controls
        RATE = 3.4          # velocidad a la que se mueve la palanca
        CENTER = 2.6        # velocidad de autocentrado

        def axis(cur, pos, neg):
            if keys[pos] and not keys[neg]:
                return move_toward(cur, 1.0, RATE * dt)
            if keys[neg] and not keys[pos]:
                return move_toward(cur, -1.0, RATE * dt)
            return move_toward(cur, 0.0, CENTER * dt)

        # W = morro abajo, S = morro arriba (como una palanca real que se
        # empuja hacia delante para picar)
        c.pitch = axis(c.pitch, pygame.K_s, pygame.K_w)
        c.roll = axis(c.roll, pygame.K_d, pygame.K_a)
        c.yaw = axis(c.yaw, pygame.K_e, pygame.K_q)

        if keys[pygame.K_LSHIFT] or keys[pygame.K_RSHIFT]:
            c.throttle = clamp(c.throttle + 0.55 * dt, 0.0, 1.0)
        if keys[pygame.K_LCTRL] or keys[pygame.K_RCTRL]:
            c.throttle = clamp(c.throttle - 0.55 * dt, 0.0, 1.0)
        c.afterburner = keys[pygame.K_TAB] and c.throttle > 0.9
        c.speedbrake = move_toward(c.speedbrake, 1.0 if keys[pygame.K_b] else 0.0, 2.0 * dt)
        c.brakes = 1.0 if keys[pygame.K_SPACE] else 0.0

    # ------------------------------------------------------------------
    def physics(self, dt):
        steps = int(dt / PHYS_DT) + 1
        steps = min(steps, 12)              # nunca bloquear el bucle
        h = dt / steps
        for _ in range(steps):
            t = self.dyn.tel
            self.fbw.update(h, self.controls.pitch, self.controls.roll,
                            self.controls.yaw, t)
            self.dyn.step(h, self.controls, self.fbw, self.tvc)
            if self.dyn.crashed:
                break

    # ------------------------------------------------------------------
    def draw(self):
        s = self.screen
        s.fill(VOID)
        t = self.dyn.tel
        rect = self.r.view_rect

        # --- Cielo: degradado cacheado + estrellas + sol -------------------
        s.blit(self.sky.surface(rect.w, rect.h, t.altitude), rect.topleft)

        self.r.begin(self.cam)
        if self.show_sky:
            # Las estrellas van ANTES que el terreno: estan infinitamente
            # lejos, asi que cualquier cosa las tapa.
            self.stars.draw(s, self.r, rect, t.altitude)
        clip = s.get_clip()
        s.set_clip(rect)

        self.world.draw(self.r, self.dyn.pos, t.altitude)

        if self.show_trail and len(self.trail) > 1:
            # La traza se apaga hacia el pasado: el presente es el mas brillante
            pts = self.trail
            n = len(pts)
            for i in range(n - 1):
                f = i / n
                col = (0, int(30 + 150 * f), int(20 + 90 * f))
                self.r.draw_polyline_world([pts[i], pts[i + 1]], col, 1)

        # En cabina no se dibuja el propio avion: estas dentro de el
        hide = (self.cam.mode == Camera.COCKPIT)
        tint = 0.40 if self.dyn.crashed else 1.0
        self.ac.draw(self.r, self.dyn.pos, self.dyn.quat, self.controls.gear,
                     hide=hide, tint=tint)

        draw_force_vectors(self.r, t, self.dyn.pos, self.show_forces and not hide)

        s.set_clip(clip)

        # Efecto de tubo: viñeta y lineas de barrido sobre la escena 3D.
        # Van ANTES del HUD para que la simbologia quede nitida encima.
        if self.show_crt:
            s.blit(self._vig, rect.topleft)
            s.blit(self._scan, rect.topleft)

        self.hud.draw(s, self.r, t, self.cam, self)
        if self.show_radar:
            self.radar.draw(s, rect, t, self.dyn.pos, self.env.terrain,
                            self.contacts)
        self.legend.draw(s, t, self)
        self._status_bar(s)
        if self.show_help:
            self._help(s)
        if self.msg_t > 0:
            self._toast(s)
        if self.dyn.crashed:
            self._crash_banner(s, rect)
        pygame.display.flip()

    # ------------------------------------------------------------------
    def _status_bar(self, s):
        """Barra de estado inferior: el 'pie de teletipo'."""
        y = self.H - 21
        pygame.draw.rect(s, INK, (self.legend.W + 1, y, self.W, 21))
        rule(s, self.legend.W + 1, self.W, y, PHOS_LOW)
        t = self.dyn.tel
        bits = [
            (f"{self.clock.get_fps():3.0f} FPS", STEEL),
            (f"FISICA {PHYS_HZ:.0f} HZ", STEEL),
            (f"T+{t.t:07.1f} S", PHOS_MID),
            (f"ESCALA x{self.time_scale:g}", AMBER if self.time_scale < 1 else STEEL),
            (self.env.weather_name(), CYAN),
            (f"MASA {t.mass:.0f} KG", STEEL),
        ]
        if self.paused:
            bits.append(("== PAUSA ==", AMBER))
        x = self.legend.W + 14
        for txt, col in bits:
            surf = self.fonts.tiny.render(txt, True, col)
            s.blit(surf, (x, y + 5))
            x += surf.get_width() + 8
            pygame.draw.rect(s, PHOS_LOW, (x, y + 5, 1, 9))
            x += 8

    def _toast(self, s):
        """Aviso momentaneo: bloque invertido, imposible de no ver."""
        surf = self.fonts.bold.render(self.msg.upper(), True, VOID)
        w, h = surf.get_width() + 24, 24
        x = self.legend.W + (self.W - self.legend.W) // 2 - w // 2
        y = 84
        pygame.draw.rect(s, PHOS, (x, y, w, h))
        pygame.draw.rect(s, VOID, (x + 3, y + 3, 3, h - 6))
        s.blit(surf, (x + 12, y + 5))

    def _crash_banner(self, s, rect):
        txt = self.fonts.huge.render("PERDIDA DEL APARATO", True, RED)
        sub = self.fonts.norm.render(
            f"{self.dyn.crash_reason.upper()}   ·   [R] REINICIAR", True, BONE)
        cx, cy = rect.centerx, rect.centery
        bw = max(txt.get_width(), sub.get_width()) + 60
        pygame.draw.rect(s, VOID, (cx - bw // 2, cy - 44, bw, 88))
        pygame.draw.rect(s, RED, (cx - bw // 2, cy - 44, bw, 88), 2)
        s.blit(txt, (cx - txt.get_width() // 2, cy - 30))
        s.blit(sub, (cx - sub.get_width() // 2, cy + 12))

    def _help(self, s):
        w, h = 480, 648
        x = self.legend.W + (self.W - self.legend.W) // 2 - w // 2
        y = max(10, self.H // 2 - h // 2)
        pygame.draw.rect(s, VOID, (x, y, w, h))
        pygame.draw.rect(s, PHOS, (x, y, w, h), 2)
        pygame.draw.rect(s, PHOS, (x, y, w, 24))
        s.blit(self.fonts.head.render("MANUAL DE MANDOS", True, VOID), (x + 14, y + 5))
        s.blit(self.fonts.tiny.render("F1 CERRAR", True, VOID),
               (x + w - 74, y + 7))
        yy = y + 36
        for num, key, desc in HELP:
            if desc is None:
                yy += 5
                yy = block_label(s, self.fonts.head, x + 14, yy, num, key,
                                 PHOS, w - 28)
                continue
            s.blit(self.fonts.norm.render(key, True, AMBER), (x + 26, yy))
            s.blit(self.fonts.norm.render(desc, True, STEEL), (x + 168, yy))
            yy += 16

    # ------------------------------------------------------------------
    def update(self, frame):
        """Avanza un cuadro. La llama App; aqui no hay bucle propio."""
        self.read_inputs(frame)
        if not self.paused:
            dt = frame * self.time_scale
            self.physics(dt)
            self.msg_t = max(0.0, self.msg_t - frame)
            # Traza de la trayectoria: un punto cada 0.12 s
            self._trail_acc += dt
            if self.show_trail and self._trail_acc > 0.12:
                self._trail_acc = 0.0
                self.trail.append(self.dyn.pos.copy())
                if len(self.trail) > 700:
                    self.trail.pop(0)
        self.clock.tick()
        self.cam.update(frame, self.dyn.pos, self.dyn.quat, self.dyn.tel.v_ned)


def main():
    from .app import main as run
    return run()
