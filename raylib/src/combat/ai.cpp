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
    // SIN IMPLEMENTAR. Cuando se haga: convertir el error de rumbo y de senda
    // en mandos de alabeo y cabeceo, y dejar que la ley de mandos electrica
    // haga el resto. La IA NO debe escribir deflexiones de superficie: si lo
    // hiciera, se saltaria los limitadores y volaria mejor que lo posible.
    (void)f; (void)target_ned; (void)throttle;
}

void CombatAI::update(double dt, Fighter& f, const FlightDynamics& player) {
    t_in_state_ += dt;
    const Geometry g = measure(f.dyn, player);
    (void)g;
    // SIN IMPLEMENTAR: transiciones de la maquina de estados y llamada a
    // `fly_to`. Ver la cabecera para el criterio de cada estado.
}

}  // namespace su57
