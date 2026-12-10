#include "view/weather_fx.hpp"

#include <rlgl.h>

#include <algorithm>
#include <cmath>

#include "view/renderer.hpp"
#include "view/theme.hpp"

namespace su57 {
namespace {

// Ruido determinista a partir de un indice. Igual que en el bosque y en las
// estrellas: nada de esto se guarda entre ejecuciones, se recalcula.
double hash1(long i, long salt) {
    long h = (i * 73856093L) ^ (salt * 83492791L);
    h = (h ^ (h >> 13)) * 1274126177L;
    return static_cast<double>((h ^ (h >> 16)) & 0xFFFFFF) / 16777216.0;
}

// Envuelve una coordenada dentro de una caja centrada en `c` de semilado `b`.
// Es lo que hace que un punado de gotas parezca lluvia infinita: la que sale
// por un lado reaparece por el contrario, y como todas son iguales, nadie
// nota que son las mismas.
double wrap_around(double v, double c, double b) {
    const double d = v - c;
    if (d > b) return v - 2.0 * b;
    if (d < -b) return v + 2.0 * b;
    return v;
}

double smoothstep(double a, double b, double x) {
    const double t = clampd((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

struct LocalWeather {
    double cover;
    double rain;
    double storm;
};

LocalWeather weather_at(const Environment& env, const Vec3& pos, double time) {
    // Bandas amplias que avanzan sobre el escenario. La deformacion evita
    // que el frente parezca una linea recta y no modifica el modelo de vuelo.
    const double along = (pos.x * 0.8 + pos.y * 0.6) / 100000.0 - time * 0.0005;
    const double across = (pos.x * -0.6 + pos.y * 0.8) / 150000.0 - time * 0.00025;
    const double phase = along + 0.28 * std::sin(2.0 * M_PI * across);
    const double band = 0.5 + 0.5 * std::sin(2.0 * M_PI * phase);
    const double coverage = smoothstep(0.12, 0.88, band);
    return LocalWeather{
        env.cloud_cover * (0.18 + 0.82 * coverage),
        env.rain * smoothstep(0.48, 0.78, coverage),
        env.storm * smoothstep(0.62, 0.90, coverage)};
}

}  // namespace

// ==========================================================================
void CloudLayer::seed(const Vec3& ac_pos, double base_alt) {
    puffs_.clear();
    puffs_.reserve(count);
    for (int i = 0; i < count; ++i) {
        // Cada cumulo es un racimo, no una bola: varias burbujas juntas dan
        // la silueta irregular que tiene una nube de verdad.
        const double a = hash1(i, 1) * 2.0 * M_PI;
        const double r = std::sqrt(hash1(i, 2)) * spread;
        puffs_.push_back(Puff{
            Vec3{ac_pos.x + r * std::cos(a), ac_pos.y + r * std::sin(a),
                 -(base_alt + (hash1(i, 3) - 0.5) * 420.0)},
            160.0 + 320.0 * hash1(i, 4),
            0.42 + 0.22 * hash1(i, 5)});
    }
    init_ = true;
}

void CloudLayer::update(double dt, const Vec3& wind_ned, const Vec3& ac_pos,
                        double base_alt) {
    if (!enabled) return;
    if (!init_ || puffs_.size() != static_cast<std::size_t>(count))
        seed(ac_pos, base_alt);

    for (Puff& p : puffs_) {
        // Las nubes van CON el aire. No es decoracion: es la forma mas
        // directa de ver hacia donde sopla y a que velocidad.
        p.pos += wind_ned * dt;
        p.pos.x = wrap_around(p.pos.x, ac_pos.x, spread);
        p.pos.y = wrap_around(p.pos.y, ac_pos.y, spread);
    }
}

void CloudLayer::draw(const Vec3& ac_pos, double cover,
                      const TimeOfDay& tod) const {
    if (!enabled || cover <= 0.01 || puffs_.empty()) return;

    // La luz que reciben es la del cielo a su altura, no un blanco fijo: al
    // atardecer las nubes se tinen de naranja por abajo antes que el suelo.
    const double day = tod.daylight();
    const SkyColor sun = sun_disc_color(tod);
    const double lit = 0.34 + 0.66 * day;
    const unsigned char alpha =
        static_cast<unsigned char>(clampd(24.0 + 42.0 * cover, 0, 255));
    // Corona superior iluminada por el sol y base inferior en sombra azulada
    const Color crown{
        static_cast<unsigned char>(clampd((212 + 0.24 * sun.r) * lit, 0, 255)),
        static_cast<unsigned char>(clampd((212 + 0.20 * sun.g) * lit, 0, 255)),
        static_cast<unsigned char>(clampd((218 + 0.14 * sun.b) * lit, 0, 255)),
        alpha};
    const Color base{
        static_cast<unsigned char>(clampd((138 + 0.12 * sun.r) * lit, 0, 255)),
        static_cast<unsigned char>(clampd((148 + 0.10 * sun.g) * lit, 0, 255)),
        static_cast<unsigned char>(clampd((170 + 0.10 * sun.b) * lit, 0, 255)),
        static_cast<unsigned char>(clampd(alpha * 0.85, 0, 255))};

    // Sin escritura de profundidad. Son volumenes translucidos que no estan
    // ordenados de lejos a cerca: si escribieran profundidad, la primera que
    // se dibujara borraria las de detras y la capa se llenaria de agujeros.
    rlDisableDepthMask();
    const int shown = static_cast<int>(puffs_.size() * clampd(cover, 0, 1));
    for (int i = 0; i < shown; ++i) {
        const Puff& p = puffs_[i];
        const Vec3 d = p.pos - ac_pos;
        if (glm::length(d) > spread * 1.3) continue;
        // Racimo volumetrico ancho y suave: base en sombra + corona al sol
        const Vector3 c = to_rl(p.pos);
        static const double DX[6] = { 0.00,  0.88, -0.82,  0.40, -0.45,  0.10};
        static const double DY[6] = {-0.14, -0.10, -0.12,  0.16,  0.12,  0.28};
        static const double DZ[6] = { 0.00,  0.34,  0.46, -0.58, -0.36,  0.12};
        static const double SC[6] = { 1.15,  0.82,  0.78,  0.70,  0.72,  0.86};
        for (int k = 0; k < 6; ++k) {
            const float r = static_cast<float>(p.radius * SC[k]);
            rlPushMatrix();
            rlTranslatef(c.x + static_cast<float>(DX[k] * p.radius),
                         c.y + static_cast<float>(DY[k] * p.radius * p.squash),
                         c.z + static_cast<float>(DZ[k] * p.radius));
            rlScalef(1.15f, static_cast<float>(p.squash * 0.78), 1.15f);
            DrawSphereEx(Vector3{0, 0, 0}, r, 9, 12, (k >= 3) ? crown : base);
            rlPopMatrix();
        }
    }
    rlEnableDepthMask();
}

// ==========================================================================
void RainField::update(double dt, const Vec3& eye, const Vec3& vel_ned,
                       const Vec3& wind_ned, double intensity) {
    if (intensity <= 0.01) { init_ = false; return; }
    eye_ = eye;
    if (!init_ || drops_.size() != static_cast<std::size_t>(count)) {
        drops_.clear();
        drops_.reserve(count);
        for (int i = 0; i < count; ++i)
            drops_.push_back(Vec3{eye.x + (hash1(i, 1) * 2.0 - 1.0) * box,
                                  eye.y + (hash1(i, 2) * 2.0 - 1.0) * box,
                                  eye.z + (hash1(i, 3) * 2.0 - 1.0) * box});
        init_ = true;
    }

    // Velocidad terminal de una gota de lluvia: ~9 m/s. No es un numero
    // inventado, sale de igualar peso y resistencia para un diametro de 2 mm.
    const Vec3 fall{wind_ned.x, wind_ned.y, 9.0};
    for (Vec3& d : drops_) {
        d += fall * dt;
        d.x = wrap_around(d.x, eye.x, box);
        d.y = wrap_around(d.y, eye.y, box);
        d.z = wrap_around(d.z, eye.z, box);
    }
}

void RainField::draw(double intensity, const Vec3& vel_ned,
                     const Vec3& wind_ned) const {
    if (intensity <= 0.01 || drops_.empty()) return;

    // La direccion del trazo es la del aire RESPECTO AL AVION. Por eso a
    // 300 m/s la lluvia no cae: pasa de frente, casi horizontal. Volando
    // rapido, la lluvia se ve como rayas hacia atras, no como gotas.
    Vec3 rel = Vec3{wind_ned.x, wind_ned.y, 9.0} - vel_ned;
    const double n = glm::length(rel);
    if (n < 1e-3) return;
    rel /= n;
    // Traza mas larga cuanto mas rapido pasa el aire, hasta un limite
    const double len = clampd(n * 0.055, 0.6, 9.0);

    const unsigned char a =
        static_cast<unsigned char>(clampd(70.0 + 130.0 * intensity, 0, 255));
    const Color col{168, 190, 214, a};
    const int shown = static_cast<int>(drops_.size() * clampd(intensity, 0, 1));
    // Cada gota es una tira fina que mira a la camara, no una linea GL: una
    // linea mide 1 px sea cual sea la resolucion y en Windows con pantallas
    // de 1080p o mas la lluvia quedaba casi invisible.
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    const double half_w = 0.045;
    for (int i = 0; i < shown; ++i) {
        const Vec3 a0 = drops_[i];
        const Vec3 to_eye = a0 - eye_;
        Vec3 side = glm::cross(rel, to_eye);
        const double sl = glm::length(side);
        if (sl < 1e-6) continue;
        side *= half_w / sl;
        // Mas ancha cuanto mas lejos, para que no desaparezca a 30 m
        const double dist = glm::length(to_eye);
        side *= (1.0 + dist * 0.06);
        const Vec3 b0 = a0 + rel * len;
        const Vector3 p0 = to_rl(a0 - side), p1 = to_rl(a0 + side);
        const Vector3 p2 = to_rl(b0 + side), p3 = to_rl(b0 - side);
        DrawTriangle3D(p0, p1, p2, col);
        DrawTriangle3D(p0, p2, p3, col);
    }
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

// ==========================================================================
void Lightning::update(double dt, double storm) {
    flash_ = std::max(0.0, flash_ - dt * 3.2);
    if (storm <= 0.01) return;
    next_ -= dt * storm;
    if (next_ <= 0.0) {
        flash_ = 0.55 + 0.45 * hash1(static_cast<long>(GetTime() * 1000.0), 7);
        // Entre 1,5 y 9 s, mas seguidos cuanto mas fuerte la tormenta
        next_ = 1.5 + 7.5 * hash1(static_cast<long>(GetTime() * 997.0), 11);
    }
}

void Lightning::draw(Rectangle view) const {
    if (flash_ <= 0.01) return;
    // Solo el destello, no el rayo. Desde dentro de una cabina, de un
    // relampago se percibe sobre todo que TODO se ilumina un instante; ver
    // la descarga en si es lo raro.
    const unsigned char a = static_cast<unsigned char>(clampd(flash_ * 165.0,
                                                             0, 255));
    DrawRectangleRec(view, Color{226, 232, 246, a});
}

// ==========================================================================
void WeatherFX::update(double dt, const Environment& env, const Vec3& ac_pos,
                       const Vec3& eye, const Vec3& vel_ned) {
    weather_time_ += std::max(0.0, dt);
    const LocalWeather local = weather_at(env, ac_pos, weather_time_);
    const Vec3 wind = env.wind.mean_wind(-ac_pos.z);
    clouds.update(dt, wind, ac_pos, env.cloud_base);
    rain.update(dt, eye, vel_ned, wind, local.rain);
    lightning.update(dt, local.storm);
}

void WeatherFX::draw_world(const Environment& env, const Vec3& ac_pos,
                           const Vec3& vel_ned, const TimeOfDay& tod) const {
    const LocalWeather local = weather_at(env, ac_pos, weather_time_);
    clouds.draw(ac_pos, local.cover, tod);
    rain.draw(local.rain, vel_ned, env.wind.mean_wind(-ac_pos.z));
}

void WeatherFX::draw_screen(const Environment& env, Rectangle view) const {
    lightning.draw(view);
}

}  // namespace su57
