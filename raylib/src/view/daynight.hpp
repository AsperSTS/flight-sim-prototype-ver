#pragma once
// Ciclo dia/noche e iluminacion procedural.
//
// Traduccion de notocar/pygame/src/view/daynight.py.
//
// La fisica de la luz que se modela, simplificada pero con la forma correcta:
//
//   1. POSICION SOLAR con las formulas astronomicas reales (declinacion,
//      angulo horario, latitud). El sol sale por donde debe y en invierno
//      describe un arco mas bajo.
//   2. MASA DE AIRE: cuanto mas bajo el sol, mas atmosfera atraviesa su luz.
//      1 unidad en el cenit, ~38 en el horizonte.
//   3. DISPERSION DE RAYLEIGH ~ 1/lambda^4: el azul se dispersa 5.5 veces
//      mas que el rojo. El cielo azul del mediodia y el rojo del ocaso
//      salen del MISMO calculo.
//   4. EXTINCION CON LA ALTURA: a 22 km ya no queda atmosfera que disperse.

#include <array>
#include <string>

#include "core/vecmath.hpp"

namespace su57 {

// Coeficientes de dispersion relativos (proporcionales a 1/lambda^4)
inline constexpr double RAYLEIGH_R = 0.1440;
inline constexpr double RAYLEIGH_G = 0.3167;
inline constexpr double RAYLEIGH_B = 0.6830;

struct SkyColor { double r, g, b; };

class TimeOfDay {
public:
    struct Preset { const char* name; double hour; };
    static constexpr std::array<Preset, 6> PRESETS = {{
        {"AMANECER", 6.4}, {"MANANA", 10.0}, {"MEDIODIA", 13.0},
        {"TARDE", 17.0}, {"ATARDECER", 19.4}, {"NOCHE", 23.0},
    }};

    double hour = 10.0;
    double rate = 0.0;          // horas simuladas por segundo real
    double moon_offset = 5.0;   // desfase lunar [h] = fase del dia

    explicit TimeOfDay(double h = 10.0, double latitude_deg = 45.0,
                       int day_of_year = 196)
        : hour(h), lat_(latitude_deg * D2R), day_(day_of_year) {
        update(0.0);
    }

    void update(double dt);
    void set_preset(int i);
    std::string preset_name() const;

    const Vec3& sun_dir() const { return sun_; }
    const Vec3& moon_dir() const { return moon_; }
    double elevation() const { return elev_; }
    double moon_elevation() const { return moon_elev_; }
    bool is_day() const { return elev_ > 0.0; }
    double moon_phase() const;

    // 0 de noche cerrada, 1 con el sol alto. Incluye los crepusculos.
    double daylight() const;
    // Masa de aire de Kasten-Young. 1 en el cenit, ~38 en el horizonte.
    double air_mass() const;

private:
    double lat_;
    int day_;
    Vec3 sun_{0.0}, moon_{0.0};
    double elev_ = 0.0, moon_elev_ = 0.0;
};

// Colores del cielo del cenit al horizonte.
std::array<SkyColor, 72> sky_column(const TimeOfDay& tod, double altitude);
// El mismo calculo evaluado en la direccion del sol.
SkyColor sun_disc_color(const TimeOfDay& tod);
// Aplica la luz del momento al color base de una superficie.
SkyColor light_surface(const SkyColor& base, const TimeOfDay& tod);
// Las estrellas compiten con la luz del cielo: de noche, o muy alto.
double star_visibility(const TimeOfDay& tod, double altitude);

}  // namespace su57
