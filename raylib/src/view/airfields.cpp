#include "view/airfields.hpp"

#include <algorithm>
#include <cmath>

#include "view/renderer.hpp"
#include "view/theme.hpp"

namespace su57 {
namespace {

// Colores normalizados de la aviacion real. No son decorativos: cada uno
// significa una cosa concreta y el piloto los lee sin pensar.
constexpr Color LUZ_BORDE   = {255, 246, 214, 255};  // blanco: borde de pista
constexpr Color LUZ_UMBRAL  = { 40, 255, 120, 255};  // verde: umbral, aterriza
constexpr Color LUZ_FIN     = {255,  48,  32, 255};  // rojo: fin de pista
constexpr Color LUZ_EJE     = {180, 220, 255, 255};  // eje central
constexpr Color LUZ_FARO    = { 60, 255, 160, 255};  // faro de aerodromo

// Dos triangulos horizontales que forman un rectangulo, dado su centro, sus
// dos semiejes y la cota.
void quad(const Vec3& c, const Vec3& u, const Vec3& v, Color col) {
    const Vec3 a = c - u - v, b = c + u - v, d = c + u + v, e = c - u + v;
    DrawTriangle3D(to_rl(a), to_rl(b), to_rl(d), col);
    DrawTriangle3D(to_rl(a), to_rl(d), to_rl(e), col);
    // Tambien por debajo: al pasar por encima con alabeo fuerte se ve el
    // dorso, y una pista que desaparece al invertir el avion desconcierta.
    DrawTriangle3D(to_rl(a), to_rl(d), to_rl(b), col);
    DrawTriangle3D(to_rl(a), to_rl(e), to_rl(d), col);
}

}  // namespace

// --------------------------------------------------------------------------
Airfields::Airfields(const Terrain& terrain) {
    // Emplazamientos escogidos sobre el relieve que ya existe. Ver la
    // cabecera de core/world.hpp para el mapa del escenario.
    fields_ = {
        {"COSTA NORTE",   9600.0,  -3200.0,  10.0 * D2R, 2400.0, 24.0, 0.0, true},
        {"VALLE DEL RIO", 17500.0,  2600.0, 340.0 * D2R, 1800.0, 20.0, 0.0, true},
        {"MESETA ALTA",   41000.0, -8200.0,  55.0 * D2R, 1500.0, 20.0, 0.0, true},
    };
    for (Airfield& f : fields_) {
        // La cota se toma en el CENTRO de la pista y luego se aplana todo a
        // ella: una pista real es un plano, no sigue el terreno. Que el
        // terreno de debajo no coincida exactamente es aceptable; que la
        // pista ondule, no.
        const double cn = f.north + std::cos(f.heading) * f.length * 0.5;
        const double ce = f.east + std::sin(f.heading) * f.length * 0.5;
        f.elevation = std::max(terrain.height(cn, ce), 4.0);
    }
}

// --------------------------------------------------------------------------
bool Airfields::surface_at(double n, double e, double& height_out) const {
    for (const Airfield& f : fields_) {
        // Al marco de la pista: `s` a lo largo, `t` a lo ancho.
        const double dn = n - f.north, de = e - f.east;
        const double c = std::cos(f.heading), s = std::sin(f.heading);
        const double along = dn * c + de * s;
        const double across = -dn * s + de * c;
        if (along < 0.0 || along > f.length) continue;
        if (std::fabs(across) > f.half_w) continue;
        height_out = f.elevation;
        return true;
    }
    return false;
}

// --------------------------------------------------------------------------
// Encola una baliza. El halo es lo que hace que una luz se vea desde 10 km
// siendo, en pixeles, mas pequena que uno.
void Airfields::flush_lights() {
    if (lights_.empty()) return;
    // Halos primero, todos dentro de UN solo bloque aditivo.
    BeginBlendMode(BLEND_ADDITIVE);
    for (const Light& l : lights_)
        for (int i = 3; i >= 2; --i)
            DrawSphereEx(to_rl(l.pos), static_cast<float>(l.size * i * 1.9),
                         4, 6,
                         Color{l.col.r, l.col.g, l.col.b,
                               static_cast<unsigned char>(
                                   clampd(78.0 * l.glow / i, 0, 255))});
    EndBlendMode();
    // Y despues los nucleos solidos, ya sin cambiar de modo.
    for (const Light& l : lights_)
        DrawSphereEx(to_rl(l.pos), static_cast<float>(l.size), 4, 6, l.col);
    lights_.clear();
}

void Airfields::draw_one(const Airfield& f, const TimeOfDay& tod, double dist,
                         bool lights) {
    const double c = std::cos(f.heading), s = std::sin(f.heading);
    const Vec3 fwd{c, s, 0.0};             // a lo largo de la pista
    const Vec3 side{-s, c, 0.0};           // a lo ancho
    const double z = -f.elevation;
    const Vec3 head{f.north, f.east, z};   // umbral
    const Vec3 mid = head + fwd * (f.length * 0.5);

    // --- Asfalto ----------------------------------------------------------
    // Un gris que oscurece de noche: el asfalto no emite luz propia.
    const double day = clampd(tod.daylight(), 0.0, 1.0);
    const double k = 0.30 + 0.70 * day;
    const Color asfalto{static_cast<unsigned char>(46 * k + 6),
                        static_cast<unsigned char>(48 * k + 7),
                        static_cast<unsigned char>(54 * k + 8), 255};
    quad(mid, fwd * (f.length * 0.5), side * f.half_w, asfalto);

    // Explanada de estacionamiento, a un lado
    const Color plataforma{static_cast<unsigned char>(38 * k + 6),
                           static_cast<unsigned char>(40 * k + 7),
                           static_cast<unsigned char>(45 * k + 8), 255};
    quad(mid + side * (f.half_w + 70.0), fwd * (f.length * 0.22),
         side * 62.0, plataforma);

    // --- Marcas de pintura -------------------------------------------------
    const Color pintura{static_cast<unsigned char>(214 * k + 20),
                        static_cast<unsigned char>(218 * k + 20),
                        static_cast<unsigned char>(206 * k + 20), 255};
    // Eje central a trazos, 30 m de raya y 20 de hueco, como el reglamento
    for (double d = 60.0; d < f.length - 60.0; d += 50.0)
        quad(head + fwd * (d + 15.0), fwd * 15.0, side * 0.9, pintura);
    // Umbral: las barras que marcan donde empieza lo utilizable
    for (int i = -3; i <= 3; ++i) {
        if (i == 0) continue;
        quad(head + fwd * 26.0 + side * (i * f.half_w / 4.2),
             fwd * 18.0, side * 1.6, pintura);
    }
    // Bordes
    quad(mid + side * (f.half_w - 1.2), fwd * (f.length * 0.5), side * 0.7,
         pintura);
    quad(mid - side * (f.half_w - 1.2), fwd * (f.length * 0.5), side * 0.7,
         pintura);

    // --- Balizas ----------------------------------------------------------
    if (lights) {
        const double sz = clampd(dist * 0.0016, 1.1, 9.0);
        // Borde: cada 60 m a ambos lados
        for (double d = 0.0; d <= f.length; d += 60.0) {
            const Vec3 p = head + fwd * d;
            lights_.push_back(Light{p + side * f.half_w + Vec3{0, 0, -1.2},
                                    sz, 1.0, LUZ_BORDE});
            lights_.push_back(Light{p - side * f.half_w + Vec3{0, 0, -1.2},
                                    sz, 1.0, LUZ_BORDE});
        }
        // Umbral verde y fin rojo: dicen por que extremo se entra
        for (int i = -2; i <= 2; ++i) {
            lights_.push_back(Light{
                head + side * (i * f.half_w / 2.4) + Vec3{0, 0, -1.2},
                sz * 1.15, 1.5, LUZ_UMBRAL});
            lights_.push_back(Light{
                head + fwd * f.length + side * (i * f.half_w / 2.4)
                + Vec3{0, 0, -1.2}, sz * 1.15, 1.5, LUZ_FIN});
        }
        // Eje central, mas juntas
        for (double d = 30.0; d < f.length; d += 90.0)
            lights_.push_back(Light{head + fwd * d + Vec3{0, 0, -0.9},
                                    sz * 0.7, 0.7, LUZ_EJE});

        // Aproximacion: hilera de luces ANTES del umbral, alineada con la
        // pista. Es lo que permite encontrar la cabecera de noche desde
        // varios kilometros, cuando la pista aun no se distingue.
        for (double d = 90.0; d <= 630.0; d += 90.0)
            lights_.push_back(Light{head - fwd * d + Vec3{0, 0, -1.4},
                                    sz * 0.95, 1.2, LUZ_BORDE});
    }

    // --- Torre de control --------------------------------------------------
    if (!f.tower) return;
    const Vec3 base = mid + side * (f.half_w + 46.0);
    const double alt = 26.0;
    const Color hormigon{static_cast<unsigned char>(96 * k + 10),
                         static_cast<unsigned char>(100 * k + 11),
                         static_cast<unsigned char>(104 * k + 12), 255};
    DrawCylinderEx(to_rl(base), to_rl(base + Vec3{0, 0, -alt}), 4.6f, 3.4f, 8,
                   hormigon);
    // Cabina acristalada, mas ancha que el fuste
    DrawCylinderEx(to_rl(base + Vec3{0, 0, -alt}),
                   to_rl(base + Vec3{0, 0, -(alt + 7.0)}), 7.6f, 6.4f, 8,
                   Color{static_cast<unsigned char>(60 * k + 20),
                         static_cast<unsigned char>(90 * k + 30),
                         static_cast<unsigned char>(110 * k + 40), 255});

    if (!lights) return;
    // Faro rotativo. Un aerodromo real lleva uno que gira a ~12 vueltas por
    // minuto y se ve desde el aire mucho antes que la pista. El haz se dibuja
    // como un cono aditivo que barre el cielo.
    const Vec3 top = base + Vec3{0, 0, -(alt + 9.0)};
    lights_.push_back(Light{top, 2.2, 2.2, LUZ_FARO});
    const double ang = GetTime() * 1.25;      // 12 vueltas por minuto
    const Vec3 dir{std::cos(ang), std::sin(ang), -0.18};
    BeginBlendMode(BLEND_ADDITIVE);
    for (int i = 3; i >= 1; --i)
        DrawCylinderEx(to_rl(top), to_rl(top + dir * 900.0),
                       0.6f * i, 26.0f * i, 5,
                       Color{LUZ_FARO.r, LUZ_FARO.g, LUZ_FARO.b,
                             static_cast<unsigned char>(15 / i)});
    EndBlendMode();
    // Luces rojas de obstaculo, como en cualquier estructura alta
    if ((static_cast<int>(GetTime() * 1.2) % 2) == 0)
        lights_.push_back(Light{base + Vec3{0, 0, -(alt + 7.4)},
                                1.3, 1.4, LUZ_FIN});
}

// --------------------------------------------------------------------------
void Airfields::draw(const Vec3& ac_pos, const TimeOfDay& tod,
                     double view_dist) {
    // Se encienden cuando la luz natural baja, no a una hora fija: es la
    // misma condicion que usa un aerodromo de verdad.
    const bool lights = lights_forced || tod.daylight() < 0.42;
    for (const Airfield& f : fields_) {
        const Vec3 c{f.north + std::cos(f.heading) * f.length * 0.5,
                     f.east + std::sin(f.heading) * f.length * 0.5,
                     -f.elevation};
        const double d = glm::length(c - ac_pos);
        if (d > view_dist * 1.1) continue;
        draw_one(f, tod, d, lights);
    }
    // Un solo vaciado para las balizas de TODAS las pistas.
    flush_lights();
}

}  // namespace su57
