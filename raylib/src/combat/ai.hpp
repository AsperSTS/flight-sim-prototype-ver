#pragma once
// Inteligencia de combate del videojuego. ESQUELETO: la interfaz y el modelo
// de decision estan definidos; la ejecucion, no.
//
// Los adversarios son rivales de un juego de simulacion: vuelan el mismo
// modelo de fisica para que el combate enseñe algo, y nada de esto sale de
// doctrina real.
//
// DECISION DE DISENO QUE IMPORTA. Un adversario puede hacerse de dos formas:
//
//   (a) mover un icono por el mapa con reglas de movimiento inventadas, o
//   (b) darle un FlightDynamics propio y pilotarlo con una ley de control.
//
// Aqui se elige (b). Cuesta mas, pero es lo unico coherente con un simulador
// cuyo proposito es entender la fisica: si el adversario no estuviera sujeto
// a las mismas ecuaciones, ganaria virajes imposibles y todo lo que el
// usuario aprendiera peleando contra el seria falso. Un contrario que no
// puede sostener 9 g sin perder energia ENSENA algo; uno que gira a velocidad
// constante porque asi se programo, no.
//
// Por eso `Fighter` contiene una dinamica completa y la IA solo escribe en
// sus `Controls`: exactamente la misma superficie que usa el jugador.
//
// Estado: sin implementar. Las llamadas en app/sim_loop.cpp estan escritas y
// comentadas, marcadas con "IA:".

#include <vector>

#include "control/fbw.hpp"
#include "core/dynamics.hpp"
#include "core/environment.hpp"

namespace su57 {

// Un adversario: mismo modelo fisico que el jugador, distinto piloto.
struct Fighter {
    FlightDynamics dyn;
    FlyByWire fbw;
    ThrustVectoring tvc;
    Controls controls;
    bool alive = true;
    double damage = 0.0;

    explicit Fighter(Environment& env) : dyn(env) {}
};

// Maniobra en curso. La maquina de estados es la de un manual de combate
// aereo real, no una invencion: cada estado tiene una condicion de entrada
// medible sobre la geometria del encuentro.
enum class Maneuver {
    CRUISE,        // navegando hacia el area
    INTERCEPT,     // rumbo de colision hacia el blanco
    PURSUIT,       // detras y dentro del cono de tiro
    BREAK,         // viraje maximo para romper una solucion de tiro enemiga
    EXTEND,        // alejarse recuperando energia antes de volver
    DEFENSIVE      // esquivando un misil
};

class CombatAI {
public:
    // Habilidad [0,1]. No cambia la fisica del avion, solo la calidad de las
    // decisiones: cuanto antes ve la amenaza, cuanto aprovecha la energia y
    // cuanto tarda en disparar.
    double skill = 0.6;

    // Un paso de decision por adversario. Escribe en `f.controls` y nada mas:
    // la fisica la integra despues el mismo `step_once` del jugador.
    void update(double dt, Fighter& f, const FlightDynamics& player);

    Maneuver state() const { return state_; }

private:
    Maneuver state_ = Maneuver::CRUISE;
    double t_in_state_ = 0.0;

    // Geometria del encuentro. Estos tres numeros bastan para decidir: son
    // los mismos que usa un piloto real.
    //   aspecto  angulo entre mi morro y la linea al blanco
    //   desviacion  angulo entre el morro del blanco y la linea hacia mi
    //   energia  diferencia de altura de energia (He), no de velocidad
    struct Geometry { double range, aspect, deviation, energy_advantage; };
    static Geometry measure(const FlightDynamics& me, const FlightDynamics& him);

    void fly_to(Fighter& f, const Vec3& target_ned, double throttle);
};

}  // namespace su57
