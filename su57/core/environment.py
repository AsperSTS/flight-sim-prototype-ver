"""
El mundo alrededor del avion: viento, cortante, turbulencia y terreno.

El avion nunca vuela en aire quieto. Lo que genera sustentacion es la
velocidad RELATIVA al aire, no respecto al suelo. Toda la diferencia entre
"velocidad verdadera" (TAS) y "velocidad sobre el suelo" (GS) viene de aqui.
"""

import math
import random
import numpy as np

from .atmosphere import atmosphere


class Wind:
    """Campo de viento: componente media + cortante + turbulencia de Dryden.

    - Viento medio: sopla desde una direccion dada (convencion meteorologica).
    - Cortante (wind shear): el viento crece con la altura por friccion con el
      suelo. Se modela con la ley logaritmica de capa limite atmosferica.
    - Turbulencia: modelo de Dryden simplificado. Se filtra ruido blanco con
      un filtro pasa-bajos cuya constante de tiempo depende de la escala de
      longitud de las rafagas y de la velocidad del avion.
    """

    def __init__(self, speed_10m=6.0, direction_deg=250.0, turbulence=0.35, seed=7):
        self.speed_10m = speed_10m          # velocidad a 10 m de altura [m/s]
        self.direction = math.radians(direction_deg)  # DE donde viene
        self.turbulence = turbulence        # 0 = calma, 1 = severa
        self.rng = random.Random(seed)
        self._gust = np.zeros(3)            # estado del filtro de Dryden
        self.roughness = 0.15               # z0, longitud de rugosidad [m]
        self.gust_body = np.zeros(3)        # ultima rafaga aplicada
        self.mean_ned = np.zeros(3)

    def mean_wind(self, altitude: float) -> np.ndarray:
        """Viento medio en NED [m/s]. Perfil logaritmico + giro de Ekman."""
        h = max(altitude, 0.5)
        # Ley logaritmica: V(h) = V_ref * ln(h/z0) / ln(h_ref/z0)
        prof = math.log(h / self.roughness) / math.log(10.0 / self.roughness)
        prof = max(prof, 0.0)
        # En altura el viento tambien se acelera con el gradiente de presion
        prof *= 1.0 + 0.00012 * h
        speed = self.speed_10m * prof

        # Espiral de Ekman: por Coriolis, el viento gira con la altura
        # (a la derecha en el hemisferio norte) hasta ~30 grados.
        veer = math.radians(28.0) * (1.0 - math.exp(-h / 900.0))
        d = self.direction + veer
        # Convencion: "viento de 250" sopla HACIA 250-180 = 70 grados
        vx = -speed * math.cos(d)   # componente Norte
        vy = -speed * math.sin(d)   # componente Este
        return np.array([vx, vy, 0.0])

    def update(self, dt: float, altitude: float, tas: float):
        """Integra el filtro de Dryden para la componente turbulenta."""
        if self.turbulence <= 0.0:
            self._gust[:] = 0.0
            return
        h = max(altitude, 10.0)
        # Escala de longitud de las rafagas (MIL-F-8785C, baja altitud)
        L = 200.0 if h > 600.0 else h / (0.177 + 0.000823 * h) ** 1.2
        L = min(max(L, 30.0), 750.0)
        # Intensidad: decae con la altura (la turbulencia nace del suelo)
        sigma = self.turbulence * 3.2 * math.exp(-h / 4500.0)
        sigma += self.turbulence * 0.6      # turbulencia de aire claro residual

        V = max(tas, 20.0)
        tau = L / V                          # constante de tiempo del filtro
        alpha = math.exp(-dt / max(tau, 1e-3))
        gain = sigma * math.sqrt(1.0 - alpha * alpha)
        for i in range(3):
            self._gust[i] = alpha * self._gust[i] + gain * self.rng.gauss(0.0, 1.0)
        # La componente vertical es tipicamente mas debil cerca del suelo
        self._gust[2] *= 0.7

    def velocity(self, pos_ned: np.ndarray, dt: float, tas: float) -> np.ndarray:
        """Velocidad total del aire en NED [m/s]. pos_ned[2] es negativa arriba."""
        altitude = -pos_ned[2]
        self.update(dt, altitude, tas)
        self.mean_ned = self.mean_wind(altitude)
        return self.mean_ned + self._gust

    @property
    def gust(self) -> np.ndarray:
        return self._gust


class Terrain:
    """Relieve procedural determinista (suma de senos: 'value noise' barato).

    No es un mapa real, pero da referencia visual de altura, permite
    colisiones y habilita el efecto suelo cerca de la pista.
    """

    RUNWAY_LEN = 3000.0
    RUNWAY_HALF_W = 30.0
    RUNWAY_HEADING = 0.0     # pista alineada al Norte

    def __init__(self, seed=3):
        rng = random.Random(seed)
        self.octaves = []
        amp, freq = 320.0, 1.0 / 9000.0
        for _ in range(5):
            self.octaves.append((amp, freq,
                                 rng.uniform(0, 6.28), rng.uniform(0, 6.28),
                                 rng.uniform(0.7, 1.4)))
            amp *= 0.48
            freq *= 2.13

    def height(self, north: float, east: float) -> float:
        """Elevacion del terreno [m sobre el nivel del mar]."""
        h = 0.0
        for amp, freq, px, py, aniso in self.octaves:
            h += amp * math.sin(north * freq + px) * math.cos(east * freq * aniso + py)
        h = h * 0.5 + 160.0
        # Aplana una cuenca alrededor de la pista para poder despegar
        d = math.hypot(north, east)
        flat = math.exp(-(d / 4200.0) ** 2)
        return h * (1.0 - flat) + 120.0 * flat

    def height_grid(self, north: np.ndarray, east: np.ndarray) -> np.ndarray:
        """Version vectorizada de height() para mallar el terreno cada frame.

        Un bucle Python sobre 1600 vertices costaria mas que todo el resto
        del cuadro; con numpy son microsegundos.
        """
        h = np.zeros_like(north)
        for amp, freq, px, py, aniso in self.octaves:
            h += amp * np.sin(north * freq + px) * np.cos(east * freq * aniso + py)
        h = h * 0.5 + 160.0
        d = np.hypot(north, east)
        flat = np.exp(-(d / 4200.0) ** 2)
        return h * (1.0 - flat) + 120.0 * flat

    def on_runway(self, north: float, east: float) -> bool:
        return (abs(east) < self.RUNWAY_HALF_W
                and -300.0 < north < self.RUNWAY_LEN)


class Thermals:
    """Termicas: columnas de aire ascendente sobre terreno calentado.

    Se activan con el 'calor' del escenario. Producen ascendencias de
    varios m/s que el avion siente como cambios bruscos de sustentacion.
    """

    def __init__(self, strength=2.5, seed=11):
        self.strength = strength
        rng = random.Random(seed)
        self.cells = [(rng.uniform(-9000, 9000), rng.uniform(-9000, 9000),
                       rng.uniform(400, 1100), rng.uniform(0.6, 1.6))
                      for _ in range(26)]

    def updraft(self, north: float, east: float, altitude: float) -> float:
        """Velocidad vertical del aire [m/s], positiva hacia arriba."""
        if self.strength <= 0.0 or altitude > 3500.0:
            return 0.0
        w = 0.0
        for cn, ce, radius, k in self.cells:
            d2 = (north - cn) ** 2 + (east - ce) ** 2
            r2 = radius * radius
            if d2 < 9.0 * r2:
                w += k * self.strength * math.exp(-d2 / r2)
        # Las termicas se debilitan al acercarse a la base de las nubes
        return w * max(0.0, 1.0 - altitude / 3500.0)


class Environment:
    """Agrupa todo lo externo al avion."""

    # (nombre, viento a 10 m, direccion, turbulencia, termicas, desvio ISA)
    WEATHER = [
        ("CALMA / ISA",          0.0,  0.0, 0.00, 0.0,  0.0),
        ("BRISA / ISA+5",        6.0, 250.0, 0.30, 1.6,  5.0),
        ("DIA CALUROSO ISA+25", 10.0, 210.0, 0.55, 4.5, 25.0),
        ("TORMENTA / ISA-10",   22.0, 300.0, 1.00, 6.0, -10.0),
    ]

    def __init__(self):
        self.wind = Wind()
        self.terrain = Terrain()
        self.thermals = Thermals()
        self.temperature_offset = 0.0   # ISA+N: dia caluroso reduce densidad
        self.weather = 1
        self.set_weather(1)

    # ------------------------------------------------------------------
    def set_weather(self, index: int):
        """Aplica un preajuste meteorologico completo.

        Cada preajuste toca a la vez viento, turbulencia, termicas y
        temperatura, porque en la atmosfera real van siempre juntos: un dia
        caluroso tiene aire menos denso Y termicas fuertes.
        """
        self.weather = index % len(self.WEATHER)
        _, spd, dr, turb, therm, iso = self.WEATHER[self.weather]
        self.wind.speed_10m = spd
        self.wind.direction = math.radians(dr)
        self.wind.turbulence = turb
        self.thermals.strength = therm
        self.temperature_offset = iso

    def cycle_weather(self):
        self.set_weather(self.weather + 1)

    def weather_name(self) -> str:
        return self.WEATHER[self.weather][0]

    def atmo(self, altitude: float):
        a = atmosphere(altitude)
        if abs(self.temperature_offset) < 1e-6:
            return a
        # Un dia ISA+20 mantiene la presion pero sube T, luego rho = p/(R T) baja:
        # menos sustentacion, menos empuje, pista mas larga. Es el efecto real
        # de "dia caluroso" sobre las prestaciones.
        from .atmosphere import AtmoState, R_AIR, GAMMA
        T = a.T + self.temperature_offset
        rho = a.p / (R_AIR * T)
        snd = math.sqrt(GAMMA * R_AIR * T)
        return AtmoState(a.h, T, a.p, rho, snd, a.mu, rho / 1.225)

    def air_velocity(self, pos_ned: np.ndarray, dt: float, tas: float) -> np.ndarray:
        v = self.wind.velocity(pos_ned, dt, tas).copy()
        up = self.thermals.updraft(pos_ned[0], pos_ned[1], -pos_ned[2])
        v[2] -= up      # NED: z hacia abajo, ascendencia es z negativa
        return v
