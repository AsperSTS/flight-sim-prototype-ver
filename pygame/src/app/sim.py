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
from ..view.daynight import TimeOfDay
from ..view.sky import SkyGradient, Starfield
from ..view.terrain_mesh import TerrainMesh
from ..view.voxel import VoxelTerrain
from ..view.scenery import Carrier, PineForest
from ..view.weather_fx import WeatherFX, WindField, draw_wind_indicator
from ..combat.weapons import WeaponSystem
from ..combat.render_weapons import draw_weapons
from ..sound.sound_manager import SoundManager
from ..view.weather_fx import WeatherFX
from ..view import units
from ..view.theme import (AMBER, BONE, CYAN, INK, PHOS, PHOS_DIM, PHOS_LOW,
                          PHOS_MID, RED, STEEL, STEEL_DIM, VOID, Fonts,
                          PART_COLORS, block_label, make_scanlines,
                          make_vignette, rule)
from ..core.vecmath import clamp, move_toward

PHYS_HZ = 240.0
PHYS_DT = 1.0 / PHYS_HZ


HELP = [
    ("10", "VUELO  ·  MANO IZQUIERDA", None),
    (None, "W / S", "CABECEO: MORRO ABAJO / ARRIBA"),
    (None, "A / D", "ALABEO IZQUIERDA / DERECHA"),
    (None, "Q / E", "GUINADA  ·  PEDALES"),
    ("20", "POTENCIA  ·  MANO DERECHA", None),
    (None, "FLECHA ARRIBA", "MAS GAS  ·  PULSAR = +5%"),
    (None, "FLECHA ABAJO", "MENOS GAS  ·  PULSAR = -5%"),
    (None, "MAYUS IZQ", "POSTQUEMADOR  ·  MANTENER, SOLO AL 100%"),
    ("30", "ARMAMENTO", None),
    (None, "ESPACIO", "CANON 30 mm  ·  MANTENER = RAFAGA"),
    (None, "M", "LANZAR MISIL R-77"),
    ("40", "SISTEMAS", None),
    (None, "G", "TREN DE ATERRIZAJE"),
    (None, "B", "FRENOS EN TIERRA / AEROFRENOS EN VUELO"),
    (None, "MAYUS + P", "FRENO DE ESTACIONAMIENTO"),
    (None, "V", "FLAPS"),
    (None, "F", "FLY-BY-WIRE  ON / OFF"),
    (None, "X", "LIMITADOR DE ALFA  ·  3 MODOS (COBRA)"),
    (None, "T", "EMPUJE VECTORIAL  ON / OFF"),
    (None, "K", "FALLO DEL MOTOR IZQUIERDO"),
    ("50", "VISTA Y ANALISIS", None),
    (None, "TRACKPAD", "MOVER LA MIRILLA / LA VISTA"),
    (None, "+ / -  ·  RUEDA", "CAMPO DE VISION (FOV)"),
    (None, "CTRL + RUEDA", "ACERCAR / ALEJAR LA CAMARA"),
    (None, "C  ·  Z", "CAMBIAR CAMARA  ·  CENTRAR VISTA"),
    (None, "F7", "CAMPO DE VIENTO EN 3D"),
    (None, "F8", "RADAR"),
    (None, "H  ·  J", "VECTORES DE FUERZA  ·  TRAZA"),
    (None, "1 - 4", "PAGINAS DE LA LEYENDA"),
    ("60", "SIMULACION", None),
    (None, "P", "PAUSA"),
    (None, "[  /  ]", "CAMARA LENTA / TIEMPO NORMAL"),
    (None, "R  ·  MAYUS+R", "REINICIAR EN AIRE  ·  EN PISTA"),
    (None, "N", "CAMBIAR METEOROLOGIA"),
    (None, "F1  ·  ESC", "ESTA AYUDA  ·  VOLVER AL MENU"),
]


class Simulator:
    def __init__(self, screen, fonts, vehicle=vehicles.DEFAULT):
        """El simulador se construye alrededor de un PERFIL de vehiculo.

        Nada de aqui menciona al Su-57: pide su aerodinamica, su motor, su
        malla y su ley de mando al perfil. Cambiar de jet es cambiar el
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
        self.voxel = VoxelTerrain(self.env.terrain)
        self.mesh = TerrainMesh(self.env.terrain)
        # 0 = rejilla alambrica  ·  1 = malla suave  ·  2 = cubos
        self.terrain_mode = 1
        # 0=rejilla  1=malla suave (por defecto)  2=cubos
        self.forest = PineForest(self.env.terrain)
        self.carrier = Carrier(self.env.terrain)

        self.ac = AircraftRenderer(self.profile.build_mesh(),
                                   self.profile.build_gear())
        self.legend = Legend(self.fonts, screen.get_height())
        self.hud = HUD(self.fonts)
        self.radar = Radar()
        self.stars = Starfield()
        self.sky = SkyGradient()
        self.tod = TimeOfDay(hour=10.0)      # reloj del escenario
        self.fx = WeatherFX()
        self.wind_field = WindField()
        self.weapons = WeaponSystem()
        # El audio esta cableado pero desactivado: ver
        # su57/sound/sound_manager.py (SOUND_ENABLED)
        self.audio = SoundManager()
        self.audio.start_loops()
        self.fx = WeatherFX()
        self.wind_field = WindField()
        self.weapons = WeaponSystem()
        # El audio esta cableado pero desactivado: ver
        # su57/sound/sound_manager.py (SOUND_ENABLED)
        self.audio = SoundManager()
        self.audio.start_loops()
        self.units = units.METRICO      # km/h y metros por defecto
        self.contacts = world_contacts(self.env.terrain)

        self.paused = False
        self.time_scale = 1.0
        self.show_forces = True
        self.show_trail = True
        self.show_help = False
        self.settings_open = False
        self.settings_panel = None    # lo inyecta App
        self.show_radar = True
        self.show_sky = True
        self.show_crt = True
        self.show_weather = True
        self.show_wind_field = False
        # Escala de render de la ESCENA 3D. El HUD y la leyenda van
        # siempre a resolucion nativa: el texto escalado se ve fatal.
        self.render_scale = 0.72
        self._scene = None
        self.g_tolerance = 1.0    # multiplicador de resistencia a la G
        self.trail = []
        self._trail_acc = 0.0
        self.running = True
        self.msg = ""
        self.msg_t = 0.0
        self.exit_to_menu = False
        self._last_space = -9.9      # para detectar la doble pulsacion

        self._layout(*screen.get_size())

    # ------------------------------------------------------------------
    def start(self, on_runway: bool):
        """Coloca el jet en la situacion inicial elegida en el menu."""
        self.dyn.reset(in_air=not on_runway)
        self.fbw.reset()
        self.weapons.reload()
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
                # Boton pulsado = puntería fina. En un trackpad, arrastrar
                # con un dedo mientras se pulsa es el gesto natural para
                # ajustar con precision.
                if pygame.mouse.get_pressed()[0]:
                    dx *= 0.30
                    dy *= 0.30
                self.cam.mouse_look(dx, dy)
            elif ev.type == pygame.MOUSEWHEEL:
                # TRACKPAD DE MAC. Un trackpad genera muchos eventos pequenos
                # por gesto, no clics discretos como una rueda: si cada uno
                # aplicase un paso completo, el zoom saltaria de golpe.
                #
                # `precise_y` (SDL 2.0.18+) trae el desplazamiento real en
                # fracciones; se usa cuando esta disponible y se escala para
                # que un gesto normal de dos dedos recorra un rango util.
                fine = getattr(ev, "precise_y", None)
                amount = fine if fine is not None else float(ev.y)
                if pygame.key.get_mods() & pygame.KMOD_CTRL:
                    # Ctrl + dos dedos: acercar/alejar la camara externa.
                    # En macOS este gesto es tambien el zoom del sistema, asi
                    # que el pellizco puede llegar aqui como Ctrl+rueda.
                    self.cam.zoom(amount * 0.5)
                else:
                    self.cam.zoom_fov(-amount * 0.5)
            elif ev.type == pygame.KEYDOWN:
                self._keydown(ev)

    def _keydown(self, ev):
        k = ev.key
        # Con el panel abierto, las flechas y Enter son suyos
        if self.settings_open and self.settings_panel is not None:
            if k in (pygame.K_F2, pygame.K_TAB, pygame.K_ESCAPE):
                self.settings_open = False
                return
            self.settings_panel.handle(ev)
            return
        mods = pygame.key.get_mods()
        c = self.controls
        if k == pygame.K_ESCAPE:
            self.exit_to_menu = True
        elif k == pygame.K_F1:
            self.show_help = not self.show_help
        elif k in (pygame.K_F2, pygame.K_TAB):
            # Ajustes EN VUELO: se superponen y el avion sigue volando.
            self.settings_open = not self.settings_open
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
        elif k == pygame.K_UP:
            c.throttle = clamp(round(c.throttle * 20 + 1) / 20.0, 0.0, 1.0)
        elif k == pygame.K_DOWN:
            c.throttle = clamp(round(c.throttle * 20 - 1) / 20.0, 0.0, 1.0)
        elif k == pygame.K_m:
            self.weapons.launch_missile(self.dyn, self.contacts)
        elif k == pygame.K_F7:
            self.show_wind_field = not self.show_wind_field
            self.notify("CAMPO DE VIENTO " + ("ON" if self.show_wind_field else "OFF"))
        elif k in (pygame.K_PLUS, pygame.K_EQUALS, pygame.K_KP_PLUS):
            self.cam.zoom_fov(-1)
            self.notify(f"FOV {math.degrees(self.cam.fov):.0f} gr")
        elif k in (pygame.K_MINUS, pygame.K_KP_MINUS):
            self.cam.zoom_fov(+1)
            self.notify(f"FOV {math.degrees(self.cam.fov):.0f} gr")
        elif k == pygame.K_p and (mods & pygame.KMOD_SHIFT):
            c.parking_brake = not c.parking_brake
            self.notify("FRENO DE ESTACIONAMIENTO "
                        + ("PUESTO" if c.parking_brake else "SUELTO")); return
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
            self.fbw.maneuver_mode = (self.fbw.maneuver_mode + 1) % 3
            self.notify(("LIMITADOR NORMAL  ·  ALFA 28",
                         "SUPERMANIOBRA  ·  ALFA 42",
                         "LIMITADOR DESCONECTADO  ·  ALFA LIBRE")[
                             self.fbw.maneuver_mode])
        elif k == pygame.K_t:
            self.tvc.enabled = not self.tvc.enabled
            self.notify("EMPUJE VECTORIAL " + ("ON" if self.tvc.enabled else "OFF"))
        elif k == pygame.K_k:
            self.dyn.prop.failed[0] = not self.dyn.prop.failed[0]
            self.notify("MOTOR IZQUIERDO " +
                        ("PARADO" if self.dyn.prop.failed[0] else "RECUPERADO"))
        elif k == pygame.K_F8:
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

        # MANO IZQUIERDA (WASD + QE) = superficies de vuelo.
        # W empuja el morro abajo y S lo sube, como una palanca real: se
        # empuja hacia delante para picar.
        c.pitch = axis(c.pitch, pygame.K_s, pygame.K_w)
        c.roll = axis(c.roll, pygame.K_d, pygame.K_a)
        c.yaw = axis(c.yaw, pygame.K_e, pygame.K_q)

        # MANO DERECHA (flechas) = potencia. Mantener acelera de forma
        # continua; una pulsacion suelta da el escalon de 5 % (ver _keydown).
        if keys[pygame.K_UP]:
            c.throttle = clamp(c.throttle + 0.55 * dt, 0.0, 1.0)
        if keys[pygame.K_DOWN]:
            c.throttle = clamp(c.throttle - 0.55 * dt, 0.0, 1.0)

        # POSTQUEMADOR: Mayus izquierdo MANTENIDO, y solo con el gas al tope.
        # Al soltarlo vuelve a empuje militar, que es como funciona el tope
        # fisico del mando de gases de un caza.
        c.afterburner = keys[pygame.K_LSHIFT] and c.throttle > 0.98

        # FRENOS / AEROFRENOS con B: en tierra frena rueda, en aire despliega
        # los aerofrenos. Una sola tecla porque conceptualmente es lo mismo:
        # "quiero frenar".
        braking = keys[pygame.K_b]
        on_gnd = self.dyn.tel.on_ground
        c.brakes = move_toward(c.brakes, 1.0 if (braking and on_gnd) else 0.0,
                               4.0 * dt)
        c.speedbrake = move_toward(c.speedbrake,
                                   1.0 if (braking and not on_gnd) else 0.0,
                                   2.0 * dt)

        # ARMAS: espacio mantenido = rafaga continua de canon
        self.weapons.trigger(keys[pygame.K_SPACE], self.dyn, dt)


    # ------------------------------------------------------------------
    def physics(self, dt):
        steps = int(dt / PHYS_DT) + 1
        steps = min(steps, 12)              # nunca bloquear el bucle
        h = dt / steps
        for _ in range(steps):
            t = self.dyn.tel
            self.fbw.update(h, self.controls.pitch, self.controls.roll,
                            self.controls.yaw, t, on_ground=t.on_ground)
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
        if self.render_scale >= 0.99:
            s.blit(self.sky.surface(rect.w, rect.h, t.altitude, self.tod),
                   rect.topleft)

        # --- ESCALA DE RENDER ---------------------------------------------
        # La escena 3D se dibuja en una superficie mas pequena y se estira al
        # final. Rellenar poligonos por software cuesta proporcionalmente al
        # numero de PIXELES: a 0.72 son la mitad, y el terreno de bloques es
        # justo lo que se come ese presupuesto. El HUD no pasa por aqui.
        scene_rect = rect
        if self.render_scale < 0.99:
            sw = max(64, int(rect.w * self.render_scale))
            sh = max(64, int(rect.h * self.render_scale))
            if self._scene is None or self._scene.get_size() != (sw, sh):
                self._scene = pygame.Surface((sw, sh))
            self._scene.blit(pygame.transform.scale(
                self.sky.surface(rect.w, rect.h, t.altitude, self.tod),
                (sw, sh)), (0, 0))
            self.r.surf = self._scene
            self.r.set_viewport(0, 0, sw, sh)
            scene_rect = self.r.view_rect

        self.r.begin(self.cam)
        if self.show_sky:
            # Las estrellas van ANTES que el terreno: estan infinitamente
            # lejos, asi que cualquier cosa las tapa.
            self.stars.draw(self.r.surf, self.r, scene_rect, t.altitude, self.tod)
        clip = s.get_clip()
        s.set_clip(rect)

        # Terreno: cubos (estilo Minecraft) o rejilla alambrica
        if self.terrain_mode == 0:
            self.world.draw(self.r, self.dyn.pos, t.altitude, self.tod)
            self.carrier.draw(self.r, self.tod)
            self.forest.draw(self.r, scene_rect, self.dyn.pos, self.tod)
        else:
            # El plano de horizonte lejano va SIEMPRE, tambien en modo cubos.
            # Los cubos solo cubren unos km; mas alla se veia el degradado
            # gris del cielo ocupando toda la mitad inferior de la pantalla,
            # que es lo que hacia parecer que el suelo no existia.
            self.world._draw_horizon(self.r, self.dyn.pos, t.altitude, self.tod)
            self.voxel.draw(self.r, scene_rect, self.dyn.pos, self.tod)
            if self.terrain_mode == 2:
                self.world.draw(self.r, self.dyn.pos, t.altitude, self.tod,
                                solid=False)
            self.carrier.draw(self.r, self.tod)
            self.forest.draw(self.r, scene_rect, self.dyn.pos, self.tod)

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

        if self.show_weather:
            self.fx.draw_world(self.r, scene_rect, self.env, self.dyn.pos, self.tod)

        self.wind_field.enabled = self.show_wind_field
        self.wind_field.draw(self.r, scene_rect, self.env, self.dyn.pos, self.tod)
        draw_weapons(self.r, self.weapons, self.cam.pos)

        draw_force_vectors(self.r, t, self.dyn.pos, self.show_forces and not hide)

        if self.show_weather:
            self.fx.draw_screen(s, self.r, rect, self.env, t, self.tod)
        # Volcar la escena escalada y devolver el renderer a resolucion
        # nativa, para que el HUD proyecte con la geometria correcta.
        if self.render_scale < 0.99 and self._scene is not None:
            s.blit(pygame.transform.smoothscale(self._scene, rect.size),
                   rect.topleft)
            self.r.surf = s
            self.r.set_viewport(rect.x, rect.y, rect.w, rect.h)
            self.r.begin(self.cam)

        s.set_clip(clip)

        # Efecto de tubo: viñeta y lineas de barrido sobre la escena 3D.
        # Van ANTES del HUD para que la simbologia quede nitida encima.
        if self.show_crt:
            s.blit(self._vig, rect.topleft)
            s.blit(self._scan, rect.topleft)

        self.hud.draw(s, self.r, t, self.cam, self)
        draw_wind_indicator(s, rect, self.fonts, t, self.units)
        if self.show_radar:
            self.radar.draw(s, rect, t, self.dyn.pos, self.env.terrain,
                            self.contacts)
        self.legend.draw(s, t, self)
        self._status_bar(s)
        if self.settings_open and self.settings_panel is not None:
            self._settings_overlay(s)
        self._settings_button(s)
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
        txt = self.fonts.huge.render("PERDIDA DEL JET", True, RED)
        sub = self.fonts.norm.render(
            f"{self.dyn.crash_reason.upper()}   ·   [R] REINICIAR", True, BONE)
        cx, cy = rect.centerx, rect.centery
        bw = max(txt.get_width(), sub.get_width()) + 60
        pygame.draw.rect(s, VOID, (cx - bw // 2, cy - 44, bw, 88))
        pygame.draw.rect(s, RED, (cx - bw // 2, cy - 44, bw, 88), 2)
        s.blit(txt, (cx - txt.get_width() // 2, cy - 30))
        s.blit(sub, (cx - sub.get_width() // 2, cy + 12))

    def _settings_button(self, s):
        """Pestana de ajustes, arriba a la derecha. Siempre visible."""
        rect = self.r.view_rect
        lbl = self.fonts.tiny.render("F2  AJUSTES", True,
                                     VOID if self.settings_open else PHOS_MID)
        w, h = lbl.get_width() + 18, 18
        x, y = rect.right - w - 10, rect.top + 8
        pygame.draw.rect(s, PHOS if self.settings_open else INK, (x, y, w, h))
        pygame.draw.rect(s, PHOS_DIM, (x, y, w, h), 1)
        s.blit(lbl, (x + 9, y + 3))
        self._settings_rect = pygame.Rect(x, y, w, h)

    def _settings_overlay(self, s):
        """Ajustes superpuestos al vuelo. El avion NO se detiene: se puede
        cambiar la distancia de renderizado y ver el efecto al instante."""
        rect = self.r.view_rect
        panel = self.settings_panel
        rows = panel.rows
        w = 430
        h = 34 + len(rows) * 21 + 30
        x = rect.right - w - 10
        y = rect.top + 30
        bg = pygame.Surface((w, h), pygame.SRCALPHA)
        bg.fill((6, 10, 8, 238))
        s.blit(bg, (x, y))
        pygame.draw.rect(s, PHOS, (x, y, w, h), 1)
        pygame.draw.rect(s, PHOS, (x, y, w, 20))
        s.blit(self.fonts.head.render("AJUSTES EN VUELO", True, VOID), (x + 10, y + 3))
        yy = y + 28
        for i, (label, get, _set, help_txt) in enumerate(rows):
            act = (i == panel.sel)
            if act:
                pygame.draw.rect(s, (14, 26, 18), (x + 4, yy - 3, w - 8, 20))
                pygame.draw.rect(s, PHOS, (x + 4, yy - 3, 3, 20))
            s.blit(self.fonts.small.render(label, True, BONE if act else STEEL),
                   (x + 14, yy))
            vs = self.fonts.bold.render(str(get()), True, PHOS if act else PHOS_DIM)
            s.blit(vs, (x + w - 12 - vs.get_width(), yy - 1))
            yy += 21
        foot = self.fonts.micro.render(
            "FLECHAS MOVER Y CAMBIAR   ·   F2 CERRAR", True, STEEL_DIM)
        s.blit(foot, (x + 14, y + h - 16))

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
        self.weapons.update(frame, self.env.terrain, self.contacts)
        self.audio.update(self.dyn.tel, self.controls)
        self.tod.update(frame)
        if self.show_weather:
            self.fx.update(frame, self.env, self.dyn.tel, self.r.view_rect)
        self.dyn.g_tolerance = self.g_tolerance
        self.clock.tick()
        self.cam.update(frame, self.dyn.pos, self.dyn.quat, self.dyn.tel.v_ned)


def main():
    from .app import main as run
    return run()
