#pragma once
// Constantes fisicas y geometricas del Su-57.
//
// Traduccion literal de la clase Su57Config de pygame/src/vehicles/su57.py.
// Ni un valor redondeado: la comparacion de trayectorias entre las dos
// implementaciones solo tiene sentido si parten de los mismos numeros.
//
// Honestidad sobre los datos: los coeficientes aerodinamicos son
// estimaciones razonadas a partir de la geometria publica del aparato y de
// aviones comparables. Los reales no son publicos. Los MECANISMOS son
// correctos; los NUMEROS son plausibles.

#include <array>

#include "core/constants.hpp"

namespace su57 {

// Punto de contacto del tren: (x, y, direccionable, reparto de frenado)
struct GearContact {
    double x, y;
    bool steerable;
    double brake_share;
};

// Punto de roce de la estructura: (x, y, z bajo el CG, dureza, friccion)
struct ScrapePoint {
    double x, y, z, hardness, friction;
};

struct Su57Config {
    // --- Dimensiones -----------------------------------------------------
    static constexpr double span = 14.10;        // envergadura b [m]
    static constexpr double length = 20.10;      // longitud total [m]
    static constexpr double wing_area = 78.8;    // superficie de referencia S
    static constexpr double mac = 6.20;          // cuerda media aerodinamica c
    static constexpr double sweep_le = 48.0 * D2R;   // flecha borde de ataque
    static constexpr double aspect_ratio = span * span / wing_area;  // ~2.52
    static constexpr double wetted_area = 310.0; // superficie mojada [m^2]

    // --- Masas ------------------------------------------------------------
    static constexpr double empty_mass = 18500.0;     // vacio operativo [kg]
    static constexpr double fuel_capacity = 10300.0;  // combustible interno
    static constexpr double payload = 1200.0;         // armamento interno
    static constexpr double max_mass = 35000.0;       // MTOW [kg]

    // --- Inercias a masa media [kg m^2] -----------------------------------
    // El avion es largo y estrecho: mucho mas facil de alabear (Ixx pequeno)
    // que de cabecear o guinar. Por eso rola a 250 grados/s.
    static constexpr double Ixx = 31000.0;
    static constexpr double Iyy = 182000.0;
    static constexpr double Izz = 202000.0;
    static constexpr double Ixz = 3100.0;   // acopla alabeo y guinada

    // --- Propulsion: 2 x AL-41F1 -----------------------------------------
    static constexpr int    engines = 2;
    static constexpr double thrust_mil = 88000.0;   // militar por motor [N]
    static constexpr double thrust_ab = 147000.0;   // con postcombustion [N]
    // Consumo especifico. Los 0.79 y 1.95 son los valores de catalogo del
    // AL-41F1 y vienen en la unidad tradicional de la aviacion,
    // kg/(kgf*h): kilos de combustible por hora y por KILOPONDIO de empuje.
    //
    // El modelo trabaja en kg/(N*s), asi que hay que dividir por 3600 Y POR
    // g. Faltaba lo segundo, y por eso el avion consumia 9.8 veces de mas:
    // vaciaba los 8 240 kg de combustible en 38 segundos de postcombustion,
    // se quedaba sin empuje a mitad de trayecto y desde fuera parecia que el
    // motor tenia un tope de 600 km/h. No lo tenia: es que llegaba seco.
    //
    // Un kilopondio es el peso de un kilogramo, 9.80665 N. Confundirlo con
    // el newton es el error de unidades clasico en propulsion, y no da un
    // fallo ruidoso: da un avion que vuela, pero mal.
    static constexpr double tsfc_mil = 0.79 / (3600.0 * G0);  // [kg/(N s)]
    static constexpr double tsfc_ab = 1.95 / (3600.0 * G0);
    static constexpr double spool_time = 2.6;       // inercia del motor [s]
    static constexpr double engine_rotor_inertia = 6.0;   // efecto giroscopico
    static constexpr double engine_rpm_max = 1450.0;      // [rad/s]
    static constexpr double tvc_limit = 16.0 * D2R; // toberas vectoriales
    static constexpr double engine_arm_y = 1.35;    // separacion lateral [m]

    // --- Eficacia de los mandos ------------------------------------------
    // Replicada aqui para que la ley de control no tenga que importar el
    // modulo aerodinamico. Es lo unico que el fly-by-wire necesita saber de
    // la aerodinamica: cuanto momento da cada unidad de deflexion.
    static constexpr double Cm_de = 0.68;
    static constexpr double Cl_da = 0.115;
    static constexpr double Cn_dr = 0.085;

    // --- Limites ----------------------------------------------------------
    static constexpr double n_limit_pos = 9.0;      // estructural +
    static constexpr double n_limit_neg = -3.0;
    static constexpr double q_limit = 78000.0;      // presion dinamica [Pa]
    static constexpr double skin_temp_limit = 480.0;   // termico [K]
    static constexpr double mach_limit = 2.05;

    // --- Tren de aterrizaje ----------------------------------------------
    static constexpr double gear_stiffness = 5.2e5;    // rigidez [N/m]
    static constexpr double gear_damping = 6.5e4;      // amortiguamiento
    static constexpr double gear_static_height = 2.1;  // altura del CG [m]

    // La rueda de morro dirige pero NO frena: si frenara, al pisar el freno
    // el morro se hundiria y el avion daria un latigazo.
    static constexpr std::array<GearContact, 3> gear_contacts = {{
        { 4.60,  0.00, true,  0.0},     // morro
        {-1.40, -2.30, false, 1.0},     // principal izquierda
        {-1.40,  2.30, false, 1.0},     // principal derecha
    }};

    // Puntos de roce de la estructura: puntas de ala y cola. No son tren,
    // pero SI tocan el suelo si el avion se inclina demasiado, y entonces el
    // suelo empuja. Sin ellos nada impide que siga rodando sobre su eje
    // hasta quedar boca abajo en la pista.
    static constexpr std::array<ScrapePoint, 4> scrape_points = {{
        { -3.60, -7.05, 0.35, 0.55, 0.75},   // punta de ala izquierda
        { -3.60,  7.05, 0.35, 0.55, 0.75},   // punta de ala derecha
        {-11.00,  0.00, 0.80, 0.70, 0.60},   // cola
        {  9.20,  0.00, 0.30, 0.50, 0.60},   // morro
    }};

    static constexpr double tire_mu_roll = 0.03;    // rodadura
    static constexpr double tire_mu_brake = 0.55;   // frenado
    static constexpr double tire_mu_side = 0.85;    // agarre lateral maximo
    static constexpr double tire_cornering = 7.5;   // rigidez de deriva [1/rad]
    static constexpr double nose_steer_max = 55.0 * D2R;
    static constexpr double nose_steer_rate = 1.4 * D2R * 40.0;
};

inline constexpr Su57Config CFG{};

}  // namespace su57
