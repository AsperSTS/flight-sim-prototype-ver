#pragma once
// Sistema de mandos electricos (fly-by-wire).
//
// Ver docs/vol-08-control-fly-by-wire.md
// para el desarrollo completo, incluido el registro de la depuracion.
//
// POR QUE EXISTE: el Su-57 tiene estabilidad relajada y un amortiguamiento
// natural de zeta ~ 0.06 en el modo de periodo corto. El criterio militar
// exige zeta entre 0.35 y 1.30. Sin computadora, el avion oscila unos 25
// ciclos antes de calmarse y un piloto entra en resonancia con el.
//
// METODO: INVERSION DINAMICA. En vez de ajustar ganancias a mano (que
// dependerian de velocidad, altitud y masa), la ley calcula el MOMENTO que
// hace falta y lo convierte en deflexion invirtiendo la aerodinamica:
//
//     M_deseado = I * (aceleracion angular deseada)
//     delta     = M_deseado / (q_dinamica * S * cuerda * C_delta)
//
// La division por la presion dinamica hace que la ganancia se adapte sola.

#include "core/vecmath.hpp"
#include "vehicles/su57_config.hpp"

namespace su57 {

// Lo que la ley necesita saber del avion. Es un subconjunto de Telemetry,
// declarado aparte para que `control` no dependa de `core/dynamics`.
struct ControlState {
    double tas = 0.0, qbar = 0.0, rho = 1.225, mass = 28000.0, weight = 274000.0;
    double alpha = 0.0, beta = 0.0;
    double roll = 0.0, pitch = 0.0;
    double p = 0.0, q = 0.0, r = 0.0;
    double nz = 1.0;
};

class FlyByWire {
public:
    // Constantes de tiempo de los lazos internos de razon angular [s].
    // Son el unico ajuste "de sensacion": mas pequeno = mas nervioso.
    static constexpr double TAU_P = 0.16;   // alabeo: el eje mas rapido
    static constexpr double TAU_Q = 0.30;   // cabeceo
    static constexpr double TAU_R = 0.55;   // guinada: va sobrado de inercia

    bool enabled = true;
    bool arcade_mode = false;

    // Salidas: deflexiones normalizadas -1..1
    double elevator = 0.0, aileron = 0.0, rudder = 0.0;

    // Tres posiciones del limitador de alfa, como el selector real de un
    // Su-27/Su-35. La tercera es la que permite la cobra.
    double alpha_limit = 28.0 * D2R;        // NORMAL
    double alpha_limit_soft = 42.0 * D2R;   // SUPERMANIOBRA
    double alpha_limit_off = 110.0 * D2R;   // LIMITADOR DESCONECTADO
    double n_limit = 9.0;
    double n_limit_neg = -3.0;
    int maneuver_mode = 0;      // 0 normal, 1 supermaniobra, 2 desconectado

    double actuator_rate = 6.0; // rangos completos por segundo

    bool saturated = false;
    double alpha_protection = 0.0;
    double low_speed = 0.0;
    double n_cmd = 1.0;
    bool on_ground_law = false;

    void reset();
    void update(double dt, double cmd_pitch, double cmd_roll, double cmd_yaw,
                const ControlState& state, bool on_ground = false);
    const char* mode_name() const;

private:
    double i_pitch_ = 0.0, i_roll_ = 0.0, i_yaw_ = 0.0;

    void ground_law(double dt, double cmd_pitch, double cmd_roll,
                    double cmd_yaw);
    void inertia(double mass, double& Ixx, double& Iyy, double& Izz) const;
};

// --------------------------------------------------------------------------
// Toberas orientables (TVC 3D). +-16 grados. A baja velocidad, cuando las
// superficies aerodinamicas ya no muerden, el empuje sigue dando control:
// eso permite maniobras post-perdida como la cobra.
class ThrustVectoring {
public:
    double pitch = 0.0;   // rad, positivo = morro arriba
    double yaw = 0.0;
    bool enabled = true;
    bool arcade_mode = false;
    double rate = 1.2;    // rad/s de las toberas
    double blend = 0.0;

    void reset() { pitch = yaw = 0.0; blend = 0.0; }

    void update(double dt, double elevator, double rudder, double qbar,
                double limit, bool inhibit = false, double alpha = 0.0);
};

}  // namespace su57
