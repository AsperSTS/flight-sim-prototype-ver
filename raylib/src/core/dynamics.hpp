#pragma once
// Dinamica de solido rigido con 6 grados de libertad.
//
// Ver docs/vol-05-cuerpo-rigido-6dof.md
//
// Se resuelven las ecuaciones de Newton-Euler en ejes cuerpo:
//
//     m (dv/dt + w x v) = F        (traslacion, con arrastre de ejes)
//     I dw/dt + w x (I w) = M      (rotacion, con acoplamiento giroscopico)
//
// Los terminos w x v y w x (I w) introducen la fuerza centrifuga aparente y
// el acoplamiento inercial: no son fuerzas reales, son consecuencia de
// escribir las ecuaciones en un sistema que gira con el avion.
//
// Integracion: Runge-Kutta de 4 orden a paso fijo (240 Hz), para que las
// rotaciones rapidas (hasta 250 grados/s de alabeo) no acumulen error.

#include <array>
#include <string>

#include "control/fbw.hpp"
#include "core/constants.hpp"
#include "core/environment.hpp"
#include "core/vecmath.hpp"
#include "vehicles/su57_aero.hpp"
#include "vehicles/su57_config.hpp"

namespace su57 {

struct Controls {
    double pitch = 0.0;       // palanca -1..1
    double roll = 0.0;
    double yaw = 0.0;         // pedales / direccion de la rueda de morro
    double throttle = 0.0;    // 0..1
    bool afterburner = false;
    double speedbrake = 0.0;
    double flaps = 0.0;
    double gear = 1.0;        // 1 = extendido
    double brakes = 0.0;      // freno de pedal
    bool parking_brake = false;

    // Tres estados de freno, como en un avion real: sin pulsar (libre),
    // pulsado (proporcional) y enclavado (estacionamiento).
    double brake_force() const { return parking_brake ? 1.0 : brakes; }
};

// Todo lo que la leyenda y el HUD necesitan mostrar.
struct Telemetry {
    double t = 0.0;
    // Cinematica
    double altitude = 0.0, agl = 0.0;
    double tas = 0.0, cas = 0.0, eas = 0.0, gs = 0.0, mach = 0.0, vs = 0.0;
    double alpha = 0.0, beta = 0.0;
    double roll = 0.0, pitch = 0.0, yaw = 0.0;
    double p = 0.0, q = 0.0, r = 0.0;
    double gamma = 0.0;
    // Atmosfera
    double rho = 0.0, temp = 0.0, press = 0.0, sound = 0.0;
    double qbar = 0.0, reynolds = 0.0;
    // Fuerzas [N]
    double lift = 0.0, drag = 0.0, side = 0.0, thrust = 0.0, weight = 0.0;
    double centripetal = 0.0, coriolis = 0.0, net_force = 0.0;
    Vec3 F_lift_ned{0.0}, F_drag_ned{0.0}, F_thrust_ned{0.0};
    Vec3 F_weight_ned{0.0}, F_net_ned{0.0}, F_centripetal_ned{0.0};
    Vec3 v_ned{0.0}, wind_ned{0.0};
    // Coeficientes
    double CL = 0.0, CD = 0.0, Cm = 0.0;
    double CD_para = 0.0, CD_ind = 0.0, CD_wave = 0.0, ld_ratio = 0.0;
    // Factores de carga
    double nx = 0.0, ny = 0.0, nz = 1.0, n_total = 1.0;
    // Viraje
    double turn_rate = 0.0, turn_radius = 0.0, bank_required = 0.0;
    // Energia
    double ps = 0.0, energy_height = 0.0;
    // Masa y motor
    double mass = 0.0, fuel = 0.0;
    double egt = 0.0, fuel_flow = 0.0, spool = 0.0, ab = 0.0;
    double skin_temp = 0.0, stag_temp = 0.0, heat_flux = 0.0;
    // Estado
    bool stalled = false, on_ground = false;
    double gear_load = 0.0, ground_effect = 1.0;
    bool over_g = false, over_q = false, over_temp = false;
    double gloc = 0.0;
    double redout = 0.0;
    bool crashed = false;
    std::string crash_reason;
};

// --------------------------------------------------------------------------
class FlightDynamics {
public:
    // Estado (13 numeros). Ver docs/vol-05 § 5.1.
    Vec3 pos{0.0, 0.0, -120.0};   // NED [m]
    Vec3 vel{0.0};                // ejes cuerpo [m/s]
    Quat quat{};                  // orientacion
    Vec3 omega{0.0};              // p, q, r [rad/s]
    double fuel = CFG.fuel_capacity * 0.8;

    Telemetry tel;
    double t = 0.0;
    double steer = 0.0;           // angulo real de la rueda de morro [rad]
    double g_tolerance = 1.0;     // >1 = piloto mas resistente a la G
    bool arcade_mode = false;     // true = modo arcade (agil, sin roturas en aire)
    bool crashed = false;
    std::string crash_reason;

    Aerodynamics aero;
    Propulsion prop;
    ThermalModel thermal;

    explicit FlightDynamics(Environment& env, double latitude_deg = 45.0)
        : env_(env), lat_(latitude_deg * D2R) {}

    double mass() const { return CFG.empty_mass + fuel + CFG.payload; }

    void reset(bool in_air = true);
    // Rellena la telemetria antes del primer paso, para que la ley de
    // control no arranque leyendo ceros.
    void prime(const Controls& c, ThrustVectoring& tvc);
    void step(double dt, const Controls& c, FlyByWire& fbw,
              ThrustVectoring& tvc);

    // Estado que consume la ley de control
    ControlState control_state() const;

    Environment& env() { return env_; }

private:
    Environment& env_;
    double lat_;
    Vec3 wind_ned_{0.0};
    // Posicion del instante en que se registro la telemetria (la etapa k1
    // del RK4, es decir, el PRINCIPIO del paso). El contacto con el suelo se
    // mide ahi; para saber sobre que se estaba apoyando hay que mirar ahi
    // tambien, no en la posicion del final del paso.
    Vec3 rec_pos_{0.0};
    ThrustVectoring* tvc_ = nullptr;
    double g_exposure_ = 0.0;
    double g_neg_exposure_ = 0.0;

    struct State { Vec3 pos, vel; Quat quat; Vec3 omega; };
    struct Deriv { Vec3 dpos, acc; Quat dquat; Vec3 domega; };
    struct Ctrl {
        double de, da, dr, flaps, speedbrake, gear, brakes, steer;
    };

    Mat3 inertia() const;
    void aero_angles(const Vec3& vel_rel, double& alpha, double& beta,
                     double& V) const;
    Deriv derivatives(const State& s, const Ctrl& ctrl, bool record);
    void ground(const Vec3& pos, const Vec3& vel, const Vec3& omega,
                const Mat3& C, const Ctrl& ctrl,
                Vec3& F, Vec3& M, bool& on_ground, double& load) const;
    void post(double dt, const Controls& c);
    void set_crash(const std::string& reason);
};

}  // namespace su57
