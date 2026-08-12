"""
Sistema de mandos electricos (fly-by-wire) con leyes de control.

Por que existe: el Su-57 tiene ESTABILIDAD RELAJADA. Su centro aerodinamico
esta cerca del centro de gravedad (o por delante), asi que apenas se opone a
las perturbaciones y ademas casi no amortigua. Es como equilibrar un lapiz de
punta: imposible a mano. La computadora corrige 240 veces por segundo.

Lo que hace el piloto NO es mover la superficie: le pide al ordenador un
factor de carga (cabeceo) o una razon de alabeo. El ordenador decide la
deflexion e impone ademas los limites de alfa y de G.

--------------------------------------------------------------------------
METODO: INVERSION DINAMICA
--------------------------------------------------------------------------
En vez de ajustar ganancias a mano (que dependerian de la velocidad, la
altura y la masa), la ley calcula el MOMENTO que hace falta y despues lo
convierte en deflexion invirtiendo la aerodinamica:

    M_deseado = I * (aceleracion angular deseada)
    delta     = M_deseado / (q_dinamica * S * cuerda * C_delta)

La division por la presion dinamica hace que la ganancia se adapte sola:
a 900 km/h las superficies muerden mucho y la deflexion sale pequena; a
250 km/h sale grande. Es exactamente lo que hace un FBW real, y evita el
problema clasico de un PID con ganancia fija: estable en crucero e
inestable (oscilacion inducida por el piloto) en aproximacion.

Pulsa [F] para desconectarlo y comprobar en directo lo que pasa sin el.
"""

import math

from ..core.vecmath import clamp, move_toward

D2R = math.pi / 180.0
G0 = 9.80665


class FlyByWire:
    # Constantes de tiempo de los lazos internos de razon angular [s].
    # Son el unico ajuste "de sensacion": mas pequeno = mas nervioso.
    TAU_P = 0.16        # alabeo: el eje mas rapido
    TAU_Q = 0.30        # cabeceo
    TAU_R = 0.55        # guinada: el mas lento, va sobrado de inercia

    def __init__(self, config=None):
        """`config` es el Su57Config (o equivalente) del aparato pilotado.

        La ley NO importa ningun modulo de vehiculo: recibe las constantes.
        Asi el mismo fly-by-wire sirve para cualquier aparato y no hay
        dependencias circulares entre control y vehiculos.
        """
        if config is None:                      # importacion perezosa
            from .. import vehicles
            config = vehicles.get(vehicles.DEFAULT).config
        self.CFG = config
        self.enabled = True

        # Salidas: deflexiones de mando normalizadas -1..1
        self.elevator = 0.0
        self.aileron = 0.0
        self.rudder = 0.0

        # Integradores (compensan trim, peso y errores del modelo)
        self._i_pitch = 0.0
        self._i_roll = 0.0
        self._i_yaw = 0.0

        # Limites de la envolvente que el ordenador protege
        self.alpha_limit = 28.0 * D2R
        self.alpha_limit_soft = 40.0 * D2R    # con supermaniobra activa
        self.n_limit = 9.0
        self.n_limit_neg = -3.0
        self.supermaneuver = False            # [X] libera el limitador de alfa

        # Velocidad maxima de los actuadores hidraulicos [rango completo/s]
        self.actuator_rate = 6.0

        self.saturated = False
        self.alpha_protection = 0.0
        self.n_cmd = 1.0

    def reset(self):
        """Deja la ley como recien encendida.

        Limpiar solo los integradores NO basta: las SALIDAS tambien son
        estado. Si el aparato se reinicia mientras el estabilizador estaba
        al tope, el actuador arranca desde ahi y necesita ~0.17 s para
        volver al centro. A 220 m/s eso es un tiron de varias G antes de que
        el piloto haya tocado nada, y puede romper el avion.
        """
        self._i_pitch = self._i_roll = self._i_yaw = 0.0
        self.elevator = self.aileron = self.rudder = 0.0
        self.saturated = False
        self.alpha_protection = 0.0
        self.n_cmd = 1.0

    def mode_name(self):
        if self.supermaneuver:
            return "SUPERMANIOBRA a<40"
        if self.alpha_protection > 0.5:
            return "LIMITE DE ALFA"
        if self.saturated:
            return "MANDO SATURADO"
        return "NORMAL  n / p"

    # ------------------------------------------------------------------
    def _inertia(self, mass):
        """Inercias escaladas con la masa actual (mismo criterio que dynamics)."""
        C = self.CFG
        s = mass / (C.empty_mass + C.fuel_capacity * 0.5 + C.payload)
        return C.Ixx * s, C.Iyy * s, C.Izz * s

    # ------------------------------------------------------------------
    def update(self, dt, cmd_pitch, cmd_roll, cmd_yaw, state):
        """cmd_* en -1..1. `state` es la telemetria del paso anterior."""
        if not self.enabled:
            # Mando directo: la deflexion es proporcional a la palanca.
            # Con este avion, eso significa divergir en ~2 s.
            rate = self.actuator_rate * dt
            self.elevator = move_toward(self.elevator, cmd_pitch, rate)
            self.aileron = move_toward(self.aileron, cmd_roll, rate)
            self.rudder = move_toward(self.rudder, cmd_yaw, rate)
            self.alpha_protection = 0.0
            self.saturated = False
            return

        V = max(state.tas, 25.0)
        qbar = max(state.qbar, 150.0)
        Ixx, Iyy, Izz = self._inertia(max(state.mass, 1000.0))
        C = self.CFG
        S = C.wing_area

        # Eficacia de cada mando [N m por unidad de deflexion]. Es lo que se
        # invierte para pasar de momento deseado a deflexion.
        eff_pitch = max(qbar * S * C.mac * abs(C.Cm_de), 1.0)
        eff_roll = max(qbar * S * C.span * abs(C.Cl_da), 1.0)
        eff_yaw = max(qbar * S * C.span * abs(C.Cn_dr), 1.0)

        # ================= CABECEO: mando en factor de carga ===============
        alpha_max = self.alpha_limit_soft if self.supermaneuver else self.alpha_limit

        # Cuanta G puede dar realmente el ala aqui y ahora. A baja velocidad
        # no hay 9 G disponibles por mucho que se tire de la palanca.
        n_available = clamp(qbar * S * 1.75 / max(state.weight, 1.0),
                            0.15, self.n_limit)

        # Con la palanca centrada el ordenador mantiene la trayectoria:
        # en viraje eso exige n = 1/cos(alabeo), que es lo que evita que el
        # avion "caiga" dentro del giro. Es la compensacion de viraje real.
        phi = clamp(abs(state.roll), 0.0, 1.30)
        n_hold = clamp(1.0 / max(math.cos(phi), 0.28), 1.0, 3.2)
        if cmd_pitch >= 0.0:
            n_cmd = n_hold + cmd_pitch * (min(self.n_limit, n_available) - n_hold)
        else:
            n_cmd = n_hold + cmd_pitch * (n_hold - self.n_limit_neg)
        self.n_cmd = n_cmd = clamp(n_cmd, self.n_limit_neg, self.n_limit)

        # --- Lazo externo: de factor de carga a razon de cabeceo -----------
        # Cinematica exacta del vuelo:  q = (g/V)·(n - cos(alabeo)·cos(cabeceo))
        # En un viraje nivelado a 60 gr la razon de cabeceo NO es cero: el
        # avion tiene que ir "subiendo el morro" continuamente para no caerse
        # dentro del giro. Sin este termino de alimentacion directa el lazo se
        # equilibra con un error permanente de G y el avion desciende en
        # espiral, que es exactamente el fallo clasico de un control solo por
        # realimentacion.
        cos_ref = math.cos(state.roll) * math.cos(state.pitch)
        q_ff = G0 * (n_cmd - cos_ref) / V
        q_cmd = q_ff + 2.2 * G0 * (n_cmd - state.nz) / V
        q_cmd = clamp(q_cmd, -1.2, 1.2)

        # --- Limitador de alfa: prioridad maxima --------------------------
        margin = (alpha_max - state.alpha) / (7.0 * D2R)
        if margin < 1.0:
            self.alpha_protection = clamp(1.0 - margin, 0.0, 1.0)
            q_cmd = min(q_cmd, margin * 0.9)
        else:
            self.alpha_protection = 0.0
        if state.alpha < -14.0 * D2R:
            q_cmd = max(q_cmd, 0.0)

        # Lazo interno: inversion dinamica. La aceleracion angular deseada
        # lleva la razon actual a la pedida en TAU_Q segundos.
        q_err = q_cmd - state.q
        M_des = Iyy * q_err / self.TAU_Q
        u_pitch = M_des / eff_pitch
        # Integrador: absorbe el trim (Cm0, posicion del CG, empuje...)
        self._i_pitch = clamp(self._i_pitch + q_err * dt * 0.9, -0.55, 0.55)
        u_pitch += self._i_pitch

        # ================= ALABEO: mando en razon de alabeo ================
        # 250 gr/s a media velocidad; se recorta a alfa alta para no provocar
        # acoplamiento inercial (roll coupling) ni barrena.
        p_max = 250.0 * D2R * clamp(1.0 - 0.72 * abs(state.alpha) / (35 * D2R), 0.15, 1.0)
        p_cmd = cmd_roll * p_max
        p_err = p_cmd - state.p
        u_roll = (Ixx * p_err / self.TAU_P) / eff_roll
        self._i_roll = clamp(self._i_roll + p_err * dt * 0.10, -0.30, 0.30)
        u_roll += self._i_roll

        # ================= GUINADA: coordinacion de viraje =================
        # Amortiguador de guinada + giro coordinado: anula el derrape para
        # que "la bola quede centrada", lo que el piloto haria con los pedales.
        # beta > 0 es viento relativo por la derecha; se corrige guinando a la
        # derecha, luego la realimentacion es POSITIVA.
        r_ideal = (G0 / V) * math.tan(clamp(state.roll, -1.35, 1.35)) * math.cos(state.alpha)
        r_err = r_ideal - state.r
        # El derrape se convierte en una razon de guinada pedida extra
        r_err += 2.4 * state.beta
        u_yaw = (Izz * r_err / self.TAU_R) / eff_yaw
        self._i_yaw = clamp(self._i_yaw + state.beta * dt * 0.35, -0.25, 0.25)
        u_yaw += self._i_yaw
        u_yaw += cmd_yaw          # el pedal manual siempre suma (derrape a peticion)

        self.saturated = (abs(u_pitch) > 1.0 or abs(u_roll) > 1.0 or abs(u_yaw) > 1.0)

        # Antiwindup: si la superficie esta al tope, el integrador no crece.
        if abs(u_pitch) > 1.0:
            self._i_pitch *= 0.995
        if abs(u_roll) > 1.0:
            self._i_roll *= 0.99

        rate = self.actuator_rate * dt
        self.elevator = move_toward(self.elevator, clamp(u_pitch, -1, 1), rate)
        self.aileron = move_toward(self.aileron, clamp(u_roll, -1, 1), rate)
        self.rudder = move_toward(self.rudder, clamp(u_yaw, -1, 1), rate)


class ThrustVectoring:
    """Toberas orientables (TVC 3D).

    Las toberas del Su-57 giran +-16 grados. A baja velocidad, cuando las
    superficies aerodinamicas ya no muerden (poca presion dinamica), el
    empuje vectorial sigue dando control: eso permite maniobras post-perdida
    como la cobra o el 'kulbit'.

    La mezcla es progresiva: cuanto menor es la presion dinamica, mas se
    apoya el control en las toberas. Asi el avion se siente igual de solido
    a 200 km/h que a Mach 1.6.
    """

    def __init__(self):
        self.pitch = 0.0     # rad, positivo = morro arriba
        self.yaw = 0.0
        self.enabled = True
        self.rate = 1.2      # rad/s de las toberas
        self.blend = 0.0

    def reset(self):
        """Toberas al centro. Mismo motivo que en FlyByWire.reset()."""
        self.pitch = self.yaw = 0.0
        self.blend = 0.0

    def update(self, dt, elevator, rudder, qbar, limit):
        if not self.enabled:
            target_p = target_y = 0.0
            self.blend = 0.0
        else:
            self.blend = clamp(1.0 - qbar / 14000.0, 0.0, 1.0)
            target_p = elevator * limit * (0.25 + 0.75 * self.blend)
            target_y = rudder * limit * 0.5 * (0.20 + 0.80 * self.blend)
        self.pitch = move_toward(self.pitch, target_p, self.rate * dt)
        self.yaw = move_toward(self.yaw, target_y, self.rate * dt)
