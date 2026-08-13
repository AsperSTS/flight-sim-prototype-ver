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
        # Tres posiciones del limitador de alfa, como el selector real de
        # un Su-27/Su-35. La tercera es la que permite la cobra: con 40
        # grados de tope el morro no llega ni a la vertical.
        self.alpha_limit = 28.0 * D2R         # NORMAL: envolvente segura
        self.alpha_limit_soft = 42.0 * D2R    # SUPERMANIOBRA
        self.alpha_limit_off = 110.0 * D2R    # LIMITADOR DESCONECTADO
        self.n_limit = 9.0
        self.n_limit_neg = -3.0
        # 0 = normal, 1 = supermaniobra, 2 = limitador desconectado. [X] cicla.
        self.maneuver_mode = 0

        # Velocidad maxima de los actuadores hidraulicos [rango completo/s]
        self.actuator_rate = 6.0

        self.saturated = False
        self.alpha_protection = 0.0
        self.low_speed = 0.0
        self.n_cmd = 1.0
        self.on_ground_law = False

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
        self.low_speed = 0.0
        self.n_cmd = 1.0
        self.on_ground_law = False

    def _ground_law(self, dt, cmd_pitch, cmd_roll, cmd_yaw):
        """Ley de tierra: mando directo y suave, sin coordinacion.

        El estabilizador sigue respondiendo (hace falta para rotar en el
        despegue y para cargar el tren de morro), pero nada intenta
        estabilizar actitudes que en tierra no tienen sentido. La direccion
        la lleva la rueda de morro, no el timon.
        """
        rate = self.actuator_rate * dt
        self.elevator = move_toward(self.elevator, cmd_pitch * 0.7, rate)
        self.aileron = move_toward(self.aileron, cmd_roll * 0.5, rate)
        self.rudder = move_toward(self.rudder, cmd_yaw * 0.4, rate)
        self._i_pitch = self._i_roll = self._i_yaw = 0.0
        self.alpha_protection = 0.0
        self.saturated = False
        self.on_ground_law = True

    def mode_name(self):
        if getattr(self, "on_ground_law", False):
            return "LEY DE TIERRA"
        if getattr(self, "low_speed", 0.0) > 0.35:
            return "BAJA VELOCIDAD"
        if self.maneuver_mode == 2:
            return "LIMITADOR DESCONECTADO"
        if self.maneuver_mode == 1:
            return "SUPERMANIOBRA a<42"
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
    def update(self, dt, cmd_pitch, cmd_roll, cmd_yaw, state, on_ground=False):
        """cmd_* en -1..1. `state` es la telemetria del paso anterior.

        `on_ground` selecciona la LEY DE TIERRA. No es un detalle: en tierra
        las leyes de vuelo son activamente daninas.

        Con el avion parado y viento cruzado, casi toda su velocidad relativa
        al aire es viento, asi que el derrape medido es enorme (73 grados en
        las pruebas). La ley de vuelo intenta coordinar ese derrape con
        timon a fondo, el empuje vectorial lo amplifica a 130 kN m, y el
        avion se sale de la pista girando. El derrape en tierra no significa
        nada: el avion va donde apuntan las ruedas.

        Los aviones reales conmutan a una ley de tierra en cuanto hay peso
        sobre el tren. Esto hace lo mismo.
        """
        if on_ground:
            self._ground_law(dt, cmd_pitch, cmd_roll, cmd_yaw)
            return
        if not self.enabled:
            # Mando directo: la deflexion es proporcional a la palanca.
            # Con este avion, eso significa divergir en ~2 s.
            rate = self.actuator_rate * dt
            self.elevator = move_toward(self.elevator, cmd_pitch, rate)
            self.aileron = move_toward(self.aileron, cmd_roll, rate)
            self.rudder = move_toward(self.rudder, cmd_yaw, rate)
            self.alpha_protection = 0.0
            self.saturated = False
            self.on_ground_law = False
            return

        self.on_ground_law = False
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
        alpha_max = (self.alpha_limit, self.alpha_limit_soft,
                     self.alpha_limit_off)[self.maneuver_mode]

        # Cuanta G puede dar realmente el ala aqui y ahora. A baja velocidad
        # no hay 9 G disponibles por mucho que se tire de la palanca.
        # Con el limitador desconectado tambien se libera el tope de G: es
        # el mismo interruptor. El aviso de sobrecarga sigue activo, pero
        # ahora la responsabilidad es del piloto.
        n_top = self.n_limit if self.maneuver_mode < 2 else 11.0
        n_available = clamp(qbar * S * 1.75 / max(state.weight, 1.0),
                            0.15, n_top)

        # Con la palanca centrada el ordenador mantiene la trayectoria:
        # en viraje eso exige n = 1/cos(alabeo), que es lo que evita que el
        # avion "caiga" dentro del giro. Es la compensacion de viraje real.
        phi = clamp(abs(state.roll), 0.0, 1.30)
        n_hold = clamp(1.0 / max(math.cos(phi), 0.28), 1.0, 3.2)
        if cmd_pitch >= 0.0:
            n_cmd = n_hold + cmd_pitch * (min(n_top, n_available) - n_hold)
        else:
            n_cmd = n_hold + cmd_pitch * (n_hold - self.n_limit_neg)
        self.n_cmd = n_cmd = clamp(n_cmd, self.n_limit_neg, n_top)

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

        # Con el limitador desconectado la proteccion de baja velocidad
        # tambien se retira: si no, impediria justo la maniobra que se
        # quiere hacer (una cobra ES quedarse sin velocidad a proposito).
        # --- Proteccion de baja velocidad ---------------------------------
        # Si el avion se queda sin velocidad, mantener el morro alto lo mata:
        # se hunde con alfa clavado en el limite, sin energia para recuperar.
        # Un piloto baja el morro para cambiar altura por velocidad. Esto
        # hace lo mismo, y es lo que en un Airbus se llama "alpha floor".
        #
        # El fallo que lo destapo: tras un tiron a fondo el avion quedaba a
        # 100 m/s con alfa 26 grados, el limitador impedia subir mas pero
        # nada bajaba el morro, y caia 3 000 m sin responder.
        # Velocidad de perdida a 1 g en las condiciones actuales.
        # La proteccion entra a 1.45 Vs y llega al maximo a 1.05 Vs: es el
        # mismo margen con que se protege un avion de linea (1.3 Vs es la
        # velocidad de aproximacion tipica, y ahi ya debe haber margen).
        v_safe = math.sqrt(2.0 * state.weight
                           / max(state.rho * S * 1.45, 1e-3)) if state.rho > 0 else 90.0
        self.low_speed = clamp((v_safe * 1.45 - V) / (v_safe * 0.40), 0.0, 1.0)
        if self.maneuver_mode == 2:
            self.low_speed = 0.0
        if self.low_speed > 0.0:
            # Alfa objetivo decreciente: cuanto menos velocidad, mas abajo
            # hay que poner el morro para recuperarla.
            alpha_max = alpha_max * (1.0 - 0.72 * self.low_speed)

        # --- Limitador de alfa: prioridad maxima --------------------------
        margin = (alpha_max - state.alpha) / (7.0 * D2R)
        if margin < 1.0:
            self.alpha_protection = clamp(1.0 - margin, 0.0, 1.0)
            # margin negativo => q_cmd negativo => el morro BAJA de verdad.
            # Antes se acotaba a >= -1.5*0.8 y el avion podia quedarse
            # colgado del limitador sin bajar nunca.
            q_cmd = min(q_cmd, clamp(margin, -2.5, 1.0) * 0.9)
        else:
            self.alpha_protection = 0.0
        if state.alpha < -14.0 * D2R:
            q_cmd = max(q_cmd, 0.0)

        # Lazo interno: inversion dinamica. La aceleracion angular deseada
        # lleva la razon actual a la pedida en TAU_Q segundos.
        q_err = q_cmd - state.q
        M_des = Iyy * q_err / self.TAU_Q
        u_pitch = M_des / eff_pitch
        # Integrador: absorbe el trim (Cm0, posicion del CG, empuje...).
        # Su autoridad se recorta cuando el limitador de alfa o la proteccion
        # de baja velocidad estan actuando: si no, se carga a tope pidiendo
        # morro arriba y luego bloquea la recuperacion durante segundos.
        i_lim = 0.55 * (1.0 - 0.85 * max(self.alpha_protection, self.low_speed))
        self._i_pitch = clamp(self._i_pitch + q_err * dt * 0.9, -0.55, i_lim)
        u_pitch += self._i_pitch

        # --- Mando directo con el limitador desconectado -------------------
        # El lazo de factor de carga es excelente dentro de la envolvente,
        # pero en regimen post-perdida se queda corto: cree que ya esta
        # dando la razon de cabeceo pedida y solo manda un 7 % de
        # estabilizador, con lo que alfa se estanca en 40 grados.
        #
        # En un Su-35 real, desconectar el limitador da al piloto autoridad
        # DIRECTA sobre la superficie. Es lo que permite la cobra, y es lo
        # que se hace aqui: la palanca se suma al mando estabilizado. La
        # computadora sigue amortiguando; simplemente deja de decidir ella
        # cuanta autoridad usar.
        if self.maneuver_mode == 2:
            u_pitch += cmd_pitch * 0.85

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

        # Antiwindup: si la superficie esta al tope, el integrador se
        # descarga en vez de seguir creciendo. 0.97 por paso a 240 Hz son
        # ~1.4 s de constante de tiempo: rapido para soltar el mando,
        # lento para no perturbar el vuelo normal.
        if abs(u_pitch) > 1.0:
            self._i_pitch *= 0.97
        if abs(u_roll) > 1.0:
            self._i_roll *= 0.97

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

    def update(self, dt, elevator, rudder, qbar, limit, inhibit=False,
               alpha=0.0):
        """`alpha` en radianes: activa el modo post-perdida.

        POR QUE HACE FALTA EL ANGULO DE ATAQUE AQUI. Mezclar solo por
        presion dinamica no basta. En una cobra el avion va todavia a 500
        km/h (presion dinamica alta, la tobera casi no entra) pero a 38
        grados de alfa el estabilizador esta en flujo desprendido y ya no
        muerde. El resultado medido: alfa se quedaba clavada en 38 grados
        con las toberas a 0.9 grados de 16 disponibles.

        En el avion real, en regimen post-perdida el control de cabeceo lo
        hace practicamente solo el empuje vectorial. Eso es lo que hace
        posible la cobra, y es lo que este termino reproduce.
        """
        if not self.enabled or inhibit:
            target_p = target_y = 0.0
            self.blend = 0.0
        else:
            by_q = clamp(1.0 - qbar / 14000.0, 0.0, 1.0)
            # A partir de 22 grados de alfa el mando aerodinamico se degrada
            # rapido; a 40 ya no queda practicamente nada.
            post_stall = clamp((abs(alpha) - 0.384) / 0.314, 0.0, 1.0)
            self.blend = max(by_q, post_stall)
            # La ganancia sube en post-perdida: la tobera tiene que suplir
            # lo que el estabilizador ya no da.
            gain = 1.0 + 2.2 * post_stall
            target_p = clamp(elevator * gain, -1.0, 1.0) * limit * (
                0.25 + 0.75 * self.blend)
            target_y = clamp(rudder * gain, -1.0, 1.0) * limit * 0.5 * (
                0.20 + 0.80 * self.blend)
        self.pitch = move_toward(self.pitch, target_p, self.rate * dt)
        self.yaw = move_toward(self.yaw, target_y, self.rate * dt)
