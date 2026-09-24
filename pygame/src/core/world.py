"""
Escenario: costa, bosque de pinos, volcan y cordillera.

La geografia esta compuesta a mano con primitivas, no sacada de un mapa. Es
deliberado: un escenario diseñado se lee mejor que uno realista, y aqui lo
que importa es tener referencias visuales de escala mientras se vuela.

DISPOSICION  (x = norte en km, y = este en km, origen = portaaviones)

     x=55 |  ####  CORDILLERA  picos de 6 000 a 8 200 m
          |  ####
     x=30 |      /\\   VOLCAN  cono de 3 700 m, 9 km de base
          |     /  \\
     x=14 |   ~~~~~~~   valle del rio, serpentea hacia el mar
          |  ,,,,,,,,   bosque de pinos en la llanura costera
      x=7 |  =========  LINEA DE COSTA
          |
      x=0 |  [ ]        PORTAAVIONES, en mar abierto

El relieve anterior tenia 480 m de rango en 80 km: una llanura que desde
3 000 m de altura parecia un mar liso. Sin variacion vertical no hay
sensacion de altura, y sin ella volar alto y volar bajo se ven igual.
"""

import math

import numpy as np

SEA_LEVEL = 0.0


class Terrain:
    """Relieve compuesto. `height()` y `height_grid()` son la interfaz."""

    # --- Portaaviones (sustituye a la pista en tierra) --------------------
    # Un Nimitz mide 333 x 77 m; la pista angulada, unos 230 m utiles.
    CARRIER_LEN = 300.0
    CARRIER_HALF_W = 38.0
    CARRIER_DECK = 20.0          # altura de la cubierta sobre el mar
    RUNWAY_LEN = CARRIER_LEN     # nombres que espera el resto del codigo
    RUNWAY_HALF_W = CARRIER_HALF_W
    RUNWAY_HEADING = 0.0

    # --- Geografia [m] ----------------------------------------------------
    COAST_X = 7_000.0            # linea de costa
    BEACH_W = 900.0              # ancho de la transicion playa
    VOLCANO = (23_000.0, 1_500.0)
    VOLCANO_PEAK = 3_700.0       # como el Fuji
    VOLCANO_BASE = 9_000.0
    RANGE_X = 46_000.0           # eje de la cordillera
    RANGE_PEAK = 7_400.0
    RANGE_WIDTH = 11_000.0
    RIVER_W = 700.0

    def __init__(self, seed=3):
        rng = np.random.default_rng(seed)
        # Octavas de ruido. Cada una gira su rejilla un angulo irracional
        # para que no se alineen y no aparezcan cuadriculas visibles.
        self.octaves = []
        amp, freq = 1.0, 1.0 / 14_000.0
        for k in range(6):
            ang = 0.7 * k + rng.uniform(0, 0.5)
            self.octaves.append((amp, freq, math.cos(ang), math.sin(ang),
                                 rng.uniform(0, 6.28), rng.uniform(0, 6.28)))
            amp *= 0.47
            freq *= 2.17

    # ------------------------------------------------------------------
    def _fbm(self, n, e):
        """Ruido fractal en [-1, 1]. Suma de senos rotados."""
        out = np.zeros_like(n, dtype=float)
        norm = 0.0
        for (amp, f, ca, sa, px, py) in self.octaves:
            u = (n * ca - e * sa) * f
            v = (n * sa + e * ca) * f
            out += amp * np.sin(u + px) * np.cos(v + py)
            norm += amp
        return out / norm

    # ------------------------------------------------------------------
    def height_grid(self, north, east):
        """Altura del terreno [m]. Vectorizado; es la version de referencia."""
        n = np.asarray(north, dtype=float)
        e = np.asarray(east, dtype=float)
        base = self._fbm(n, e)

        # --- 1. Mar y costa ----------------------------------------------
        # La costa no es recta: se ondula con el propio ruido, lo que da
        # entrantes y salientes sin necesidad de dibujarlos.
        coast = self.COAST_X + 1_800.0 * self._fbm(n * 0.35 + 9_000.0, e * 0.35)
        # `land` va de 0 (mar abierto) a 1 (tierra firme)
        land = np.clip((n - coast) / self.BEACH_W, 0.0, 1.0)
        land = land * land * (3.0 - 2.0 * land)        # suavizado suave

        # Fondo marino: baja hacia el sur, no es un plano
        sea = -60.0 - 240.0 * np.clip((coast - n) / 24_000.0, 0.0, 1.0)
        sea = sea + 25.0 * base

        # --- 2. Llanura costera ------------------------------------------
        # Sube despacio tierra adentro. Es donde va el bosque de pinos.
        inland = np.clip((n - coast) / 16_000.0, 0.0, 1.0)
        plain = 40.0 + 620.0 * inland + 190.0 * base * (0.4 + inland)

        # --- 3. Volcan ----------------------------------------------------
        # Cono de revolucion con el perfil concavo tipico de un
        # estratovolcan: exponente > 1 hace las laderas curvas, no rectas.
        dv = np.hypot(n - self.VOLCANO[0], e - self.VOLCANO[1])
        cone = np.clip(1.0 - dv / self.VOLCANO_BASE, 0.0, 1.0) ** 1.55
        # Las laderas llevan barrancos radiales, como los del Fuji
        gullies = 1.0 + 0.06 * np.sin(np.arctan2(e - self.VOLCANO[1],
                                                 n - self.VOLCANO[0]) * 22.0)
        volcano = self.VOLCANO_PEAK * cone * gullies
        # Crater: hunde la cima
        crater = np.clip(1.0 - dv / 620.0, 0.0, 1.0) ** 0.6
        volcano -= 260.0 * crater

        # --- 4. Cordillera ------------------------------------------------
        # Cresta alargada este-oeste con perfil gaussiano transversal. Los
        # picos salen del ruido longitudinal, por eso no son todos iguales.
        axis = self.RANGE_X + 4_200.0 * self._fbm(e * 0.6, n * 0.0 + 400.0)
        across = np.abs(n - axis) / self.RANGE_WIDTH
        ridge = np.exp(-across * across * 2.6)
        peaks = 0.55 + 0.45 * self._fbm(e * 2.4 + 1_000.0, n * 0.5)
        mountains = self.RANGE_PEAK * ridge * peaks
        # Rugosidad de alta frecuencia solo en la montana: aristas y circos
        mountains += 900.0 * ridge * self._fbm(n * 3.1, e * 3.1)

        # --- 5. Valle del rio --------------------------------------------
        # Serpentea desde la costa hasta la base del volcan. Es el "sendero"
        # por el que se vuela bajo.
        river_y = 1_500.0 * np.sin((n - coast) / 5_200.0) + 900.0
        dr = np.abs(e - river_y)
        in_river = np.exp(-(dr / self.RIVER_W) ** 2)
        # Solo talla entre la costa y el volcan
        reach = np.clip((n - coast) / 1_500.0, 0.0, 1.0) * \
            np.clip((self.VOLCANO[0] - 2_000.0 - n) / 4_000.0, 0.0, 1.0)
        carve = in_river * reach

        # --- Composicion --------------------------------------------------
        h = plain + volcano + mountains
        h = h * (1.0 - 0.72 * carve)          # el rio hunde el terreno
        h = np.where(land > 0.0, h * land + sea * (1.0 - land), sea)

        # Zona plana alrededor del portaaviones: mar liso para operar
        d0 = np.hypot(n, e)
        calm = np.exp(-(d0 / 2_600.0) ** 2)
        h = h * (1.0 - calm) + (-80.0) * calm
        return h

    # ------------------------------------------------------------------
    def height(self, north: float, east: float) -> float:
        """Version escalar. Llama a la vectorizada para no duplicar la
        formula: dos implementaciones de la misma cosa siempre acaban
        divergiendo, y aqui una discrepancia significa que el avion
        colisiona con un terreno distinto del que ve."""
        return float(self.height_grid(np.array([[north]]),
                                      np.array([[east]]))[0, 0])

    # ------------------------------------------------------------------
    def is_sea(self, north: float, east: float) -> bool:
        return self.height(north, east) < SEA_LEVEL

    def on_runway(self, north: float, east: float) -> bool:
        """Sobre la cubierta del portaaviones."""
        return (abs(east) < self.CARRIER_HALF_W
                and -60.0 < north < self.CARRIER_LEN)

    def deck_height(self, north: float, east: float) -> float:
        """Superficie solida: la cubierta, el AGUA en el mar, o el terreno.

        Devolvia el terreno tambien en el mar, es decir el FONDO: el avion
        podia hundirse hasta -90 m y solo chocaba contra el lecho marino.
        """
        if self.on_runway(north, east):
            return self.CARRIER_DECK
        return max(self.height(north, east), SEA_LEVEL)

    def over_water(self, north: float, east: float) -> bool:
        """Agua abierta. Tocarla es amerizar, y un caza no amariza."""
        return (not self.on_runway(north, east)
                and self.height(north, east) < SEA_LEVEL)
