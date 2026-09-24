#pragma once
// Atmosfera Estandar Internacional (ISA / U.S. Standard Atmosphere 1976).
//
// Traduccion literal de notocar/pygame/src/core/atmosphere.py. Modela como cambian
// temperatura, presion, densidad y velocidad del sonido con la altitud. Es la
// base de TODA la aerodinamica: sin densidad no hay sustentacion y sin
// velocidad del sonido no hay numero de Mach.
//
// Ver docs/vol-02-atmosfera.md para la deduccion de las formulas.

#include <cmath>

#include "constants.hpp"

namespace su57 {

struct AtmoState {
    double h    = 0.0;    // altitud geometrica [m]
    double T    = T0;     // temperatura estatica [K]
    double p    = P0;     // presion estatica [Pa]
    double rho  = RHO0;   // densidad [kg/m^3]
    double a    = A0;     // velocidad del sonido [m/s]
    double mu   = 1.789e-5;  // viscosidad dinamica [Pa s]
    double sigma = 1.0;   // rho / rho0
};

// Altitud geopotencial: corrige que la gravedad decrece con la altura, de
// modo que las formulas barometricas siguen siendo validas.
inline double geopotential(double h_geometric) {
    return R_EARTH * h_geometric / (R_EARTH + h_geometric);
}

// Gravedad segun ley del inverso del cuadrado. A 20 km cae ~0.6 %.
inline double gravity(double h_geometric) {
    const double ratio = R_EARTH / (R_EARTH + h_geometric);
    return G0 * ratio * ratio;
}

// Viscosidad dinamica (ley de Sutherland). Necesaria para Reynolds.
// Contraintuitivamente, la viscosidad del aire AUMENTA con la temperatura.
inline double sutherland_viscosity(double T) {
    return 1.458e-6 * std::pow(T, 1.5) / (T + 110.4);
}

// Estado completo del aire a una altitud geometrica dada.
AtmoState atmosphere(double h_geometric);

// Velocidad equivalente: la que produciria la misma presion dinamica a nivel
// del mar. Es lo que "siente" la estructura.
inline double eas_from_tas(double tas, double rho) {
    return tas * std::sqrt((rho > 1e-6 ? rho : 1e-6) / RHO0);
}

// Velocidad calibrada: lo que marca el anemometro. Ecuacion de Saint-Venant
// para flujo compresible: el Pitot mide presion de impacto, no velocidad.
inline double cas_from_tas(double tas, const AtmoState& atm) {
    if (tas <= 0.0) return 0.0;
    const double M = tas / atm.a;
    const double qc = atm.p * (std::pow(1.0 + 0.2 * M * M, 3.5) - 1.0);
    const double inner = std::pow(qc / P0 + 1.0, 1.0 / 3.5) - 1.0;
    const double v = 5.0 * inner;
    return A0 * std::sqrt(v > 0.0 ? v : 0.0);
}

// Temperatura de recuperacion sobre la piel. El aire se frena contra el
// fuselaje y su energia cinetica se vuelve calor. r = 0.89 en capa limite
// turbulenta. A Mach 2 en la tropopausa son ~390 K sobre el morro.
inline double recovery_temperature(double T_static, double mach,
                                   double r = 0.89) {
    return T_static * (1.0 + r * 0.5 * (GAMMA_AIR - 1.0) * mach * mach);
}

// Temperatura de estancamiento total (frenado ideal completo, r = 1).
inline double stagnation_temperature(double T_static, double mach) {
    return T_static * (1.0 + 0.5 * (GAMMA_AIR - 1.0) * mach * mach);
}

}  // namespace su57
