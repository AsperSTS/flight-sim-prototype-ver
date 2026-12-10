#include "view/daynight.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace su57 {

void TimeOfDay::update(double dt) {
    if (rate != 0.0) {
        hour = std::fmod(hour + rate * dt, 24.0);
        if (hour < 0.0) hour += 24.0;
    }

    // Declinacion solar. El signo es NEGATIVO: el coseno vale +1 cerca del
    // 1 de enero, que en el hemisferio norte es invierno (declinacion -23.4).
    // Con el signo cambiado, julio salia como diciembre y el sol de mediodia
    // se quedaba en 22 grados de elevacion en vez de 67.
    const double decl = -23.44 * D2R
                        * std::cos(2.0 * M_PI * (day_ + 10) / 365.25);
    // Angulo horario: 15 grados por hora, cero al mediodia solar
    const double H = 15.0 * (hour - 12.0) * D2R;

    double sin_el = std::sin(lat_) * std::sin(decl)
                    + std::cos(lat_) * std::cos(decl) * std::cos(H);
    sin_el = clampd(sin_el, -1.0, 1.0);
    const double el = std::asin(sin_el);
    double cos_az = (std::sin(decl) - std::sin(lat_) * sin_el)
                    / std::max(std::cos(lat_) * std::cos(el), 1e-6);
    double az = std::acos(clampd(cos_az, -1.0, 1.0));
    if (H > 0.0) az = 2.0 * M_PI - az;

    elev_ = el;
    // En NED, z negativa es hacia arriba
    sun_ = Vec3{std::cos(el) * std::cos(az), std::cos(el) * std::sin(az),
                -std::sin(el)};

    // --- Luna: mismo calculo, desfasado ---------------------------------
    // El desfase fija que fase lunar es "hoy". Con 5 h, a las 10:00 la luna
    // esta alta y visible, que es lo habitual en cuarto creciente. No se
    // puede tener la luna a la vista de dia Y de noche con una sola fase:
    // es astronomia, no una limitacion del modelo.
    double hm = std::fmod(hour + moon_offset, 24.0);
    const double Hm = 15.0 * (hm - 12.0) * D2R;
    const double dm = -decl * 0.75;
    double sin_em = std::sin(lat_) * std::sin(dm)
                    + std::cos(lat_) * std::cos(dm) * std::cos(Hm);
    sin_em = clampd(sin_em, -1.0, 1.0);
    const double em = std::asin(sin_em);
    double cos_am = (std::sin(dm) - std::sin(lat_) * sin_em)
                    / std::max(std::cos(lat_) * std::cos(em), 1e-6);
    double am = std::acos(clampd(cos_am, -1.0, 1.0));
    if (Hm > 0.0) am = 2.0 * M_PI - am;
    moon_elev_ = em;
    moon_ = Vec3{std::cos(em) * std::cos(am), std::cos(em) * std::sin(am),
                 -std::sin(em)};
}

void TimeOfDay::set_preset(int i) {
    const int n = static_cast<int>(PRESETS.size());
    hour = PRESETS[((i % n) + n) % n].hour;
    update(0.0);
}

std::string TimeOfDay::preset_name() const {
    const char* best = PRESETS[0].name;
    double bd = 99.0;
    for (const auto& p : PRESETS) {
        const double d = std::min(std::fabs(hour - p.hour),
                                  24.0 - std::fabs(hour - p.hour));
        if (d < bd) { bd = d; best = p.name; }
    }
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%s  %02d:%02d", best,
                  static_cast<int>(hour),
                  static_cast<int>(std::fmod(hour, 1.0) * 60.0));
    return buf;
}

double TimeOfDay::moon_phase() const {
    return std::fmod(static_cast<double>(day_), 29.53) / 29.53;
}

double TimeOfDay::daylight() const {
    const double e = elev_ * R2D;
    if (e <= -18.0) return 0.0;       // noche astronomica
    if (e >= 10.0) return 1.0;
    return std::pow(clampd((e + 18.0) / 28.0, 0.0, 1.0), 1.6);
}

double TimeOfDay::air_mass() const {
    const double e = std::max(elev_ * R2D, -3.0);
    return 1.0 / (std::sin(e * D2R)
                  + 0.50572 * std::pow(e + 6.07995, -1.6364));
}

// ==========================================================================
std::array<SkyColor, 72> sky_column(const TimeOfDay& tod, double altitude) {
    const double day = tod.daylight();
    const double am = tod.air_mass();

    // Extincion por el camino atmosferico: exp(-tau * masa_de_aire)
    const double amc = clampd(am, 1.0, 26.0) * 0.34;
    const double tr = std::exp(-RAYLEIGH_R * amc);
    const double tg = std::exp(-RAYLEIGH_G * amc);
    const double tb = std::exp(-RAYLEIGH_B * amc);

    // Color del cielo = luz que LLEGA hasta ese punto de la atmosfera,
    // multiplicada por lo que se dispersa hacia el ojo:
    //     cielo = transmitancia_solar  x  eficiencia_Rayleigh
    // Los dos factores tiran en sentidos opuestos y por eso el MISMO
    // calculo da el azul del mediodia y el rojo del ocaso. Aplicar Rayleigh
    // a los dos factores atenua el azul dos
    // veces y deja un cielo casi negro a mediodia.
    const double sr = tr * RAYLEIGH_R;
    const double sg = tg * RAYLEIGH_G;
    const double sb = tb * RAYLEIGH_B;

    const double thin = std::pow(1.0 - clampd(altitude / 22000.0, 0.0, 1.0), 1.5);
    const double zr = sr * day * thin * 330.0;
    const double zg = sg * day * thin * 330.0;
    const double zb = sb * day * thin * 330.0;

    // La bruma del horizonte es mas clara y desaturada, pero conserva el
    // TINTE de la luz solar: gris azulado de dia, naranja al atardecer.
    const double tmax = std::max({tr, tg, tb, 1e-6});
    const double hr = (0.45 + 0.55 * tr / tmax) * 132.0 * day * thin;
    const double hg = (0.45 + 0.55 * tg / tmax) * 152.0 * day * thin;
    const double hb = (0.45 + 0.55 * tb / tmax) * 178.0 * day * thin;

    // De noche el cielo NO es negro: hay resplandor de luna y de estrellas.
    // Antes eran 2-6 sobre 255, un negro que en cualquier monitor se lee como
    // pantalla apagada. La luna alta lo sube a un azul marino legible.
    const double moon_up = clampd(std::sin(std::max(tod.moon_elevation(), 0.0)), 0.0, 1.0);
    const double night = (1.0 - day) * thin * (1.0 + 2.2 * moon_up);
    std::array<SkyColor, 72> out{};
    for (int i = 0; i < 72; ++i) {
        const double f = i / 71.0;      // 0 = cenit, 1 = horizonte
        // MEZCLA hacia la bruma, no multiplicacion: multiplicar satura los
        // canales y deja el horizonte en blanco puro, que es lo que hacia
        // que a mediodia todo pareciese niebla.
        const double m = f * f * f;
        out[i].r = clampd(zr * (1.0 - m) + hr * m + 7.0 * night * (0.4 + 0.8 * f), 0, 255);
        out[i].g = clampd(zg * (1.0 - m) + hg * m + 10.0 * night * (0.4 + 0.8 * f), 0, 255);
        out[i].b = clampd(zb * (1.0 - m) + hb * m + 20.0 * night * (0.4 + 0.8 * f), 0, 255);
    }
    return out;
}

SkyColor sun_disc_color(const TimeOfDay& tod) {
    const double am = clampd(tod.air_mass(), 1.0, 30.0) * 0.30;
    const double k = clampd(tod.daylight() * 1.4, 0.0, 1.0) * 255.0;
    return SkyColor{clampd(std::exp(-RAYLEIGH_R * am) * k, 0, 255),
                    clampd(std::exp(-RAYLEIGH_G * am) * k, 0, 255),
                    clampd(std::exp(-RAYLEIGH_B * am) * k, 0, 255)};
}

SkyColor light_surface(const SkyColor& base, const TimeOfDay& tod) {
    const double day = tod.daylight();
    const double diffuse =
        0.20 + 0.80 * clampd(std::pow(std::sin(std::max(tod.elevation(), 0.0)),
                                      0.6), 0.0, 1.0);
    const SkyColor sun = sun_disc_color(tod);
    const double wr = 0.45 + 0.55 * sun.r / 255.0;
    const double wg = 0.45 + 0.55 * sun.g / 255.0;
    const double wb = 0.45 + 0.55 * sun.b / 255.0;
    // De noche el terreno no desaparece: se ve en azul muy oscuro. Es una
    // licencia deliberada (sin ella el vuelo nocturno seria injugable) pero
    // responde a algo real: la luz de la luna y el resplandor del cielo.
    const double moon_up = clampd(std::sin(std::max(tod.moon_elevation(), 0.0)), 0.0, 1.0);
    const double n = (1.0 - day) * (0.30 + 0.30 * moon_up);
    return SkyColor{
        clampd(base.r * diffuse * wr * day + base.r * n * 0.55, 0, 255),
        clampd(base.g * diffuse * wg * day + base.g * n * 0.75, 0, 255),
        clampd(base.b * diffuse * wb * day + base.b * n * 1.35, 0, 255)};
}

double star_visibility(const TimeOfDay& tod, double altitude) {
    // Dos caminos las hacen visibles: que sea de noche, o volar tan alto que
    // ya no quede atmosfera que disperse la luz del sol. Los pilotos del U-2
    // veian estrellas a mediodia por la segunda razon.
    const double thin = 1.0 - std::exp(-std::max(altitude, 0.0) / 9000.0);
    const double night = 1.0 - tod.daylight();
    return clampd(std::max(night, std::pow(thin, 2.2)), 0.0, 1.0);
}

}  // namespace su57
