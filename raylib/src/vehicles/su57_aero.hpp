#pragma once
// Aerodinamica, propulsion y modelo termico del Su-57.
//
// Traduccion literal de notocar/pygame/src/vehicles/su57.py. Todas las formulas
// mantienen los mismos nombres de variable que el original para poder
// compararlas linea a linea.
//
// Ver docs/vol-03-aerodinamica.md y docs/vol-07-propulsion-y-termica.md.

#include <cmath>

#include "core/atmosphere.hpp"
#include "core/constants.hpp"
#include "core/vecmath.hpp"
#include "vehicles/su57_config.hpp"

namespace su57 {

struct LiftResult {
    double cl;        // coeficiente de sustentacion
    double cl_alpha;  // pendiente de la curva (Kp)
    bool stalled;     // el vortice ha estallado
};

struct DragResult {
    double cd;        // total
    double cd_para;   // parasita (friccion + forma)
    double cd_ind;    // inducida (el precio de sustentar)
    double cd_wave;   // de onda (choques)
};

struct LateralResult {
    double Cl;   // momento de alabeo
    double Cn;   // momento de guinada
    double CY;   // fuerza lateral
};

class Aerodynamics {
public:
    // Arrastre parasito base. Un caza furtivo limpio con armamento interno
    // tiene un CD0 muy bajo: por eso hace supercrucero.
    static constexpr double cd0_clean = 0.0195;
    static constexpr double oswald = 0.82;

    // Derivadas de amortiguamiento. Todas negativas = todas amortiguan.
    static constexpr double Cmq = -6.2;    // cabeceo
    static constexpr double Clp = -0.34;   // alabeo
    static constexpr double Cnr = -0.42;   // guinada
    static constexpr double Clr = 0.14;    // alabeo inducido por guinada
    static constexpr double Cnp = -0.05;

    // Estabilidad estatica lateral-direccional
    static constexpr double Clbeta = -0.11;  // efecto diedro
    static constexpr double Cnbeta = 0.17;   // estabilidad de veleta
    static constexpr double Cybeta = -0.95;  // fuerza lateral por derrape

    // Autoridad de mandos. Convencion: cada mando es POSITIVO en el sentido
    // de la respuesta que produce (de > 0 = morro arriba, da > 0 = alabeo a
    // la derecha, dr > 0 = morro a la derecha). Evita errores de signo.
    static constexpr double Cm_de = 0.68;
    static constexpr double Cl_da = 0.115;
    static constexpr double Cn_dr = 0.085;
    static constexpr double Cl_dr = 0.012;
    static constexpr double Cn_da = -0.008;

    // Margen estatico: estabilidad relajada, ingobernable sin computadora.
    static constexpr double static_margin = -0.035;
    static constexpr double Cm0 = 0.012;

    double lift_curve_slope(double mach) const;
    LiftResult lift_coefficient(double alpha, double mach) const;
    DragResult drag_coefficient(double cl, double alpha, double mach,
                                double beta, double ground_factor,
                                double speedbrake, double gear,
                                double flaps) const;
    double pitching_moment(double alpha, double mach, double cl, double q_hat,
                           double de, double flaps) const;
    LateralResult lateral_moments(double beta, double p_hat, double r_hat,
                                  double da, double dr, double alpha,
                                  double mach) const;
};

// ==========================================================================
class Propulsion {
public:
    double spool = 0.0;      // nivel real del motor 0..1 (con inercia)
    double ab_spool = 0.0;   // nivel de postcombustion 0..1
    double thrust = 0.0;     // empuje total actual [N]
    double fuel_flow = 0.0;  // consumo [kg/s]
    double egt = 300.0;      // temperatura de gases de escape [K]
    bool failed[2] = {false, false};

    double update(double dt, double throttle, bool afterburner,
                  const AtmoState& atm, double mach);

    // Momento angular del rotor. Al cabecear rapido, un motor girando genera
    // un par de guinada (efecto giroscopico).
    double rotor_momentum() const {
        return CFG.engine_rotor_inertia * CFG.engine_rpm_max * spool
               * static_cast<double>(CFG.engines);
    }
};

// ==========================================================================
class ThermalModel {
public:
    double skin_temp = 288.15;
    double stagnation = 288.15;
    double recovery = 288.15;
    double heat_flux = 0.0;
    double area = 6.0;             // area representativa del morro [m^2]
    double thermal_mass = 4200.0;  // m*cp del morro [J/K]
    double emissivity = 0.85;

    void update(double dt, const AtmoState& atm, double mach, double tas);
};

}  // namespace su57
