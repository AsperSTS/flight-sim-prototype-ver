#pragma once
// El mundo alrededor del avion: viento, cortante, turbulencia y terreno.
//
// Traduccion de notocar/pygame/src/core/environment.py.
//
// El avion nunca vuela en aire quieto. Lo que genera sustentacion es la
// velocidad RELATIVA al aire, no respecto al suelo. Toda la diferencia entre
// "velocidad verdadera" (TAS) y "velocidad sobre el suelo" (GS) viene de aqui.

#include <array>
#include <random>
#include <string>

#include "core/atmosphere.hpp"
#include "core/vecmath.hpp"
#include "core/world.hpp"

namespace su57 {

// --------------------------------------------------------------------------
class Wind {
public:
    double speed_10m = 6.0;              // velocidad a 10 m [m/s]
    double direction = 250.0 * D2R;      // DE donde viene
    double turbulence = 0.35;            // 0 = calma, 1 = severa
    double roughness = 0.15;             // z0, longitud de rugosidad [m]
    Vec3 mean_ned{0.0};

    explicit Wind(unsigned seed = 7) : rng_(seed) {}

    // Viento medio: perfil logaritmico de capa limite + espiral de Ekman.
    Vec3 mean_wind(double altitude) const;

    // Integra el filtro de Dryden para la componente turbulenta.
    void update(double dt, double altitude, double tas);

    Vec3 velocity(const Vec3& pos_ned, double dt, double tas);
    const Vec3& gust() const { return gust_; }

private:
    std::mt19937 rng_;
    std::normal_distribution<double> normal_{0.0, 1.0};
    Vec3 gust_{0.0};
};

// --------------------------------------------------------------------------
// Termicas: columnas de aire ascendente sobre terreno calentado.
class Thermals {
public:
    double strength = 2.5;

    explicit Thermals(unsigned seed = 11);
    double updraft(double north, double east, double altitude) const;

private:
    struct Cell { double n, e, radius, k; };
    std::array<Cell, 26> cells_;
};

// --------------------------------------------------------------------------
class Environment {
public:
    // (nombre, viento 10 m, direccion, turbulencia, termicas, ISA,
    //  cobertura de nubes, base [m], lluvia, actividad electrica)
    struct WeatherPreset {
        const char* name;
        double wind, dir, turb, therm, iso;
        double cloud_cover, cloud_base, rain, storm;
    };
    static const std::array<WeatherPreset, 5> WEATHER;

    Wind wind;
    Terrain terrain;
    Thermals thermals;
    double temperature_offset = 0.0;   // ISA+N: dia caluroso reduce densidad
    int weather = 0;
    double cloud_cover = 0.0, cloud_base = 2400.0, rain = 0.0, storm = 0.0;

    Environment() { set_weather(0); }   // despejado por defecto

    void set_weather(int index);
    void cycle_weather() { set_weather(weather + 1); }
    const char* weather_name() const { return WEATHER[weather].name; }

    AtmoState atmo(double altitude) const;
    Vec3 air_velocity(const Vec3& pos_ned, double dt, double tas);
};

}  // namespace su57
