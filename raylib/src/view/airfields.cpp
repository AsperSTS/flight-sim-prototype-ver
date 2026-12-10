#include "view/airfields.hpp"

#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstring>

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

// Acumulador de geometria para construir una malla estatica una sola vez.
// Las caras horizontales se emiten por ambos lados, como hacia el quad
// inmediato anterior: al invertir el avion la pista no debe desaparecer.
struct MeshAccum {
    std::vector<float> v;
    std::vector<unsigned char> c;
    std::vector<unsigned short> i;

    void quad(const Vec3& center, const Vec3& u, const Vec3& w, Color col) {
        const unsigned short base = static_cast<unsigned short>(v.size() / 3);
        const Vec3 p[4] = {center - u - w, center + u - w,
                           center + u + w, center - u + w};
        for (const Vec3& q : p) {
            const Vector3 r = to_rl(q);
            v.push_back(r.x);
            v.push_back(r.y);
            v.push_back(r.z);
        }
        for (int k = 0; k < 4; ++k) {
            c.push_back(col.r);
            c.push_back(col.g);
            c.push_back(col.b);
            c.push_back(col.a);
        }
        // Dos triangulos por delante y dos por detras.
        const unsigned short idx[12] = {0, 1, 2, 0, 2, 3,
                                        0, 2, 1, 0, 3, 2};
        for (unsigned short k : idx)
            i.push_back(static_cast<unsigned short>(base + k));
    }

    void cylinder(const Vec3& a, const Vec3& b, float ra, float rb, int seg,
                  Color col) {
        const Vec3 d = b - a;
        const double len = glm::length(d);
        if (len < 1e-6 || seg < 3) return;
        const Vec3 ax = d / len;
        const Vec3 ref = (std::fabs(ax.z) < 0.9) ? Vec3{0.0, 0.0, 1.0}
                                                 : Vec3{1.0, 0.0, 0.0};
        Vec3 u = glm::cross(ax, ref);
        const double ul = glm::length(u);
        if (ul < 1e-9) return;
        u /= ul;
        const Vec3 w = glm::cross(ax, u);

        const unsigned short base = static_cast<unsigned short>(v.size() / 3);
        for (int k = 0; k <= seg; ++k) {
            const double ang = 2.0 * M_PI * k / seg;
            const Vec3 r = u * std::cos(ang) + w * std::sin(ang);
            const Vector3 p0 = to_rl(a + r * static_cast<double>(ra));
            const Vector3 p1 = to_rl(b + r * static_cast<double>(rb));
            v.push_back(p0.x); v.push_back(p0.y); v.push_back(p0.z);
            v.push_back(p1.x); v.push_back(p1.y); v.push_back(p1.z);
            for (int q = 0; q < 2; ++q) {
                c.push_back(col.r);
                c.push_back(col.g);
                c.push_back(col.b);
                c.push_back(col.a);
            }
        }
        for (int k = 0; k < seg; ++k) {
            const unsigned short a0 = static_cast<unsigned short>(base + k * 2);
            const unsigned short b0 = static_cast<unsigned short>(a0 + 1);
            const unsigned short a1 = static_cast<unsigned short>(a0 + 2);
            const unsigned short b1 = static_cast<unsigned short>(a1 + 1);
            i.push_back(a0); i.push_back(b1); i.push_back(b0);
            i.push_back(a0); i.push_back(a1); i.push_back(b1);
        }
    }
};

void upload_mesh(MeshAccum& acc, Mesh& mesh) {
    mesh = {};
    if (acc.v.empty() || acc.i.empty()) return;
    mesh.vertexCount = static_cast<int>(acc.v.size() / 3);
    mesh.triangleCount = static_cast<int>(acc.i.size() / 3);

    mesh.vertices = static_cast<float*>(MemAlloc(acc.v.size() * sizeof(float)));
    std::memcpy(mesh.vertices, acc.v.data(), acc.v.size() * sizeof(float));
    mesh.colors = static_cast<unsigned char*>(MemAlloc(acc.c.size()));
    std::memcpy(mesh.colors, acc.c.data(), acc.c.size());
    mesh.indices = static_cast<unsigned short*>(
        MemAlloc(acc.i.size() * sizeof(unsigned short)));
    std::memcpy(mesh.indices, acc.i.data(), acc.i.size() * sizeof(unsigned short));

    UploadMesh(&mesh, false);
}

}  // namespace

// --------------------------------------------------------------------------
Airfields::~Airfields() {
    for (FieldGfx& g : gfx_)
        if (g.ready) UnloadMesh(g.mesh);
    if (light_tex_ready_) UnloadTexture(light_tex_);
    if (material_ready_) UnloadMaterial(material_);
}

void Airfields::reset() {
    for (FieldGfx& g : gfx_)
        if (g.ready) UnloadMesh(g.mesh);
    gfx_.clear();
    fields_.clear();
    built_ = false;
}

void Airfields::build() const {
    if (built_) return;
    built_ = true;
    // 10 bases y pistas repartidas por todo el mundo (costa, canones, salar, volcan, fiordos).
    static const char* NAMES[10] = {
        "BASE COSTA SUR", "VALLE INTERIOR", "MESETA ALTA", "BASE NORTE", "BAHIA ESTE",
        "PISTA CANON ROJO", "BASE SALAR", "CALDERA VOLCAN", "FIORDO OESTE", "ATOLON SUR"
    };
    static const double LEN[10]    = {2400.0, 2100.0, 1850.0, 2300.0, 1950.0,
                                      2000.0, 2600.0, 1800.0, 2150.0, 1900.0};
    static const double HALF_W[10] = {  24.0,   22.0,   20.0,   24.0,   20.0,
                                        22.0,   26.0,   20.0,   22.0,   20.0};

    const std::vector<Terrain::StripSite> sites = terrain_->strip_sites(10);
    for (std::size_t k = 0; k < sites.size() && k < 10; ++k) {
        const Terrain::StripSite& s = sites[k];
        const double len = LEN[k];
        // `north`/`east` son el UMBRAL; el candidato es el centro de pista.
        const double cn = std::cos(s.heading) * len * 0.5;
        const double ce = std::sin(s.heading) * len * 0.5;
        Airfield f{NAMES[k], s.north - cn, s.east - ce, s.heading,
                   len, HALF_W[k], 0.0, k < 7, k == 0};
        // La cota se toma en el centro de la pista y se aplana todo a ella.
        f.elevation = std::max(s.elevation, 4.0);
        fields_.push_back(f);
    }
}

// --------------------------------------------------------------------------
bool Airfields::surface_at(double n, double e, double& height_out) const {
    build();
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
void Airfields::ensure_material() {
    if (material_ready_) return;
    material_ = LoadMaterialDefault();
    material_ready_ = true;
}

void Airfields::ensure_light_tex() {
    if (light_tex_ready_) return;
    Image img = GenImageGradientRadial(64, 64, 0.0f, WHITE,
                                       Color{255, 255, 255, 0});
    light_tex_ = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(light_tex_, TEXTURE_FILTER_BILINEAR);
    light_tex_ready_ = true;
}

// Encola una baliza. El halo es lo que hace que una luz se vea desde 10 km
// siendo, en pixeles, mas pequena que uno.
void Airfields::flush_lights(const Camera3D& cam) {
    if (lights_.empty() && beams_.empty()) return;
    // Crear la textura ANTES de abrir el lote: LoadTextureFromImage cambia el
    // estado de textura y no debe hacerlo en mitad de un BeginBlendMode.
    ensure_light_tex();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);

    // Haces de los faros giratorios.
    for (const Beam& b : beams_)
        for (int i = 3; i >= 1; --i)
            DrawCylinderEx(to_rl(b.top), to_rl(b.top + b.dir * 900.0),
                           0.6f * i, 26.0f * i, 5,
                           Color{LUZ_FARO.r, LUZ_FARO.g, LUZ_FARO.b,
                                 static_cast<unsigned char>(15 / i)});

    // Halos y nucleos, todos dentro del mismo lote aditivo. Un billboard
    // cuesta cuatro vertices; una esfera procedural costaba generar la malla
    // entera en la CPU en cada llamada.
    for (const Light& l : lights_)
        DrawBillboard(cam, light_tex_, to_rl(l.pos),
                      static_cast<float>(l.size * 6.0),
                      Color{l.col.r, l.col.g, l.col.b,
                            static_cast<unsigned char>(
                                clampd(78.0 * l.glow, 0, 255))});
    for (const Light& l : lights_)
        DrawBillboard(cam, light_tex_, to_rl(l.pos),
                      static_cast<float>(l.size * 2.2), l.col);

    EndBlendMode();
    rlEnableDepthMask();
    lights_.clear();
    beams_.clear();
}

void Airfields::draw_one(const Airfield& f, const Vec3& ac_pos,
                         const TimeOfDay& tod, double dist, bool lights,
                         FieldGfx& gfx) {
    const double c = std::cos(f.heading), s = std::sin(f.heading);
    const Vec3 fwd{c, s, 0.0};             // a lo largo de la pista
    const Vec3 side{-s, c, 0.0};           // a lo ancho
    const double z = -f.elevation;
    const Vec3 head{f.north, f.east, z};   // umbral
    const Vec3 mid = head + fwd * (f.length * 0.5);

    const double day = clampd(tod.daylight(), 0.0, 1.0);

    // La geometria estatica se reconstruye solo cuando cambia la luz del dia.
    // El umbral de 0.04 evita rehacerla en cada fotograma por un cambio
    // imperceptible; el coste de una reconstruccion son unas decenas de
    // microsegundos por pista.
    if (!gfx.ready || std::fabs(day - gfx.day) > 0.04) {
        if (gfx.ready) {
            UnloadMesh(gfx.mesh);
            gfx.mesh = {};
            gfx.ready = false;
        }

        MeshAccum acc;
        const double k = 0.30 + 0.70 * day;

        // --- Asfalto ------------------------------------------------------
        const Color asfalto{static_cast<unsigned char>(46 * k + 6),
                            static_cast<unsigned char>(48 * k + 7),
                            static_cast<unsigned char>(54 * k + 8), 255};
        acc.quad(mid, fwd * (f.length * 0.5), side * f.half_w, asfalto);

        // Explanada de estacionamiento y calle de rodaje de conexion
        const Color plataforma{static_cast<unsigned char>(38 * k + 6),
                               static_cast<unsigned char>(40 * k + 7),
                               static_cast<unsigned char>(45 * k + 8), 255};
        const Vec3 apron_c = mid + side * (f.half_w + 74.0);
        acc.quad(apron_c, fwd * (f.length * 0.22), side * 58.0, plataforma);
        for (double off : {-f.length * 0.16, f.length * 0.16})
            acc.quad(mid + fwd * off + side * (f.half_w + 18.0),
                     fwd * 14.0, side * 18.0, plataforma);

        // 3 refugios/hangares reforzados en la plataforma
        const Color hangar_col{static_cast<unsigned char>(64 * k + 8),
                               static_cast<unsigned char>(68 * k + 9),
                               static_cast<unsigned char>(72 * k + 10), 255};
        const Color hangar_roof{static_cast<unsigned char>(46 * k + 6),
                                static_cast<unsigned char>(52 * k + 8),
                                static_cast<unsigned char>(56 * k + 9), 255};
        for (int h = -1; h <= 1; ++h) {
            const Vec3 hc = apron_c + fwd * (h * 68.0) + side * 34.0;
            acc.quad(hc + Vec3{0, 0, -11.0}, fwd * 18.0, side * 16.0, hangar_roof);
            acc.quad(hc + fwd * 18.0 + Vec3{0, 0, -5.5}, side * 16.0,
                     Vec3{0, 0, 5.5}, hangar_col);
            acc.quad(hc - fwd * 18.0 + Vec3{0, 0, -5.5}, side * 16.0,
                     Vec3{0, 0, 5.5}, hangar_col);
            acc.quad(hc + side * 16.0 + Vec3{0, 0, -5.5}, fwd * 18.0,
                     Vec3{0, 0, 5.5}, hangar_col);
        }

        // --- Marcas de pintura -------------------------------------------
        const Color pintura{static_cast<unsigned char>(214 * k + 20),
                            static_cast<unsigned char>(218 * k + 20),
                            static_cast<unsigned char>(206 * k + 20), 255};
        for (double d = 60.0; d < f.length - 60.0; d += 50.0)
            acc.quad(head + fwd * (d + 15.0), fwd * 15.0, side * 0.9, pintura);
        for (double end_d : {26.0, f.length - 26.0}) {
            for (int i = -3; i <= 3; ++i) {
                if (i == 0) continue;
                acc.quad(head + fwd * end_d + side * (i * f.half_w / 4.2),
                         fwd * 18.0, side * 1.6, pintura);
            }
        }
        for (int sgn : {-1, 1}) {
            acc.quad(head + fwd * 280.0 + side * (sgn * f.half_w * 0.45),
                     fwd * 24.0, side * 3.8, pintura);
            acc.quad(head + fwd * (f.length - 280.0) + side * (sgn * f.half_w * 0.45),
                     fwd * 24.0, side * 3.8, pintura);
        }
        acc.quad(mid + side * (f.half_w - 1.2), fwd * (f.length * 0.5), side * 0.7,
                 pintura);
        acc.quad(mid - side * (f.half_w - 1.2), fwd * (f.length * 0.5), side * 0.7,
                 pintura);

        // --- Torre de control --------------------------------------------
        if (f.tower) {
            const Vec3 base = mid + side * (f.half_w + 46.0);
            const double alt = 26.0;
            const Color hormigon{static_cast<unsigned char>(96 * k + 10),
                                 static_cast<unsigned char>(100 * k + 11),
                                 static_cast<unsigned char>(104 * k + 12), 255};
            acc.cylinder(base, base + Vec3{0, 0, -alt}, 4.6f, 3.4f, 8, hormigon);
            acc.cylinder(base + Vec3{0, 0, -alt},
                         base + Vec3{0, 0, -(alt + 7.0)}, 7.6f, 6.4f, 8,
                         Color{static_cast<unsigned char>(60 * k + 20),
                               static_cast<unsigned char>(90 * k + 30),
                               static_cast<unsigned char>(110 * k + 40), 255});
        }

        upload_mesh(acc, gfx.mesh);
        gfx.day = day;
        gfx.ready = true;
    }

    DrawMesh(gfx.mesh, material_, MatrixIdentity());

    // --- PAPI (4 luces de senda de planeo de 3 grados) --------------------
    // Solo cerca: a 15 km una luz de 2 m es menos de un pixel.
    if (dist < 15000.0) {
        const Vec3 tdz = head + fwd * 280.0;
        const Vec3 rel = ac_pos - tdz;
        const double horiz = std::max(1.0, std::hypot(rel.x, rel.y));
        const double alt_above = std::max(0.0, (-ac_pos.z) - f.elevation);
        const double glide_deg = std::atan2(alt_above, horiz) * (180.0 / M_PI);
        static const double PAPI_ANG[4] = {2.5, 2.83, 3.17, 3.5};
        const double psz = clampd(dist * 0.0018, 1.3, 8.0);
        for (int i = 0; i < 4; ++i) {
            const Color pc = (glide_deg >= PAPI_ANG[i])
                ? Color{255, 250, 235, 255}
                : Color{255,  45,  32, 255};
            lights_.push_back(Light{
                tdz - side * (f.half_w + 10.0 + i * 6.5) + Vec3{0, 0, -1.6},
                psz, 1.45, pc});
        }
    }

    // --- Balizas ----------------------------------------------------------
    // El halo de una baliza se ve de noche desde varios kilometros. Mas alla
    // no aporta nada y suma cientos de billboards por frame.
    if (lights && dist < 35000.0) {
        const double sz = clampd(dist * 0.0016, 1.1, 9.0);
        for (double d = 0.0; d <= f.length; d += 60.0) {
            const Vec3 p = head + fwd * d;
            lights_.push_back(Light{p + side * f.half_w + Vec3{0, 0, -1.2},
                                    sz, 1.0, LUZ_BORDE});
            lights_.push_back(Light{p - side * f.half_w + Vec3{0, 0, -1.2},
                                    sz, 1.0, LUZ_BORDE});
        }
        for (int i = -2; i <= 2; ++i) {
            lights_.push_back(Light{
                head + side * (i * f.half_w / 2.4) + Vec3{0, 0, -1.2},
                sz * 1.15, 1.5, LUZ_UMBRAL});
            lights_.push_back(Light{
                head + fwd * f.length + side * (i * f.half_w / 2.4)
                + Vec3{0, 0, -1.2}, sz * 1.15, 1.5, LUZ_FIN});
        }
        for (double d = 30.0; d < f.length; d += 90.0)
            lights_.push_back(Light{head + fwd * d + Vec3{0, 0, -0.9},
                                    sz * 0.7, 0.7, LUZ_EJE});
        for (double d = 90.0; d <= 630.0; d += 90.0)
            lights_.push_back(Light{head - fwd * d + Vec3{0, 0, -1.4},
                                    sz * 0.95, 1.2, LUZ_BORDE});
    }

    // --- Faro rotativo ----------------------------------------------------
    if (!f.tower || !lights || dist >= 35000.0) return;
    const Vec3 base = mid + side * (f.half_w + 46.0);
    const double alt = 26.0;
    const Vec3 top = base + Vec3{0, 0, -(alt + 9.0)};
    lights_.push_back(Light{top, 2.2, 2.2, LUZ_FARO});
    const double ang = GetTime() * 1.25;      // 12 vueltas por minuto
    beams_.push_back(Beam{top, Vec3{std::cos(ang), std::sin(ang), -0.18}});
    if ((static_cast<int>(GetTime() * 1.2) % 2) == 0)
        lights_.push_back(Light{base + Vec3{0, 0, -(alt + 7.4)},
                                1.3, 1.4, LUZ_FIN});
}

// --------------------------------------------------------------------------
void Airfields::draw(const Vec3& ac_pos, const TimeOfDay& tod,
                     double view_dist, const Camera3D& cam) {
    build();
    if (gfx_.size() != fields_.size()) gfx_.resize(fields_.size());
    ensure_material();
    // Se encienden cuando la luz natural baja, no a una hora fija: es la
    // misma condicion que usa un aerodromo de verdad.
    const bool lights = lights_forced || tod.daylight() < 0.42;
    const double max_dist = std::min(view_dist * 1.1, 45000.0);
    for (std::size_t i = 0; i < fields_.size(); ++i) {
        const Airfield& f = fields_[i];
        const Vec3 c{f.north + std::cos(f.heading) * f.length * 0.5,
                     f.east + std::sin(f.heading) * f.length * 0.5,
                     -f.elevation};
        const double d = glm::length(c - ac_pos);
        if (d > max_dist) continue;
        draw_one(f, ac_pos, tod, d, lights, gfx_[i]);
    }
    // Un solo vaciado para las balizas de TODAS las pistas.
    flush_lights(cam);
}

}  // namespace su57
