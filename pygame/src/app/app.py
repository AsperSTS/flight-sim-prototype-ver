"""
Aplicacion: ventana, maquina de estados y bucle principal.

Separada del simulador a proposito. `Simulator` solo sabe de fisica y
dibujo de la escena; `App` sabe de pantallas, entrada global y del ciclo de
vida del programa. Anadir una pantalla nueva no toca la fisica, y cambiar la
fisica no toca el menu.
"""

import sys

import pygame

from .. import vehicles
from ..view.theme import Fonts, VOID
from .sim import Simulator
from .states import FLIGHT, LOADING, MENU, SETTINGS, LoadingScreen, Menu, Settings


class App:
    def __init__(self, width=1600, height=940, vehicle=vehicles.DEFAULT):
        pygame.init()
        pygame.display.set_caption("Su-57 · Simulador de dinamica de vuelo")
        self.screen = pygame.display.set_mode((width, height), pygame.RESIZABLE)
        self.clock = pygame.time.Clock()
        self.fonts = Fonts()
        self.vehicle = vehicle
        self.running = True

        self.sim = None
        self.menu = None
        self.settings = None
        self.state = LOADING
        self.loading = LoadingScreen(self.fonts, self._tasks())

    # ------------------------------------------------------------------
    def _tasks(self):
        """Lo que la pantalla de carga construye de verdad, en orden."""
        box = {}

        def profile():
            box['profile'] = vehicles.get(self.vehicle)

        def build_sim():
            box['sim'] = Simulator(self.screen, self.fonts, self.vehicle)

        def warm_atmosphere():
            from ..core.atmosphere import atmosphere
            for h in range(0, 32000, 25):
                atmosphere(float(h))     # rellena la cache de una vez

        def build_terrain():
            box['sim'].world.build_grid(0.0, 0.0, 3000.0)

        def build_menu():
            self.menu = Menu(self.fonts, box['profile'])
            self.sim = box['sim']
            self.settings = Settings(self.fonts, self.sim)
            # El mismo objeto sirve para la pantalla de ajustes y
            # para el panel superpuesto en vuelo: una sola fuente
            # de verdad, imposible que se desincronicen.
            self.sim.settings_panel = self.settings

        return [
            ("Cargando perfil del aparato", profile),
            ("Construyendo modelo aerodinamico", build_sim),
            ("Tabulando atmosfera estandar", warm_atmosphere),
            ("Generando relieve del terreno", build_terrain),
            ("Calibrando fly-by-wire", lambda: box['sim'].fbw.reset()),
            ("Preparando interfaz", build_menu),
        ]

    # ------------------------------------------------------------------
    def handle_events(self):
        for ev in pygame.event.get():
            if ev.type == pygame.QUIT:
                self.running = False
                return
            if ev.type == pygame.VIDEORESIZE:
                self.screen = pygame.display.set_mode((ev.w, ev.h), pygame.RESIZABLE)
                if self.sim is not None:
                    self.sim.screen = self.screen
                    self.sim.r.surf = self.screen
                    self.sim._layout(ev.w, ev.h)
                continue

            if self.state == MENU:
                if ev.type == pygame.KEYDOWN and ev.key == pygame.K_ESCAPE:
                    self.running = False
                self.menu.handle(ev)
            elif self.state == SETTINGS:
                self.settings.handle(ev)
            elif self.state == FLIGHT:
                self.sim.handle_event(ev)
            else:
                self.loading.handle(ev)

    # ------------------------------------------------------------------
    def update(self, dt):
        if self.state == LOADING:
            self.loading.update(dt)
            if self.loading.finished:
                self.state = MENU
            return

        if self.state == MENU:
            self.menu.update(dt)
            act = self.menu.action
            if act is not None:
                self.menu.action = None
                if act == Menu.OPEN_SETTINGS:
                    self.state = SETTINGS
                else:
                    self.sim.start(on_runway=(act == Menu.START_RUNWAY))
                    self.state = FLIGHT
                    pygame.event.clear()
            return

        if self.state == SETTINGS:
            self.settings.update(dt)
            if self.settings.close:
                self.settings.close = False
                self.state = MENU
            return

        # FLIGHT
        self.sim.update(dt)
        if self.sim.exit_to_menu:
            self.sim.exit_to_menu = False
            self.state = MENU

    # ------------------------------------------------------------------
    def draw(self):
        if self.state == LOADING:
            self.loading.draw(self.screen)
        elif self.state == MENU:
            self.menu.draw(self.screen)
        elif self.state == SETTINGS:
            self.settings.draw(self.screen)
        else:
            self.sim.draw()
        pygame.display.flip()

    # ------------------------------------------------------------------
    def run(self):
        while self.running:
            dt = min(self.clock.tick(60) / 1000.0, 0.1)
            self.handle_events()
            if not self.running:
                break
            self.update(dt)
            self.draw()
        pygame.quit()
        return 0


def main(vehicle=vehicles.DEFAULT):
    return App(vehicle=vehicle).run()
