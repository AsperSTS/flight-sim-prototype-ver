#pragma once
// Constantes fisicas. Copiadas literalmente de notocar/pygame/src/core/atmosphere.py:
// cualquier discrepancia aqui invalida la comparacion de trayectorias entre
// las dos implementaciones, asi que NO se redondean ni se "limpian".

namespace su57 {

inline constexpr double R_AIR       = 287.05287;    // aire seco [J/(kg K)]
inline constexpr double GAMMA_AIR   = 1.4;          // cp/cv
inline constexpr double G0          = 9.80665;      // gravedad estandar [m/s^2]
inline constexpr double R_EARTH     = 6356766.0;    // radio geopotencial [m]
inline constexpr double OMEGA_EARTH = 7.2921159e-5; // rotacion terrestre [rad/s]
inline constexpr double SIGMA_SB    = 5.670374e-8;  // Stefan-Boltzmann

inline constexpr double RHO0 = 1.225;      // densidad al nivel del mar
inline constexpr double P0   = 101325.0;   // presion al nivel del mar [Pa]
inline constexpr double T0   = 288.15;     // temperatura al nivel del mar [K]
inline constexpr double A0   = 340.294;    // velocidad del sonido [m/s]

inline constexpr double D2R = 0.017453292519943295;
inline constexpr double R2D = 57.29577951308232;

// Paso de integracion. La fisica corre a 240 Hz pase lo que pase con los
// fotogramas: ver docs/vol-05-cuerpo-rigido-6dof.md § 5.5.
inline constexpr double PHYS_HZ = 240.0;
inline constexpr double PHYS_DT = 1.0 / PHYS_HZ;

}  // namespace su57
