#pragma once
// Sistema de unidades para la presentacion.
//
// Traduccion de notocar/pygame/src/view/units.py.
//
// La fisica trabaja SIEMPRE en unidades del sistema internacional. Este
// modulo solo traduce en el ultimo momento, al dibujar. Nunca al reves: si
// una conversion se colara hacia dentro del modelo, apareceria un error
// imposible de rastrear.

#include <array>
#include <string>

namespace su57 {

struct UnitSystem {
    const char* key;
    const char* name;
    // factor desde SI, etiqueta, decimales
    double speed_f;    const char* speed_l;    int speed_d;
    double alt_f;      const char* alt_l;      int alt_d;
    double vs_f;       const char* vs_l;       int vs_d;
    double dist_f;     const char* dist_l;     int dist_d;
    double mass_f;     const char* mass_l;
    double force_f;    const char* force_l;
    const char* temp_l;

    double spd(double v_ms) const { return v_ms * speed_f; }
    double alt(double m) const { return m * alt_f; }
    double vs(double v_ms) const { return v_ms * vs_f; }
    double dist(double m) const { return m * dist_f; }
    double mass_of(double kg) const { return kg * mass_f; }
    double force_of(double n) const { return n * force_f; }

    // Fahrenheit necesita el desplazamiento DESPUES de escalar; por eso no
    // basta con un factor y un offset genericos.
    double temp(double kelvin) const {
        const double c = kelvin - 273.15;
        return (temp_l[0] == 'F') ? c * 1.8 + 32.0 : c;
    }
};

inline constexpr UnitSystem AERONAUTICO{
    "aero", "AERONAUTICO",
    1.94384, "kt", 0,          // m/s -> nudos
    3.28084, "ft", 0,          // m   -> pies
    196.850, "fpm", 0,         // m/s -> pies por minuto
    1.0 / 1852.0, "nm", 2,     // m   -> millas nauticas
    1.0, "kg",
    0.001, "kN",
    "C"};

inline constexpr UnitSystem METRICO{
    "metrico", "METRICO",
    3.6, "km/h", 0,
    1.0, "m", 0,
    1.0, "m/s", 1,
    0.001, "km", 2,
    1.0, "kg",
    0.001, "kN",
    "C"};

inline constexpr UnitSystem IMPERIAL{
    "imperial", "IMPERIAL",
    2.23694, "mph", 0,
    3.28084, "ft", 0,
    196.850, "fpm", 0,
    1.0 / 1609.34, "mi", 2,
    2.20462, "lb",
    224.809 / 1000.0, "klbf",
    "F"};

inline constexpr std::array<const UnitSystem*, 3> ALL_UNITS =
    {&METRICO, &AERONAUTICO, &IMPERIAL};   // metrico por defecto

inline const UnitSystem& units_by_index(int i) {
    const int n = static_cast<int>(ALL_UNITS.size());
    return *ALL_UNITS[((i % n) + n) % n];
}

}  // namespace su57
