#include "core/environment.hpp"

#include <algorithm>
#include <cmath>

namespace su57 {

// --------------------------------------------------------------------------
Vec3 Wind::mean_wind(double altitude) const {
    const double h = std::max(altitude, 0.5);
    // Ley logaritmica de capa limite: V(h) = V_ref * ln(h/z0) / ln(h_ref/z0).
    // Es la razon de que el viento a 3 000 m triplique al de la pista.
    double prof = std::log(h / roughness) / std::log(10.0 / roughness);
    prof = std::max(prof, 0.0);
    // En altura el viento tambien se acelera con el gradiente de presion
    prof *= 1.0 + 0.00012 * h;
    const double speed = speed_10m * prof;

    // Espiral de Ekman: por Coriolis el viento gira con la altura (a la
    // derecha en el hemisferio norte) hasta ~30 grados. Por eso el viento en
    // pista y el de 500 m no soplan en la misma direccion.
    const double veer = 28.0 * D2R * (1.0 - std::exp(-h / 900.0));
    const double d = direction + veer;
    // Convencion meteorologica: "viento de 250" sopla HACIA 70 grados. De ahi
    // los signos negativos.
    return Vec3{-speed * std::cos(d), -speed * std::sin(d), 0.0};
}

void Wind::update(double dt, double altitude, double tas) {
    if (turbulence <= 0.0) {
        gust_ = Vec3{0.0};
        return;
    }
    const double h = std::max(altitude, 10.0);
    // Escala de longitud de las rafagas (MIL-F-8785C, baja altitud)
    double L = (h > 600.0) ? 200.0
                           : h / std::pow(0.177 + 0.000823 * h, 1.2);
    L = std::min(std::max(L, 30.0), 750.0);
    // Intensidad: decae con la altura, porque la turbulencia nace del suelo.
    // El termino constante es turbulencia de aire claro, que puede aparecer
    // a cualquier altitud cerca de una corriente en chorro.
    double sigma = turbulence * 3.2 * std::exp(-h / 4500.0);
    sigma += turbulence * 0.6;

    const double V = std::max(tas, 20.0);
    const double tau = L / V;
    const double a = std::exp(-dt / std::max(tau, 1e-3));
    // La ganancia lleva raiz(1-a^2) para que la desviacion tipica resultante
    // sea EXACTAMENTE sigma. Sin ella, la intensidad de la turbulencia
    // dependeria del paso de integracion: a 240 Hz seria distinta que a 60.
    const double gain = sigma * std::sqrt(1.0 - a * a);
    gust_.x = a * gust_.x + gain * normal_(rng_);
    gust_.y = a * gust_.y + gain * normal_(rng_);
    gust_.z = a * gust_.z + gain * normal_(rng_);
    // La componente vertical es tipicamente mas debil cerca del suelo
    gust_.z *= 0.7;
}

Vec3 Wind::velocity(const Vec3& pos_ned, double dt, double tas) {
    const double altitude = -pos_ned.z;
    update(dt, altitude, tas);
    mean_ned = mean_wind(altitude);
    return mean_ned + gust_;
}

// --------------------------------------------------------------------------
Thermals::Thermals(unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> pos(-9000.0, 9000.0);
    std::uniform_real_distribution<double> rad(400.0, 1100.0);
    std::uniform_real_distribution<double> str(0.6, 1.6);
    for (auto& c : cells_) c = Cell{pos(rng), pos(rng), rad(rng), str(rng)};
}

double Thermals::updraft(double north, double east, double altitude) const {
    if (strength <= 0.0 || altitude > 3500.0) return 0.0;
    double w = 0.0;
    for (const Cell& c : cells_) {
        const double dn = north - c.n, de = east - c.e;
        const double d2 = dn * dn + de * de;
        const double r2 = c.radius * c.radius;
        if (d2 < 9.0 * r2) w += c.k * strength * std::exp(-d2 / r2);
    }
    // Las termicas se debilitan al acercarse a la base de las nubes
    return w * std::max(0.0, 1.0 - altitude / 3500.0);
}

// --------------------------------------------------------------------------
// Cada preajuste toca a la vez viento, turbulencia, termicas, temperatura y
// nubosidad, porque en la atmosfera real van siempre juntos: un dia caluroso
// tiene aire menos denso Y termicas fuertes.
const std::array<Environment::WeatherPreset, 5> Environment::WEATHER = {{
    {"CIELO DESPEJADO",      0.0,   0.0, 0.00, 0.0,   0.0, 0.00, 2400.0, 0.0, 0.0},
    {"BRISA / ISA+5",        6.0, 250.0, 0.30, 1.6,   5.0, 0.22, 2100.0, 0.0, 0.0},
    {"DIA CALUROSO ISA+25", 10.0, 210.0, 0.55, 4.5,  25.0, 0.40, 3000.0, 0.0, 0.0},
    {"LLUVIA / ISA-3",      14.0, 190.0, 0.62, 2.0,  -3.0, 0.80, 1100.0, 0.7, 0.15},
    {"TORMENTA / ISA-10",   22.0, 300.0, 1.00, 6.0, -10.0, 1.00,  800.0, 1.0, 1.0},
}};

void Environment::set_weather(int index) {
    const int n = static_cast<int>(WEATHER.size());
    weather = ((index % n) + n) % n;
    const WeatherPreset& w = WEATHER[weather];
    wind.speed_10m = w.wind;
    wind.direction = w.dir * D2R;
    wind.turbulence = w.turb;
    thermals.strength = w.therm;
    temperature_offset = w.iso;
    cloud_cover = w.cloud_cover;
    cloud_base = w.cloud_base;
    rain = w.rain;
    storm = w.storm;
}

AtmoState Environment::atmo(double altitude) const {
    AtmoState a = atmosphere(altitude);
    if (std::fabs(temperature_offset) < 1e-6) return a;
    // Un dia ISA+20 mantiene la presion pero sube T, luego rho = p/(R T) baja:
    // menos sustentacion, menos empuje y pista mas larga. Es el efecto real
    // de "dia caluroso" sobre las prestaciones.
    const double T = a.T + temperature_offset;
    const double rho = a.p / (R_AIR * T);
    AtmoState out = a;
    out.T = T;
    out.rho = rho;
    out.a = std::sqrt(GAMMA_AIR * R_AIR * T);
    out.sigma = rho / RHO0;
    return out;
}

Vec3 Environment::air_velocity(const Vec3& pos_ned, double dt, double tas) {
    Vec3 v = wind.velocity(pos_ned, dt, tas);
    const double up = thermals.updraft(pos_ned.x, pos_ned.y, -pos_ned.z);
    v.z -= up;      // NED: z hacia abajo, una ascendencia es z negativa
    return v;
}

}  // namespace su57
