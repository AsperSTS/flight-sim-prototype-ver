"""
Modelo del Sukhoi Su-57 'Felon': geometria, masa, aerodinamica y propulsion.

Los coeficientes son estimaciones de ingenieria a partir de datos publicos
(dimensiones, empuje, techo, Mach maximo) combinadas con metodos clasicos
(DATCOM, analogia de borde de ataque de Polhamus). No son datos clasificados
ni una tabla de tunel de viento: son el orden de magnitud correcto para que
la DINAMICA sea fiel, que es lo que interesa aqui.
"""

import math
import numpy as np

from ..core.atmosphere import (GAMMA, R_AIR, SIGMA_SB, recovery_temperature,
                         stagnation_temperature)
from ..core.vecmath import clamp

D2R = math.pi / 180.0
R2D = 180.0 / math.pi


# ===========================================================================
#  GEOMETRIA Y MASA
# ===========================================================================
class Su57Config:
    # --- Dimensiones ---
    span = 14.10             # envergadura b [m]
    length = 20.10           # longitud total [m]
    wing_area = 78.8         # superficie alar de referencia S [m^2]
    mac = 6.20               # cuerda media aerodinamica c [m]
    sweep_le = 48.0 * D2R    # flecha del borde de ataque [rad]
    aspect_ratio = span * span / wing_area          # AR ~ 2.52
    wetted_area = 310.0      # superficie mojada [m^2] (para friccion de piel)

    # --- Masas ---
    empty_mass = 18_500.0    # vacio operativo [kg]
    fuel_capacity = 10_300.0 # combustible interno [kg]
    payload = 1_200.0        # armamento en bahias internas [kg]
    max_mass = 35_000.0      # MTOW [kg]

    # --- Inercias a masa media [kg m^2] ---
    # El avion es largo y estrecho: mucho mas facil de alabear (Ixx pequeno)
    # que de cabecear o guinar. Por eso la razon de alabeo llega a 250 grados/s.
    Ixx = 31_000.0
    Iyy = 182_000.0
    Izz = 202_000.0
    Ixz = 3_100.0            # producto de inercia (acopla alabeo y guinada)

    # --- Propulsion: 2 x AL-41F1 ---
    engines = 2
    thrust_mil = 88_000.0    # empuje militar por motor a nivel del mar [N]
    thrust_ab = 147_000.0    # empuje con postcombustion por motor [N]
    # Consumo especifico. Los 0.79 y 1.95 son los valores de catalogo del
    # AL-41F1 en la unidad tradicional de la aviacion, kg/(kgf*h): kilos de
    # combustible por hora y por KILOPONDIO de empuje. El modelo trabaja en
    # kg/(N s), asi que hay que dividir por 3600 Y POR g. Faltaba lo segundo,
    # y el avion consumia 9.8 veces de mas: vaciaba los 8 240 kg en 38 s de
    # postcombustion y se quedaba sin empuje a mitad de trayecto.
    tsfc_mil = 0.79 / (3600.0 * 9.80665)  # consumo militar [kg/(N s)]
    tsfc_ab = 1.95 / (3600.0 * 9.80665)   # con postcombustion
    spool_time = 2.6         # constante de tiempo de aceleracion del motor [s]
    engine_rotor_inertia = 6.0   # inercia del rotor [kg m^2], efecto giroscopico
    engine_rpm_max = 1450.0      # velocidad angular del rotor [rad/s]
    tvc_limit = 16.0 * D2R   # deflexion maxima de toberas vectoriales [rad]
    engine_arm_y = 1.35      # separacion lateral de toberas [m], empuje asimetrico

    # --- Eficacia de los mandos, replicada aqui para que la ley de control
    # no tenga que importar el modulo aerodinamico del jet. Es lo unico
    # que el fly-by-wire necesita saber de la aerodinamica: cuanto momento
    # da cada unidad de deflexion.
    Cm_de = 0.68
    Cl_da = 0.115
    Cn_dr = 0.085

    # --- Limites ---
    n_limit_pos = 9.0        # factor de carga estructural +
    n_limit_neg = -3.0
    q_limit = 78_000.0       # presion dinamica maxima [Pa] (~800 kt EAS)
    skin_temp_limit = 480.0  # limite termico de la estructura [K]
    mach_limit = 2.05

    # --- Tren de aterrizaje ---
    gear_stiffness = 5.2e5   # rigidez del amortiguador [N/m]
    gear_damping = 6.5e4     # amortiguamiento [N s/m]
    gear_static_height = 2.1 # altura del CG con tren extendido [m]
    # Tren: (x, y, direccionable, reparto de frenado).
    # La rueda de morro dirige pero NO frena: si frenara, al pisar el freno
    # el morro se hundiria y el avion daria un latigazo.
    gear_contacts = (
        (4.60,  0.00, True,  0.0),      # morro
        (-1.40, -2.30, False, 1.0),     # principal izquierda
        (-1.40,  2.30, False, 1.0),     # principal derecha
    )
    # Puntos de roce de la estructura: puntas de ala y cola. No son tren,
    # pero SI tocan el suelo si el avion se inclina demasiado, y entonces
    # el suelo empuja. Sin ellos nada impide que el avion siga rodando
    # sobre su eje hasta ponerse boca abajo en la pista.
    # (x, y, z bajo el CG, dureza relativa, friccion)
    scrape_points = (
        (-3.60, -7.05, 0.35, 0.55, 0.75),   # punta de ala izquierda
        (-3.60,  7.05, 0.35, 0.55, 0.75),   # punta de ala derecha
        (-11.0,  0.00, 0.80, 0.70, 0.60),   # cola
        (9.20,   0.00, 0.30, 0.50, 0.60),   # morro
    )
    tire_mu_roll = 0.03      # friccion de rodadura
    tire_mu_brake = 0.55     # friccion de frenado
    tire_mu_side = 0.85      # agarre lateral maximo antes de derrapar
    tire_cornering = 7.5     # rigidez de deriva [1/rad]: satura a ~6.5 gr
    nose_steer_max = 55.0 * D2R   # giro maximo de la rueda de morro
    nose_steer_rate = 1.4 * D2R * 40.0   # velocidad del actuador [rad/s]


CFG = Su57Config()


# ===========================================================================
#  AERODINAMICA
# ===========================================================================
# Tabla de arrastre de onda: la resistencia que aparece al formarse ondas de
# choque. Sube muchisimo cerca de Mach 1 ("barrera del sonido") y luego baja.
_WAVE_M = np.array([0.0, 0.80, 0.90, 0.98, 1.05, 1.20, 1.50, 2.00, 2.60])
_WAVE_CD = np.array([0.0, 0.0, 0.005, 0.019, 0.028, 0.026, 0.021, 0.017, 0.015])


class Aerodynamics:
    """Coeficientes aerodinamicos no lineales dependientes de alfa, beta y Mach."""

    # Arrastre parasito base (friccion de piel + forma). Un caza furtivo limpio
    # con armamento interno tiene un CD0 muy bajo: por eso hace supercrucero.
    cd0_clean = 0.0195
    oswald = 0.82           # factor de eficiencia de Oswald

    # Derivadas de amortiguamiento (adimensionales, por rad de razon reducida).
    # Son las que hacen que el avion se "calme" solo tras una perturbacion.
    Cmq = -6.2              # amortiguamiento en cabeceo
    Clp = -0.34             # amortiguamiento en alabeo
    Cnr = -0.42             # amortiguamiento en guinada
    Clr = 0.14              # alabeo inducido por guinada
    Cnp = -0.05

    # Estabilidad estatica lateral-direccional
    Clbeta = -0.11          # efecto diedro: derrapar produce alabeo correctivo
    Cnbeta = 0.17           # estabilidad de veleta: el morro busca el viento
    Cybeta = -0.95          # fuerza lateral por derrape

    # Autoridad de las superficies de mando.
    # Convencion: cada mando es POSITIVO en el sentido de la respuesta que
    # produce (de > 0 = morro arriba, da > 0 = alabeo a la derecha,
    # dr > 0 = morro a la derecha). Evita errores de signo.
    Cm_de = 0.68            # estabilizadores todo-movil (muy potentes)
    Cl_da = 0.115           # alerones / elevones
    Cn_dr = 0.085           # timones (dos derivas inclinadas)
    Cl_dr = 0.012
    Cn_da = -0.008          # guinada adversa por alerones

    # Margen estatico. El Su-57 vuela con estabilidad relajada: el centro
    # aerodinamico esta DELANTE del centro de gravedad, asi que es
    # ligeramente inestable en cabeceo. Eso lo hace agilisimo pero
    # imposible de volar sin computadora (ver fbw.py).
    static_margin = -0.035  # negativo = inestable
    Cm0 = 0.012

    def lift_curve_slope(self, mach: float) -> float:
        """Pendiente de sustentacion CL_alpha corregida por compresibilidad.

        Formula DATCOM para ala en flecha de bajo alargamiento. Vale tanto
        en subsonico (beta^2 = 1-M^2) como en supersonico (M^2-1).
        """
        AR = CFG.aspect_ratio
        m2 = mach * mach
        if mach < 0.95:
            beta2 = max(1.0 - m2, 0.05)
        elif mach < 1.05:
            beta2 = 0.05        # region transonica: la teoria lineal falla
        else:
            beta2 = m2 - 1.0
        tan_sweep = math.tan(CFG.sweep_le)
        k = 0.97                # relacion pendiente 2D / 2*pi
        rad = (AR * AR * beta2 / (k * k)) * (1.0 + tan_sweep * tan_sweep / beta2) + 4.0
        return 2.0 * math.pi * AR / (2.0 + math.sqrt(rad))

    def lift_coefficient(self, alpha: float, mach: float):
        r"""CL(alfa) con sustentacion de vortice (analogia de Polhamus).

        Un ala delta con extensiones de raiz (LERX) como la del Su-57 no
        entra en perdida a 15 grados como un ala recta: el borde de ataque
        afilado desprende un VORTICE estable que succiona el extrados y
        genera sustentacion extra hasta 35-40 grados de alfa. Por eso el
        avion puede hacer la 'cobra de Pugachev'.

            CL = Kp*sin(a)cos^2(a)  +  Kv*sin^2(a)cos(a)
                 \___ flujo adherido ___/  \___ vortice ___/
        """
        Kp = self.lift_curve_slope(mach)
        # La contribucion de vortice se debilita en supersonico (el vortice
        # se rompe cuando el borde de ataque pasa a ser supersonico)
        Kv = Kp * 0.92 * clamp(1.35 - 0.45 * mach, 0.15, 1.0)

        sa, ca = math.sin(alpha), math.cos(alpha)
        cl_att = Kp * sa * ca * ca
        cl_vor = Kv * sa * abs(sa) * ca

        # Rotura del vortice ('vortex burst'): mas alla de ~38 grados el
        # vortice estalla y la sustentacion se derrumba -> perdida profunda.
        burst_a = (38.0 if mach < 0.6 else 30.0) * D2R
        if abs(alpha) > burst_a:
            excess = (abs(alpha) - burst_a) / (18.0 * D2R)
            cl_vor *= math.exp(-2.2 * excess * excess)
            cl_att *= math.exp(-0.9 * excess * excess)

        cl = cl_att + cl_vor
        stalled = abs(alpha) > burst_a
        return cl, Kp, stalled

    def drag_coefficient(self, cl: float, alpha: float, mach: float,
                         beta: float, ground_factor: float,
                         speedbrake: float, gear: float, flaps: float):
        """Descompone el arrastre total en sus mecanismos fisicos."""
        # 1) Parasito: friccion de piel + presion de forma
        cd_para = self.cd0_clean
        cd_para += 0.021 * gear          # tren extendido: muchisima resistencia
        cd_para += 0.055 * speedbrake    # aerofrenos
        cd_para += 0.012 * flaps

        # 2) Inducido: el precio inevitable de generar sustentacion.
        #    Parte se debe al flujo adherido (CL^2/(pi AR e)) y parte al
        #    vortice, que no recupera succion de borde de ataque y por tanto
        #    inclina el vector fuerza hacia atras: CD ~ CL*tan(alfa).
        cdi_attached = cl * cl / (math.pi * CFG.aspect_ratio * self.oswald)
        cdi_vortex = 0.42 * abs(cl) * abs(math.sin(alpha)) * abs(math.tan(clamp(alpha, -1.2, 1.2)))
        cd_ind = (cdi_attached + cdi_vortex) * ground_factor

        # 3) Onda de choque
        cd_wave = float(np.interp(mach, _WAVE_M, _WAVE_CD))

        # 4) Derrape: volar de lado es como poner una pared al viento
        cd_beta = 1.35 * beta * beta

        return cd_para + cd_ind + cd_wave + cd_beta, cd_para, cd_ind, cd_wave

    def pitching_moment(self, alpha: float, mach: float, cl: float,
                        q_hat: float, de: float, flaps: float) -> float:
        """Coeficiente de momento de cabeceo alrededor del CG."""
        # Estabilidad estatica: Cm_alpha = CL_alpha * (margen estatico)
        cm = self.Cm0 + cl * self.static_margin

        # 'Tuck under' supersonico: al pasar Mach 1 el centro de presiones
        # retrocede ~10 % de la cuerda y el morro tiende a bajar solo.
        # Es un efecto real e importante, historicamente peligroso.
        if mach > 0.92:
            shift = 0.10 * clamp((mach - 0.92) / 0.35, 0.0, 1.0)
            cm -= cl * shift

        # Inestabilidad de cabeceo a alfa alta (pitch-up del ala en flecha)
        if abs(alpha) > 25.0 * D2R:
            cm += 0.22 * math.copysign((abs(alpha) - 25.0 * D2R) ** 2, alpha)

        cm += self.Cmq * q_hat                 # amortiguamiento aerodinamico
        cm += self.Cm_de * de                  # estabilizadores
        cm -= 0.05 * flaps
        return cm

    def lateral_moments(self, beta: float, p_hat: float, r_hat: float,
                        da: float, dr: float, alpha: float, mach: float):
        """Momentos de alabeo y guinada. Devuelve (Cl, Cn, CY).

        NOTA SOBRE DERRAPE GRANDE. Las derivadas laterales (Cnbeta, Clbeta,
        Cybeta) son *derivadas*: valen alrededor de beta = 0 y hasta unos
        15-20 grados. Mas alla, el flujo sobre el fuselaje y las derivas se
        desprende y el momento deja de crecer; a 90 grados de derrape el
        avion es una pared y no hay ninguna "veleta" que valga.

        Usar la formula lineal fuera de rango produce disparates. El caso que
        lo destapo: un avion PARADO en pista con 4 m/s de viento cruzado tiene
        beta = 73 grados (casi toda su velocidad relativa es viento), y el
        modelo lineal generaba un par de guinada que lo hacia girar 105
        grados y salirse de la pista.

        La correccion son dos factores:
          - sin(beta) en vez de beta: coincide con el lineal para angulos
            pequenos y satura de forma natural.
          - un factor que decae con el derrape, porque pasado el
            desprendimiento el momento cae en vez de mantenerse.
        """
        sb = math.sin(beta)
        # Decaimiento por desprendimiento: 1 a beta=0, ~0.5 a 45 grados
        stall_beta = 1.0 / (1.0 + 2.4 * sb * sb)

        # A alfa alta las derivas quedan a la sombra del fuselaje y pierden
        # eficacia: es la causa clasica de la barrena.
        fin_eff = clamp(1.0 - 0.85 * (abs(alpha) / (45.0 * D2R)) ** 2, 0.12, 1.0)
        comp = clamp(1.0 / math.sqrt(abs(1.0 - min(mach, 0.95) ** 2)), 1.0, 2.2)
        if mach > 1.05:
            comp = clamp(2.0 / math.sqrt(mach * mach - 1.0), 0.4, 2.2)

        Cl = (self.Clbeta * sb * stall_beta * comp
              + self.Clp * p_hat
              + self.Clr * r_hat
              + self.Cl_da * da * clamp(1.0 - 0.5 * abs(alpha) / (40 * D2R), 0.3, 1.0)
              + self.Cl_dr * dr * fin_eff)

        Cn = (self.Cnbeta * sb * stall_beta * fin_eff * comp
              + self.Cnr * r_hat * fin_eff
              + self.Cnp * p_hat
              + self.Cn_dr * dr * fin_eff
              + self.Cn_da * da)

        CY = self.Cybeta * sb * fin_eff + 0.14 * dr * fin_eff
        return Cl, Cn, CY


# ===========================================================================
#  PROPULSION
# ===========================================================================
class Propulsion:
    """Dos turbofanes con postcombustion y toberas de empuje vectorial."""

    def __init__(self):
        self.spool = 0.0        # nivel real del motor 0..1 (con inercia)
        self.ab_spool = 0.0     # nivel de postcombustion 0..1
        self.thrust = 0.0       # empuje total actual [N]
        self.fuel_flow = 0.0    # consumo [kg/s]
        self.egt = 300.0        # temperatura de gases de escape [K]
        self.failed = [False, False]

    def update(self, dt, throttle, afterburner, atm, mach):
        """throttle 0..1 (0..0.85 militar, >0.85 habilita AB si esta armado)."""
        # Inercia del motor: no responde al instante, tiene 'spool-up'
        tau = CFG.spool_time
        self.spool += (throttle - self.spool) * (1.0 - math.exp(-dt / tau))
        ab_target = 1.0 if (afterburner and throttle > 0.9) else 0.0
        self.ab_spool += (ab_target - self.ab_spool) * (1.0 - math.exp(-dt / 1.1))

        # --- Lapso con altitud ---
        # El empuje escala casi con la densidad: menos aire, menos gasto masico.
        # El exponente 0.85 recoge que la caida de temperatura ayuda un poco.
        sigma = clamp(atm.rho / 1.225, 1e-4, 1.4)
        alt_factor = sigma ** 0.85

        # --- Efecto de compresion dinamica (ram) ---
        # Al volar rapido, la propia velocidad comprime el aire en la toma y
        # el empuje aumenta. Por eso el Su-57 tiene mas empuje a Mach 1.8
        # que parado, y por eso puede llegar a Mach 2.
        ram = 1.0 + 0.44 * mach ** 1.55
        if mach > 2.1:      # mas alla, la toma se ahoga y el empuje cae
            ram *= math.exp(-2.5 * (mach - 2.1))

        mil = CFG.thrust_mil * alt_factor * ram
        ab_extra = (CFG.thrust_ab - CFG.thrust_mil) * (sigma ** 0.75) * ram

        n_ok = sum(0 if f else 1 for f in self.failed)
        core = clamp(self.spool / 0.85, 0.0, 1.0)
        per_engine = mil * (0.05 + 0.95 * core) + ab_extra * self.ab_spool
        self.thrust = per_engine * n_ok

        # --- Consumo ---
        sfc = CFG.tsfc_mil + (CFG.tsfc_ab - CFG.tsfc_mil) * self.ab_spool
        self.fuel_flow = self.thrust * sfc * (0.85 + 0.15 * mach)

        # --- Temperatura de gases (indicador de salud del motor) ---
        egt_target = 320.0 + 900.0 * core + 620.0 * self.ab_spool + 0.35 * (atm.T - 288.0)
        self.egt += (egt_target - self.egt) * (1.0 - math.exp(-dt / 3.0))
        return self.thrust

    @property
    def rotor_momentum(self) -> float:
        """Momento angular del rotor [kg m^2/s]. Produce efecto giroscopico:
        al cabecear rapido, un motor girando genera un par de guinada."""
        return CFG.engine_rotor_inertia * CFG.engine_rpm_max * self.spool * CFG.engines


# ===========================================================================
#  MODELO TERMICO
# ===========================================================================
class ThermalModel:
    """Calentamiento cinetico de la piel del morro.

    A Mach 2 el aire frenado contra el morro alcanza ~390 K. La piel se
    calienta por conveccion y se enfria por radiacion. Este equilibrio es
    lo que limita la velocidad maxima sostenida de un avion, no el empuje:
    a partir de cierto Mach el aluminio se ablanda y hay que usar titanio.
    """

    def __init__(self):
        self.skin_temp = 288.15
        self.stagnation = 288.15
        self.recovery = 288.15
        self.heat_flux = 0.0
        self.area = 6.0            # area representativa del morro [m^2]
        self.thermal_mass = 4200.0 # m*cp del morro [J/K]
        self.emissivity = 0.85

    def update(self, dt, atm, mach, tas):
        self.stagnation = stagnation_temperature(atm.T, mach)
        self.recovery = recovery_temperature(atm.T, mach)

        # Coeficiente de conveccion aproximado por correlacion de placa plana
        # turbulenta: h ~ 0.0296 * Re^0.8 * Pr^(1/3) * k / L
        if tas > 5.0:
            Re = atm.rho * tas * 3.0 / max(atm.mu, 1e-7)
            k_air = 0.0241 * (atm.T / 273.15) ** 0.9
            nu = 0.0296 * Re ** 0.8 * 0.71 ** (1.0 / 3.0)
            h_conv = clamp(nu * k_air / 3.0, 5.0, 4000.0)
        else:
            h_conv = 8.0

        q_conv = h_conv * self.area * (self.recovery - self.skin_temp)
        q_rad = self.emissivity * SIGMA_SB * self.area * (
            self.skin_temp ** 4 - max(atm.T, 100.0) ** 4)
        self.heat_flux = q_conv - q_rad
        dT = self.heat_flux / self.thermal_mass * dt
        # Limitador de paso para evitar inestabilidad numerica del termino T^4
        self.skin_temp += clamp(dT, -60.0 * dt, 60.0 * dt)
        self.skin_temp = clamp(self.skin_temp, 150.0, 1400.0)


# ===========================================================================
#  PERFIL: lo que el simulador consume
# ===========================================================================
# Esta es la unica parte que el resto del programa conoce. Para anadir otro
# jet basta con crear un modulo analogo y registrarlo en
# `su57/vehicles/__init__.py`. La fisica de `su57.core` no cambia una linea.

def _profile():
    from . import VehicleProfile
    from .su57_mesh import build_gear, build_su57
    from ..control.fbw import FlyByWire, ThrustVectoring
    return VehicleProfile(
        key="su57",
        name="Sukhoi 57",
        designation="FELON",
        kind="fixed_wing",
        config=CFG,
        aero=Aerodynamics,
        prop=Propulsion,
        thermal=ThermalModel,
        build_mesh=build_su57,
        build_gear=build_gear,
        control_law=FlyByWire,
        tvc=ThrustVectoring,
        notes=[
            "Estabilidad relajada: ingobernable sin fly-by-wire.",
            "Empuje vectorial 3D +-16 grados en las dos toberas.",
            "Sustentacion de vortice: controlable hasta 40 grados de alfa.",
        ],
    )


PROFILE = _profile()
