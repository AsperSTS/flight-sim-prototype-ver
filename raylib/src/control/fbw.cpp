#include "control/fbw.hpp"

#include <algorithm>
#include <cmath>

namespace su57 {

void FlyByWire::reset() {
    // Se ponen a cero TAMBIEN las superficies, no solo los integradores.
    // Si el aparato se reinicia con el estabilizador al tope, el actuador
    // arranca desde ahi y tarda ~0.17 s en volver al centro: a 220 m/s eso
    // es un tiron de varias G antes de que el piloto toque nada.
    i_pitch_ = i_roll_ = i_yaw_ = 0.0;
    elevator = aileron = rudder = 0.0;
    saturated = false;
    alpha_protection = 0.0;
    low_speed = 0.0;
    n_cmd = 1.0;
    on_ground_law = false;
}

void FlyByWire::inertia(double mass, double& Ixx, double& Iyy,
                        double& Izz) const {
    const double s = mass / (CFG.empty_mass + CFG.fuel_capacity * 0.5
                             + CFG.payload);
    Ixx = CFG.Ixx * s;
    Iyy = CFG.Iyy * s;
    Izz = CFG.Izz * s;
}

// Ley de tierra: mando directo y suave, sin coordinacion.
//
// El estabilizador sigue respondiendo (hace falta para rotar en el despegue),
// pero nada intenta estabilizar actitudes que en tierra no tienen sentido.
// La direccion la lleva la rueda de morro, no el timon.
void FlyByWire::ground_law(double dt, double cmd_pitch, double cmd_roll,
                           double cmd_yaw) {
    const double rate = (arcade_mode ? 10.5 : actuator_rate) * dt;
    elevator = move_toward(elevator, cmd_pitch * 0.7, rate);
    aileron = move_toward(aileron, cmd_roll * 0.5, rate);
    rudder = move_toward(rudder, cmd_yaw * 0.4, rate);
    i_pitch_ = i_roll_ = i_yaw_ = 0.0;
    alpha_protection = 0.0;
    saturated = false;
    on_ground_law = true;
}

const char* FlyByWire::mode_name() const {
    if (on_ground_law) return "LEY DE TIERRA";
    if (low_speed > 0.35) return "BAJA VELOCIDAD";
    if (maneuver_mode == 2) return "LIMITADOR DESCONECTADO";
    if (maneuver_mode == 1) return "SUPERMANIOBRA a<42";
    if (alpha_protection > 0.5) return "LIMITE DE ALFA";
    if (saturated) return "MANDO SATURADO";
    return "NORMAL  n / p";
}

// --------------------------------------------------------------------------
void FlyByWire::update(double dt, double cmd_pitch, double cmd_roll,
                       double cmd_yaw, const ControlState& state,
                       bool on_ground) {
    // La ley de tierra no es un detalle: en tierra las leyes de vuelo son
    // activamente daninas. Con el avion parado y viento cruzado, casi toda
    // su velocidad relativa es viento y el derrape medido llega a 73 grados;
    // la ley de vuelo intenta coordinarlo con timon a fondo, el empuje
    // vectorial lo amplifica a 130 kN m y el avion se sale de la pista.
    if (on_ground) {
        ground_law(dt, cmd_pitch, cmd_roll, cmd_yaw);
        return;
    }
    if (!enabled) {
        // Mando directo: la deflexion es proporcional a la palanca. Con este
        // avion, eso significa divergir en ~2 s.
        const double rate = (arcade_mode ? 10.5 : actuator_rate) * dt;
        elevator = move_toward(elevator, cmd_pitch, rate);
        aileron = move_toward(aileron, cmd_roll, rate);
        rudder = move_toward(rudder, cmd_yaw, rate);
        alpha_protection = 0.0;
        saturated = false;
        on_ground_law = false;
        return;
    }

    on_ground_law = false;
    const double V = std::max(state.tas, 25.0);
    const double qbar = std::max(state.qbar, 150.0);
    double Ixx, Iyy, Izz;
    inertia(std::max(state.mass, 1000.0), Ixx, Iyy, Izz);
    const double S = CFG.wing_area;

    // Eficacia de cada mando [N m por unidad de deflexion]. Es lo que se
    // invierte para pasar de momento deseado a deflexion.
    const double eff_pitch =
        std::max(qbar * S * CFG.mac * std::fabs(CFG.Cm_de), 1.0);
    const double eff_roll =
        std::max(qbar * S * CFG.span * std::fabs(CFG.Cl_da), 1.0);
    const double eff_yaw =
        std::max(qbar * S * CFG.span * std::fabs(CFG.Cn_dr), 1.0);

    // ============ CABECEO: mando en factor de carga =======================
    const double limits[3] = {alpha_limit, alpha_limit_soft, alpha_limit_off};
    double alpha_max = arcade_mode ? std::max(limits[maneuver_mode], 45.0 * D2R)
                                   : limits[maneuver_mode];

    // Cuanta G puede dar realmente el ala aqui y ahora.
    const double n_top = arcade_mode ? 13.0 : ((maneuver_mode < 2) ? n_limit : 11.0);
    const double n_neg_lim = arcade_mode ? -5.0 : n_limit_neg;
    const double n_available =
        clampd(qbar * S * (arcade_mode ? 2.45 : 1.75) / std::max(state.weight, 1.0), 0.15, n_top);

    // Con la palanca centrada el ordenador mantiene la TRAYECTORIA: en
    // viraje eso exige n = 1/cos(alabeo), que es lo que evita que el avion
    // caiga dentro del giro.
    const double phi = clampd(std::fabs(state.roll), 0.0, 1.30);
    const double n_hold = clampd(1.0 / std::max(std::cos(phi), 0.28), 1.0, 3.2);
    double n_cmd_local;
    if (cmd_pitch >= 0.0) {
        n_cmd_local = n_hold + cmd_pitch * (std::min(n_top, n_available) - n_hold);
    } else {
        n_cmd_local = n_hold + cmd_pitch * (n_hold - n_neg_lim);
    }
    n_cmd = n_cmd_local = clampd(n_cmd_local, n_neg_lim, n_top);

    // --- Lazo externo: de factor de carga a razon de cabeceo --------------
    // Cinematica EXACTA: q = (g/V)(n - cos(alabeo) cos(cabeceo)).
    // En un viraje nivelado a 60 grados la razon de cabeceo NO es cero: el
    // avion tiene que subir el morro continuamente para no caerse dentro del
    // giro. Sin esta alimentacion directa el lazo se equilibra con error
    // permanente de G y el avion desciende en espiral: es el fallo clasico
    // de un control solo por realimentacion.
    const double cos_ref = std::cos(state.roll) * std::cos(state.pitch);
    const double q_ff = G0 * (n_cmd_local - cos_ref) / V;
    double q_cmd = q_ff + 2.2 * G0 * (n_cmd_local - state.nz) / V;
    q_cmd = clampd(q_cmd, -1.2, 1.2);

    // --- Proteccion de baja velocidad ("alpha floor") ---------------------
    // Si el avion se queda sin velocidad, mantener el morro alto lo mata: se
    // hunde con alfa clavado en el limite y sin energia para recuperar. Un
    // piloto baja el morro para cambiar altura por velocidad; esto hace lo
    // mismo. Entra a 1.45 Vs y llega al maximo a 1.05 Vs.
    const double v_safe =
        (state.rho > 0.0)
            ? std::sqrt(2.0 * state.weight
                        / std::max(state.rho * S * 1.45, 1e-3))
            : 90.0;
    low_speed = clampd((v_safe * 1.28 - V) / (v_safe * 0.35), 0.0, 1.0);
    // Con el limitador desconectado la proteccion tambien se retira: si no,
    // impediria justo la maniobra que se quiere hacer (una cobra ES quedarse
    // sin velocidad a proposito).
    if (maneuver_mode == 2) low_speed = 0.0;
    if (low_speed > 0.0) alpha_max *= (1.0 - 0.52 * low_speed);

    // --- Limitador de alfa: prioridad maxima -------------------------------
    const double margin = (alpha_max - state.alpha) / (7.0 * D2R);
    if (margin < 1.0) {
        alpha_protection = clampd(1.0 - margin, 0.0, 1.0);
        // margin negativo => q_cmd negativo => el morro BAJA de verdad.
        q_cmd = std::min(q_cmd, clampd(margin, -2.5, 1.0) * 0.9);
    } else {
        alpha_protection = 0.0;
    }
    if (state.alpha < -14.0 * D2R) q_cmd = std::max(q_cmd, 0.0);

    // Lazo interno: inversion dinamica.
    const double tau_q = arcade_mode ? (TAU_Q * 0.62) : TAU_Q;
    const double q_err = q_cmd - state.q;
    const double M_des = Iyy * q_err / tau_q;
    double u_pitch = M_des / eff_pitch;
    // El integrador absorbe el trim. Su autoridad se recorta cuando el
    // limitador o la proteccion de baja velocidad actuan: si no, se carga a
    // tope pidiendo morro arriba y luego bloquea la recuperacion.
    const double i_lim =
        0.55 * (1.0 - 0.85 * std::max(alpha_protection, low_speed));
    i_pitch_ = clampd(i_pitch_ + q_err * dt * 0.9, -0.55, i_lim);
    u_pitch += i_pitch_;

    // Con el limitador desconectado, la palanca se SUMA al mando
    // estabilizado. El lazo de factor de carga es excelente dentro de la
    // envolvente, pero en post-perdida cree que ya da la razon pedida y solo
    // manda un 7 % de estabilizador. En un Su-35 real desconectar el
    // limitador da autoridad DIRECTA sobre la superficie: eso es lo que
    // permite la cobra.
    if (maneuver_mode == 2) u_pitch += cmd_pitch * 0.85;

    // ============ ALABEO: mando en razon de alabeo ========================
    // 250 gr/s a media velocidad; se recorta a alfa alta para no provocar
    // acoplamiento inercial ni barrena.
    const double p_max =
        (arcade_mode ? 340.0 : 250.0) * D2R
        * clampd(1.0 - (arcade_mode ? 0.35 : 0.72) * std::fabs(state.alpha) / (35.0 * D2R), 0.25, 1.0);
    const double p_cmd = cmd_roll * p_max;
    const double p_err = p_cmd - state.p;
    const double tau_p = arcade_mode ? (TAU_P * 0.65) : TAU_P;
    double u_roll = (Ixx * p_err / tau_p) / eff_roll;
    i_roll_ = clampd(i_roll_ + p_err * dt * 0.10, -0.30, 0.30);
    u_roll += i_roll_;

    // ============ GUINADA: coordinacion de viraje =========================
    // beta > 0 es viento relativo por la derecha; se corrige guinando a la
    // derecha, luego la realimentacion es POSITIVA.
    const double r_ideal = (G0 / V) * std::tan(clampd(state.roll, -1.35, 1.35))
                           * std::cos(state.alpha);
    double r_err = r_ideal - state.r;
    r_err += 2.4 * state.beta;
    double u_yaw = (Izz * r_err / TAU_R) / eff_yaw;
    i_yaw_ = clampd(i_yaw_ + state.beta * dt * 0.35, -0.25, 0.25);
    u_yaw += i_yaw_;
    u_yaw += cmd_yaw;    // el pedal manual siempre suma (derrape a peticion)

    saturated = (std::fabs(u_pitch) > 1.0 || std::fabs(u_roll) > 1.0
                 || std::fabs(u_yaw) > 1.0);

    // Antiwindup: si la superficie esta al tope, el integrador se descarga.
    // 0.97 por paso a 240 Hz son ~1.4 s de constante de tiempo: rapido para
    // soltar el mando, lento para no perturbar el vuelo normal.
    if (std::fabs(u_pitch) > 1.0) i_pitch_ *= 0.97;
    if (std::fabs(u_roll) > 1.0) i_roll_ *= 0.97;

    const double rate = (arcade_mode ? 10.5 : actuator_rate) * dt;
    elevator = move_toward(elevator, clampd(u_pitch, -1.0, 1.0), rate);
    aileron = move_toward(aileron, clampd(u_roll, -1.0, 1.0), rate);
    rudder = move_toward(rudder, clampd(u_yaw, -1.0, 1.0), rate);
}

// --------------------------------------------------------------------------
void ThrustVectoring::update(double dt, double elevator, double rudder,
                             double qbar, double limit, bool inhibit,
                             double alpha) {
    double target_p, target_y;
    if (!enabled || inhibit) {
        // Un chorro desviado con el avion en el suelo solo sirve para
        // sacarlo de la pista.
        target_p = target_y = 0.0;
        blend = 0.0;
    } else {
        const double by_q = clampd(1.0 - qbar / 14000.0, 0.0, 1.0);
        // POR QUE HACE FALTA ALFA AQUI. Mezclar solo por presion dinamica no
        // basta: en una cobra el avion va todavia a 500 km/h (presion alta,
        // la tobera casi no entra) pero a 38 grados de alfa el estabilizador
        // esta en flujo desprendido y ya no muerde. Medido: alfa se quedaba
        // clavada en 38 grados con las toberas a 0.9 de 16 grados.
        const double post_stall =
            clampd((std::fabs(alpha) - 0.384) / 0.314, 0.0, 1.0);
        blend = std::max(by_q, post_stall);
        // La ganancia sube en post-perdida: la tobera suple lo que el
        // estabilizador ya no da.
        const double gain = 1.0 + 2.2 * post_stall;
        target_p = clampd(elevator * gain, -1.0, 1.0) * limit
                   * (0.25 + 0.75 * blend);
        target_y = clampd(rudder * gain, -1.0, 1.0) * limit * 0.5
                   * (0.20 + 0.80 * blend);
    }
    pitch = move_toward(pitch, target_p, rate * dt);
    yaw = move_toward(yaw, target_y, rate * dt);
}

}  // namespace su57
