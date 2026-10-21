"""
Ciclo dia/noche e iluminacion procedural.

No hay shaders de GPU: aqui un "shader" es una funcion que devuelve un color
a partir de la geometria y de la posicion del sol. Se evalua por banda o por
arista, no por pixel, que es lo que lo hace viable en Python puro.

La fisica de la luz que se modela, simplificada pero con la forma correcta:

  1. POSICION SOLAR. Se calcula con las formulas astronomicas reales
     (declinacion, angulo horario, latitud). El sol sale y se pone por donde
     debe, y en invierno describe un arco mas bajo.

  2. MASA DE AIRE. Cuanto mas bajo el sol, mas atmosfera atraviesa su luz.
     A 90 grados de elevacion, 1 unidad; en el horizonte, ~38. De ahi que
     los atardeceres sean rojos: el azul se dispersa por el camino y solo
     llega el rojo.

  3. DISPERSION DE RAYLEIGH. La intensidad dispersada va como 1/lambda^4,
     asi que el azul (450 nm) se dispersa ~5.5 veces mas que el rojo
     (650 nm). Eso da el cielo azul de dia y el rojo del ocaso, y ambos
     salen del MISMO calculo.

  4. EXTINCION CON LA ALTURA. La columna de aire por encima cae
     exponencialmente, asi que a 15 km el cielo es casi negro.
"""

import math

import numpy as np
import pygame

from ..core.vecmath import clamp

# Coeficientes de dispersion relativos (proporcionales a 1/lambda^4)
RAYLEIGH = np.array([0.1440, 0.3167, 0.6830])   # R, G, B normalizados


class TimeOfDay:
    """Reloj del escenario y geometria solar."""

    PRESETS = [
        ("AMANECER", 6.4),
        ("MANANA", 10.0),
        ("MEDIODIA", 13.0),
        ("TARDE", 17.0),
        ("ATARDECER", 19.4),
        ("NOCHE", 23.0),
    ]

    def __init__(self, hour=10.0, latitude_deg=45.0, day_of_year=196):
        self.hour = hour
        self.lat = math.radians(latitude_deg)
        self.day = day_of_year
        self.rate = 0.0            # horas simuladas por segundo real
        self.moon_offset = 5.0     # desfase lunar [h] = fase del dia
        self._sun = np.zeros(3)
        self._moon = np.zeros(3)
        self._elev = 0.0
        self._moon_elev = 0.0
        self.update(0.0)

    # ------------------------------------------------------------------
    def set_preset(self, i):
        self.hour = self.PRESETS[i % len(self.PRESETS)][1]
        self.update(0.0)

    def preset_name(self):
        """Nombre del tramo horario mas cercano, para mostrar en ajustes."""
        best, bd = self.PRESETS[0][0], 99.0
        for name, h in self.PRESETS:
            d = min(abs(self.hour - h), 24.0 - abs(self.hour - h))
            if d < bd:
                bd, best = d, name
        return f"{best}  {int(self.hour):02d}:{int(self.hour % 1 * 60):02d}"

    # ------------------------------------------------------------------
    def update(self, dt):
        if self.rate:
            self.hour = (self.hour + self.rate * dt) % 24.0

        # Declinacion solar: inclinacion del eje terrestre proyectada.
        # 23.44 grados es la oblicuidad; el desfase de 10 dias sitúa el
        # solsticio de invierno donde toca.
        # El signo es NEGATIVO: el coseno vale +1 cerca del 1 de enero, que
        # en el hemisferio norte es invierno (declinacion -23.4 grados).
        # Con el signo cambiado, julio salia como diciembre y el sol de
        # mediodia se quedaba en 22 grados de elevacion en vez de 67.
        decl = -math.radians(23.44) * math.cos(
            2 * math.pi * (self.day + 10) / 365.25)
        # Angulo horario: 15 grados por hora, cero al mediodia solar
        H = math.radians(15.0 * (self.hour - 12.0))

        sin_el = (math.sin(self.lat) * math.sin(decl)
                  + math.cos(self.lat) * math.cos(decl) * math.cos(H))
        sin_el = clamp(sin_el, -1.0, 1.0)
        el = math.asin(sin_el)
        # Acimut desde el norte, positivo hacia el este
        cos_az = ((math.sin(decl) - math.sin(self.lat) * sin_el)
                  / max(math.cos(self.lat) * math.cos(el), 1e-6))
        az = math.acos(clamp(cos_az, -1.0, 1.0))
        if H > 0:
            az = 2 * math.pi - az

        self._elev = el
        # En NED, z negativa es hacia arriba
        self._sun = np.array([math.cos(el) * math.cos(az),
                              math.cos(el) * math.sin(az),
                              -math.sin(el)])

        # --- Luna: mismo calculo, desfasado medio dia ---------------------
# El desfase fija que fase lunar es "hoy". Con 5 h, a las 10:00
        # (la hora por defecto del simulador) la luna esta alta y visible,
        # que es lo habitual en cuarto creciente. No se puede tener la luna
        # a la vista de dia Y de noche con una sola fase: es fisica, no una
        # limitacion del modelo. Cambia `moon_offset` para otros dias.
        Hm = math.radians(15.0 * ((self.hour + self.moon_offset) % 24.0 - 12.0))
        dm = -decl * 0.75
        sin_em = (math.sin(self.lat) * math.sin(dm)
                  + math.cos(self.lat) * math.cos(dm) * math.cos(Hm))
        em = math.asin(clamp(sin_em, -1.0, 1.0))
        cos_am = ((math.sin(dm) - math.sin(self.lat) * sin_em)
                  / max(math.cos(self.lat) * math.cos(em), 1e-6))
        am = math.acos(clamp(cos_am, -1.0, 1.0))
        if Hm > 0:
            am = 2 * math.pi - am
        self._moon_elev = em
        self._moon = np.array([math.cos(em) * math.cos(am),
                               math.cos(em) * math.sin(am),
                               -math.sin(em)])

    # ------------------------------------------------------------------
    @property
    def sun_dir(self) -> np.ndarray:
        return self._sun

    @property
    def moon_dir(self) -> np.ndarray:
        """Direccion de la luna.

        Aproximacion deliberada: la luna se sitúa como un sol retrasado
        ~12.4 horas (medio periodo sinodico por dia) y con la declinacion
        cambiada de signo. No es efemerides reales, pero da lo que importa:
        sale por el este, se pone por el oeste, esta alta cuando el sol esta
        bajo, y su posicion cambia de un dia para otro.
        """
        return self._moon

    @property
    def moon_phase(self) -> float:
        """0 = luna nueva, 0.5 = llena, 1 = nueva otra vez."""
        return (self.day % 29.53) / 29.53

    @property
    def elevation(self) -> float:
        return self._elev

    @property
    def is_day(self) -> bool:
        return self._elev > 0.0

    def daylight(self) -> float:
        """0 de noche cerrada, 1 con el sol alto. Incluye los crepusculos."""
        e = math.degrees(self._elev)
        if e <= -18.0:
            return 0.0                     # noche astronomica
        if e >= 10.0:
            return 1.0
        return clamp((e + 18.0) / 28.0, 0.0, 1.0) ** 1.6

    def air_mass(self) -> float:
        """Masa de aire atravesada por la luz solar. 1 en el cenit, ~38 en
        el horizonte (formula de Kasten-Young, valida hasta bajo el horizonte).
        """
        e = max(math.degrees(self._elev), -3.0)
        return 1.0 / (math.sin(math.radians(e))
                      + 0.50572 * (e + 6.07995) ** -1.6364)


# ==========================================================================
def sky_column(tod: TimeOfDay, altitude: float, bands: int = 72):
    """Colores del cielo del cenit al horizonte. Devuelve una lista RGB.

    Es el "shader" de cielo: se evalua una vez por banda (72 valores) y se
    cachea. Evaluarlo por pixel en Python seria inviable; por banda cuesta
    microsegundos y el resultado es indistinguible en un degradado vertical.
    """
    day = tod.daylight()
    am = tod.air_mass()

    # Extincion por el camino atmosferico: exp(-tau * masa_de_aire).
    # El azul se extingue mas -> al amanecer y al ocaso queda el rojo.
    tau = RAYLEIGH * clamp(am, 1.0, 26.0) * 0.34
    transmitted = np.exp(-tau)

    # Color del cielo = luz que LLEGA hasta ese punto de la atmosfera,
    # multiplicada por lo que se dispersa hacia el ojo:
    #
    #     cielo = transmitancia_solar  x  eficiencia_Rayleigh
    #
    # Los dos factores tiran en sentidos opuestos y por eso el mismo
    # calculo da el azul del mediodia y el rojo del ocaso:
    #   - mediodia (masa de aire 1.1): apenas hay extincion, manda el
    #     Rayleigh, que favorece el azul.
    #   - ocaso (masa de aire 26): la extincion ha borrado el azul de la luz
    #     que llega, y solo queda rojo que dispersar.
    #
    # Aplicar Rayleigh a los DOS factores (el error que tenia antes) atenua
    # el azul dos veces y deja un cielo casi negro a mediodia.
    scattered = transmitted * RAYLEIGH

    # A 22 km ya no queda atmosfera que disperse: negro.
    thin = (1.0 - clamp(altitude / 22000.0, 0.0, 1.0)) ** 1.5

    # Color del cenit y color de la bruma del horizonte.
    zenith = scattered * day * thin * 330.0
    # La bruma (dispersion multiple + aerosoles) es mas clara y desaturada,
    # pero conserva el TINTE de la luz solar: gris azulado de dia, naranja
    # al atardecer. Se calcula tinendo un gris con el color del sol.
    tint = transmitted / max(transmitted.max(), 1e-6)
    haze = (0.45 + 0.55 * tint) * np.array([132.0, 152.0, 178.0]) * day * thin

    out = []
    night = (1.0 - day) * thin
    for i in range(bands):
        f = i / (bands - 1)                 # 0 = cenit, 1 = horizonte
        # MEZCLA hacia la bruma, no multiplicacion. Multiplicar satura los
        # canales y deja el horizonte en blanco puro: eso es lo que hacia
        # que a mediodia todo pareciese niebla. Mezclar mantiene el color.
        m = f ** 3.0
        col = zenith * (1.0 - m) + haze * m
        # Suelo de luz nocturna: nunca es negro absoluto bajo el horizonte
        col = col + np.array([2.0, 3.0, 6.0]) * night * (0.4 + 0.8 * f)
        out.append(tuple(int(clamp(c, 0, 255)) for c in col))
    return out


def sun_disc_color(tod: TimeOfDay):
    """Color del disco solar. Rojo cuando esta bajo, blanco cuando alto."""
    am = clamp(tod.air_mass(), 1.0, 30.0)
    tau = RAYLEIGH * am * 0.30
    c = np.exp(-tau) * 255.0 * clamp(tod.daylight() * 1.4, 0.0, 1.0)
    return tuple(int(clamp(v, 0, 255)) for v in c)


def light_terrain(base_rgb, tod: TimeOfDay):
    """Aplica la luz del momento al color base de una banda de terreno.

    De noche el terreno no desaparece: se ve en azul muy oscuro. Es una
    licencia deliberada — sin ella el vuelo nocturno seria injugable — pero
    responde a algo real: la luz de la luna y el resplandor del cielo.
    """
    day = tod.daylight()
    # Iluminacion difusa: el sol bajo ilumina rasante y todo queda mas oscuro
    diffuse = 0.20 + 0.80 * clamp(math.sin(max(tod.elevation, 0.0)) ** 0.6, 0, 1)
    warm = np.array(sun_disc_color(tod), dtype=float) / 255.0
    warm = 0.45 + 0.55 * warm            # no llegar a saturar el tinte
    base = np.array(base_rgb, dtype=float)
    lit = base * diffuse * warm * day
    # Componente nocturna azulada
    night = base * 0.16 * (1.0 - day)
    night = night * np.array([0.55, 0.75, 1.35])
    return tuple(int(clamp(v, 0, 255)) for v in (lit + night))


def star_visibility(tod: TimeOfDay, altitude: float) -> float:
    """Las estrellas compiten con la luz del cielo.

    Dos caminos las hacen visibles: que sea de noche, o que se vuele tan
    alto que ya no quede atmosfera que disperse la luz del sol. Los pilotos
    del U-2 veian estrellas a mediodia por la segunda razon.
    """
    thin = 1.0 - math.exp(-max(altitude, 0.0) / 9000.0)
    night = 1.0 - tod.daylight()
    # De dia hay que subir MUCHO para ver estrellas: el exponente 2.2 hace
    # que a 600 m sean invisibles y a 12 km ya se distingan, que es lo que
    # describen los pilotos de gran altitud.
    return clamp(max(night, thin ** 2.2), 0.0, 1.0)
