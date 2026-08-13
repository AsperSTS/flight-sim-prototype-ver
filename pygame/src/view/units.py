"""
Sistema de unidades para la presentacion.

La fisica trabaja SIEMPRE en unidades del sistema internacional. Este modulo
solo traduce en el ultimo momento, al dibujar. Nunca al reves: si una
conversion se colara hacia dentro del modelo, aparecerian errores
imposibles de rastrear.

Tres juegos:
  AERONAUTICO  nudos, pies, pies/minuto   (lo que usa la aviacion real)
  METRICO      km/h, metros, m/s          (lo que se entiende sin traducir)
  IMPERIAL     mph, pies, pies/minuto
"""

from dataclasses import dataclass
from typing import Callable, List


@dataclass(frozen=True)
class UnitSystem:
    key: str
    name: str
    # (factor desde SI, etiqueta, decimales)
    speed: tuple
    altitude: tuple
    vspeed: tuple
    distance: tuple
    mass: tuple
    force: tuple
    temp_offset: float = -273.15      # K -> C
    temp_scale: float = 1.0
    temp_label: str = "C"

    # -- conversores -----------------------------------------------------
    def spd(self, v_ms: float) -> float:
        return v_ms * self.speed[0]

    def alt(self, m: float) -> float:
        return m * self.altitude[0]

    def vs(self, v_ms: float) -> float:
        return v_ms * self.vspeed[0]

    def dist(self, m: float) -> float:
        return m * self.distance[0]

    def mass_of(self, kg: float) -> float:
        return kg * self.mass[0]

    def force_of(self, n: float) -> float:
        return n * self.force[0]

    def temp(self, kelvin: float) -> float:
        return (kelvin + self.temp_offset) * self.temp_scale

    # -- formateo listo para pintar --------------------------------------
    def fmt_spd(self, v_ms, w=6):
        return f"{self.spd(v_ms):{w}.{self.speed[2]}f}", self.speed[1]

    def fmt_alt(self, m, w=6):
        return f"{self.alt(m):{w}.{self.altitude[2]}f}", self.altitude[1]

    def fmt_vs(self, v_ms, w=6):
        return f"{self.vs(v_ms):+{w}.{self.vspeed[2]}f}", self.vspeed[1]

    def fmt_dist(self, m, w=8):
        return f"{self.dist(m):{w}.{self.distance[2]}f}", self.distance[1]


AERONAUTICO = UnitSystem(
    key="aero", name="AERONAUTICO",
    speed=(1.94384, "kt", 0),          # m/s -> nudos
    altitude=(3.28084, "ft", 0),       # m   -> pies
    vspeed=(196.850, "fpm", 0),        # m/s -> pies/min
    distance=(1 / 1852.0, "nm", 2),    # m   -> millas nauticas
    mass=(1.0, "kg", 0),
    force=(0.001, "kN", 1),
)

METRICO = UnitSystem(
    key="metrico", name="METRICO",
    speed=(3.6, "km/h", 0),
    altitude=(1.0, "m", 0),
    vspeed=(1.0, "m/s", 1),
    distance=(0.001, "km", 2),
    mass=(1.0, "kg", 0),
    force=(0.001, "kN", 1),
)

IMPERIAL = UnitSystem(
    key="imperial", name="IMPERIAL",
    speed=(2.23694, "mph", 0),
    altitude=(3.28084, "ft", 0),
    vspeed=(196.850, "fpm", 0),
    distance=(1 / 1609.34, "mi", 2),
    mass=(2.20462, "lb", 0),
    force=(224.809 / 1000.0, "klbf", 1),
    temp_offset=-273.15, temp_scale=1.8, temp_label="F",
)

ALL: List[UnitSystem] = [AERONAUTICO, METRICO, IMPERIAL]


def by_index(i: int) -> UnitSystem:
    return ALL[i % len(ALL)]


def index_of(u: UnitSystem) -> int:
    return ALL.index(u)


# Fahrenheit necesita el desplazamiento despues de escalar
def to_temp(u: UnitSystem, kelvin: float) -> float:
    c = kelvin - 273.15
    if u.temp_label == "F":
        return c * 1.8 + 32.0
    return c
