"""
Dinamica de solido rigido con 6 grados de libertad.

Se resuelven las ecuaciones de Newton-Euler en ejes cuerpo:

    m (dv/dt + w x v) = F        (traslacion, con termino de arrastre de ejes)
    I dw/dt + w x (I w) = M      (rotacion, con acoplamiento giroscopico)

El termino  w x v  y el  w x (I w)  son los que introducen la FUERZA
CENTRIFUGA aparente y el acoplamiento inercial: no son fuerzas reales, son
consecuencia de escribir las ecuaciones en un sistema que gira con el avion.
Ahi esta exactamente la relacion centripeta/centrifuga que se quiere ver.

La integracion es Runge-Kutta de 4 orden a paso fijo (240 Hz) para que las
rotaciones rapidas (hasta 250 grados/s de alabeo) no acumulen error.
"""

import math
from dataclasses import dataclass, field
import numpy as np

D2R = math.pi / 180.0
R2D = 180.0 / math.pi
from .atmosphere import (G0, OMEGA_EARTH, R_EARTH, cas_from_tas, eas_from_tas,
                         gravity)
from .vecmath import (clamp, euler_from_quat, move_toward, quat_derivative,
                      quat_normalize,
                      quat_to_dcm)


@dataclass
class Controls:
    pitch: float = 0.0        # palanca -1..1
    roll: float = 0.0
    yaw: float = 0.0          # pedales / direccion de la rueda de morro
    throttle: float = 0.0     # 0..1
    afterburner: bool = False
    speedbrake: float = 0.0
    flaps: float = 0.0
    gear: float = 1.0         # 1 = extendido
    brakes: float = 0.0       # freno de pedal, 0..1
    parking_brake: bool = False   # freno de estacionamiento (enclavado)

    def brake_force(self) -> float:
        """Frenado efectivo. El de estacionamiento manda sobre el de pedal.

        Tres estados, como en un avion real:
          - sin pulsar          : ruedas libres
          - pulsado / mantenido : freno de rueda proporcional
          - enclavado           : freno de estacionamiento, al maximo
        """
        return 1.0 if self.parking_brake else self.brakes


@dataclass
class Telemetry:
    """Todo lo que la leyenda necesita mostrar. Se rellena cada paso."""
    t: float = 0.0
    # Cinematica
    altitude: float = 0.0
    agl: float = 0.0
    tas: float = 0.0; cas: float = 0.0; eas: float = 0.0; gs: float = 0.0
    mach: float = 0.0
    vs: float = 0.0
    alpha: float = 0.0; beta: float = 0.0
    roll: float = 0.0; pitch: float = 0.0; yaw: float = 0.0
    p: float = 0.0; q: float = 0.0; r: float = 0.0
    gamma: float = 0.0        # angulo de trayectoria
    # Atmosfera
    rho: float = 0.0; temp: float = 0.0; press: float = 0.0
    sound: float = 0.0; qbar: float = 0.0; reynolds: float = 0.0
    # Fuerzas [N]
    lift: float = 0.0; drag: float = 0.0; side: float = 0.0
    thrust: float = 0.0; weight: float = 0.0
    centripetal: float = 0.0; coriolis: float = 0.0
    net_force: float = 0.0
    F_lift_ned: np.ndarray = field(default_factory=lambda: np.zeros(3))
    F_drag_ned: np.ndarray = field(default_factory=lambda: np.zeros(3))
    F_thrust_ned: np.ndarray = field(default_factory=lambda: np.zeros(3))
    F_weight_ned: np.ndarray = field(default_factory=lambda: np.zeros(3))
    F_net_ned: np.ndarray = field(default_factory=lambda: np.zeros(3))
    F_centripetal_ned: np.ndarray = field(default_factory=lambda: np.zeros(3))
    v_ned: np.ndarray = field(default_factory=lambda: np.zeros(3))
    wind_ned: np.ndarray = field(default_factory=lambda: np.zeros(3))
    # Coeficientes
    CL: float = 0.0; CD: float = 0.0; Cm: float = 0.0
    CD_para: float = 0.0; CD_ind: float = 0.0; CD_wave: float = 0.0
    ld_ratio: float = 0.0
    # Factores de carga
    nx: float = 0.0; ny: float = 0.0; nz: float = 1.0
    n_total: float = 1.0
    # Viraje
    turn_rate: float = 0.0; turn_radius: float = 0.0
    bank_required: float = 0.0
    # Energia
    ps: float = 0.0           # potencia especifica en exceso [m/s]
    energy_height: float = 0.0
    # Masa
    mass: float = 0.0; fuel: float = 0.0
    # Motor / termica
    egt: float = 0.0; fuel_flow: float = 0.0; spool: float = 0.0; ab: float = 0.0
    skin_temp: float = 0.0; stag_temp: float = 0.0; heat_flux: float = 0.0
    # Estado
    stalled: bool = False
    on_ground: bool = False
    gear_load: float = 0.0
    ground_effect: float = 1.0
    over_g: bool = False
    over_q: bool = False
    over_temp: bool = False
    gloc: float = 0.0         # 0..1 perdida de vision por G
    crashed: bool = False
    crash_reason: str = ""


class FlightDynamics:
    """Integra el estado completo del Su-57."""

    def __init__(self, env, profile=None, latitude_deg=45.0):
        """`profile` es un VehicleProfile. Si no se da, se usa el por defecto.

        La fisica de esta clase no sabe que aparato esta integrando: pide
        los modelos al perfil y los usa a traves de su interfaz.
        """
        if profile is None:
            from .. import vehicles
            profile = vehicles.get(vehicles.DEFAULT)
        self.profile = profile
        self.CFG = profile.config
        self.env = env
        self.aero = profile.aero()
        self.prop = profile.prop()
        self.thermal = profile.thermal()
        self.lat = latitude_deg * D2R

        # Vector de estado
        self.pos = np.array([0.0, 0.0, -120.0 - self.CFG.gear_static_height])  # NED
        self.vel = np.array([0.0, 0.0, 0.0])       # ejes cuerpo [m/s]
        self.quat = np.array([1.0, 0.0, 0.0, 0.0])
        self.omega = np.zeros(3)                    # p, q, r [rad/s]
        self.fuel = self.CFG.fuel_capacity * 0.8

        self.tel = Telemetry()
        self.t = 0.0
        self._g_exposure = 0.0
        self._wind_ned = np.zeros(3)
        self.tvc = None          # lo inyecta el simulador
        self.steer = 0.0         # angulo real de la rueda de morro [rad]
        self.g_tolerance = 1.0   # >1 = piloto mas resistente a la G
        self.crashed = False
        self.crash_reason = ""

    # ------------------------------------------------------------------
    @property
    def mass(self) -> float:
        return self.CFG.empty_mass + self.fuel + self.CFG.payload

    def inertia(self):
        """Tensor de inercia con el producto Ixz, que acopla alabeo y guinada.

        Escala con la masa: con los depositos llenos el avion es mas 'perezoso'.
        """
        s = self.mass / (self.CFG.empty_mass + self.CFG.fuel_capacity * 0.5 + self.CFG.payload)
        Ixx, Iyy, Izz, Ixz = self.CFG.Ixx * s, self.CFG.Iyy * s, self.CFG.Izz * s, self.CFG.Ixz * s
        return np.array([[Ixx, 0.0, -Ixz],
                         [0.0, Iyy, 0.0],
                         [-Ixz, 0.0, Izz]])

    # ------------------------------------------------------------------
    def _aero_angles(self, vel_rel):
        """Angulo de ataque y de derrape a partir de la velocidad relativa."""
        u, v, w = vel_rel
        V = float(np.linalg.norm(vel_rel))
        if V < 0.5:
            return 0.0, 0.0, V
        alpha = math.atan2(w, u if abs(u) > 1e-6 else 1e-6)
        beta = math.asin(clamp(v / V, -1.0, 1.0))
        return alpha, beta, V

    # ------------------------------------------------------------------
    def derivatives(self, pos, vel, quat, omega, ctrl, dt_hint, record=False):
        """Calcula las derivadas del estado. Corazon del simulador."""
        C = quat_to_dcm(quat)              # NED -> cuerpo
        Ct = C.T                            # cuerpo -> NED
        altitude = -pos[2]
        atm = self.env.atmo(altitude)
        g = gravity(altitude)
        m = self.mass

        # ---- Velocidad relativa al AIRE (lo unico que genera aerodinamica)
        vel_ned = Ct @ vel
        wind = self._wind_ned
        vel_rel = vel - C @ wind
        alpha, beta, V = self._aero_angles(vel_rel)
        mach = V / atm.a
        qbar = 0.5 * atm.rho * V * V

        # ---- Efecto suelo -------------------------------------------------
        # Cerca del suelo el ala no puede desprender su torbellino libremente:
        # el arrastre inducido cae y el avion "flota" en el aterrizaje.
        agl = altitude - self.env.terrain.deck_height(pos[0], pos[1])
        h_b = max(agl, 0.1) / self.CFG.span
        ge = (16.0 * h_b) ** 2 / (1.0 + (16.0 * h_b) ** 2) if h_b < 1.2 else 1.0
        ge = clamp(ge, 0.45, 1.0)

        # ---- Mandos -------------------------------------------------------
        de, da, dr = ctrl['de'], ctrl['da'], ctrl['dr']

        # Razones angulares adimensionales (frecuencia reducida)
        p, q_rate, r = omega
        if V > 5.0:
            p_hat = p * self.CFG.span / (2.0 * V)
            q_hat = q_rate * self.CFG.mac / (2.0 * V)
            r_hat = r * self.CFG.span / (2.0 * V)
        else:
            p_hat = q_hat = r_hat = 0.0

        # ---- Coeficientes -------------------------------------------------
        CL, cla, stalled = self.aero.lift_coefficient(alpha, mach)
        # Los flaps aumentan la curvatura del perfil; el estabilizador, al
        # pedir morro arriba, hace fuerza hacia abajo y resta sustentacion.
        CL += 0.42 * ctrl['flaps'] - 0.28 * de
        CD, cd_p, cd_i, cd_w = self.aero.drag_coefficient(
            CL, alpha, mach, beta, ge, ctrl['speedbrake'], ctrl['gear'], ctrl['flaps'])
        Cm = self.aero.pitching_moment(alpha, mach, CL, q_hat, de, ctrl['flaps'])
        Cl_m, Cn_m, CY = self.aero.lateral_moments(beta, p_hat, r_hat, da, dr, alpha, mach)

        S = self.CFG.wing_area
        lift = qbar * S * CL
        drag = qbar * S * CD
        side = qbar * S * CY

        # ---- De ejes viento a ejes cuerpo ---------------------------------
        ca, sa = math.cos(alpha), math.sin(alpha)
        cb, sb = math.cos(beta), math.sin(beta)
        Fx_a = -drag * ca * cb - side * ca * sb + lift * sa
        Fy_a = -drag * sb + side * cb
        Fz_a = -drag * sa * cb - side * sa * sb - lift * ca
        F_aero = np.array([Fx_a, Fy_a, Fz_a])

        # ---- Propulsion ---------------------------------------------------
        thrust = self.prop.thrust
        if self.tvc is not None:
            tp, ty = self.tvc.pitch, self.tvc.yaw
        else:
            tp = ty = 0.0
        # tp > 0 desvia el chorro de forma que el morro sube: la reaccion
        # empuja la cola hacia abajo (+z cuerpo) y hacia la izquierda (-y).
        F_thrust = np.array([thrust * math.cos(tp) * math.cos(ty),
                             -thrust * math.sin(ty),
                             thrust * math.sin(tp)])

        # ---- Gravedad -----------------------------------------------------
        F_grav = C @ np.array([0.0, 0.0, m * g])

        # ---- Efectos de la Tierra en rotacion ------------------------------
        # Coriolis: en el hemisferio norte desvia a la derecha. Sobre 1000 km
        # de vuelo son varios kilometros de error: por eso la navegacion
        # inercial lo corrige.
        omega_e_ned = OMEGA_EARTH * np.array([math.cos(self.lat), 0.0, -math.sin(self.lat)])
        omega_e_b = C @ omega_e_ned
        a_coriolis = -2.0 * np.cross(omega_e_b, vel)
        # Curvatura terrestre (efecto Eotvos): volar rapido hacia el este
        # 'alivia' peso porque se aumenta la fuerza centrifuga planetaria.
        vh2 = vel_ned[0] ** 2 + vel_ned[1] ** 2
        a_transport = C @ np.array([0.0, 0.0, -vh2 / (R_EARTH + altitude)])
        F_earth = m * (a_coriolis + a_transport)

        # ---- Reaccion del suelo -------------------------------------------
        F_gear, M_gear, on_ground, gear_load = self._ground(pos, vel, omega, C, Ct, ctrl, m, g)

        F_total = F_aero + F_thrust + F_grav + F_earth + F_gear

        # ---- Momentos ------------------------------------------------------
        L_m = qbar * S * self.CFG.span * Cl_m
        M_m = qbar * S * self.CFG.mac * Cm
        N_m = qbar * S * self.CFG.span * Cn_m

        # Empuje vectorial: las toberas estan 8.4 m por detras del CG, asi que
        # una pequena desviacion del chorro da un par enorme. M = r x F.
        arm_x = 8.4
        M_m += thrust * math.sin(tp) * arm_x
        N_m += thrust * math.sin(ty) * arm_x
        # Con 147 kN por motor y 8.4 m de brazo, 16 grados dan ~680 kN m:
        # mas que los estabilizadores a baja velocidad. Ese es todo el punto
        # del empuje vectorial y lo que permite maniobrar en perdida.
        # Momento del empuje respecto al eje vertical si un motor falla
        if self.prop.failed[0] != self.prop.failed[1]:
            sgn = 1.0 if self.prop.failed[0] else -1.0
            N_m += sgn * thrust * self.CFG.engine_arm_y

        # Efecto giroscopico de los rotores: los compresores giran a
        # 14 000 rpm; al cabecear, su momento angular genera guinada.
        h_rot = np.array([self.prop.rotor_momentum, 0.0, 0.0])
        M_gyro = -np.cross(omega, h_rot)

        M_total = np.array([L_m, M_m, N_m]) + M_gyro + M_gear

        # ---- Ecuaciones de Newton-Euler -----------------------------------
        # El termino -w x v es la aceleracion centripeta vista desde el avion.
        acc = F_total / m - np.cross(omega, vel)
        I = self.inertia()
        omega_dot = np.linalg.solve(I, M_total - np.cross(omega, I @ omega))

        dpos = Ct @ vel
        dquat = quat_derivative(quat, omega)

        if record:
            # Posicion del instante en que se registra el contacto: el agua
            # hay que buscarla aqui, no en la posicion del final del paso.
            self._rec_pos = np.array(pos, dtype=float)
            self._record(locals())

        return dpos, acc, dquat, omega_dot

    # ------------------------------------------------------------------
    def _ground(self, pos, vel, omega, C, Ct, ctrl, m, g):
        """Tren de aterrizaje: muelle-amortiguador + modelo de neumatico.

        La parte vertical es un muelle con amortiguador. La horizontal es lo
        que de verdad decide si el avion rueda recto o se va de morro, y se
        modela con la fisica real del neumatico:

        FUERZA LATERAL POR ANGULO DE DERIVA. Una rueda que avanza con un
        pequeno angulo respecto a su plano genera una fuerza lateral casi
        proporcional a ese angulo, hasta que satura en mu*Fn (a partir de
        ~7 grados de deriva ya derrapa). Como las ruedas estan a distinta
        distancia del centro de gravedad, el conjunto produce un par
        restaurador que mantiene el avion alineado.

        Sin este modelo, una racha de viento lateral hace que la estabilidad
        de veleta aerodinamica guine el avion sin que nada se oponga: en las
        pruebas se desviaba 387 m y giraba 95 grados en 20 segundos de
        carrera. Con el, rueda recto.
        """
        # `deck_height` devuelve la cubierta del portaaviones si se esta
        # sobre el, y la del terreno si no. Asi la cubierta es solida.
        terrain_h = self.env.terrain.deck_height(pos[0], pos[1])
        altitude = -pos[2]
        gear_ext = ctrl['gear']
        CFG = self.CFG
        h = CFG.gear_static_height
        F = np.zeros(3)
        M = np.zeros(3)
        total_load = 0.0
        on_ground = False

        # Friccion segun la superficie
        mu_roll = CFG.tire_mu_roll
        mu_brake = CFG.tire_mu_brake
        mu_side = CFG.tire_mu_side
        if not self.env.terrain.on_runway(pos[0], pos[1]):
            mu_roll += 0.09          # fuera de pista: terreno blando
            mu_side *= 0.75          # y menos agarre lateral

        brakes = ctrl['brakes']
        steer = ctrl['steer']        # angulo real de la rueda de morro [rad]

        for (cx, cy, steerable, brake_share) in CFG.gear_contacts:
            cp = np.array([cx, cy, h])
            # Con el tren recogido el "punto de contacto" es la propia panza
            cp_eff = cp * (gear_ext if gear_ext > 0.05 else 0.15)
            r_ned = Ct @ cp_eff
            h_pt = altitude - r_ned[2]
            pen = terrain_h - h_pt            # penetracion en el suelo [m]
            if pen <= 0.0:
                continue
            on_ground = True

            # --- Reaccion normal ------------------------------------------
            v_pt = Ct @ (vel + np.cross(omega, cp_eff))
            v_normal = -v_pt[2]                    # positiva hacia abajo
            Fn = CFG.gear_stiffness * pen - CFG.gear_damping * v_normal
            Fn = max(Fn, 0.0)
            if gear_ext < 0.5:
                Fn *= 3.0                          # aterrizaje de panza: brutal
            total_load += Fn
            if Fn < 1.0:
                continue

            # --- Marco de la rueda ----------------------------------------
            # La de morro puede estar girada; las principales van rectas.
            ang = steer if steerable else 0.0
            fwd = Ct @ np.array([math.cos(ang), math.sin(ang), 0.0])
            side = Ct @ np.array([-math.sin(ang), math.cos(ang), 0.0])
            # Proyectadas al plano del suelo: una rueda rueda sobre el suelo,
            # no sobre el plano del avion.
            fwd[2] = 0.0
            side[2] = 0.0
            nf = np.linalg.norm(fwd)
            ns = np.linalg.norm(side)
            if nf < 1e-6 or ns < 1e-6:
                continue
            fwd /= nf
            side /= ns

            v_h = np.array([v_pt[0], v_pt[1], 0.0])
            v_fwd = float(v_h @ fwd)
            v_side = float(v_h @ side)

            # --- Fuerza longitudinal: rodadura o frenado -------------------
            mu_long = mu_roll + brakes * brake_share * (mu_brake - mu_roll)
            # tanh evita el chirrido numerico al cruzar v = 0: en vez de un
            # salto de signo, la fuerza pasa suavemente por cero.
            F_long = -math.tanh(v_fwd / 0.4) * mu_long * Fn

            # --- Fuerza lateral: modelo de neumatico ----------------------
            # Angulo de deriva. El +0.6 del denominador evita que a velocidad
            # casi nula el angulo se dispare a 90 grados por ruido.
            slip = math.atan2(v_side, abs(v_fwd) + 0.6)
            F_side = -clamp(CFG.tire_cornering * slip, -mu_side, mu_side) * Fn

            F_ned = np.array([0.0, 0.0, -Fn]) + fwd * F_long + side * F_side
            F_b = C @ F_ned
            F += F_b
            M += np.cross(cp_eff, F_b)

        # --- Roce de la estructura contra el suelo ------------------------
        # Puntas de ala, cola y morro. Solo actuan si de verdad tocan, pero
        # cuando lo hacen impiden que el avion siga girando sobre su eje.
        #
        # Sin esto, con viento de tormenta el avion se ponia boca abajo en
        # la pista (177 grados de alabeo) y se destruia: nada se oponia una
        # vez que las ruedas del lado alto se despegaban. Un ala tocando el
        # asfalto es exactamente lo que lo impide en la realidad.
        for (sx, sy, sz, hard, mu_s) in getattr(CFG, 'scrape_points', ()):
            cp = np.array([sx, sy, sz])
            r_ned = Ct @ cp
            pen = terrain_h - (altitude - r_ned[2])
            if pen <= 0.0:
                continue
            on_ground = True
            v_pt = Ct @ (vel + np.cross(omega, cp))
            Fn = CFG.gear_stiffness * hard * pen - CFG.gear_damping * hard * (-v_pt[2])
            Fn = max(Fn, 0.0)
            if Fn < 1.0:
                continue
            total_load += Fn
            v_h = np.array([v_pt[0], v_pt[1], 0.0])
            sp = float(np.linalg.norm(v_h))
            # Raspar es friccion pura de deslizamiento, sin direccion
            F_ned = np.array([0.0, 0.0, -Fn])
            if sp > 0.1:
                F_ned = F_ned - (v_h / sp) * mu_s * Fn
            F_b = C @ F_ned
            F += F_b
            M += np.cross(cp, F_b)

        return F, M, on_ground, total_load

    # ------------------------------------------------------------------
    def step(self, dt, controls: Controls, fbw, tvc):
        """Avanza la simulacion un paso con Runge-Kutta 4."""
        self.tvc = tvc
        atm = self.env.atmo(-self.pos[2])
        C = quat_to_dcm(self.quat)
        vel_rel_prev = self.vel - C @ self._wind_ned
        V_prev = float(np.linalg.norm(vel_rel_prev))
        mach_prev = V_prev / atm.a

        # Viento y turbulencia (fuera del RK4: es una entrada externa)
        self._wind_ned = self.env.air_velocity(self.pos, dt, V_prev)

        # Motor y termica
        self.prop.update(dt, controls.throttle, controls.afterburner, atm, mach_prev)
        self.thermal.update(dt, atm, mach_prev, V_prev)
        burn = self.prop.fuel_flow * dt
        self.fuel = max(0.0, self.fuel - burn)
        if self.fuel <= 0.0:
            self.prop.thrust = 0.0
            self.prop.spool *= 0.9

        # Mandos vectoriales
        qbar_prev = 0.5 * atm.rho * V_prev * V_prev
        tvc.update(dt, fbw.elevator, fbw.rudder, qbar_prev, self.CFG.tvc_limit,
                   inhibit=self.tel.on_ground, alpha=self.tel.alpha)

        # --- Direccion de la rueda de morro -----------------------------
        # La autoridad cae con la velocidad: a 5 km/h se gira casi en el
        # sitio, a 200 km/h un giro brusco volcaria el avion. Es lo que hace
        # un sistema real, y lo que impide que el pedal sea inutilizable en
        # la carrera de despegue.
        auth = clamp(1.0 - V_prev / 55.0, 0.10, 1.0)

        # Amortiguador del tren de morro. Todo tren de morro lleva uno (el
        # "shimmy damper"), y los aviones modernos anaden realimentacion de
        # rumbo. Sin el, el avion es DIRECCIONALMENTE NEUTRO en tierra:
        #
        #   La fuerza lateral de cada rueda es proporcional a su carga
        #   vertical, y el centro de las cargas verticales esta en el centro
        #   de gravedad por definicion del equilibrio estatico. Luego el
        #   momento de guinada por deslizamiento lateral puro es CERO,
        #   siempre, para cualquier reparto de tren. Nada devuelve el rumbo.
        #
        # El resultado es un weathervaning sin freno: con 4 m/s de viento
        # cruzado el avion giraba 69 grados y se salia de la pista. El
        # amortiguador convierte la guinada no pedida en giro correctivo de
        # la rueda, que es justo lo que hace el hardware real.
        damp = 0.0
        if self.tel.on_ground:
            damp = clamp(-self.tel.r * 2.2, -0.6, 0.6)
        cmd = clamp(controls.yaw + damp, -1.0, 1.0)
        target = cmd * self.CFG.nose_steer_max * auth
        self.steer = move_toward(self.steer, target,
                                 self.CFG.nose_steer_rate * dt)

        ctrl = {
            'de': fbw.elevator, 'da': fbw.aileron, 'dr': fbw.rudder,
            'flaps': controls.flaps, 'speedbrake': controls.speedbrake,
            'gear': controls.gear, 'brakes': controls.brake_force(),
            'steer': self.steer,
        }

        if self.crashed:
            return

        # --- Runge-Kutta 4 --------------------------------------------------
        y0 = (self.pos.copy(), self.vel.copy(), self.quat.copy(), self.omega.copy())

        def f(y, record=False):
            return self.derivatives(y[0], y[1], y[2], y[3], ctrl, dt, record)

        k1 = f(y0, record=True)
        y1 = tuple(y0[i] + 0.5 * dt * k1[i] for i in range(4))
        k2 = f(y1)
        y2 = tuple(y0[i] + 0.5 * dt * k2[i] for i in range(4))
        k3 = f(y2)
        y3 = tuple(y0[i] + dt * k3[i] for i in range(4))
        k4 = f(y3)

        new = tuple(y0[i] + (dt / 6.0) * (k1[i] + 2 * k2[i] + 2 * k3[i] + k4[i])
                    for i in range(4))
        self.pos, self.vel, self.quat, self.omega = new
        self.quat = quat_normalize(self.quat)
        # Saturacion de seguridad numerica
        self.omega = np.clip(self.omega, -12.0, 12.0)
        self.vel = np.clip(self.vel, -900.0, 900.0)

        self.t += dt
        self._post(dt, controls)

    # ------------------------------------------------------------------
    def _record(self, L):
        """Guarda las magnitudes calculadas dentro de derivatives()."""
        t = self.tel
        C, Ct = L['C'], L['Ct']
        t.alpha, t.beta = L['alpha'], L['beta']
        t.tas = L['V']; t.mach = L['mach']; t.qbar = L['qbar']
        t.rho = L['atm'].rho; t.temp = L['atm'].T; t.press = L['atm'].p
        t.sound = L['atm'].a
        t.CL, t.CD, t.Cm = L['CL'], L['CD'], L['Cm']
        t.CD_para, t.CD_ind, t.CD_wave = L['cd_p'], L['cd_i'], L['cd_w']
        t.lift, t.drag, t.side = L['lift'], L['drag'], L['side']
        t.thrust = L['thrust']
        t.weight = L['m'] * L['g']
        t.stalled = L['stalled']
        t.on_ground = L['on_ground']
        t.gear_load = L['gear_load']
        t.ground_effect = L['ge']
        t.agl = L['agl']
        t.altitude = L['altitude']
        t.v_ned = L['vel_ned'].copy()
        t.wind_ned = L['wind'].copy()
        t.reynolds = L['atm'].rho * L['V'] * self.CFG.mac / max(L['atm'].mu, 1e-9)

        # Vectores de fuerza expresados en NED, para dibujarlos en pantalla
        alpha, beta = L['alpha'], L['beta']
        ca, sa = math.cos(alpha), math.sin(alpha)
        cb, sb = math.cos(beta), math.sin(beta)
        lift, drag = L['lift'], L['drag']
        F_lift_b = np.array([lift * sa, 0.0, -lift * ca])
        F_drag_b = np.array([-drag * ca * cb, -drag * sb, -drag * sa * cb])
        t.F_lift_ned = Ct @ F_lift_b
        t.F_drag_ned = Ct @ F_drag_b
        t.F_thrust_ned = Ct @ L['F_thrust']
        t.F_weight_ned = np.array([0.0, 0.0, L['m'] * L['g']])
        t.F_net_ned = Ct @ L['F_total']
        t.net_force = float(np.linalg.norm(L['F_total']))

        # Factores de carga: lo que marca el acelerometro (sin la gravedad)
        F_spec = (L['F_aero'] + L['F_thrust'] + L['F_gear']) / L['m']
        t.nx = F_spec[0] / G0
        t.ny = F_spec[1] / G0
        t.nz = -F_spec[2] / G0
        t.n_total = float(np.linalg.norm(F_spec)) / G0
        t.coriolis = float(np.linalg.norm(L['m'] * L['a_coriolis']))

    # ------------------------------------------------------------------
    def _post(self, dt, controls):
        """Magnitudes derivadas que solo se necesitan una vez por frame."""
        t = self.tel
        t.t = self.t
        atm = self.env.atmo(-self.pos[2])
        C = quat_to_dcm(self.quat)
        Ct = C.T
        vel_ned = Ct @ self.vel

        t.altitude = -self.pos[2]
        t.agl = t.altitude - self.env.terrain.deck_height(self.pos[0], self.pos[1])
        t.gs = float(math.hypot(vel_ned[0], vel_ned[1]))
        t.vs = -vel_ned[2]
        t.cas = cas_from_tas(t.tas, atm)
        t.eas = eas_from_tas(t.tas, atm.rho)
        t.roll, t.pitch, t.yaw = euler_from_quat(self.quat)
        t.p, t.q, t.r = self.omega
        t.mass = self.mass
        t.fuel = self.fuel
        t.egt = self.prop.egt
        t.fuel_flow = self.prop.fuel_flow
        t.spool = self.prop.spool
        t.ab = self.prop.ab_spool
        t.skin_temp = self.thermal.skin_temp
        t.stag_temp = self.thermal.stagnation
        t.heat_flux = self.thermal.heat_flux
        t.ld_ratio = t.lift / t.drag if t.drag > 1.0 else 0.0

        speed = float(np.linalg.norm(vel_ned))
        t.gamma = math.asin(clamp(-vel_ned[2] / speed, -1, 1)) if speed > 1 else 0.0

        # --- Viraje: relacion centripeta / centrifuga -----------------------
        # La componente de la fuerza neta PERPENDICULAR a la velocidad es la
        # centripeta: la unica que curva la trayectoria. La "centrifuga" que
        # siente el piloto es su reaccion en el sistema no inercial del avion.
        #
        # Se mide en 3D. Antes se usaban solo las componentes horizontales y
        # se dividia por la velocidad horizontal: correcto en un viraje
        # nivelado y un disparate al encabritar, donde esa velocidad tiende a
        # cero y el cociente explota (un tiron de 7 g daba 659 gr/s). La
        # curvatura de la trayectoria es |a_perp| / V con V la velocidad
        # TOTAL; en un viraje nivelado coincide con la formula antigua.
        if speed > 5.0:
            vhat = vel_ned / speed
            F_perp = t.F_net_ned - vhat * float(t.F_net_ned @ vhat)
            t.centripetal = float(np.linalg.norm(F_perp))
            t.F_centripetal_ned = F_perp
            a_c = t.centripetal / max(t.mass, 1.0)
            t.turn_radius = speed * speed / a_c if a_c > 0.01 else float('inf')
            t.turn_rate = a_c / speed
            # Alabeo para un viraje HORIZONTAL con esta curvatura: solo la
            # parte horizontal de la centripeta tiene sentido aqui.
            a_h = math.hypot(F_perp[0], F_perp[1]) / max(t.mass, 1.0)
            t.bank_required = math.atan2(a_h, G0)
        else:
            t.centripetal = 0.0
            t.turn_radius = float('inf')
            t.turn_rate = 0.0
            t.F_centripetal_ned = np.zeros(3)

        # --- Energia --------------------------------------------------------
        # Altura de energia: la altitud que alcanzaria convirtiendo toda su
        # velocidad en altura. Es LA moneda del combate aereo.
        t.energy_height = t.altitude + t.tas ** 2 / (2.0 * G0)
        if t.weight > 1.0:
            t.ps = t.tas * (t.thrust - t.drag) / t.weight
        # Ps > 0: puede subir o acelerar. Ps < 0: esta perdiendo energia.

        # --- Limites de la envolvente ---------------------------------------
        t.over_g = t.nz > self.CFG.n_limit_pos or t.nz < self.CFG.n_limit_neg
        t.over_q = t.qbar > self.CFG.q_limit
        t.over_temp = t.skin_temp > self.CFG.skin_temp_limit

        # --- Fisiologia del piloto: G-LOC -----------------------------------
        # Por encima de ~5 G sostenidos la sangre deja de llegar al cerebro.
        # La vision se estrecha (tunel) y despues se pierde el conocimiento.
        # Hay unos 5 s de "reserva" antes de que empiece a notarse.
        # `g_tolerance` desplaza el umbral y ralentiza la acumulacion. Con
        # 2.0, el desvanecimiento empieza a 8 G en vez de a 4 y avanza a la
        # mitad de ritmo: suficiente para ensayar maniobras extremas sin que
        # la pantalla se cierre antes de completarlas.
        gt = max(self.g_tolerance, 0.1)
        gz = t.nz
        umbral_pos = 4.0 * gt
        umbral_neg = -1.5 * gt
        if gz > umbral_pos:
            self._g_exposure += (gz - umbral_pos) * dt * 0.30 / gt
        elif gz < umbral_neg:
            self._g_exposure += (umbral_neg - gz) * dt * 0.55 / gt
        else:
            self._g_exposure -= dt * 0.55
        self._g_exposure = clamp(self._g_exposure, 0.0, 3.0)
        t.gloc = clamp(self._g_exposure / 2.0, 0.0, 1.0)

        # --- Colision / rotura ----------------------------------------------
        if not self.crashed:
            # El CG por debajo de la superficie es SIEMPRE un impacto, toque
            # lo que toque. Exigir ademas "no en tierra" dejaba el choque al
            # muelle del tren, que daba miles de g antes de colapsar.
            water = self.env.terrain.over_water(self.pos[0], self.pos[1])
            if t.agl < 0.0:
                self._crash("Impacto contra el agua" if water
                            else "Impacto contra el terreno")
            # El contacto se registra al principio del paso: el agua se busca
            # en esa misma posicion. Mezclarla con la del final estrellaba
            # cada despegue al cruzar la proa del portaaviones.
            elif t.on_ground and self.env.terrain.over_water(
                    self._rec_pos[0], self._rec_pos[1]):
                self._crash("Impacto contra el agua")
            elif t.on_ground and controls.gear < 0.5 and t.tas > 30.0:
                self._crash("Aterrizaje sin tren")
            elif t.gear_load > 2.4e6:
                self._crash("Tren de aterrizaje colapsado")
            elif t.nz > 13.0 or t.nz < -6.0:
                self._crash("Rotura estructural por factor de carga")
            elif t.qbar > self.CFG.q_limit * 1.45:
                self._crash("Rotura por presion dinamica")
            elif t.skin_temp > 900.0:
                self._crash("Fallo estructural por temperatura")
        t.crashed = self.crashed
        t.crash_reason = self.crash_reason

    def _crash(self, reason):
        self.crashed = True
        self.crash_reason = reason

    # ------------------------------------------------------------------
    def prime(self, controls, tvc=None):
        """Rellena la telemetria SIN avanzar el tiempo.

        Hace falta tras un reset: la ley de mando consume la telemetria del
        paso anterior, y si esa telemetria es la de otra situacion (por
        ejemplo, parado en pista con presion dinamica nula) el fly-by-wire
        divide por una q ridicula, saca deflexion al tope y pega un tiron que
        puede romper el avion en el primer segundo.

        Se calcula un estado coherente con la situacion recien creada.
        """
        atm = self.env.atmo(-self.pos[2])
        C = quat_to_dcm(self.quat)
        V = float(np.linalg.norm(self.vel))
        self._wind_ned = self.env.air_velocity(self.pos, 0.0, max(V, 1.0))
        self.prop.update(1e-3, controls.throttle, controls.afterburner, atm,
                         V / atm.a)
        self.tvc = tvc
        ctrl = {'de': 0.0, 'da': 0.0, 'dr': 0.0,
                'flaps': controls.flaps, 'speedbrake': controls.speedbrake,
                'gear': controls.gear, 'brakes': controls.brake_force(),
                'steer': 0.0}
        self.derivatives(self.pos, self.vel, self.quat, self.omega,
                         ctrl, 1e-3, record=True)
        self._post(1e-3, controls)
        # El chequeo de colision no debe dispararse por un estado inicial
        self.crashed = False
        self.crash_reason = ""
        self.tel.crashed = False
        self.tel.crash_reason = ""

    # ------------------------------------------------------------------
    def reset(self, in_air=True):
        self._rec_pos = np.zeros(3)
        self.crashed = False
        self.crash_reason = ""
        self._g_exposure = 0.0
        self.tel = Telemetry()          # sin residuos del vuelo anterior
        self.fuel = self.CFG.fuel_capacity * 0.8
        self.omega = np.zeros(3)
        self.prop.spool = 0.0
        self.prop.ab_spool = 0.0
        self.prop.failed = [False, False]
        self.thermal.skin_temp = 288.15
        if in_air:
            # En el aire: sobre el mar, encarado a la costa y al volcan
            self.pos = np.array([-2000.0, 900.0, -2600.0])
            self.quat = np.array([1.0, 0.0, 0.0, 0.0])
            self.vel = np.array([220.0, 0.0, 0.0])
            self.prop.spool = 0.6
        else:
            # Arranque en la cubierta del portaaviones, no en el mar
            h = self.env.terrain.deck_height(40.0, 0.0)
            self.pos = np.array([40.0, 0.0, -(h + self.CFG.gear_static_height)])
            self.quat = np.array([1.0, 0.0, 0.0, 0.0])
            self.vel = np.zeros(3)
