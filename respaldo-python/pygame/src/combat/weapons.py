"""
Sistema de armas: canon de 30 mm y misiles R-77.

Los proyectiles son objetos fisicos de pleno derecho, no efectos visuales:
tienen masa, sufren gravedad y resistencia, y se integran con el mismo dt
que el avion. Una trazadora que se dibuja donde no esta no ensena nada;
una que sigue una parabola real deja ver por que disparar a un blanco en
movimiento exige adelantar el punto de mira.

  CANON  GSh-30-1, 30 mm, 1 500 disparos/minuto, 900 m/s en boca.
  MISIL  R-77, acelera hasta Mach 3 y luego planea; guiado proporcional.
"""

import math

import numpy as np

from ..core.atmosphere import atmosphere
from ..core.vecmath import clamp, quat_to_dcm

G0 = 9.80665


class Bullet:
    """Proyectil de 30 mm.

    Balistica real y barata: gravedad mas resistencia cuadratica. El
    coeficiente balistico se expresa como masa/(Cd*A), que es la forma en
    que se tabula de verdad, y evita tener que inventar un area frontal.
    """

    MUZZLE = 900.0          # velocidad en boca [m/s]
    MASS = 0.39             # proyectil de 30 mm [kg]
    CD_A = 0.00042          # Cd * area frontal [m^2]
    LIFE = 4.0              # segundos antes de descartarlo

    __slots__ = ("pos", "vel", "t", "alive")

    def __init__(self, pos, vel):
        self.pos = np.array(pos, dtype=float)
        self.vel = np.array(vel, dtype=float)
        self.t = 0.0
        self.alive = True

    def update(self, dt, terrain):
        v = float(np.linalg.norm(self.vel))
        rho = atmosphere(max(-self.pos[2], 0.0)).rho
        # a = g - (rho Cd A / 2m) |v| v
        drag = (0.5 * rho * self.CD_A / self.MASS) * v
        self.vel += (np.array([0.0, 0.0, G0]) - drag * self.vel) * dt
        self.pos += self.vel * dt
        self.t += dt
        if self.t > self.LIFE:
            self.alive = False
        elif -self.pos[2] < terrain.height(self.pos[0], self.pos[1]):
            self.alive = False


class Missile:
    """R-77 simplificado.

    Tres fases, como un misil real:
      1. EYECCION  cae libre ~0.25 s para separarse del avion.
      2. IMPULSO   motor cohete 6 s, acelera hasta ~Mach 3.
      3. PLANEO    sin motor, decelerando, hasta agotar la energia.

    El guiado es NAVEGACION PROPORCIONAL, que es lo que usan de verdad:
    en vez de apuntar al blanco, se gira a una velocidad proporcional al
    giro de la LINEA DE VISION. Perseguir el blanco directamente (pure
    pursuit) hace que el misil llegue siempre por detras y gaste el doble
    de energia; la navegacion proporcional lo lleva al punto de encuentro.
    """

    THRUST = 12_000.0       # empuje del cohete [N]
    MASS0 = 175.0           # masa inicial [kg]
    BURN = 6.0              # duracion del impulso [s]
    BURN_RATE = 3.5         # gasto de propulsante [kg/s]
    N_GAIN = 3.6            # constante de navegacion proporcional
    CD_A = 0.010
    LIFE = 60.0
    MAX_G = 40.0            # limite estructural del misil

    def __init__(self, pos, vel, target=None):
        self.pos = np.array(pos, dtype=float)
        self.vel = np.array(vel, dtype=float)
        self.mass = self.MASS0
        self.t = 0.0
        self.alive = True
        self.target = target
        self.trail = [self.pos.copy()]
        self._los = None

    # ------------------------------------------------------------------
    def update(self, dt, terrain, contacts=None):
        self.t += dt
        v = float(np.linalg.norm(self.vel))
        rho = atmosphere(max(-self.pos[2], 0.0)).rho

        acc = np.array([0.0, 0.0, G0])          # gravedad

        # --- Impulso ------------------------------------------------------
        if 0.25 < self.t < 0.25 + self.BURN and v > 1.0:
            acc += (self.vel / v) * (self.THRUST / self.mass)
            self.mass = max(self.mass - self.BURN_RATE * dt, 60.0)

        # --- Resistencia --------------------------------------------------
        acc -= (0.5 * rho * self.CD_A / self.mass) * v * self.vel

        # --- Guiado -------------------------------------------------------
        if self.target is not None and self.t > 0.25 and v > 20.0:
            rel = np.asarray(self.target) - self.pos
            dist = float(np.linalg.norm(rel))
            if dist > 12.0:
                los = rel / dist
                if self._los is not None:
                    # Velocidad de giro de la linea de vision
                    omega = np.cross(self._los, los) / dt
                    a_cmd = self.N_GAIN * v * np.cross(omega, self.vel / v)
                    # Saturar al limite estructural
                    a_mag = float(np.linalg.norm(a_cmd))
                    if a_mag > self.MAX_G * G0:
                        a_cmd *= (self.MAX_G * G0) / a_mag
                    acc += a_cmd
                self._los = los
            else:
                self.alive = False          # impacto

        self.vel += acc * dt
        self.pos += self.vel * dt

        if len(self.trail) < 220 and (len(self.trail) == 0 or
                                      np.linalg.norm(self.pos - self.trail[-1]) > 18.0):
            self.trail.append(self.pos.copy())
        if self.t > self.LIFE:
            self.alive = False
        elif -self.pos[2] < terrain.height(self.pos[0], self.pos[1]):
            self.alive = False


# ==========================================================================
class WeaponSystem:
    """Gestiona municion, cadencia y los proyectiles en vuelo."""

    GUN_RPM = 1500.0            # GSh-30-1
    GUN_ROUNDS = 150            # dotacion real del Su-57
    MISSILES = 4                # R-77 en bahia principal
    GUN_MUZZLE_OFFSET = np.array([6.2, -0.9, 0.15])   # boca, en ejes cuerpo

    def __init__(self):
        self.bullets = []
        self.missiles = []
        self.rounds = self.GUN_ROUNDS
        self.missiles_left = self.MISSILES
        self._cooldown = 0.0
        self.firing = False
        self.last_event = ""
        self.event_t = 0.0

    # ------------------------------------------------------------------
    def trigger(self, held, dyn, dt):
        """Gatillo del canon. `held` = espacio mantenido."""
        self.firing = bool(held) and self.rounds > 0
        self._cooldown -= dt
        if not self.firing or self._cooldown > 0.0:
            return
        self._cooldown = 60.0 / self.GUN_RPM
        self.rounds -= 1
        Ct = quat_to_dcm(dyn.quat).T
        muzzle = dyn.pos + Ct @ self.GUN_MUZZLE_OFFSET
        # La bala sale del canon SUMADA a la velocidad del avion: por eso
        # disparar hacia delante a Mach 1 da una bala mucho mas rapida.
        v = Ct @ (np.array([Bullet.MUZZLE, 0.0, 0.0])) + Ct @ dyn.vel
        self.bullets.append(Bullet(muzzle, v))
        self._note("CANON")

    # ------------------------------------------------------------------
    def launch_missile(self, dyn, contacts=None):
        if self.missiles_left <= 0:
            self._note("SIN MISILES")
            return
        self.missiles_left -= 1
        Ct = quat_to_dcm(dyn.quat).T
        rail = dyn.pos + Ct @ np.array([0.5, 0.0, 1.1])
        vel = Ct @ dyn.vel
        tgt = self._pick_target(dyn, contacts)
        self.missiles.append(Missile(rail, vel, tgt))
        self._note("MISIL R-77" + ("  ENGANCHADO" if tgt is not None else "  SIN BLANCO"))

    def _pick_target(self, dyn, contacts):
        """Blanco mas cercano al eje de la mira, dentro de 30 grados."""
        if not contacts:
            return None
        Ct = quat_to_dcm(dyn.quat).T
        nose = Ct @ np.array([1.0, 0.0, 0.0])
        best, best_cos = None, math.cos(math.radians(30.0))
        for c in contacts:
            if getattr(c, "kind", "") not in ("hostile", "neutral"):
                continue
            p = np.array([c.north, c.east, -c.altitude])
            rel = p - dyn.pos
            d = float(np.linalg.norm(rel))
            if d < 60.0 or d > 30000.0:
                continue
            cosang = float(rel @ nose) / d
            if cosang > best_cos:
                best_cos, best = cosang, p
        return best

    # ------------------------------------------------------------------
    def update(self, dt, terrain, contacts=None):
        for b in self.bullets:
            b.update(dt, terrain)
        for m in self.missiles:
            m.update(dt, terrain, contacts)
        self.bullets = [b for b in self.bullets if b.alive]
        self.missiles = [m for m in self.missiles if m.alive]
        self.event_t = max(0.0, self.event_t - dt)

    def _note(self, txt):
        self.last_event = txt
        self.event_t = 1.4

    def reload(self):
        self.rounds = self.GUN_ROUNDS
        self.missiles_left = self.MISSILES
        self.bullets.clear()
        self.missiles.clear()
