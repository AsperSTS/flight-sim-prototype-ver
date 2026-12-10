#include "combat/ai.hpp"

#include <algorithm>
#include <cmath>

namespace su57 {

// La geometria SI se calcula ya: es la parte que no depende de tener la IA
// terminada, y tenerla medida permite comprobar contra el simulador que los
// tres numeros salen con el signo y el orden de magnitud correctos antes de
// construir la maquina de estados encima.
CombatAI::Geometry CombatAI::measure(const FlightDynamics& me,
                                     const FlightDynamics& him) {
    Geometry g{};
    const Vec3 rel = him.pos - me.pos;
    g.range = glm::length(rel);
    if (g.range < 1e-6) return g;
    const Vec3 los = rel / g.range;

    // Aspecto: cuanto tengo que girar para apuntarle.
    const Mat3 C = quat_to_dcm(me.quat);
    const Vec3 nose = dcm_mul_T(C, Vec3{1.0, 0.0, 0.0});
    g.aspect = std::acos(clampd(glm::dot(nose, los), -1.0, 1.0));

    // Desviacion: cuanto tiene que girar EL para apuntarme. Aspecto pequeno y
    // desviacion grande es la posicion ganadora: le veo la cola.
    const Mat3 Ch = quat_to_dcm(him.quat);
    const Vec3 his_nose = dcm_mul_T(Ch, Vec3{1.0, 0.0, 0.0});
    g.deviation = std::acos(clampd(glm::dot(his_nose, -los), -1.0, 1.0));

    // Ventaja de energia en altura equivalente. La velocidad sola engana: se
    // convierte en altura y viceversa, y lo que decide un combate es la SUMA.
    g.energy_advantage = me.tel.energy_height - him.tel.energy_height;
    return g;
}

void CombatAI::fly_to(Fighter& f, const Vec3& target_ned, double throttle) {
    // Convierte la direccion deseada en el marco cuerpo del caza en mandos de
    // alabeo, cabeceo y guinada para el FBW (nunca escribe deflexiones).
    Vec3 rel = target_ned - f.dyn.pos;
    const double dist = glm::length(rel);
    if (dist < 1e-3) return;
    const Vec3 los_ned = rel / dist;

    // Pasa la linea de vision a ejes cuerpo (x morro, y derecha, z abajo).
    const Mat3 C = quat_to_dcm(f.dyn.quat);
    const Vec3 los_b = C * los_ned;

    // Error angular en cuerpo:
    //   los_b.y > 0 -> blanco a la derecha -> alabeo positivo + tirar de palanca
    //   los_b.z < 0 -> blanco arriba (eje z es abajo) -> cabeceo positivo (morro arriba)
    const double yaw_err = std::atan2(los_b.y, std::max(los_b.x, 0.05));
    const double pitch_err = std::atan2(-los_b.z, std::hypot(los_b.x, los_b.y));

    // Alabeo hacia el plano del blanco (bank-to-turn) si el error lateral es grande;
    // en plano nivelado, corrige con timon.
    const double bank_cmd = (std::fabs(los_b.y) > 0.06 || los_b.x < 0.0)
        ? std::atan2(los_b.y, std::max(-los_b.z, 0.25))
        : 0.0;
    const double gain = 0.65 + 0.35 * clampd(skill, 0.0, 1.0);

    // Proteccion contra el suelo: si baja de 220 m AGL, impone recuperacion.
    const double agl = f.dyn.tel.agl;
    if (agl < 220.0) {
        const double roll_lvl = -f.dyn.tel.roll;
        f.controls.roll = clampd(roll_lvl * 1.4, -1.0, 1.0);
        f.controls.pitch = clampd((0.35 - f.dyn.tel.pitch) * 2.2, -0.5, 1.0);
        f.controls.yaw = 0.0;
        f.controls.throttle = 1.0;
        f.controls.afterburner = true;
        return;
    }

    f.controls.roll = clampd(bank_cmd * 1.35 * gain, -1.0, 1.0);
    // Cabeceo: al girar fuerte con alabeo, tirar de palanca acelera el viraje.
    double pull = pitch_err * 2.1 * gain;
    if (los_b.x < 0.2) pull = std::max(pull, 0.75 * gain);
    f.controls.pitch = clampd(pull, -0.85, 1.0);
    f.controls.yaw = clampd(yaw_err * 0.4, -0.35, 0.35);
    f.controls.throttle = clampd(throttle, 0.15, 1.0);
    f.controls.afterburner = (throttle > 0.96);
    f.controls.gear = 0.0;
    f.controls.flaps = 0.0;
    f.controls.speedbrake = (throttle < 0.30 && f.dyn.tel.tas > 220.0) ? 0.8 : 0.0;
}

void CombatAI::update(double dt, Fighter& f, const FlightDynamics& player) {
    if (!f.alive || f.dyn.crashed) return;
    t_in_state_ += dt;
    const Geometry g = measure(f.dyn, player);

    // Transiciones de maquina de estados segun geometria y energia real.
    const double react = 0.85 + 0.30 * (1.0 - clampd(skill, 0.0, 1.0));
    const bool player_on_six = (g.range < 2400.0 && g.deviation < 24.0 * D2R && g.aspect > 85.0 * D2R);
    const bool low_energy = (f.dyn.tel.tas < 135.0 || g.energy_advantage < -1800.0);

    auto transition = [&](Maneuver next) {
        if (state_ != next) {
            state_ = next;
            t_in_state_ = 0.0;
        }
    };

    if (player_on_six && state_ != Maneuver::DEFENSIVE) {
        transition(Maneuver::BREAK);
    } else if (state_ == Maneuver::BREAK && t_in_state_ > 4.5 * react) {
        transition(low_energy ? Maneuver::EXTEND : Maneuver::PURSUIT);
    } else if (state_ == Maneuver::EXTEND) {
        if (g.range > 3200.0 && f.dyn.tel.tas > 230.0) transition(Maneuver::INTERCEPT);
    } else if (g.range > 7500.0) {
        transition(Maneuver::INTERCEPT);
    } else if (g.range < 4500.0) {
        if (low_energy && g.range < 1400.0 && g.aspect > 65.0 * D2R)
            transition(Maneuver::EXTEND);
        else
            transition(Maneuver::PURSUIT);
    } else if (state_ == Maneuver::CRUISE && g.range < 14000.0) {
        transition(Maneuver::INTERCEPT);
    }

    // Punto objetivo segun maniobra activa
    const Vec3 p_vel = player.tel.v_ned;
    const Vec3 rel = player.pos - f.dyn.pos;
    const double t_lead = clampd(g.range / 750.0, 0.0, 3.5);
    const Vec3 lead_pos = player.pos + p_vel * t_lead;

    switch (state_) {
        case Maneuver::CRUISE: {
            const Vec3 wp{f.dyn.pos.x + 2000.0, f.dyn.pos.y, -3500.0};
            fly_to(f, wp, 0.72);
            break;
        }
        case Maneuver::INTERCEPT: {
            fly_to(f, lead_pos, 1.0);
            break;
        }
        case Maneuver::PURSUIT: {
            // Persecucion con adelanto proporcional a la habilidad
            const Vec3 aim = player.pos + p_vel * (t_lead * (0.4 + 0.6 * skill));
            const double thr = (g.range < 700.0 && f.dyn.tel.tas > player.tel.tas + 40.0)
                ? 0.45 : 0.98;
            fly_to(f, aim, thr);
            break;
        }
        case Maneuver::BREAK: {
            // Viraje de ruptura perpendicular + Split-S si hay altura
            const Vec3 los = (g.range > 1.0) ? (rel / g.range) : Vec3{1.0, 0.0, 0.0};
            const Vec3 beam = glm::cross(los, Vec3{0.0, 0.0, -1.0});
            const double bn = glm::length(beam);
            const Vec3 perp = (bn > 1e-3) ? (beam / bn) : Vec3{0.0, 1.0, 0.0};
            const double dive = (f.dyn.tel.agl > 1500.0) ? 550.0 : -200.0;
            fly_to(f, f.dyn.pos + perp * 1200.0 + Vec3{0.0, 0.0, dive}, 1.0);
            break;
        }
        case Maneuver::EXTEND: {
            // Alejarse en linea recta acelerando en postcombustion
            const Vec3 away = (g.range > 1.0) ? (-rel / g.range) : Vec3{1.0, 0.0, 0.0};
            fly_to(f, f.dyn.pos + away * 2500.0 + Vec3{0.0, 0.0, 180.0}, 1.0);
            break;
        }
        case Maneuver::DEFENSIVE: {
            // Notch + jinking sinusoidal para romper el guiado proporcional
            const Vec3 los = (g.range > 1.0) ? (rel / g.range) : Vec3{1.0, 0.0, 0.0};
            const Vec3 beam = glm::cross(los, Vec3{0.0, 0.0, -1.0});
            const double bn = glm::length(beam);
            const Vec3 perp = (bn > 1e-3) ? (beam / bn) : Vec3{0.0, 1.0, 0.0};
            const double jink = std::sin(t_in_state_ * 3.8) * 420.0;
            fly_to(f, f.dyn.pos + perp * 1400.0 + Vec3{0.0, 0.0, jink + 220.0}, 1.0);
            break;
        }
    }
}

}  // namespace su57
