"""
Leyenda lateral y HUD, en estetica de terminal de fosforo.

La leyenda de la izquierda es el laboratorio: ahi se lee cada fuerza, cada
coeficiente y cada limite. El HUD es lo que veria el piloto.

Simbolos clave del HUD y por que importan:
  - CRUZ FIJA (boresight): hacia donde APUNTA el morro.
  - CIRCULO CON ALAS (vector velocidad): hacia donde SE MUEVE de verdad.
  La separacion vertical entre ambos ES el angulo de ataque, dibujado a
  escala. La separacion horizontal es el derrape. Todo el vuelo esta en esa
  diferencia: el avion nunca va exactamente a donde apunta.
"""

import math
import numpy as np
import pygame

from ..vehicles.su57 import CFG
from .theme import (AMBER, AMBER_DIM, BONE, CYAN, CYAN_DIM, C_CENTRI, C_DRAG,
                    C_LIFT, C_NET, C_THRUST, C_VEL, C_WEIGHT, C_WIND, GRID,
                    INK, INK_HI, PHOS, PHOS_DIM, PHOS_LOW, PHOS_MID, RED,
                    RED_DIM, STEEL, STEEL_DIM, VOID, Fonts, block_label,
                    center_bar, corners, frame, rule, seg_bar)
from ..core.vecmath import clamp

G0 = 9.80665
KT = 1.94384        # m/s -> nudos
FT = 3.28084        # m   -> pies
FPM = 196.85        # m/s -> pies por minuto


# ==========================================================================
class Legend:
    """Panel izquierdo. Cuatro paginas, siempre con el bloque de estado."""

    W = 356

    def __init__(self, fonts: Fonts, height: int):
        self.f = fonts
        self.h = height
        self.page = 0
        self.PAGES = ("FUERZAS", "AERO", "ENERGIA", "SISTEMAS")

    # -- primitivas de fila --------------------------------------------
    def _row(self, s, y, label, value, unit="", color=PHOS, bar=None):
        """Fila etiqueta/valor. El valor va alineado por la derecha siempre:
        asi las cifras cambian sin que el ojo tenga que reencontrarlas."""
        s.blit(self.f.small.render(label.upper(), True, STEEL), (16, y))
        vs = self.f.bold.render(value, True, color)
        s.blit(vs, (self.W - 58 - vs.get_width(), y - 1))
        if unit:
            s.blit(self.f.micro.render(unit.upper(), True, STEEL_DIM),
                   (self.W - 52, y + 2))
        if bar is not None:
            seg_bar(s, 16, y + 14, self.W - 74, bar[0],
                    bar[2] if len(bar) > 2 else PHOS, bar[1])
            return y + 23
        return y + 15

    def _vec(self, s, y, color, label, value, unit=""):
        """Fila de vector: lleva una muestra del color con el que se dibuja
        en la escena 3D, para poder cruzar panel y mundo de un vistazo."""
        pygame.draw.rect(s, color, (16, y + 3, 12, 6))
        s.blit(self.f.small.render(label.upper(), True, STEEL), (34, y))
        vs = self.f.bold.render(value, True, color)
        s.blit(vs, (self.W - 58 - vs.get_width(), y - 1))
        if unit:
            s.blit(self.f.micro.render(unit, True, STEEL_DIM), (self.W - 52, y + 2))
        return y + 15

    def _note(self, s, y, *lines):
        """Nota al pie de seccion: la fisica explicada en una linea."""
        for ln in lines:
            s.blit(self.f.micro.render(ln.upper(), True, PHOS_DIM), (16, y))
            y += 11
        return y + 5

    def _sec(self, s, y, num, title):
        return block_label(s, self.f.head, 16, y, num, title, PHOS, self.W - 20)

    # ------------------------------------------------------------------
    def draw(self, s, t, sim):
        self.u = sim.units          # sistema de unidades activo
        self.sim = sim
        pygame.draw.rect(s, INK, (0, 0, self.W, self.h))
        pygame.draw.rect(s, PHOS_DIM, (self.W - 1, 0, 2, self.h))

        y = self._title(s, t)
        y = self._tabs(s, y)
        y = self._basics(s, y, t)

        if self.page == 0:
            self._page_forces(s, y, t)
        elif self.page == 1:
            self._page_aero(s, y, t)
        elif self.page == 2:
            self._page_energy(s, y, t)
        else:
            self._page_systems(s, y, t, sim)

        self._alerts(s, t)

    # ------------------------------------------------------------------
    def _title(self, s, t):
        pygame.draw.rect(s, PHOS, (0, 0, self.W, 26))
        tw = self.f.title.render("SUKHOI 57", True, VOID)
        s.blit(tw, (14, 4))
        s.blit(self.f.small.render("FELON", True, VOID), (20 + tw.get_width(), 9))
        st = "AVERIA" if t.crashed else ("TIERRA" if t.on_ground else "EN VUELO")
        ss = self.f.bold.render(st, True, VOID)
        s.blit(ss, (self.W - 14 - ss.get_width(), 7))
        s.blit(self.f.micro.render(
            "SISTEMA DE ANALISIS DE DINAMICA DE VUELO", True, PHOS_MID), (14, 30))
        rule(s, 14, self.W - 14, 43, PHOS_LOW)
        return 50

    def _tabs(self, s, y):
        x = 14
        for i, name in enumerate(self.PAGES):
            act = (i == self.page)
            lbl = self.f.tiny.render(f"{i+1} {name}", True, VOID if act else STEEL)
            w = lbl.get_width() + 10
            pygame.draw.rect(s, PHOS if act else INK_HI, (x, y, w, 15))
            if not act:
                pygame.draw.rect(s, PHOS_LOW, (x, y, w, 15), 1)
            s.blit(lbl, (x + 5, y + 2))
            x += w + 3
        return y + 23

    # ------------------------------------------------------------------
    def _basics(self, s, y, t):
        u = self.u
        y = self._sec(s, y, "01", "ESTADO")
        v, lbl = u.fmt_spd(t.cas)
        y = self._row(s, y, "VEL. INDICADA  CAS", v, lbl, CYAN)
        v, lbl = u.fmt_spd(t.tas)
        y = self._row(s, y, "VEL. VERDADERA TAS", v, lbl, CYAN)
        mcol = RED if t.mach > 2.0 else (AMBER if t.mach > 1.0 else PHOS)
        y = self._row(s, y, "NUMERO DE MACH", f"{t.mach:6.3f}", "", mcol)
        v, lbl = u.fmt_alt(t.altitude)
        y = self._row(s, y, "ALTITUD MSL", v, lbl, PHOS)
        acol = RED if (t.agl < 150 and t.vs < -5) else PHOS
        v, lbl = u.fmt_alt(t.agl)
        y = self._row(s, y, "ALTURA SOBRE SUELO", v, lbl, acol)
        v, lbl = u.fmt_vs(t.vs)
        y = self._row(s, y, "VEL. VERTICAL", v, lbl, PHOS if t.vs > -1 else AMBER)
        hdg = (math.degrees(t.yaw) + 360.0) % 360.0
        y = self._row(s, y, "RUMBO", f"{hdg:6.1f}", "gr", PHOS)
        y = self._row(s, y, "ALABEO / CABECEO",
                      f"{math.degrees(t.roll):+4.0f} {math.degrees(t.pitch):+4.0f}", "gr")
        if t.on_ground:
            c = self.sim.controls
            st = "ESTACIONAMIENTO" if c.parking_brake else (
                "FRENANDO" if c.brakes > 0.05 else "LIBRE")
            col = RED if c.parking_brake else (
                AMBER if c.brakes > 0.05 else STEEL)
            y = self._row(s, y, "FRENOS", st, "", col)
            y = self._row(s, y, "RUEDA DE MORRO",
                          f"{math.degrees(self.sim.dyn.steer):+6.1f}", "gr", CYAN)
        return y + 7

    # ------------------------------------------------------------------
    def _page_forces(self, s, y, t):
        kN = 1000.0
        y = self._sec(s, y, "02", "FUERZAS SOBRE EL AVION")
        y = self._vec(s, y, C_LIFT, "SUSTENTACION  L", f"{t.lift/kN:8.1f}", "kN")
        y = self._vec(s, y, C_DRAG, "RESISTENCIA   D", f"{t.drag/kN:8.1f}", "kN")
        y = self._vec(s, y, C_THRUST, "EMPUJE        T", f"{t.thrust/kN:8.1f}", "kN")
        y = self._vec(s, y, C_WEIGHT, "PESO          W", f"{t.weight/kN:8.1f}", "kN")
        y = self._vec(s, y, C_CENTRI, "CENTRIPETA    Fc", f"{t.centripetal/kN:8.1f}", "kN")
        y = self._vec(s, y, C_NET, "RESULTANTE    F", f"{t.net_force/kN:8.1f}", "kN")
        y += 3
        # "L>W sube" es falso con alabeo: a 60 grados L = 2W y no se sube.
        y = self._note(s, y, "VERTICAL: L COS(ALABEO) CONTRA W",
                       "TRAYECTORIA: T CONTRA D + W SEN(GAMMA)",
                       "Fc CURVA LA TRAYECTORIA")

        y = self._sec(s, y, "03", "FACTOR DE CARGA   n = F/W")
        nz = t.nz
        col = RED if (nz > CFG.n_limit_pos or nz < CFG.n_limit_neg) else (
            AMBER if (nz > 7.0 or nz < -2.0) else PHOS)
        y = self._row(s, y, "VERTICAL nz  ·  LO QUE SIENTES", f"{nz:+6.2f}", "g", col,
                      bar=(abs(nz) / 9.5, CFG.n_limit_pos / 9.5))
        y = self._row(s, y, "LONGITUDINAL nx", f"{t.nx:+6.2f}", "g")
        y = self._row(s, y, "LATERAL ny  ·  DERRAPE", f"{t.ny:+6.2f}", "g",
                      AMBER if abs(t.ny) > 0.25 else PHOS)
        y += 2
        y = self._note(s, y, f"A {nz:+.1f} G UN PILOTO DE 80 KG PESA COMO {abs(nz)*80:.0f} KG",
                       "EL CUERPO NO DISTINGUE G DE GRAVEDAD")

        y = self._sec(s, y, "04", "TIERRA EN ROTACION")
        y = self._row(s, y, "FUERZA DE CORIOLIS", f"{t.coriolis:8.1f}", "N", CYAN)
        g_local = G0 * (1.0 - 2.0 * t.altitude / 6.371e6)
        y = self._row(s, y, "GRAVEDAD LOCAL", f"{g_local:8.5f}", "m/s2", CYAN)
        y = self._row(s, y, "PESO PERDIDO POR ALTURA",
                      f"{t.mass*(G0-g_local):8.1f}", "N", CYAN_DIM)
        y = self._note(s, y, "CORIOLIS DESVIA A LA DERECHA EN EL HEMISFERIO N",
                       "SIN CORREGIR, ~200 KM CADA 1000 A 900 KM/H",
                       "POR ESO LA NAVEGACION INERCIAL LO CORRIGE")
        return y

    # ------------------------------------------------------------------
    def _page_aero(self, s, y, t):
        y = self._sec(s, y, "02", "ANGULOS AERODINAMICOS")
        a = math.degrees(t.alpha)
        col = RED if t.stalled else (AMBER if a > 22 else PHOS)
        y = self._row(s, y, "ANGULO DE ATAQUE  ALFA", f"{a:+6.2f}", "gr", col,
                      bar=(clamp(abs(a) / 42.0, 0, 1), 0.67))
        y = self._row(s, y, "DERRAPE  BETA", f"{math.degrees(t.beta):+6.2f}", "gr",
                      AMBER if abs(math.degrees(t.beta)) > 8 else PHOS)
        y = self._row(s, y, "TRAYECTORIA  GAMMA", f"{math.degrees(t.gamma):+6.2f}", "gr", CYAN)
        y = self._note(s, y, "ALFA = ANGULO ENTRE EL MORRO Y EL VIENTO RELATIVO",
                       "GAMMA = ANGULO ENTRE TRAYECTORIA Y HORIZONTE")

        y = self._sec(s, y, "03", "COEFICIENTES")
        y = self._row(s, y, "SUSTENTACION  CL", f"{t.CL:7.3f}", "", C_LIFT)
        y = self._row(s, y, "RESISTENCIA   CD", f"{t.CD:7.4f}", "", C_DRAG)
        y = self._row(s, y, "  PARASITA  FRICCION+FORMA", f"{t.CD_para:7.4f}", "", STEEL)
        y = self._row(s, y, "  INDUCIDA  PRECIO DE SUSTENTAR", f"{t.CD_ind:7.4f}", "", STEEL)
        y = self._row(s, y, "  DE ONDA   CHOQUE SUPERSONICO", f"{t.CD_wave:7.4f}", "",
                      AMBER if t.CD_wave > 0.01 else STEEL)
        y = self._row(s, y, "EFICIENCIA  L/D", f"{t.ld_ratio:7.2f}", "",
                      PHOS if t.ld_ratio > 8 else AMBER)
        y = self._row(s, y, "MOMENTO CABECEO  Cm", f"{t.Cm:+7.4f}", "", PHOS)

        y = self._sec(s, y, "04", "EL AIRE")
        y = self._row(s, y, "PRESION DINAMICA  q", f"{t.qbar/1000:7.2f}", "kPa",
                      RED if t.over_q else CYAN,
                      bar=(t.qbar / (CFG.q_limit * 1.25), 0.80))
        y = self._row(s, y, "DENSIDAD  RHO", f"{t.rho:7.4f}", "kg/m3", CYAN)
        from .units import to_temp
        y = self._row(s, y, "TEMPERATURA", f"{to_temp(self.u, t.temp):+7.1f}",
                      self.u.temp_label, CYAN)
        y = self._row(s, y, "PRESION", f"{t.press/100:7.1f}", "hPa", CYAN)
        y = self._row(s, y, "VEL. DEL SONIDO", f"{t.sound:7.1f}", "m/s", CYAN)
        y = self._row(s, y, "REYNOLDS  CUERDA MEDIA", f"{t.reynolds:9.3e}", "", CYAN_DIM)
        y = self._row(s, y, "EFECTO SUELO  1=SIN EFECTO", f"{t.ground_effect:7.3f}", "",
                      PHOS if t.ground_effect < 0.98 else STEEL)
        w = t.wind_ned
        y = self._vec(s, y, C_WIND, "VIENTO N/E/VERT",
                      f"{w[0]:+.0f} {w[1]:+.0f} {-w[2]:+.0f}", "m/s")
        y = self._note(s, y, "q = 1/2 RHO V^2 . TODA FUERZA AERODINAMICA",
                       "ES PROPORCIONAL A q. ES LA MONEDA DEL VUELO.")
        return y

    # ------------------------------------------------------------------
    def _page_energy(self, s, y, t):
        y = self._sec(s, y, "02", "ENERGIA")
        u = self.u
        v, lbl = u.fmt_alt(t.energy_height, 8)
        y = self._row(s, y, "ALTURA DE ENERGIA  He", v, lbl, CYAN)
        col = PHOS if t.ps > 0 else RED
        v, lbl = u.fmt_vs(t.ps, 8)
        y = self._row(s, y, "POT. ESPECIFICA  Ps", v, lbl, col)
        ke = 0.5 * t.mass * t.tas ** 2
        pe = t.mass * G0 * t.altitude
        y = self._row(s, y, "ENERGIA CINETICA", f"{ke/1e6:8.2f}", "MJ", AMBER)
        y = self._row(s, y, "ENERGIA POTENCIAL", f"{pe/1e6:8.2f}", "MJ", AMBER)
        y = self._row(s, y, "TOTAL", f"{(ke+pe)/1e6:8.2f}", "MJ", BONE)
        y = self._note(s, y, "He = ALTURA + VELOCIDAD CONVERTIDA EN ALTURA",
                       "Ps>0: PUEDES SUBIR O ACELERAR, NO AMBAS GRATIS",
                       "EL COMBATE AEREO ES UNA GUERRA POR He")

        y = self._sec(s, y, "03", "VIRAJE: CENTRIPETA vs CENTRIFUGA")
        rad = t.turn_radius
        if not math.isfinite(rad) or rad > 1e5:
            rs, rl = "INFINITO", ""
        else:
            rs, rl = self.u.fmt_dist(rad, 8)
        y = self._row(s, y, "RADIO DE VIRAJE  R", rs, rl, C_CENTRI)
        y = self._row(s, y, "VELOCIDAD DE GIRO", f"{math.degrees(t.turn_rate):8.2f}", "gr/s", C_CENTRI)
        y = self._row(s, y, "ALABEO PARA ESTE GIRO",
                      f"{math.degrees(t.bank_required):8.1f}", "gr", C_CENTRI)
        y = self._row(s, y, "ACELERACION CENTRIPETA",
                      f"{t.centripetal/max(t.mass,1)/G0:8.2f}", "g", C_CENTRI)
        y = self._note(s, y, "R = v^2 / a_c   ·   n = 1 / cos(ALABEO)",
                       "LA CENTRIFUGA NO ES UNA FUERZA REAL:",
                       "ES TU INERCIA RESISTIENDOSE A SER CURVADA")

        y = self._sec(s, y, "04", "FISIOLOGIA DEL PILOTO")
        g = t.gloc
        col = RED if g > 0.6 else (AMBER if g > 0.25 else PHOS)
        y = self._row(s, y, "TOLERANCIA A G RESTANTE", f"{(1-g)*100:8.0f}", "%", col,
                      bar=(1.0 - g, 1.01, col))
        st = "NORMAL"
        if g > 0.85:
            st = "G-LOC · INCONSCIENTE"
        elif g > 0.55:
            st = "VISION EN TUNEL"
        elif g > 0.28:
            st = "VELO GRIS"
        y = self._row(s, y, "ESTADO VISUAL", st, "", col)
        y = self._note(s, y, "SOBRE 5 G LA SANGRE NO LLEGA A LA RETINA",
                       "LA VISION SE PIERDE ANTES QUE LA CONCIENCIA")
        return y

    # ------------------------------------------------------------------
    def _page_systems(self, s, y, t, sim):
        y = self._sec(s, y, "02", "PROPULSION  AL-41F1  x2")
        y = self._row(s, y, "EMPUJE TOTAL", f"{t.thrust/1000:8.1f}", "kN", C_THRUST)
        y = self._row(s, y, "GAS  N1", f"{t.spool*100:8.0f}", "%", PHOS, bar=(t.spool, 1.01))
        y = self._row(s, y, "POSTCOMBUSTION", f"{t.ab*100:8.0f}", "%",
                      RED if t.ab > 0.05 else STEEL, bar=(t.ab, 1.01, RED))
        from .units import to_temp
        y = self._row(s, y, "TEMP. DE GASES  EGT", f"{to_temp(self.u, t.egt):8.0f}",
                      self.u.temp_label, RED if t.egt > 1300 else AMBER)
        y = self._row(s, y, "CONSUMO", f"{t.fuel_flow*3600:8.0f}", "kg/h", AMBER)

        y = self._sec(s, y, "03", "MASA Y COMBUSTIBLE")
        y = self._row(s, y, "MASA TOTAL", f"{self.u.mass_of(t.mass):8.0f}",
                      self.u.mass[1], BONE)
        fr = t.fuel / CFG.fuel_capacity
        y = self._row(s, y, "COMBUSTIBLE", f"{t.fuel:8.0f}", "kg",
                      RED if fr < 0.08 else (AMBER if fr < 0.2 else PHOS),
                      bar=(fr, 1.01, PHOS))
        if t.fuel_flow > 1e-3:
            y = self._row(s, y, "AUTONOMIA RESTANTE",
                          f"{t.fuel/t.fuel_flow/60.0:8.1f}", "min", AMBER)

        y = self._sec(s, y, "04", "TERMICA CINETICA")
        from .units import to_temp
        y = self._row(s, y, "TEMP. REMANSO DEL AIRE",
                      f"{to_temp(self.u, t.stag_temp):8.0f}", self.u.temp_label, AMBER)
        y = self._row(s, y, "TEMP. REVESTIMIENTO",
                      f"{to_temp(self.u, t.skin_temp):8.0f}", self.u.temp_label,
                      RED if t.over_temp else AMBER,
                      bar=(t.skin_temp / CFG.skin_temp_limit, 1.0, AMBER))
        y = self._row(s, y, "FLUJO DE CALOR", f"{t.heat_flux/1000:8.1f}", "kW/m2", AMBER)
        # No es friccion: el aire frenado en el punto de remanso se COMPRIME
        # y la compresion adiabatica lo calienta, T0 = T (1 + 0.2 M^2).
        y = self._note(s, y, "EL AIRE FRENADO CONTRA EL MORRO SE COMPRIME:",
                       "A MACH 2 PASA DE 100 C. ESTO, Y NO EL EMPUJE,",
                       "LIMITA LA VELOCIDAD MAXIMA SOSTENIDA.")

        y = self._sec(s, y, "05", "MANDOS  ·  POSICION REAL")
        fbw = sim.fbw
        for lbl, val, rng, col in (
                ("ESTABILIZADOR", fbw.elevator, 1.0, CYAN),
                ("ALERONES", fbw.aileron, 1.0, CYAN),
                ("TIMONES", fbw.rudder, 1.0, CYAN),
                ("TOBERA CABECEO", math.degrees(sim.tvc.pitch), 16.0, C_THRUST),
                ("TOBERA GUINADA", math.degrees(sim.tvc.yaw), 16.0, C_THRUST)):
            s.blit(self.f.small.render(lbl, True, STEEL), (16, y))
            center_bar(s, self.W - 128, y + 4, 112, val / rng, col)
            y += 16
        y += 3
        mode = fbw.mode_name() if fbw.enabled else "DIRECTO · SIN LEY DE CONTROL"
        y = self._row(s, y, "LEY DE MANDO", mode, "", PHOS if fbw.enabled else RED)
        y = self._row(s, y, "MEZCLA DE TOBERA", f"{sim.tvc.blend*100:8.0f}", "%",
                      C_THRUST if sim.tvc.enabled else STEEL)
        return y

    # ------------------------------------------------------------------
    def _alerts(self, s, t):
        """Avisos criticos, anclados al pie del panel."""
        msgs = []
        if t.crashed:
            msgs.append((t.crash_reason.upper(), RED))
        if t.stalled:
            msgs.append(("PERDIDA · BAJA EL MORRO", RED))
        if t.over_g:
            msgs.append(("SOBRECARGA ESTRUCTURAL", RED))
        if t.over_q:
            msgs.append(("PRESION DINAMICA EXCESIVA", RED))
        if t.gloc > 0.55:
            msgs.append(("PERDIDA DE VISION POR G", RED))
        if t.agl < 300 and t.vs < -25 and not t.on_ground:
            msgs.append(("AVISO DE TERRENO · TIRA", RED))
        if t.over_temp:
            msgs.append(("REVESTIMIENTO SOBRECALENTADO", AMBER))
        if t.fuel < CFG.fuel_capacity * 0.08:
            msgs.append(("COMBUSTIBLE BAJO", AMBER))
        if 1.0 < t.mach < 1.05:
            msgs.append(("BARRERA DEL SONIDO", CYAN))
        if not msgs:
            return
        blink = (pygame.time.get_ticks() // 340) % 2 == 0
        y = self.h - 12 - 19 * len(msgs)
        for txt, col in msgs:
            on = blink or col is not RED
            bg = (26, 4, 3) if col is RED else VOID
            pygame.draw.rect(s, bg, (10, y - 2, self.W - 20, 18))
            pygame.draw.rect(s, col if on else RED_DIM, (10, y - 2, 3, 18))
            s.blit(self.f.bold.render(txt, True, col if on else RED_DIM), (20, y))
            y += 19


# ==========================================================================
class HUD:
    """Simbologia de vuelo proyectada sobre el mundo, en fosforo verde."""

    def __init__(self, fonts: Fonts):
        self.f = fonts

    def draw(self, s, r, t, cam, sim):
        self.u = sim.units          # sistema de unidades activo
        self.sim = sim
        rect = r.view_rect
        clip = s.get_clip()
        s.set_clip(rect)
        self._ladder(s, r, t, rect)
        self._boresight(s, r, t, rect)
        self._fpm(s, r, t, rect)
        self._tapes(s, r, t, rect)
        self._blocks(s, t, rect, cam, sim)
        self._primary(s, t, rect)
        s.set_clip(clip)
        if t.gloc > 0.02:
            self._gloc(s, rect, t.gloc)

    # ------------------------------------------------------------------
    def _ladder(self, s, r, t, rect):
        """Escalera de cabeceo anclada al horizonte real.

        Cada barra se construye proyectando dos puntos a 12 km en la
        direccion (rumbo actual, angulo de la barra). Al pasarlos por la
        misma camara, el alabeo y el cabeceo salen solos: no hay que rotar
        nada a mano, y la escalera queda exactamente donde la fisica dice.
        """
        psi = t.yaw
        for ang in range(-45, 46, 5):   # mas alla la escalera solo estorba
            th = math.radians(ang)
            half = math.radians(26.0 if ang == 0 else 8.0)
            pts = []
            for dpsi in (-half, half):
                a = psi + dpsi
                d = np.array([math.cos(th) * math.cos(a),
                              math.cos(th) * math.sin(a),
                              -math.sin(th)])
                x, y, vis = r.world_to_screen(r.origin + d * 12000.0)
                if not vis:
                    pts = []
                    break
                pts.append((x, y))
            if not pts:
                continue
            (x1, y1), (x2, y2) = pts
            if max(y1, y2) < rect.top - 150 or min(y1, y2) > rect.bottom + 150:
                continue
            dx, dy = x2 - x1, y2 - y1

            if ang == 0:
                # Horizonte: linea gruesa con un hueco central limpio
                pygame.draw.line(s, PHOS, (x1, y1), (x1 + dx * 0.40, y1 + dy * 0.40), 2)
                pygame.draw.line(s, PHOS, (x1 + dx * 0.60, y1 + dy * 0.60), (x2, y2), 2)
                for f in (0.0, 1.0):
                    px, py = x1 + dx * f, y1 + dy * f
                    pygame.draw.line(s, PHOS, (px, py), (px, py + 9), 2)
                continue

            if ang > 0:
                pygame.draw.line(s, PHOS_MID, (x1, y1), (x2, y2), 1)
            else:
                # Barras negativas a trazos: convencion real de HUD, permite
                # saber si estas invertido sin leer el numero.
                n = 5
                for i in range(n):
                    f0, f1 = i / n, (i + 0.5) / n
                    pygame.draw.line(s, PHOS_MID, (x1 + dx * f0, y1 + dy * f0),
                                     (x1 + dx * f1, y1 + dy * f1), 1)
            hook = -8 if ang > 0 else 8
            pygame.draw.line(s, PHOS_MID, (x1, y1), (x1, y1 - hook), 1)
            pygame.draw.line(s, PHOS_MID, (x2, y2), (x2, y2 - hook), 1)
            lbl = self.f.micro.render(f"{abs(ang)}", True, PHOS_MID)
            s.blit(lbl, (x2 + 6, (y1 + y2) / 2 - 5))

    # ------------------------------------------------------------------
    def _boresight(self, s, r, t, rect):
        """Cruz fija: hacia donde APUNTA el morro."""
        cp, sp = math.cos(t.pitch), math.sin(t.pitch)
        cy, sy = math.cos(t.yaw), math.sin(t.yaw)
        nose = np.array([cp * cy, cp * sy, -sp])
        x, y, vis = r.world_to_screen(r.origin + nose * 9000.0)
        if not vis or not rect.collidepoint(x, y):
            return
        x, y = int(x), int(y)
        for a, b in ((-15, -5), (5, 15)):
            pygame.draw.line(s, BONE, (x + a, y), (x + b, y), 1)
            pygame.draw.line(s, BONE, (x, y + a), (x, y + b), 1)
        pygame.draw.rect(s, BONE, (x - 1, y - 1, 2, 2))

    def _fpm(self, s, r, t, rect):
        """Vector velocidad: hacia donde VA el avion de verdad."""
        v = t.v_ned
        n = float(np.linalg.norm(v))
        if n < 8.0:
            return
        x, y, vis = r.world_to_screen(r.origin + (v / n) * 9000.0)
        if not vis:
            return
        # Se ancla al borde si sale de la ventana: nunca debe desaparecer
        x = int(clamp(x, rect.left + 18, rect.right - 18))
        y = int(clamp(y, rect.top + 18, rect.bottom - 18))
        pygame.draw.circle(s, PHOS, (x, y), 8, 2)
        pygame.draw.line(s, PHOS, (x - 19, y), (x - 8, y), 2)
        pygame.draw.line(s, PHOS, (x + 8, y), (x + 19, y), 2)
        pygame.draw.line(s, PHOS, (x, y - 8), (x, y - 17), 2)

    # ------------------------------------------------------------------
    def _tapes(self, s, r, t, rect):
        cy = rect.centery
        self._tape(s, rect.left + 74, cy, t.cas * KT, 20, 5, "KT CAS", True)
        self._tape(s, rect.right - 80, cy, t.altitude * FT, 200, 5, "FT MSL", False)
        self._heading(s, t, rect)

    def _tape(self, s, x, cy, value, step, count, unit, left):
        h = 155
        pygame.draw.line(s, PHOS_DIM, (x, cy - h), (x, cy + h), 1)
        base = round(value / step) * step
        for k in range(-count, count + 1):
            v = base + k * step
            py = cy - (v - value) / step * (h / count)
            if abs(py - cy) > h:
                continue
            major = (round(v / step)) % 2 == 0
            L = 10 if major else 5
            xa, xb = (x, x + L) if left else (x - L, x)
            pygame.draw.line(s, PHOS_DIM, (xa, py), (xb, py), 1)
            if major:
                lbl = self.f.micro.render(f"{v:.0f}", True, PHOS_MID)
                lx = x + 14 if left else x - 14 - lbl.get_width()
                s.blit(lbl, (lx, py - 5))
        # Ventana del valor actual: bloque invertido, la lectura primaria
        txt = self.f.bold.render(f"{value:5.0f}", True, VOID)
        bw, bh = txt.get_width() + 12, 19
        bx = x - bw - 5 if left else x + 5
        pygame.draw.rect(s, PHOS, (bx, cy - bh // 2, bw, bh))
        s.blit(txt, (bx + 6, cy - bh // 2 + 3))
        u = self.f.micro.render(unit, True, PHOS_MID)
        s.blit(u, (bx + bw / 2 - u.get_width() / 2, cy + bh))

    def _heading(self, s, t, rect):
        hdg = (math.degrees(t.yaw) + 360) % 360
        cx = rect.centerx
        y0 = rect.top + 30
        w = 280
        pygame.draw.line(s, PHOS_DIM, (cx - w // 2, y0 + 13), (cx + w // 2, y0 + 13), 1)
        for d in range(-45, 46, 5):
            hh = round((hdg + d) / 5) * 5
            px = cx + (hh - hdg) * (w / 90.0)
            if abs(px - cx) > w / 2:
                continue
            big = (hh % 10) == 0
            pygame.draw.line(s, PHOS_DIM, (px, y0 + 13), (px, y0 + (5 if big else 9)), 1)
            if big:
                lbl = self.f.micro.render(f"{hh % 360:03.0f}", True, PHOS_MID)
                s.blit(lbl, (px - lbl.get_width() / 2, y0 - 8))
        pygame.draw.polygon(s, PHOS, [(cx, y0 + 13), (cx - 6, y0 + 22), (cx + 6, y0 + 22)])
        box = self.f.bold.render(f"{hdg:03.0f}", True, VOID)
        pygame.draw.rect(s, PHOS, (cx - box.get_width() // 2 - 5, y0 + 23,
                                   box.get_width() + 10, 17))
        s.blit(box, (cx - box.get_width() // 2, y0 + 25))

    # ------------------------------------------------------------------
    def _primary(self, s, t, rect):
        """Bloque primario de vuelo, estilo cabina real.

        Los cuatro datos que un piloto mira sin pensar, grandes y siempre en
        el mismo sitio: velocidad, factor de carga, altitud y actitud. El
        resto de la simbologia puede estorbarse; estos cuatro no.

        Las unidades van SIEMPRE escritas al lado del numero. Un instrumento
        que no dice en que unidad esta es un instrumento peligroso.
        """
        u = self.u
        cx = rect.centerx
        y0 = rect.bottom - 92
        bw, bh = 470, 62
        x0 = cx - bw // 2

        pygame.draw.rect(s, (0, 0, 0), (x0, y0, bw, bh))
        pygame.draw.rect(s, PHOS_DIM, (x0, y0, bw, bh), 1)
        # Separadores verticales entre las cuatro celdas
        for k in (1, 2, 3):
            px = x0 + bw * k // 4
            pygame.draw.line(s, PHOS_LOW, (px, y0 + 6), (px, y0 + bh - 6))

        def cell(k, label, value, unit, col):
            cw = bw // 4
            px = x0 + cw * k
            lb = self.f.micro.render(label, True, PHOS_DIM)
            s.blit(lb, (px + cw // 2 - lb.get_width() // 2, y0 + 6))
            vs = self.f.big.render(value, True, col)
            s.blit(vs, (px + cw // 2 - vs.get_width() // 2, y0 + 19))
            un = self.f.micro.render(unit, True, STEEL)
            s.blit(un, (px + cw // 2 - un.get_width() // 2, y0 + bh - 15))

        # 1) Velocidad indicada
        v, ul = u.fmt_spd(t.cas, 0)
        cell(0, "VELOCIDAD", v.strip(), ul.upper(), CYAN)
        # 2) Factor de carga: el numero que mas rapido mata
        gcol = RED if (t.nz > CFG.n_limit_pos or t.nz < CFG.n_limit_neg) else (
            AMBER if (t.nz > 7.0 or t.nz < -2.0) else PHOS)
        cell(1, "CARGA", f"{t.nz:+.1f}", "G", gcol)
        # 3) Altitud
        a, al = u.fmt_alt(t.altitude, 0)
        cell(2, "ALTITUD", a.strip(), al.upper(), PHOS)
        # 4) Estabilizacion: cuanto interviene la computadora
        fbw = self.sim.fbw
        if not fbw.enabled:
            est, ecol = "OFF", RED
        elif getattr(fbw, "low_speed", 0.0) > 0.35:
            est, ecol = "V-MIN", RED
        elif fbw.alpha_protection > 0.35:
            est, ecol = "A-LIM", AMBER
        elif fbw.saturated:
            est, ecol = "SAT", AMBER
        else:
            est, ecol = "AUTO", PHOS
        cell(3, "ESTABILIZACION", est, "FBW", ecol)

        # Barra de intervencion del FBW bajo la celda 4
        inter = clamp(max(getattr(fbw, "low_speed", 0.0),
                          fbw.alpha_protection), 0.0, 1.0)
        if inter > 0.02:
            bx = x0 + bw * 3 // 4 + 8
            pygame.draw.rect(s, RED_DIM, (bx, y0 + bh - 5, bw // 4 - 16, 2))
            pygame.draw.rect(s, ecol, (bx, y0 + bh - 5,
                                       int((bw // 4 - 16) * inter), 2))

    def _blocks(self, s, t, rect, cam, sim):
        cy = rect.centery
        self._blk(s, rect.left + 20, cy - 205, [
            ("M", f"{t.mach:5.3f}", AMBER if t.mach > 1 else PHOS),
            ("G", f"{t.nz:+5.2f}", RED if t.over_g else PHOS),
            ("A", f"{math.degrees(t.alpha):+5.1f}", RED if t.stalled else PHOS),
        ])
        self._blk(s, rect.right - 118, cy - 205, [
            ("VS", f"{t.vs*FPM:+6.0f}", PHOS),
            ("AGL", f"{t.agl*FT:6.0f}", RED if t.agl < 300 else PHOS),
            ("FUEL", f"{t.fuel/CFG.fuel_capacity*100:5.0f}%", PHOS),
        ])
        # Gas, abajo al centro
        ab = sim.controls.afterburner and sim.dyn.tel.ab > 0.02
        txt = f"GAS {sim.controls.throttle*100:3.0f}%" + ("  ///AB///" if ab else "")
        col = RED if ab else PHOS
        surf = self.f.bold.render(txt, True, col)
        s.blit(surf, (rect.centerx - surf.get_width() / 2, rect.bottom - 112))
        # Modo de camara: a la derecha, para no pisar el radar
        lbl = self.f.tiny.render(f"[{cam.NAMES[cam.mode]}]   F1 AYUDA", True, PHOS_DIM)
        s.blit(lbl, (rect.right - lbl.get_width() - 20, rect.bottom - 112))

    def _blk(self, s, x, y, rows):
        for tag, val, col in rows:
            s.blit(self.f.micro.render(tag, True, PHOS_DIM), (x, y + 3))
            s.blit(self.f.bold.render(val, True, col), (x + 30, y))
            y += 17

    # ------------------------------------------------------------------
    def _gloc(self, s, rect, g):
        """Vision en tunel: la sangre abandona la retina antes que el cerebro."""
        ov = pygame.Surface(rect.size, pygame.SRCALPHA)
        maxr = int(math.hypot(rect.w, rect.h) * 0.5)
        radius = int(maxr * (1.0 - g * 0.95))
        band = max(3, (maxr - radius) // 18)
        for i in range(18):
            rr = radius + i * band
            a = int(clamp(g, 0, 1) * 255 * (1.0 - i / 18.0) ** 1.5)
            if a <= 0:
                continue
            pygame.draw.circle(ov, (0, 0, 0, a), (rect.w // 2, rect.h // 2),
                               rr + band, band + 1)
        if g > 0.9:
            ov.fill((0, 0, 0, 240))
        s.blit(ov, rect.topleft)


# ==========================================================================
def draw_force_vectors(r, t, pos_ned, show):
    """Dibuja las fuerzas como flechas 3D partiendo del centro de gravedad.

    La escala es "metros de flecha por peso": una fuerza igual al peso mide
    siempre lo mismo, asi se comparan de un vistazo sin importar si vas a
    200 o a 2000 km/h. Sin normalizar, a Mach 2 las flechas taparian la
    pantalla y a baja velocidad no se verian.
    """
    if not show:
        return
    W = max(t.weight, 1.0)
    SCALE = 15.0 / W

    for vec, col in ((t.F_lift_ned, C_LIFT),
                     (t.F_drag_ned, C_DRAG),
                     (t.F_thrust_ned, C_THRUST),
                     (t.F_weight_ned, C_WEIGHT),
                     (t.F_centripetal_ned, C_CENTRI),
                     (t.F_net_ned, C_NET)):
        v = np.asarray(vec, dtype=float)
        if float(np.linalg.norm(v)) < 1.0:
            continue
        _arrow(r, pos_ned, pos_ned + v * SCALE, col)

    # Vector velocidad: 0.1 s de vuelo, para que la flecha crezca con la
    # velocidad y se vea que el avion "va" hacia ahi.
    _arrow(r, pos_ned, pos_ned + t.v_ned * 0.07, C_VEL)
    if float(np.linalg.norm(t.wind_ned)) > 0.5:
        base = pos_ned + np.array([0.0, 0.0, -16.0])
        _arrow(r, base, base + t.wind_ned * 1.5, C_WIND)


def _arrow(r, a, b, color):
    r.draw_polyline_world([a, b], color, 2)
    d = np.asarray(b, dtype=float) - np.asarray(a, dtype=float)
    n = float(np.linalg.norm(d))
    if n < 1e-3:
        return
    d /= n
    ref = np.array([0.0, 0.0, 1.0]) if abs(d[2]) < 0.9 else np.array([1.0, 0.0, 0.0])
    p1 = np.cross(d, ref)
    p1 /= max(np.linalg.norm(p1), 1e-6)
    p2 = np.cross(d, p1)
    hl = min(n * 0.16, 4.5)
    for p in (p1, -p1, p2, -p2):
        r.draw_polyline_world([b, b - d * hl + p * hl * 0.45], color, 1)
