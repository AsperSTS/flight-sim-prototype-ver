"""
Atmosfera Estandar Internacional (ISA / U.S. Standard Atmosphere 1976).

Modela como cambian temperatura, presion, densidad y velocidad del sonido
con la altitud. Es la base de TODA la aerodinamica: sin densidad no hay
sustentacion, y sin velocidad del sonido no hay numero de Mach.
"""

import math
from dataclasses import dataclass

# --- Constantes fisicas fundamentales -------------------------------------
R_AIR = 287.05287        # Constante especifica del aire seco [J/(kg K)]
GAMMA = 1.4              # Relacion de calores especificos cp/cv del aire
G0 = 9.80665             # Gravedad estandar al nivel del mar [m/s^2]
R_EARTH = 6356766.0      # Radio terrestre efectivo (geopotencial) [m]
OMEGA_EARTH = 7.2921159e-5   # Velocidad angular de la Tierra [rad/s]
SIGMA_SB = 5.670374e-8   # Constante de Stefan-Boltzmann [W/(m^2 K^4)]

RHO0 = 1.225             # Densidad al nivel del mar [kg/m^3]
P0 = 101325.0            # Presion al nivel del mar [Pa]
T0 = 288.15              # Temperatura al nivel del mar [K]
A0 = 340.294             # Velocidad del sonido al nivel del mar [m/s]

# Capas de la atmosfera: (altura_base_geopotencial, T_base, p_base, gradiente)
# El gradiente (lapse rate) es dT/dh en K/m.
_LAYERS = (
    (0.0,     288.15, 101325.0,   -0.0065),   # Troposfera
    (11000.0, 216.65, 22632.06,    0.0),      # Tropopausa (isoterma)
    (20000.0, 216.65,  5474.889,   0.0010),   # Estratosfera baja
    (32000.0, 228.65,   868.0187,  0.0028),   # Estratosfera alta
    (47000.0, 270.65,   110.9063,  0.0),      # Estratopausa
    (51000.0, 270.65,    66.93887,-0.0028),   # Mesosfera baja
    (71000.0, 214.65,     3.956420,-0.0020),  # Mesosfera alta
)


@dataclass(frozen=True)
class AtmoState:
    """Estado termodinamico del aire a una altitud dada."""
    h: float          # altitud geometrica [m]
    T: float          # temperatura estatica [K]
    p: float          # presion estatica [Pa]
    rho: float        # densidad [kg/m^3]
    a: float          # velocidad del sonido [m/s]
    mu: float         # viscosidad dinamica [Pa s]
    sigma: float      # densidad relativa rho/rho0 (para IAS/EAS)


def geopotential(h_geometric: float) -> float:
    """Convierte altitud geometrica a geopotencial.

    La atmosfera ISA se define en altitud geopotencial porque la gravedad
    disminuye con la altura; esto lo absorbe en la coordenada.
    """
    return R_EARTH * h_geometric / (R_EARTH + h_geometric)


def gravity(h_geometric: float) -> float:
    """Gravedad segun ley del inverso del cuadrado.

    A 20 km de altitud g cae ~0.6 %: pequeno, pero es fisica real y se ve
    en el peso del avion en la leyenda.
    """
    ratio = R_EARTH / (R_EARTH + h_geometric)
    return G0 * ratio * ratio


def sutherland_viscosity(T: float) -> float:
    """Viscosidad dinamica del aire (ley de Sutherland). Necesaria para Reynolds."""
    return 1.458e-6 * T ** 1.5 / (T + 110.4)


def atmosphere(h_geometric: float) -> AtmoState:
    """Devuelve el estado completo del aire a una altitud geometrica dada."""
    h = geopotential(max(h_geometric, -1000.0))

    # Localiza la capa correspondiente
    hb, Tb, pb, lapse = _LAYERS[0]
    for layer in _LAYERS:
        if h >= layer[0]:
            hb, Tb, pb, lapse = layer
        else:
            break

    dh = h - hb
    if abs(lapse) > 1e-12:
        T = Tb + lapse * dh
        # Relacion barometrica con gradiente termico
        p = pb * (T / Tb) ** (-G0 / (lapse * R_AIR))
    else:
        T = Tb
        # Capa isoterma: decaimiento exponencial puro
        p = pb * math.exp(-G0 * dh / (R_AIR * Tb))

    T = max(T, 150.0)
    rho = p / (R_AIR * T)
    a = math.sqrt(GAMMA * R_AIR * T)
    mu = sutherland_viscosity(T)
    return AtmoState(h_geometric, T, p, rho, a, mu, rho / RHO0)


def eas_from_tas(tas: float, rho: float) -> float:
    """Velocidad equivalente: la que produciria la misma presion dinamica
    a nivel del mar. Es lo que 'siente' la estructura del avion."""
    return tas * math.sqrt(max(rho, 1e-6) / RHO0)


def cas_from_tas(tas: float, atm: AtmoState) -> float:
    """Velocidad calibrada (lo que marca el anemometro del avion).

    Usa la ecuacion de Saint-Venant para flujo compresible subsonico:
    el tubo de Pitot mide presion de impacto, no velocidad directa.
    """
    if tas <= 0.0:
        return 0.0
    M = tas / atm.a
    # Presion de impacto qc = p0_total - p_static
    qc = atm.p * ((1.0 + 0.2 * M * M) ** 3.5 - 1.0)
    # Invierte la misma relacion pero con condiciones de nivel del mar
    inner = (qc / P0 + 1.0) ** (1.0 / 3.5) - 1.0
    return A0 * math.sqrt(max(5.0 * inner, 0.0))


def recovery_temperature(T_static: float, mach: float, r: float = 0.89) -> float:
    """Temperatura de recuperacion sobre la piel del avion.

    El aire se frena contra el fuselaje y su energia cinetica se vuelve calor.
    r es el factor de recuperacion (0.89 para capa limite turbulenta).
    A Mach 2 en la tropopausa esto son ~390 K (117 C) sobre el morro.
    """
    return T_static * (1.0 + r * 0.5 * (GAMMA - 1.0) * mach * mach)


def stagnation_temperature(T_static: float, mach: float) -> float:
    """Temperatura de estancamiento total (r = 1, frenado ideal completo)."""
    return T_static * (1.0 + 0.5 * (GAMMA - 1.0) * mach * mach)
