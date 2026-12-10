// Dibujo del combate: cazas, misiles, trazadoras, bengalas, explosiones y
// particulas. Vive aparte de sim_loop.cpp para que la parte de simulacion no
// se mezcle con la de "como se ve".
//
// Orden de dibujo, y por que:
//   1. GEOMETRIA OPACA con Z-buffer: cazas, misiles, blancos de superficie.
//   2. EFECTOS TRANSLUCIDOS sin escribir profundidad: estelas, humo, fuego,
//      trazadoras y bengalas. Escribir Z en un efecto translucido hace que
//      tape lo que tiene detras con un recorte duro.
//
// La mezcla ADITIVA es la que corresponde a la luz: dos fuentes que se
// solapan suman brillo. Con el posproceso de bloom, lo aditivo brillante
// sangra alrededor y es lo que vende una trazadora o una bengala.

#include "app/gamepad_fix.hpp"
#include "app/sim_loop.hpp"

#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>

#include "view/pw/pw_assets.hpp"
#include "view/theme.hpp"
#include "view/ui.hpp"

namespace su57 {

namespace {

const Vec3 UP{0.0, 0.0, -1.0};

// Resplandor aditivo a lo largo de un segmento (capas de radio creciente y
// alfa decreciente, que es lo que se percibe como "glow").
//
// NO cambia el modo de mezcla: el llamador abre un solo bloque aditivo para
// todo el grupo. Antes cada segmento hacia su propio BeginBlendMode y cada
// cambio vaciaba el lote de rlgl, lo que costaba mas que dibujar.
void glow_segment(const Vec3& a, const Vec3& b, double radius, Color col,
                  int layers = 3, double alpha = 1.0) {
    const Vector3 ra = to_rl(a), rb = to_rl(b);
    for (int i = layers; i >= 1; --i) {
        const float r = static_cast<float>(radius * i);
        const double k = alpha * std::pow(1.0 - (i - 1.0) / layers, 2.0) * 0.85;
        DrawCylinderEx(ra, rb, r, r, 6,
                       Color{col.r, col.g, col.b,
                             static_cast<unsigned char>(clampd(col.a * k, 0, 255))});
    }
}

Vec3 unit_or(const Vec3& v, const Vec3& f) {
    const double l = glm::length(v);
    return l > 1e-9 ? v / l : f;
}

unsigned char u8(double v) {
    return static_cast<unsigned char>(clampd(v, 0.0, 255.0));
}

Color shade(Color c, double k, unsigned char a = 255) {
    return Color{u8(c.r * k), u8(c.g * k), u8(c.b * k), a};
}

// Cuadrilatero de doble cara.
void quad2(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d,
           Color top, Color bottom) {
    DrawTriangle3D(to_rl(a), to_rl(b), to_rl(c), top);
    DrawTriangle3D(to_rl(a), to_rl(c), to_rl(d), top);
    DrawTriangle3D(to_rl(a), to_rl(c), to_rl(b), bottom);
    DrawTriangle3D(to_rl(a), to_rl(d), to_rl(c), bottom);
}

void tri2(const Vec3& a, const Vec3& b, const Vec3& c, Color top, Color bottom) {
    DrawTriangle3D(to_rl(a), to_rl(b), to_rl(c), top);
    DrawTriangle3D(to_rl(a), to_rl(c), to_rl(b), bottom);
}

}  // namespace

// --------------------------------------------------------------------------
// Misil aire-aire / tierra-aire con aletas de rejilla.
//   style 0  R-77 del jugador: blanco con banda roja.
//   style 1  misil de caza enemigo: gris con banda amarilla.
//   style 2  misil de bateria SAM: oliva, mas grueso.
void Simulator::draw_missile_model(const Vec3& pos, const Vec3& vel, int style) {
    const double v = glm::length(vel);
    if (v <= 1.0) return;
    const Vec3 d = vel / v;
    const Vec3 ref = (std::fabs(d.z) < 0.9) ? UP : Vec3{1.0, 0.0, 0.0};
    const Vec3 p1 = unit_or(glm::cross(d, ref), Vec3{0.0, 1.0, 0.0});
    const Vec3 p2 = glm::cross(d, p1);

    Color body{228, 232, 238, 255}, band{208, 58, 46, 255}, dome{58, 64, 72, 255};
    double R = 0.17;
    double len = 1.0;
    if (style == 1) { body = Color{176, 178, 170, 255}; band = Color{226, 182, 40, 255}; }
    if (style == 2) { body = Color{96, 108, 82, 255}; band = Color{214, 214, 200, 255};
                      dome = Color{40, 44, 40, 255}; R = 0.24; len = 1.35; }
    const Color metal{150, 156, 166, 255};
    const Color darkm{34, 36, 40, 255};

    const Vec3 tail = pos - d * (1.85 * len);
    auto at = [&](double u) { return tail + d * (u * len); };
    // Tobera y cuerpo.
    DrawCylinderEx(to_rl(tail), to_rl(at(0.24)), static_cast<float>(R * 0.78),
                   static_cast<float>(R * 0.9), 10, darkm);
    DrawCylinderEx(to_rl(at(0.24)), to_rl(at(2.4)), static_cast<float>(R),
                   static_cast<float>(R), 12, body);
    DrawCylinderEx(to_rl(at(2.4)), to_rl(at(2.7)), static_cast<float>(R * 1.03),
                   static_cast<float>(R * 1.03), 12, band);
    DrawCylinderEx(to_rl(at(2.7)), to_rl(at(3.0)), static_cast<float>(R),
                   static_cast<float>(R), 12, body);
    // Ojiva en tres tramos: el perfil redondeado se nota a corta distancia.
    DrawCylinderEx(to_rl(at(3.0)), to_rl(at(3.3)), static_cast<float>(R),
                   static_cast<float>(R * 0.76), 12, dome);
    DrawCylinderEx(to_rl(at(3.3)), to_rl(at(3.5)), static_cast<float>(R * 0.76),
                   static_cast<float>(R * 0.42), 12, dome);
    DrawCylinderEx(to_rl(at(3.5)), to_rl(at(3.65)), static_cast<float>(R * 0.42),
                   0.0f, 12, dome);

    // Aletas de rejilla en la cola (la firma visual del R-77): un marco con
    // dos travesanos, que de lejos se lee como una superficie gris.
    const double span = (style == 2 ? 0.72 : 0.58), chord = 0.30 * len;
    for (const Vec3& ax : {p1, -p1, p2, -p2}) {
        const Vec3 root = at(0.45);
        const Vec3 a0 = root + ax * R, a1 = root + ax * (R + span);
        const Vec3 b0 = a0 + d * chord, b1 = a1 + d * chord;
        const Vec3 side = glm::cross(d, ax) * 0.035;
        quad2(a0 - side, a1 - side, b1 - side, b0 - side, Color{128, 134, 144, 90},
              Color{128, 134, 144, 90});
        DrawLine3D(to_rl(a0), to_rl(a1), metal);
        DrawLine3D(to_rl(b0), to_rl(b1), metal);
        DrawLine3D(to_rl(a1), to_rl(b1), metal);
        DrawLine3D(to_rl(a0), to_rl(b0), metal);
        const Vec3 m0 = a0 + d * (chord * 0.5), m1 = a1 + d * (chord * 0.5);
        DrawLine3D(to_rl(m0), to_rl(m1), metal);
        for (double f : {0.33, 0.66}) {
            const Vec3 q0 = a0 + (a1 - a0) * f, q1 = b0 + (b1 - b0) * f;
            DrawLine3D(to_rl(q0), to_rl(q1), metal);
        }
    }
    // Aletas centrales fijas (estrakes) y canards delanteros pequenos.
    for (const Vec3& ax : {p1 + p2, p1 - p2, -p1 + p2, -p1 - p2}) {
        const Vec3 u = unit_or(ax, p1);
        const Vec3 r0 = at(1.9) + u * R, r1 = at(1.9) + u * (R + 0.30);
        tri2(r0, r1, at(1.2) + u * R, metal, shade(metal, 0.7));
        tri2(at(3.1) + u * R, at(3.1) + u * (R + 0.2), at(3.3) + u * R, metal, shade(metal, 0.7));
    }
}

// --------------------------------------------------------------------------
// Caza: planta de doble deriva con alas trapezoidales. El alabeo viene de la
// aceleracion lateral que la IA esta pidiendo, no de una cifra inventada.
void Simulator::draw_fighter(const Bandit& bd) {
    const double v = glm::length(bd.vel);
    if (v < 1.0) return;
    const Vec3 fwd = bd.vel / v;
    Vec3 right = glm::cross(fwd, UP);
    const double rn = glm::length(right);
    right = (rn > 1e-4) ? right / rn : Vec3{0.0, 1.0, 0.0};
    const Vec3 up0 = glm::cross(right, fwd);
    const double cb = std::cos(bd.bank), sb = std::sin(bd.bank);
    // Alabeo positivo = ala derecha ABAJO (viraje a la derecha).
    const Vec3 wr = right * cb - up0 * sb;
    const Vec3 up = up0 * cb + right * sb;

    const bool ally = bd.ally;
    const Color body = ally ? Color{150, 160, 172, 255} : Color{70, 74, 82, 255};
    const Color topc = ally ? Color{176, 186, 196, 255} : Color{92, 98, 108, 255};
    const Color underc = ally ? Color{110, 120, 132, 255} : Color{48, 52, 60, 255};
    const Color accent = ally ? Color{58, 178, 214, 255} : Color{176, 40, 36, 255};
    const Color glass{20, 34, 46, 255};

    const Vec3 P = bd.pos;
    // Fuselaje y morro.
    DrawCylinderEx(to_rl(P - fwd * 8.0), to_rl(P + fwd * 3.5), 1.0f, 1.15f, 10, body);
    DrawCylinderEx(to_rl(P + fwd * 3.5), to_rl(P + fwd * 8.0), 1.15f, 0.55f, 10, body);
    DrawCylinderEx(to_rl(P + fwd * 8.0), to_rl(P + fwd * 11.0), 0.55f, 0.0f, 10,
                   shade(body, 0.7));
    // Cupula.
    DrawCylinderEx(to_rl(P + fwd * 3.8 + up * 0.85), to_rl(P + fwd * 7.2 + up * 0.55),
                   0.55f, 0.28f, 8, glass);
    // Tomas de aire bajo las raices de ala.
    for (double s : {-1.0, 1.0}) {
        DrawCylinderEx(to_rl(P + fwd * 6.0 + wr * (1.25 * s) - up * 0.35),
                       to_rl(P - fwd * 4.5 + wr * (1.25 * s) - up * 0.25),
                       0.78f, 0.7f, 8, shade(body, 0.62));
    }
    // Alas y estabilizadores.
    for (double s : {-1.0, 1.0}) {
        const Vec3 r0 = P + fwd * 3.6 + wr * (1.2 * s), r1 = P - fwd * 5.4 + wr * (1.2 * s);
        const Vec3 t0 = P - fwd * 3.2 + wr * (7.6 * s), t1 = P - fwd * 5.0 + wr * (7.6 * s);
        quad2(r0, t0, t1, r1, topc, underc);
        // Punta con el color de la unidad.
        tri2(t0, t1, t0 + wr * (0.5 * s) - fwd * 0.9, accent, accent);
        const Vec3 s0 = P - fwd * 6.6 + wr * (1.1 * s), s1 = P - fwd * 9.4 + wr * (1.1 * s);
        const Vec3 u0 = P - fwd * 8.4 + wr * (4.5 * s), u1 = P - fwd * 9.8 + wr * (4.5 * s);
        quad2(s0, u0, u1, s1, topc, underc);
        // Deriva inclinada hacia fuera.
        const Vec3 b0 = P - fwd * 5.5 + wr * (1.5 * s) + up * 0.5;
        const Vec3 b1 = P - fwd * 9.5 + wr * (1.5 * s) + up * 0.5;
        const Vec3 t = b0 + up * 3.8 + wr * (0.9 * s) - fwd * 1.6;
        const Vec3 t2 = t - fwd * 1.5;
        quad2(b0, t, t2, b1, shade(body, 1.1), shade(body, 0.8));
        tri2(t, t2, t - up * 0.7 - fwd * 0.3, accent, accent);
        // Tobera.
        DrawCylinderEx(to_rl(P - fwd * 8.6 + wr * (0.85 * s)),
                       to_rl(P - fwd * 10.0 + wr * (0.85 * s)), 0.62f, 0.5f, 8,
                       Color{34, 34, 38, 255});
    }
}

// --------------------------------------------------------------------------
// Buques y camiones. Siluetas sencillas pero con escala correcta: un buque
// es 120 m de eslora, no un cubo.
void Simulator::draw_ground_targets() {
    // A 120 km de distancia un camion ocupa menos de un pixel. La geometria
    // detallada solo se dibuja cerca; el radar y el HUD ya muestran el resto.
    const double max_dist = std::min(terrain_mesh.view_distance(), 15000.0);
    for (const GroundTarget& g : weapons.ground) {
        const double dist = glm::length(g.pos - dyn.pos);
        if (dist > max_dist) continue;
        const Vec3 f{std::cos(g.heading), std::sin(g.heading), 0.0};
        const Vec3 r = glm::cross(f, UP);
        const double dim = g.alive ? 1.0 : 0.25;
        auto C = [&](int rr, int gg, int bb) { return shade(Color{(unsigned char)rr, (unsigned char)gg, (unsigned char)bb, 255}, dim); };
        auto box = [&](const Vec3& c, double hx, double hy, double hz, Color col) {
            // Caja alineada con el rumbo: hx a lo largo, hy a lo ancho, hz altura.
            const Vec3 a = f * hx, b = r * hy, u = UP * hz;
            const Vec3 v[8] = {c - a - b - u, c + a - b - u, c + a + b - u, c - a + b - u,
                               c - a - b + u, c + a - b + u, c + a + b + u, c - a + b + u};
            const int F[6][4] = {{0,1,2,3},{4,5,6,7},{0,1,5,4},{1,2,6,5},{2,3,7,6},{3,0,4,7}};
            for (int i = 0; i < 6; ++i) {
                const double k = (i == 1) ? 1.12 : (i == 0 ? 0.6 : 0.85);
                quad2(v[F[i][0]], v[F[i][1]], v[F[i][2]], v[F[i][3]], shade(col, k), shade(col, k * 0.8));
            }
        };
        if (g.kind == GroundTarget::SHIP) {
            const Vec3 c = g.pos + Vec3{0.0, 0.0, -4.5};
            // Casco: cuerpo + proa en cuna.
            box(c, 55.0, 9.0, 4.5, C(88, 94, 100));
            const Vec3 bow = c + f * 55.0;
            tri2(bow + r * 9.0 + UP * 4.5, bow - r * 9.0 + UP * 4.5, bow + f * 22.0 + UP * 4.5,
                 C(120, 126, 132), C(70, 74, 80));
            tri2(bow + r * 9.0 + UP * 4.5, bow + f * 22.0 + UP * 4.5, bow + UP * -4.5, C(80, 86, 92), C(60, 64, 70));
            tri2(bow - r * 9.0 + UP * 4.5, bow + f * 22.0 + UP * 4.5, bow + UP * -4.5, C(80, 86, 92), C(60, 64, 70));
            // Obra viva roja.
            box(c + UP * -3.4, 56.0, 9.2, 1.1, C(118, 36, 32));
            // Superestructura y mastil.
            box(c + f * -8.0 + UP * 6.5, 16.0, 5.5, 3.5, C(150, 156, 160));
            box(c + f * -4.0 + UP * 11.0, 7.0, 3.6, 2.2, C(132, 138, 142));
            DrawCylinderEx(to_rl(c + f * -4.0 + UP * 13.0), to_rl(c + f * -4.0 + UP * 24.0), 0.5f, 0.2f, 6, C(110, 114, 118));
            box(c + f * 28.0 + UP * 6.0, 5.0, 2.4, 1.2, C(98, 104, 108));       // montura del canon
            DrawCylinderEx(to_rl(c + f * 28.0 + UP * 7.0), to_rl(c + f * 40.0 + UP * 7.5), 0.45f, 0.4f, 6, C(60, 64, 68));
            box(c + f * -36.0 + UP * 5.8, 8.0, 3.0, 1.0, C(84, 90, 96));
        } else {
            const Vec3 c = g.pos + Vec3{0.0, 0.0, -1.1};
            box(c, 4.2, 1.35, 0.9, C(76, 84, 62));             // remolque / caja
            box(c + f * 5.0 + UP * 0.2, 1.3, 1.3, 1.15, C(70, 78, 58));  // cabina
            DrawCylinderEx(to_rl(c + f * 1.5 + r * 1.4 + UP * -0.9), to_rl(c + f * 1.5 - r * 1.4 + UP * -0.9), 0.55f, 0.55f, 8, Color{20, 20, 22, 255});
            DrawCylinderEx(to_rl(c - f * 2.5 + r * 1.4 + UP * -0.9), to_rl(c - f * 2.5 - r * 1.4 + UP * -0.9), 0.55f, 0.55f, 8, Color{20, 20, 22, 255});
        }
    }

    // Espuma de todas las estelas en un solo bloque aditivo: antes cada barco
    // abria y cerraba la mezcla por su cuenta.
    bool any_foam = false;
    for (const GroundTarget& g : weapons.ground)
        if (g.alive && g.kind == GroundTarget::SHIP) { any_foam = true; break; }
    if (!any_foam) return;
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);
    for (const GroundTarget& g : weapons.ground) {
        if (!g.alive || g.kind != GroundTarget::SHIP) continue;
        const Vec3 f{std::cos(g.heading), std::sin(g.heading), 0.0};
        DrawCylinderEx(to_rl(g.pos - f * 55.0 + Vec3{0, 0, -0.4}),
                       to_rl(g.pos - f * 190.0 + Vec3{0, 0, -0.4}),
                       5.0f, 22.0f, 6, Color{150, 170, 180, 34});
    }
    EndBlendMode();
    rlEnableDepthMask();
}

// --------------------------------------------------------------------------
void Simulator::prepare_puff() {
    if (puff_ready_) return;
    // Disco suave: opaco en el centro y transparente en el borde. De el
    // salen el humo, el fuego y los destellos; solo cambian color y mezcla.
    Image img = GenImageGradientRadial(96, 96, 0.35f, WHITE, Color{255, 255, 255, 0});
    puff_tex_ = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(puff_tex_, TEXTURE_FILTER_BILINEAR);
    puff_ready_ = true;
}

void Simulator::prepare_blast() {
    if (blast_gfx_ready_) return;
    blast_shader_ = pw::assets::loadShader("explosion");
    loc_blast_view_ = GetShaderLocation(blast_shader_, "viewPos");
    loc_blast_time_ = GetShaderLocation(blast_shader_, "time");
    loc_blast_prog_ = GetShaderLocation(blast_shader_, "progress");
    blast_sphere_ = LoadModelFromMesh(GenMeshSphere(1.0f, 16, 20));
    blast_sphere_.materials[0].shader = blast_shader_;
    blast_gfx_ready_ = true;
}

void Simulator::draw_particles() {
    FxSystem& F = weapons.fx;
    if (F.parts.empty()) return;
    if (!puff_ready_) prepare_puff();
    const Vec3 eye = from_rl(cam.cam.position);
    struct Item { const Particle* p; double d; };
    static std::vector<Item> smoke, light;
    smoke.clear();
    light.clear();
    for (const Particle& p : F.parts) {
        const double d = glm::length(p.pos - eye);
        if (d > 14000.0) continue;
        const bool is_light = p.kind == Particle::FIRE || p.kind == Particle::GLOW
                              || p.kind == Particle::SPARK;
        (is_light ? light : smoke).push_back({&p, d});
    }
    std::sort(smoke.begin(), smoke.end(), [](const Item& a, const Item& b) { return a.d > b.d; });

    rlDisableDepthMask();
    // Humo, polvo, espuma: mezcla normal y de lejos a cerca.
    BeginBlendMode(BLEND_ALPHA);
    for (const Item& it : smoke) {
        const Particle& p = *it.p;
        const double f = p.t / p.life;
        if (p.kind == Particle::DEBRIS) continue;
        const double size = (p.size0 + (p.size1 - p.size0) * std::sqrt(f)) * 2.0;
        const double fade_in = clampd(p.t / 0.12, 0.0, 1.0);
        const double near_fade = clampd((it.d - 6.0) / 20.0, 0.0, 1.0);
        const double al = p.a * std::pow(1.0 - f, 1.3) * fade_in * near_fade;
        if (al < 2.0) continue;
        // El humo se aclara un poco al envejecer (se dispersa).
        const double lift = 1.0 + 0.5 * f;
        DrawBillboard(cam.cam, puff_tex_, to_rl(p.pos), static_cast<float>(size),
                      Color{u8(p.r * lift), u8(p.g * lift), u8(p.b * lift), u8(al)});
    }
    EndBlendMode();
    rlEnableDepthMask();
    // Escombros: pequenos trozos oscuros con arrastre.
    for (const Particle& p : F.parts) {
        if (p.kind != Particle::DEBRIS) continue;
        const double s = p.size0;
        DrawCubeV(to_rl(p.pos), Vector3{static_cast<float>(s), static_cast<float>(s * 0.6f), static_cast<float>(s * 0.8)},
                  Color{p.r, p.g, p.b, 255});
        const double f = p.t / p.life;
        if (f < 0.6) {
            const Vec3 v = unit_or(p.vel, Vec3{1, 0, 0});
            glow_segment(p.pos, p.pos - v * 2.5, 0.06, Color{255, 150, 60, u8(150 * (1.0 - f))}, 2);
        }
    }

    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);
    for (const Item& it : light) {
        const Particle& p = *it.p;
        const double f = p.t / p.life;
        const double fade_in = clampd(p.t / 0.05, 0.0, 1.0);
        if (p.kind == Particle::SPARK) {
            // Chispa: trazo corto en la direccion del movimiento.
            const Vec3 v = unit_or(p.vel, Vec3{0, 0, 1});
            const double len = clampd(glm::length(p.vel) * 0.022, 0.2, 5.0);
            const unsigned char al = u8(p.a * (1.0 - f));
            DrawLine3D(to_rl(p.pos), to_rl(p.pos - v * len), Color{p.r, p.g, p.b, al});
            DrawBillboard(cam.cam, puff_tex_, to_rl(p.pos),
                          static_cast<float>(std::max(0.5, it.d * 0.0018)),
                          Color{p.r, p.g, p.b, u8(al * 0.8)});
            continue;
        }
        const double size = (p.size0 + (p.size1 - p.size0) * std::sqrt(f)) * 2.0;
        double al = p.a * (1.0 - f) * fade_in;
        if (p.kind == Particle::GLOW) al = p.a * std::pow(1.0 - f, 1.6);
        // La bola de fuego se enfria: del amarillo al rojo oscuro.
        Color c{p.r, p.g, p.b, u8(al)};
        if (p.kind == Particle::FIRE) {
            c = Color{u8(p.r * (1.0 - 0.25 * f)), u8(p.g * (1.0 - 0.7 * f)),
                      u8(p.b * (1.0 - 0.6 * f)), u8(al * clampd((it.d - 4.0) / 14.0, 0.0, 1.0))};
        }
        DrawBillboard(cam.cam, puff_tex_, to_rl(p.pos), static_cast<float>(size), c);
    }
    EndBlendMode();
    rlEnableDepthMask();
}

// --------------------------------------------------------------------------
void Simulator::draw_weapons() {
    // --- PASADA 1: GEOMETRIA OPACA (con Z-buffer activo, sin parpadeo) ----
    rlEnableDepthMask();
    for (const Missile& m : weapons.missiles) draw_missile_model(m.pos, m.vel, 0);
    for (const SamMissile& sm : weapons.sam_missiles)
        draw_missile_model(sm.pos, sm.vel, sm.from_air ? 1 : 2);

    for (const Bandit& bd : weapons.bandits) {
        if (!bd.alive) continue;
        if (glm::length(bd.pos - dyn.pos) > std::min(terrain_mesh.view_distance(), 30000.0))
            continue;
        draw_fighter(bd);
    }
    // Restos ardiendo: un trozo de fuselaje girando.
    for (const Wreck& w : weapons.wrecks) {
        const Vec3 d = unit_or(w.vel, Vec3{1, 0, 0});
        const Vec3 ref = (std::fabs(d.z) < 0.9) ? UP : Vec3{1, 0, 0};
        const Vec3 p1 = unit_or(glm::cross(d, ref), Vec3{0, 1, 0});
        const Vec3 off = p1 * std::sin(w.t * 5.0 + w.spin) * 1.2;
        DrawCylinderEx(to_rl(w.pos - d * 3.5 + off), to_rl(w.pos + d * 3.5 - off), 0.9f, 0.7f, 8,
                       Color{30, 30, 34, 255});
        quad2(w.pos - d * 1.0 + p1 * 5.0, w.pos + d * 1.0 + p1 * 5.0, w.pos + d * 1.0, w.pos - d * 1.0,
              Color{44, 46, 52, 255}, Color{26, 26, 30, 255});
    }
    draw_ground_targets();

    // --- Baterias antiaereas SAM 3D (vehiculo + lanzador + radar giratorio) ---
    for (const SamBattery& sb : weapons.sams) {
        const double d = glm::length(sb.pos - dyn.pos);
        if (d > std::min(terrain_mesh.view_distance(), 20000.0)) continue;
        const Vector3 base = to_rl(sb.pos);
        if (!sb.alive) {
            DrawCube(Vector3{base.x, base.y + 1.0f, base.z}, 5.4f, 1.6f, 9.2f, Color{24, 22, 22, 255});
            continue;
        }
        DrawCube(Vector3{base.x, base.y + 1.8f, base.z}, 5.4f, 3.2f, 9.2f, Color{62, 72, 54, 255});
        const Vector3 rack0{base.x, base.y + 3.6f, base.z - 1.2f};
        const Vector3 rack1{base.x, base.y + 8.0f, base.z + 2.8f};
        DrawCylinderEx(rack0, rack1, 1.35f, 1.25f, 6, Color{84, 92, 74, 255});
        const Vector3 mast{base.x, base.y + 10.5f, base.z - 2.4f};
        DrawCylinderEx(Vector3{base.x, base.y + 3.4f, base.z - 2.4f}, mast, 0.45f, 0.35f, 6, Color{96, 102, 92, 255});
        const float rx = static_cast<float>(std::cos(sb.radar_angle)) * 3.6f;
        const float rz = static_cast<float>(std::sin(sb.radar_angle)) * 3.6f;
        DrawCylinderEx(Vector3{mast.x - rx, mast.y, mast.z - rz},
                       Vector3{mast.x + rx, mast.y, mast.z + rz},
                       0.65f, 0.65f, 6, sb.tracking ? Color{230, 70, 50, 255} : Color{165, 172, 160, 255});
    }

    // Contactos del escenario: un rombo vertical sobre cada uno
    for (const Contact& c : contacts) {
        if (c.kind == Contact::WAYPOINT) continue;
        const Vec3 p = c.pos_ned();
        const double d = glm::length(p - dyn.pos);
        if (d > terrain_mesh.view_distance()) continue;
        const double s = clampd(d * 0.02, 12.0, 260.0);
        const Color col = (c.kind == Contact::HOSTILE) ? theme::RED_
                        : (c.kind == Contact::NEUTRAL ? theme::CYAN_
                                                      : theme::STRUCTURE);
        const Vec3 up{0.0, 0.0, -s}, a{s * 0.5, 0.0, 0.0}, b{0.0, s * 0.5, 0.0};
        DrawLine3D(to_rl(p), to_rl(p + up), col);
        DrawLine3D(to_rl(p + up - a), to_rl(p + up - b), col);
        DrawLine3D(to_rl(p + up - b), to_rl(p + up + a), col);
        DrawLine3D(to_rl(p + up + a), to_rl(p + up + b), col);
        DrawLine3D(to_rl(p + up + b), to_rl(p + up - a), col);
    }

    // --- PASADA 2: EFECTOS TRANSLUCIDOS / ADITIVOS (sin escribir Z) -------
    //
    // Los efectos se agrupan por modo de mezcla. Cada BeginBlendMode vacia el
    // lote de rlgl y, en macOS, el driver traduce a Metal: decenas de cambios
    // por frame costaban mas que la propia geometria. Ahora hay dos bloques:
    // uno alfa para estelas y humos, y uno aditivo para todo lo que emite luz.
    rlDisableDepthMask();

    // A) ALFA: estelas, humo y nucleos de trazadora.
    BeginBlendMode(BLEND_ALPHA);
    for (const Bullet& b : weapons.bullets) {
        const double f = clampd(1.0 - b.t / Bullet::LIFE, 0.0, 1.0);
        Color core{255, 246, 220, 255};
        if (b.owner == 1) core = Color{255, 214, 200, 255};
        if (b.owner == 2) core = Color{220, 255, 230, 255};
        const double d = glm::length(b.pos - dyn.pos);
        const double r = clampd(d * 0.0016, 0.10, 3.0);
        const Vec3 dir = unit_or(b.vel, Vec3{1, 0, 0});
        const double len = clampd(14.0 + d * 0.012, 14.0, 70.0) * (0.5 + 0.5 * f);
        const Vec3 tailp = b.pos - dir * std::min(len, b.t * glm::length(b.vel));
        (void)r;
        DrawLine3D(to_rl(tailp), to_rl(b.pos), core);
    }

    auto draw_trail = [&](const std::vector<Missile::TrailPt>& trail, double mt, double base_r,
                          double grow, int alpha_peak, Color tint) {
        const Vec3 eye_ned = from_rl(cam.cam.position);
        const std::size_t n = trail.size();
        for (std::size_t i = 0; i + 1 < n; ++i) {
            if (glm::length(trail[i + 1].pos - trail[i].pos) < 0.5) continue;
            const double age0 = clampd((mt - trail[i].birth_t) / 6.0, 0.0, 1.0);
            const double age1 = clampd((mt - trail[i + 1].birth_t) / 6.0, 0.0, 1.0);
            if (age0 >= 0.99 && age1 >= 0.99) continue;
            const Vec3 mid = (trail[i].pos + trail[i + 1].pos) * 0.5;
            const double cam_fade = clampd((glm::length(mid - eye_ned) - 10.0) / 18.0, 0.0, 1.0);
            if (cam_fade <= 0.02) continue;
            const float r0 = static_cast<float>(base_r + grow * age0);
            const float r1 = static_cast<float>(base_r + grow * age1);
            const unsigned char a = u8(alpha_peak * (1.0 - 0.5 * (age0 + age1)) * cam_fade);
            const Vector3 p0 = to_rl(trail[i].pos), p1 = to_rl(trail[i + 1].pos);
            DrawCylinderEx(p0, p1, r0, r1, 6, Color{tint.r, tint.g, tint.b, a});
            DrawCylinderEx(p0, p1, r0 * 1.85f, r1 * 1.85f, 6,
                           Color{u8(tint.r * 0.9), u8(tint.g * 0.9), u8(tint.b * 0.92), static_cast<unsigned char>(a / 3)});
        }
    };

    for (const Missile& m : weapons.missiles) {
        const double v = glm::length(m.vel);
        if (v <= 1.0) continue;
        const Vec3 d = m.vel / v;
        draw_trail(m.trail, m.t, 0.14, 0.68, 100, Color{226, 232, 240, 255});
        const Vec3 nozzle = m.pos - d * 1.95;
        if (!m.trail.empty()) {
            const double tail_gap = glm::length(nozzle - m.trail.back().pos);
            if (tail_gap > 0.6 && tail_gap < 60.0)
                DrawCylinderEx(to_rl(m.trail.back().pos), to_rl(nozzle), 0.16f, 0.11f, 6,
                               Color{236, 240, 248, 115});
        }
    }
    for (const SamMissile& sm : weapons.sam_missiles) {
        const double v = glm::length(sm.vel);
        if (v <= 1.0) continue;
        draw_trail(sm.trail, sm.t, 0.22, 0.95, 120, Color{238, 214, 198, 255});
    }
    for (const Bandit& bd : weapons.bandits) {
        if (!bd.alive) continue;
        const double v = glm::length(bd.vel);
        if (v < 1.0) continue;
        const std::size_t tn = bd.trail.size();
        for (std::size_t i = 0; i + 1 < tn; ++i) {
            const double frac = static_cast<double>(i) / std::max<std::size_t>(tn, 1);
            const unsigned char a = u8(clampd(115.0 * frac, 4, 120));
            DrawLine3D(to_rl(bd.trail[i]), to_rl(bd.trail[i + 1]), Color{236, 240, 248, a});
        }
    }
    EndBlendMode();

    // B) ADITIVO: trazadoras, llamas, balizas y bengalas.
    BeginBlendMode(BLEND_ADDITIVE);

    // --- Trazadoras -------------------------------------------------------
    // Cada bala dibuja una raya larga hacia atras por su trayectoria, no solo
    // el paso de fisica (3.7 m): a 60 fps el ojo integra ~15 m de recorrido y
    // una trazadora real es una raya, no un punto. El color distingue de
    // quien es: ambar el propio, rojo el enemigo, verde el del ala.
    for (const Bullet& b : weapons.bullets) {
        const double f = clampd(1.0 - b.t / Bullet::LIFE, 0.0, 1.0);
        Color hot{255, 176, 70, 255};
        if (b.owner == 1) hot = Color{255, 60, 48, 255};
        if (b.owner == 2) hot = Color{90, 255, 140, 255};
        const double d = glm::length(b.pos - dyn.pos);
        const double r = clampd(d * 0.0016, 0.10, 3.0);
        const Vec3 dir = unit_or(b.vel, Vec3{1, 0, 0});
        const double len = clampd(14.0 + d * 0.012, 14.0, 70.0) * (0.5 + 0.5 * f);
        const Vec3 tailp = b.pos - dir * std::min(len, b.t * glm::length(b.vel));
        glow_segment(tailp, b.pos, r, hot, 4, 0.9);
        if (puff_ready_)
            DrawBillboard(cam.cam, puff_tex_, to_rl(b.pos), static_cast<float>(r * 7.0),
                          Color{hot.r, hot.g, hot.b, 190});
    }

    // --- Llama cohete de misiles ------------------------------------------
    for (const Missile& m : weapons.missiles) {
        const double v = glm::length(m.vel);
        if (v <= 1.0) continue;
        const Vec3 d = m.vel / v;
        const Vec3 nozzle = m.pos - d * 1.95;
        if (m.t > Missile::IGNITE_DELAY && m.t < Missile::IGNITE_DELAY + Missile::BURN) {
            const double ramp = clampd((m.t - Missile::IGNITE_DELAY) / 0.12, 0.0, 1.0);
            const double dist = glm::length(m.pos - dyn.pos);
            const double dist_scale = clampd(1.0 + dist * 0.0018, 1.0, 3.2);
            const double flick = 0.88 + 0.12 * std::sin(m.t * 90.0);
            const double flame_len = 8.5 * ramp * flick;
            if (flame_len > 0.3) {
                glow_segment(nozzle, nozzle - d * flame_len, 0.26 * ramp * dist_scale,
                             Color{255, 140, 38, 240}, 3);
                glow_segment(nozzle, nozzle - d * (flame_len * 0.45), 0.15 * ramp * dist_scale,
                             Color{255, 246, 220, 255}, 2);
                if (puff_ready_)
                    DrawBillboard(cam.cam, puff_tex_, to_rl(nozzle - d * 0.6),
                                  static_cast<float>(2.8 * ramp * dist_scale),
                                  Color{255, 190, 90, 210});
            }
        } else if (m.t > 0.35) {
            const double dist = glm::length(m.pos - dyn.pos);
            if (dist > 120.0)
                glow_segment(m.pos - d * 1.6, m.pos + d * 1.4, clampd(dist * 0.0009, 0.18, 1.8),
                             Color{255, 195, 110, 150}, 2, 0.55);
        }
    }

    // --- Misiles enemigos y SAM -------------------------------------------
    for (const SamMissile& sm : weapons.sam_missiles) {
        const double v = glm::length(sm.vel);
        if (v <= 1.0) continue;
        const Vec3 d = sm.vel / v;
        const double dist = glm::length(sm.pos - dyn.pos);
        const double ds = clampd(1.0 + dist * 0.0022, 1.0, 3.6);
        const double len = sm.from_air ? 1.0 : 1.35;
        if (sm.t < sm.burn) {
            const double flick = 0.85 + 0.15 * std::sin(sm.t * 80.0);
            glow_segment(sm.pos - d * (1.9 * len), sm.pos - d * (9.0 * flick), 0.34 * ds,
                         Color{255, 72, 28, 245}, 3);
            glow_segment(sm.pos - d * (1.9 * len), sm.pos - d * 4.4, 0.17 * ds,
                         Color{255, 242, 200, 255}, 2);
        }
        // Baliza roja intermitente a distancia: es lo que permite ver el misil
        // que viene hacia ti y reaccionar con las bengalas.
        if (!sm.decoyed && dist < 6000.0 && puff_ready_) {
            const double pulse = 0.55 + 0.45 * std::sin(GetTime() * 14.0);
            DrawBillboard(cam.cam, puff_tex_, to_rl(sm.pos),
                          static_cast<float>(clampd(dist * 0.006, 2.0, 30.0)),
                          Color{255, 60, 40, u8(160 * pulse)});
        }
    }

    // --- Bengalas ---------------------------------------------------------
    // Nucleo cegador + halo + destellos en cruz. Parpadean (la combustion de
    // magnesio no es estable) y se apagan al final.
    auto draw_flare = [&](const Flare& f, bool enemy) {
        const double fade = clampd(1.0 - f.t / Flare::LIFE, 0.0, 1.0);
        const double flick = 0.75 + 0.25 * std::sin(f.t * 61.0 + f.pos.x);
        const Vector3 p = to_rl(f.pos);
        const double dist = glm::length(f.pos - dyn.pos);
        const double sz = clampd(dist * 0.004, 1.0, 40.0);
        const Color halo = enemy ? Color{255, 170, 80, 0} : Color{255, 190, 90, 0};
        if (puff_ready_) {
            DrawBillboard(cam.cam, puff_tex_, p, static_cast<float>((7.0 * fade + 1.0) * sz * 0.5 + 2.0),
                          Color{halo.r, halo.g, halo.b, u8(130 * fade * flick)});
            DrawBillboard(cam.cam, puff_tex_, p, static_cast<float>((2.4 * fade + 0.5) * sz * 0.5 + 0.6),
                          Color{255, 250, 225, u8(255 * fade * flick)});
        }
        const float a = static_cast<float>(1.4 * fade * sz * 0.5 + 0.3);
        DrawLine3D(Vector3{p.x - a * 2.0f, p.y, p.z}, Vector3{p.x + a * 2.0f, p.y, p.z},
                   Color{255, 230, 170, u8(200 * fade)});
        DrawLine3D(Vector3{p.x, p.y - a * 2.0f, p.z}, Vector3{p.x, p.y + a * 2.0f, p.z},
                   Color{255, 230, 170, u8(200 * fade)});
    };
    for (const Flare& f : weapons.flares) draw_flare(f, false);
    for (const Flare& f : weapons.enemy_flares) draw_flare(f, true);

    // --- Escapes de cazas -------------------------------------------------
    for (const Bandit& bd : weapons.bandits) {
        if (!bd.alive) continue;
        const double v = glm::length(bd.vel);
        if (v < 1.0) continue;
        const Vec3 fwd = bd.vel / v;
        const Vec3 right = unit_or(glm::cross(fwd, UP), Vec3{0, 1, 0});
        const bool ab = bd.state == BanditState::EXTEND || bd.state == BanditState::INTERCEPT || bd.ally;
        for (double s : {-1.0, 1.0}) {
            const Vec3 n = bd.pos - fwd * 10.0 + right * (0.85 * s);
            glow_segment(n, n - fwd * (ab ? 9.0 : 5.0), 0.34, Color{255, 120, 40, 235}, 3);
            glow_segment(n, n - fwd * (ab ? 4.0 : 2.4), 0.17, Color{255, 240, 200, 255}, 2);
        }
    }
    EndBlendMode();

    // --- Humo, fuego y chispas --------------------------------------------
    draw_particles();

    // --- Explosiones: bola volumetrica (shader de cuerpo negro) + onda ----
    if (!weapons.blasts.empty() && !blast_gfx_ready_) prepare_blast();
    // Una pasada alfa para todas las bolas y una aditiva para todos los
    // destellos. Antes cada explosion abria y cerraba la mezcla dos veces.
    if (blast_gfx_ready_ && blast_shader_.id != 0) {
        BeginBlendMode(BLEND_ALPHA);
        for (const Blast& x : weapons.blasts) {
            if (x.power <= 0.3) continue;
            const double r = x.radius();
            const float prog = static_cast<float>(clampd(x.t / std::max(x.life, 0.01), 0.0, 1.0));
            const Vector3 c = to_rl(x.pos);
            const float vp[3] = {cam.cam.position.x, cam.cam.position.y, cam.cam.position.z};
            const float tm = static_cast<float>(dyn.t + x.t * 1.4);
            SetShaderValue(blast_shader_, loc_blast_view_, vp, SHADER_UNIFORM_VEC3);
            SetShaderValue(blast_shader_, loc_blast_time_, &tm, SHADER_UNIFORM_FLOAT);
            SetShaderValue(blast_shader_, loc_blast_prog_, &prog, SHADER_UNIFORM_FLOAT);
            const Matrix xf = MatrixMultiply(
                MatrixScale(static_cast<float>(r), static_cast<float>(r), static_cast<float>(r)),
                MatrixTranslate(c.x, c.y + static_cast<float>(prog * r * 0.45), c.z));
            DrawMesh(blast_sphere_.meshes[0], blast_sphere_.materials[0], xf);
        }
        EndBlendMode();
    }

    BeginBlendMode(BLEND_ADDITIVE);
    for (const Blast& x : weapons.blasts) {
        const double r = x.radius();
        const float prog = static_cast<float>(clampd(x.t / std::max(x.life, 0.01), 0.0, 1.0));
        if (prog >= 0.5f) continue;
        const Vector3 c = to_rl(x.pos);
        const float sf = 1.0f - prog / 0.5f;
        const float shock_r = static_cast<float>(r * (1.2 + 3.2 * prog));
        if (puff_ready_) {
            DrawBillboard(cam.cam, puff_tex_, c, static_cast<float>(r * 4.2 * (0.5 + prog)),
                          Color{255, 200, 120, u8(150 * sf)});
            DrawBillboard(cam.cam, puff_tex_, c, static_cast<float>(r * 1.7),
                          Color{255, 250, 225, u8(255 * sf * sf)});
        }
        if (x.power > 0.3) {
            DrawCircle3D(c, shock_r, Vector3{1.0f, 0.0f, 0.0f}, 90.0f,
                         Color{255, 220, 165, u8(170 * sf)});
            DrawCircle3D(c, shock_r * 0.98f, Vector3{0.0f, 1.0f, 0.0f}, 0.0f,
                         Color{255, 230, 190, u8(110 * sf)});
        }
    }
    EndBlendMode();
    rlEnableDepthMask();
}

// ==========================================================================
// INTERFAZ VISUAL DE COMBATE: RWR direccional, mision, ala, casco, muerte y
// parte de mision. Usa iconos, keycaps y barras visuales en lugar de bloques
// de texto plano.
// ==========================================================================
void Simulator::draw_combat_ui(Rectangle view) {
    const WeaponSystem& w = weapons;
    const bool has_gp = gamepad_enabled && first_gamepad() >= 0;
    const float cx = view.x + view.width * 0.5f;
    const float cy = view.y + view.height * 0.5f;
    const float right = view.x + view.width;

    // 1. Indicador direccional de impacto alrededor de la mira
    if (w.hit_flash > 0.02) {
        const float a = static_cast<float>(clampd(w.hit_flash, 0.0, 1.0));
        const float ang = static_cast<float>(std::atan2(w.hit_dir_y, w.hit_dir_x));
        const float rad = 96.0f;
        const Vector2 center{cx, cy};
        const float deg = ang * static_cast<float>(R2D);
        DrawRing(center, rad - 6.0f, rad + 4.0f, deg - 28.0f, deg + 28.0f, 16,
                 Color{245, 55, 45, u8(235.0 * a)});
    }

    // 1b. Hitmarker tactico en X cuando nuestros disparos/misiles aciertan
    if (w.hit_marker_t > 0.01) {
        const float a = static_cast<float>(clampd(w.hit_marker_t, 0.0, 1.0));
        const bool is_kill = w.hit_marker_kill;
        const float inner = is_kill ? 9.0f : 7.0f;
        const float outer = (is_kill ? 24.0f : 16.0f) + (1.0f - a) * (is_kill ? 8.0f : 3.0f);
        const float thick = is_kill ? 2.8f : 2.0f;
        const Color hc = is_kill
            ? Color{255, 78, 56, u8(255.0 * a)}
            : Color{255, 224, 130, u8(240.0 * a)};
        const float dirs[4][2] = {{1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
        for (const auto& d : dirs) {
            DrawLineEx(Vector2{cx + d[0] * inner, cy + d[1] * inner},
                       Vector2{cx + d[0] * outer, cy + d[1] * outer}, thick, hc);
        }
        if (is_kill) {
            DrawCircleLines(static_cast<int>(cx), static_cast<int>(cy),
                            outer + 4.0f, Color{255, 195, 70, u8(170.0 * a)});
        }
    }

    // 1b2. Aviso "DISPARA" bajo la mira cuando hay enganche activo (estilo Ace Combat)
    if (w.locked && w.missiles_left > 0 && w.kill_banner_t <= 0.01) {
        const bool pulse = (static_cast<int>(GetTime() * 6.0) % 2) == 0;
        const Color sc = pulse ? theme::PHOS : theme::PHOS_MID;
        const Rectangle sb{cx - 42.0f, cy + 54.0f, 84.0f, 20.0f};
        DrawRectangleRec(sb, Color{10, 32, 22, 130});
        DrawRectangleLinesEx(sb, 1.5f, sc);
        ui::text_center(cx, sb.y + 4.0f, "DISPARA", 10.5f, sc, 1.4f, ui::Weight::SemiBold);
    }

    // 1c. Barra luminosa estilo Ace Combat de confirmacion de derribo / captura
    if (w.kill_banner_t > 0.01 && !w.kill_banner.empty()) {
        const float fade = static_cast<float>(clampd(w.kill_banner_t / 0.65, 0.0, 1.0));
        const Color kc = (w.kill_streak >= 2) ? theme::AMBER : theme::PHOS;
        const float bar_w = std::max(300.0f,
            ui::width(w.kill_banner.c_str(), 12.5f, 1.8f, ui::Weight::SemiBold) + 64.0f);
        const float by = cy - 118.0f;
        // Resplandor horizontal suave en capas (sin recuadro pesado)
        DrawRectangleGradientH(static_cast<int>(cx - bar_w * 0.55f), static_cast<int>(by),
                               static_cast<int>(bar_w * 0.55f), 26,
                               Color{kc.r, kc.g, kc.b, 0},
                               Color{kc.r, kc.g, kc.b, u8(95.0 * fade)});
        DrawRectangleGradientH(static_cast<int>(cx), static_cast<int>(by),
                               static_cast<int>(bar_w * 0.55f), 26,
                               Color{kc.r, kc.g, kc.b, u8(95.0 * fade)},
                               Color{kc.r, kc.g, kc.b, 0});
        DrawLineEx({cx - bar_w * 0.42f, by}, {cx + bar_w * 0.42f, by},
                   1.5f, theme::with_alpha(kc, u8(210.0 * fade)));
        DrawLineEx({cx - bar_w * 0.42f, by + 26.0f}, {cx + bar_w * 0.42f, by + 26.0f},
                   1.5f, theme::with_alpha(kc, u8(210.0 * fade)));
        ui::text_center(cx, by + 6.0f, w.kill_banner.c_str(), 12.5f,
                        theme::with_alpha(theme::BONE, u8(255.0 * fade)), 1.8f,
                        ui::Weight::SemiBold);
    }

    // 1d. Subtitulo de radio tactica arriba-centro (estilo Ace Combat << ... >>)
    // Cede el espacio al RWR si hay misil o rastreo activo para no tapar alertas.
    if (!w.feed.empty() && !w.rwr_launch && !w.rwr_tracking) {
        const WeaponSystem::FeedEntry& last = w.feed.back();
        if (last.age < 4.8 && (last.kind == WeaponSystem::FeedEntry::RADIO
                               || last.kind == WeaponSystem::FeedEntry::WARN)) {
            const float fade = static_cast<float>(clampd((4.8 - last.age) / 0.8, 0.0, 1.0));
            const bool warn = (last.kind == WeaponSystem::FeedEntry::WARN);
            const Color rc = warn ? theme::RED_ : theme::CYAN_;
            const char* speaker = warn ? "ALERTA TACTICA" : "CONTROL AWACS";
            const std::string line = std::string("<< ") + last.text + " >>";
            ui::text_center(cx, view.y + 58.0f, speaker, 9.5f,
                            theme::with_alpha(rc, u8(235.0 * fade)), 1.5f,
                            ui::Weight::SemiBold);
            ui::text_center(cx, view.y + 72.0f, line.c_str(), 11.0f,
                            theme::with_alpha(theme::BONE, u8(245.0 * fade)), 0.8f,
                            ui::Weight::SemiBold);
        }
    }

    // 2. Columna tactica izquierda (a la derecha de los datos de vuelo, libre de radar y cintas)
    if (!hud.show_panel) {
        const float lx = view.x + 206.0f;
        const float lw = 216.0f;
        float ly = view.y + 22.0f;

        // Tarjeta de Mision
        const bool rtb = (w.mission.phase == MissionPhase::RTB);
        const Rectangle mbox{lx, ly, lw, 56.0f};
        // with_alpha(HAIRLINE, 190) era blanco casi opaco: el borde mas
        // brillante de la cabina estaba en una tarjeta que no cambia. Pasa a
        // HAIRLINE_HI; el realce queda para RTB, que si pide accion.
        ui::glass(mbox, theme::A_PANEL, theme::R_PANEL);
        ui::outline(mbox, rtb ? theme::with_alpha(theme::PHOS, 175)
                              : theme::HAIRLINE_HI, theme::R_PANEL);
        ui::icon(rtb ? ui::Icon::Check : ui::Icon::Target,
                 lx + 16.0f, ly + 18.0f, 13.0f, rtb ? theme::PHOS : theme::AMBER);
        const char* card_title = nullptr;
        if (net_mode) {
            const NetMode nm = net_kind();
            card_title = (nm == NetMode::COOP)
                ? TextFormat("COOP · OLA %d", w.wave)
                : (nm == NetMode::VERSUS
                    ? TextFormat("ENEMIGOS · %d - %d", net_kills, net_deaths)
                    : TextFormat("DUELO · %d - %d", net_kills, net_deaths));
        } else {
            card_title = TextFormat("M%02d · %s", w.mission.number, w.mission.name.c_str());
        }
        ui::text(lx + 30.0f, ly + 9.0f, card_title,
                 10.0f, theme::BONE, 0.9f, ui::Weight::SemiBold);
        if (rtb) {
            const bool blink = (static_cast<int>(GetTime() * 3.0) % 2) == 0;
            const bool is_cap = (w.mission.kind == MissionKind::AIRFIELD_CAPTURE);
            ui::text(lx + 30.0f, ly + 25.0f,
                     is_cap ? "ATERRIZA EN PISTA (CAPTURA)" : "ATERRIZA EN BASE / PORTAAV.",
                     8.5f, blink ? theme::PHOS : theme::PHOS_MID, 0.6f, ui::Weight::SemiBold);
            ui::bar(Rectangle{lx + 12.0f, ly + 43.0f, lw - 24.0f, 4.0f}, 1.0,
                    theme::PHOS, theme::with_alpha(theme::PHOS_LOW, 160));
        } else if (net_mode) {
            const NetMode nm = net_kind();
            const Bandit* peer_b = nullptr;
            int hostiles = 0;
            for (const Bandit& b : w.bandits) {
                if (b.remote && b.net_id == 0) peer_b = &b;
                else if (b.alive && !b.ally && !b.friendly) ++hostiles;
            }
            const bool up = peer_b != nullptr && peer_b->alive;
            const double hp = up ? clampd(peer_b->hp / 100.0, 0.0, 1.0) : 0.0;
            if (nm == NetMode::COOP) {
                ui::text(lx + 30.0f, ly + 25.0f,
                         TextFormat("HOSTILES %d · ALIADO %d%%",
                                    hostiles, static_cast<int>(hp * 100.0)),
                         9.0f, up ? theme::CYAN_ : theme::AMBER, 0.7f);
                ui::bar(Rectangle{lx + 12.0f, ly + 43.0f, lw - 24.0f, 4.5f},
                        up ? hp : 0.0, theme::CYAN_,
                        theme::with_alpha(theme::HAIRLINE, 180));
            } else {
                const char* rival_txt = !up ? "RIVAL DERRIBADO"
                    : (nm == NetMode::VERSUS
                        ? TextFormat("RIVAL %d%% · IA %d", static_cast<int>(hp * 100.0), hostiles)
                        : TextFormat("RIVAL %d%%", static_cast<int>(hp * 100.0)));
                ui::text(lx + 30.0f, ly + 25.0f, rival_txt,
                         9.0f, up ? theme::STEEL : theme::PHOS, 0.7f);
                ui::bar(Rectangle{lx + 12.0f, ly + 43.0f, lw - 24.0f, 4.5f},
                        up ? hp : 1.0, up ? theme::RED_ : theme::PHOS,
                        theme::with_alpha(theme::HAIRLINE, 180));
            }
        } else {
            const int goal = std::max(w.mission.goal, 1);
            const double frac = clampd(static_cast<double>(w.mission.done) / goal, 0.0, 1.0);
            ui::text(lx + 30.0f, ly + 25.0f,
                     TextFormat("OBJ %d/%d · IA %s", w.mission.done, w.mission.goal,
                                WeaponSystem::ai_difficulty_name(w.ai_difficulty)),
                     9.0f, theme::STEEL, 0.7f);
            ui::bar(Rectangle{lx + 12.0f, ly + 43.0f, lw - 24.0f, 4.5f}, frac,
                    theme::AMBER, theme::with_alpha(theme::HAIRLINE, 180));
        }

        // Integridad del casco
        ly += 62.0f;
        const double hf = clampd(w.hull / 100.0, 0.0, 1.0);
        const Color hcol = (hf > 0.65) ? theme::PHOS
                         : ((hf > 0.30) ? theme::AMBER : theme::RED_);
        const Rectangle hbox{lx, ly, lw, 32.0f};
        ui::glass(hbox, theme::A_PANEL, theme::R_PANEL);
        ui::outline(hbox, (hf <= 0.30) ? theme::RED_ : theme::HAIRLINE, theme::R_PANEL);
        ui::icon(ui::Icon::Hull, lx + 15.0f, ly + 16.0f, 12.0f, hcol);
        // STEEL y no STEEL_DIM: la etiqueta casi no se veia sobre cristal.
        ui::text(lx + 28.0f, ly + 5.0f, "CASCO", 8.5f, theme::STEEL, 1.0f, ui::Weight::SemiBold);
        ui::text_right(lx + lw - 10.0f, ly + 4.0f,
                       TextFormat("%.0f%%", w.hull), 10.0f, hcol, 0.6f, ui::Weight::SemiBold);
        ui::bar(Rectangle{lx + 28.0f, ly + 20.0f, lw - 38.0f, 4.5f},
                hf, hcol, theme::with_alpha(theme::HAIRLINE, 180));

        // Radio del punto de ala (wingman)
        ly += 38.0f;
        const Rectangle wbox{lx, ly, lw, 46.0f};
        ui::glass(wbox, theme::A_PANEL, theme::R_PANEL);
        ui::outline(wbox, theme::HAIRLINE, theme::R_PANEL);
        ui::icon(ui::Icon::Wing, lx + 15.0f, ly + 13.0f, 12.0f,
                 w.wing_alive ? theme::CYAN_ : theme::STEEL_DIM);
        const char* wstate = !w.wing_alive ? "CAIDO"
                           : (w.wing_cmd == WingCmd::FORMATION ? "FORMACION"
                           : (w.wing_cmd == WingCmd::ATTACK ? "ATACAR"
                           : (w.wing_cmd == WingCmd::COVER ? "CUBRIR" : "RTB")));
        ui::text(lx + 28.0f, ly + 6.0f, "ALA-1", 8.5f, theme::STEEL, 1.0f, ui::Weight::SemiBold);
        ui::text_right(lx + lw - 10.0f, ly + 6.0f, wstate, 9.0f,
                       w.wing_alive ? theme::CYAN_ : theme::RED_DIM, 0.9f, ui::Weight::SemiBold);
        if (w.wing_alive) {
            static const char* klabels[4] = {"5", "6", "7", "8"};
            static const char* clabels[4] = {"FRM", "ATK", "CUB", "RTB"};
            static const WingCmd cmds[4] = {WingCmd::FORMATION, WingCmd::ATTACK,
                                            WingCmd::COVER, WingCmd::RTB};
            float kx = lx + 10.0f;
            for (int i = 0; i < 4; ++i) {
                const bool act = (w.wing_cmd == cmds[i]);
                kx += ui::keycap(kx, ly + 23.0f, klabels[i], 8.0f,
                                 act ? theme::CYAN_ : theme::STEEL) + 3.0f;
                ui::text(kx, ly + 26.0f, clabels[i], 8.0f,
                         act ? theme::BONE : theme::STEEL_DIM, 0.3f);
                kx += ui::width(clabels[i], 8.0f, 0.3f) + 8.0f;
            }
        }

        // Registro tactico compacto (ultimas 3 lineas para mantener limpio el cristal)
        if (!w.feed.empty()) {
            float fy = ly + 54.0f;
            const std::size_t start_i = (w.feed.size() > 3) ? (w.feed.size() - 3) : 0;
            for (std::size_t fi = start_i; fi < w.feed.size(); ++fi) {
                const WeaponSystem::FeedEntry& fe = w.feed[fi];
                const float fade = static_cast<float>(clampd((9.5 - fe.age) / 1.5, 0.0, 1.0));
                if (fade <= 0.02f) continue;
                Color fc = theme::BONE;
                if (fe.kind == WeaponSystem::FeedEntry::KILL) fc = theme::PHOS;
                else if (fe.kind == WeaponSystem::FeedEntry::WARN) fc = theme::RED_;
                else if (fe.kind == WeaponSystem::FeedEntry::RADIO) fc = theme::CYAN_;
                const float fw = std::min(320.0f,
                    ui::width(fe.text.c_str(), 8.5f, 0.5f, ui::Weight::SemiBold) + 18.0f);
                const Rectangle fb{lx, fy, fw, 20.0f};
                ui::glass(fb, 0.48f * fade, 3.0f);
                DrawRectangle(static_cast<int>(fb.x), static_cast<int>(fb.y + 3.0f),
                              2, 14, theme::with_alpha(fc, u8(230.0 * fade)));
                ui::text(fb.x + 8.0f, fb.y + 4.0f, fe.text.c_str(), 8.5f,
                         theme::with_alpha(fc, u8(245.0 * fade)), 0.5f,
                         ui::Weight::SemiBold);
                fy += 23.0f;
            }
        }

        // Cartel breve de briefing al arrancar mision (centrado, sin solapar columna izquierda)
        if (w.mission.brief_t > 0.0 && !w.mission.brief.empty()) {
            const float alpha = static_cast<float>(clampd(w.mission.brief_t / 1.2, 0.0, 1.0));
            const float bw = 384.0f, bh = 50.0f;
            const Rectangle br{cx - bw * 0.5f, view.y + 126.0f, bw, bh};
            ui::glass(br, 0.78f * alpha, 6.0f);
            ui::outline(br, theme::with_alpha(theme::AMBER, u8(180 * alpha)), 6.0f);
            ui::text_center(cx, br.y + 9.0f,
                            TextFormat("MISION %02d · %s", w.mission.number, w.mission.name.c_str()),
                            11.5f, theme::with_alpha(theme::AMBER, u8(255 * alpha)), 1.5f,
                            ui::Weight::SemiBold);
            ui::text_center(cx, br.y + 28.0f, w.mission.brief.c_str(), 9.5f,
                            theme::with_alpha(theme::BONE, u8(235 * alpha)), 0.7f);
        }
    }

    // 3. Visor RWR Direccional (arriba derecha, a la izquierda de OLA/PTS, sin solapar)
    {
        const float rwr_r = 44.0f;
        const float rx = right - 282.0f;
        const float ry = view.y + 76.0f;
        const bool launch = w.rwr_launch;
        const bool track = w.rwr_tracking;
        const bool blink = (static_cast<int>(GetTime() * 8.0) % 2) == 0;
        const Color ring_col = launch ? (blink ? theme::RED_ : theme::RED_DIM)
                             : (track ? theme::AMBER : theme::HAIRLINE);
        DrawCircle(static_cast<int>(rx), static_cast<int>(ry), rwr_r + 3.0f,
                   theme::with_alpha(theme::VOID_, 175));
        DrawCircleLines(static_cast<int>(rx), static_cast<int>(ry), rwr_r, ring_col);
        DrawCircleLines(static_cast<int>(rx), static_cast<int>(ry), rwr_r * 0.55f,
                        theme::with_alpha(theme::PHOS_DIM, 95));
        DrawLine(static_cast<int>(rx - rwr_r), static_cast<int>(ry),
                 static_cast<int>(rx + rwr_r), static_cast<int>(ry),
                 theme::with_alpha(theme::PHOS_DIM, 60));
        DrawLine(static_cast<int>(rx), static_cast<int>(ry - rwr_r),
                 static_cast<int>(rx), static_cast<int>(ry + rwr_r),
                 theme::with_alpha(theme::PHOS_DIM, 60));
        // Silueta propia en el centro
        DrawTriangle(Vector2{rx, ry - 5.5f}, Vector2{rx - 4.0f, ry + 4.5f},
                     Vector2{rx + 4.0f, ry + 4.5f}, theme::PHOS);
        ui::text_center(rx, ry - rwr_r - 13.0f, "RWR", 8.5f,
                        launch ? theme::RED_ : (track ? theme::AMBER : theme::STEEL_DIM),
                        1.4f, ui::Weight::SemiBold);
        // Amenazas alrededor segun rumbo relativo
        for (const WeaponSystem::Threat& th : w.threats) {
            const double rel = th.bearing - dyn.tel.yaw;
            const double frac = clampd(th.range / 12000.0, 0.22, 0.90);
            const float px = rx + static_cast<float>(std::sin(rel) * rwr_r * frac);
            const float py = ry - static_cast<float>(std::cos(rel) * rwr_r * frac);
            const Color tc = th.missile ? theme::RED_ : theme::AMBER;
            if (th.missile) {
                DrawCircle(static_cast<int>(px), static_cast<int>(py), 3.5f, tc);
                if (blink) DrawCircleLines(static_cast<int>(px), static_cast<int>(py), 7.0f, tc);
                ui::text_center(px, py - 11.0f, "M", 8.0f, tc, 0.0f, ui::Weight::SemiBold);
            } else {
                DrawTriangle(Vector2{px, py - 4.0f}, Vector2{px - 3.5f, py + 3.0f},
                             Vector2{px + 3.5f, py + 3.0f}, tc);
            }
        }
        // Barra de proximidad de misil entrante bajo OLA/PTS (ancho 208px, sin desbordar)
        if (launch) {
            const Rectangle pbox{right - 224.0f, view.y + 112.0f, 208.0f, 44.0f};
            ui::glass(pbox, 0.86f, 5.0f);
            ui::outline(pbox, blink ? theme::RED_ : theme::RED_DIM, 5.0f);
            ui::text(pbox.x + 10.0f, pbox.y + 5.0f, "MISIL ENTRANTE", 9.0f, theme::RED_,
                     1.1f, ui::Weight::SemiBold);
            ui::text_right(pbox.x + pbox.width - 10.0f, pbox.y + 5.0f,
                           has_gp ? "L3 FLR" : "ESP FLR", 8.5f, theme::AMBER, 0.8f,
                           ui::Weight::SemiBold);
            ui::bar(Rectangle{pbox.x + 10.0f, pbox.y + 25.0f, pbox.width - 20.0f, 6.0f},
                    clampd(w.missile_prox, 0.12, 1.0), theme::RED_,
                    theme::with_alpha(theme::RED_DIM, 130));
        }
    }

    // 4. Silueta tactica de danos y pilones de misiles (junto al bloque de armas,
    //    sin solapar la cinta de altitud ni el panel de armamento en cabina 1P)
    {
        const float dmg_pct = static_cast<float>(clampd(100.0 - w.hull, 0.0, 100.0));
        const Color scol = (dmg_pct < 30.0f) ? theme::PHOS
                         : ((dmg_pct < 65.0f) ? theme::AMBER : theme::RED_);
        const float sx = right - 304.0f;
        const float sy = view.y + view.height - 96.0f;
        const Rectangle dbox{sx - 44.0f, sy - 34.0f, 88.0f, 86.0f};
        ui::glass(dbox, 0.55f, 5.0f);
        ui::outline(dbox, theme::HAIRLINE, 5.0f);
        // Silueta estilizada del caza vista desde arriba (lineas nitidas de fosforo)
        const Vector2 nose{sx, sy - 22.0f};
        const Vector2 wing_l{sx - 20.0f, sy + 4.0f};
        const Vector2 wing_r{sx + 20.0f, sy + 4.0f};
        const Vector2 tail_l{sx - 9.0f, sy + 18.0f};
        const Vector2 tail_r{sx + 9.0f, sy + 18.0f};
        DrawLineEx(nose, wing_l, 1.8f, scol);
        DrawLineEx(nose, wing_r, 1.8f, scol);
        DrawLineEx(wing_l, {sx - 5.5f, sy + 8.0f}, 1.6f, scol);
        DrawLineEx(wing_r, {sx + 5.5f, sy + 8.0f}, 1.6f, scol);
        DrawLineEx({sx - 5.5f, sy + 8.0f}, tail_l, 1.6f, scol);
        DrawLineEx({sx + 5.5f, sy + 8.0f}, tail_r, 1.6f, scol);
        DrawLineEx(tail_l, tail_r, 1.5f, scol);
        DrawLineEx(nose, {sx, sy + 16.0f}, 1.2f, theme::with_alpha(scol, 150));

        // Iconos de misiles R-77 listos a ambos lados de las alas
        const int shown_m = std::min(w.missiles_left, 4);
        for (int i = 0; i < 4; ++i) {
            const float side_s = (i < 2) ? -1.0f : 1.0f;
            const float off = ((i % 2) == 0) ? 26.0f : 33.0f;
            const bool loaded = (i < shown_m);
            const Color mc = loaded ? theme::PHOS : theme::with_alpha(theme::STEEL_DIM, 90);
            DrawLineEx({sx + side_s * off, sy - 10.0f}, {sx + side_s * off, sy + 10.0f},
                       loaded ? 2.2f : 1.2f, mc);
        }
        ui::text_center(sx, sy + 23.0f, TextFormat("DMG %.0f%%", dmg_pct), 8.5f,
                        scol, 0.9f, ui::Weight::SemiBold);
        if (!net_mode) {
            const int cap = airfields.captured_count();
            const int tot = static_cast<int>(airfields.all().size());
            ui::text_center(sx, sy + 35.0f, TextFormat("BASES %d/%d", cap, tot), 8.0f,
                            theme::CYAN_, 0.7f, ui::Weight::SemiBold);
        }
    }
}

// ==========================================================================
// PANTALLA AL MORIR / DERRIBO
// ==========================================================================
void Simulator::draw_death_screen(Rectangle view) {
    // En un duelo no hay "reiniciar vuelo": se reaparece solo a los cinco
    // segundos. Se dice cuanto falta en vez de ofrecer botones que aqui no
    // significan nada.
    if (net_mode) {
        const float cx = view.x + view.width * 0.5f;
        const float cy = view.y + view.height * 0.5f;
        DrawRectangleRec(view, Color{14, 6, 8, 150});
        const Rectangle card{cx - 240.0f, cy - 70.0f, 480.0f, 140.0f};
        ui::glass(card, 0.92f, 8.0f);
        ui::outline(card, theme::with_alpha(theme::RED_, 200), 8.0f, 1.5f);
        ui::text_center(cx, card.y + 26.0f, "AVION DERRIBADO", 24.0f,
                        theme::RED_, 2.6f, ui::Weight::SemiBold);
        const int left = static_cast<int>(std::ceil(std::max(0.0, 5.0 - net_respawn_t_)));
        ui::text_center(cx, card.y + 68.0f,
                        TextFormat("REAPARECES EN %d", left), 16.0f,
                        theme::BONE, 1.6f, ui::Weight::Medium);
        ui::text_center(cx, card.y + 100.0f,
                        "EL DUELO SIGUE: NO CIERRES LA PARTIDA", 9.5f,
                        theme::STEEL, 1.2f);
        return;
    }
    const float fade = static_cast<float>(clampd(death_t_ / 0.85, 0.0, 1.0));
    const float cx = view.x + view.width * 0.5f;
    const float cy = view.y + view.height * 0.5f;
    const bool has_gp = gamepad_enabled && first_gamepad() >= 0;

    // Velo oscuro carmesi progresivo
    DrawRectangleRec(view, Color{14, 6, 8, u8(165.0 * fade)});

    const float cw = 520.0f, ch = 350.0f;
    const Rectangle card{cx - cw * 0.5f, cy - ch * 0.5f, cw, ch};
    ui::glass(card, 0.90f * fade, 8.0f);
    ui::outline(card, theme::with_alpha(theme::RED_, u8(200.0 * fade)), 8.0f, 1.5f);
    ui::brackets(card, 18.0f, theme::with_alpha(theme::RED_, u8(240.0 * fade)), 2.0f);

    // Cabecera con icono de calavera y causa
    ui::icon(ui::Icon::Skull, cx, card.y + 38.0f, 26.0f, theme::RED_);
    const bool combat_kill = !weapons.damage_cause.empty();
    ui::text_center(cx, card.y + 62.0f,
                    combat_kill ? "AERONAVE DERRIBADA" : "PERDIDA DEL JET",
                    26.0f, theme::RED_, 2.8f, ui::Weight::SemiBold);
    std::string reason = combat_kill ? weapons.damage_cause : dyn.tel.crash_reason;
    if (reason.empty()) reason = "IMPACTO CONTRA EL TERRENO";
    for (char& c : reason) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    ui::text_center(cx, card.y + 96.0f, reason.c_str(), 11.5f, theme::BONE, 1.4f);
    ui::hline(card.x + 28.0f, card.x + cw - 28.0f, card.y + 120.0f, theme::HAIRLINE);

    // Estadisticas de la salida en 2x3 tarjetas limpias
    const int acc = weapons.shots_fired > 0
        ? static_cast<int>(std::round(100.0 * weapons.shots_hit / weapons.shots_fired)) : 0;
    struct Stat { const char* label; std::string val; Color col; };
    const Stat stats[6] = {
        {"PUNTUACION", TextFormat("%d", weapons.score), theme::AMBER},
        {"DERRIBOS AEREOS", TextFormat("%d", weapons.kills_air), theme::PHOS},
        {"SAM / TIERRA", TextFormat("%d", weapons.sams_destroyed + weapons.ground_destroyed), theme::CYAN_},
        {"PRECISION CANON", TextFormat("%d%%", acc), theme::BONE},
        {"TIEMPO VUELO", TextFormat("%.0f s", dyn.t), theme::STEEL},
        {"IMPACTOS REC.", TextFormat("%d", weapons.hits_taken), theme::RED_},
    };
    const float gw = (cw - 72.0f) / 3.0f;
    const float gh = 54.0f;
    for (int i = 0; i < 6; ++i) {
        const int col = i % 3, row = i / 3;
        const Rectangle sbox{card.x + 28.0f + col * (gw + 8.0f),
                             card.y + 134.0f + row * (gh + 8.0f), gw, gh};
        ui::glass(sbox, 0.55f, 5.0f);
        ui::outline(sbox, theme::with_alpha(theme::HAIRLINE, 120), 5.0f);
        ui::text_center(sbox.x + gw * 0.5f, sbox.y + 8.0f, stats[i].label,
                        8.0f, theme::STEEL_DIM, 1.0f, ui::Weight::SemiBold);
        ui::text_center(sbox.x + gw * 0.5f, sbox.y + 24.0f, stats[i].val.c_str(),
                        18.0f, stats[i].col, 0.8f, ui::Weight::SemiBold);
    }

    // Botones interactivos (clic o teclado/mando)
    const float by = card.y + ch - 68.0f;
    const float bw = 148.0f, bh = 38.0f;
    const Rectangle b_retry{cx - bw * 1.5f - 10.0f, by, bw, bh};
    const Rectangle b_deck {cx - bw * 0.5f,         by, bw, bh};
    const Rectangle b_menu {cx + bw * 0.5f + 10.0f, by, bw, bh};
    const Vector2 mp = GetMousePosition();
    auto draw_btn = [&](Rectangle r, const char* key, const char* label, Color accent) -> bool {
        const bool hov = CheckCollisionPointRec(mp, r);
        ui::glass(r, hov ? 0.90f : 0.68f, 5.0f);
        ui::outline(r, hov ? accent : theme::HAIRLINE, 5.0f, hov ? 1.5f : 1.0f);
        const float kw = ui::prompt_width(key, has_gp, 9.0f);
        const float lw = ui::width(label, 9.5f, 1.0f, ui::Weight::SemiBold);
        const float sx = r.x + (r.width - (kw + lw + 6.0f)) * 0.5f;
        if (has_gp) ui::pad_button(sx, r.y + 10.0f, key, 9.0f);
        else ui::keycap(sx, r.y + 10.0f, key, 9.0f, accent);
        ui::text(sx + kw + 6.0f, r.y + 13.0f, label, 9.5f,
                 hov ? accent : theme::BONE, 1.0f, ui::Weight::SemiBold);
        return hov && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    };
    if (draw_btn(b_retry, has_gp ? "A" : "R", "REINTENTAR", theme::PHOS)
        || (death_t_ > 0.5 && has_gp && IsGamepadButtonPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN))) {
        start(false);
        notify("REINICIO EN VUELO");
    }
    if (draw_btn(b_deck, has_gp ? "Y" : "SH+R", "PORTAAVIONES", theme::AMBER)) {
        start(true);
        notify("REINICIO EN CUBIERTA");
    }
    if (draw_btn(b_menu, has_gp ? "B" : "ESC", "MENU", theme::RED_)) {
        exit_to_menu = true;
    }
}

// ==========================================================================
// PARTE DE MISION CUMPLIDA (DEBRIEF)
// ==========================================================================
void Simulator::draw_debrief(Rectangle view) {
    const float fade = static_cast<float>(clampd(debrief_t_ / 0.6, 0.0, 1.0));
    const float cx = view.x + view.width * 0.5f;
    const float cy = view.y + view.height * 0.5f;
    const bool has_gp = gamepad_enabled && first_gamepad() >= 0;

    DrawRectangleRec(view, Color{6, 14, 12, u8(145.0 * fade)});

    const float cw = 490.0f, ch = 310.0f;
    const Rectangle card{cx - cw * 0.5f, cy - ch * 0.5f, cw, ch};
    ui::glass(card, 0.90f * fade, 8.0f);
    ui::outline(card, theme::with_alpha(theme::PHOS, u8(200.0 * fade)), 8.0f, 1.5f);
    ui::brackets(card, 18.0f, theme::PHOS, 2.0f);

    ui::icon(ui::Icon::Check, cx, card.y + 34.0f, 24.0f, theme::PHOS);
    ui::text_center(cx, card.y + 56.0f, "MISION CUMPLIDA", 24.0f, theme::PHOS,
                    2.6f, ui::Weight::SemiBold);
    ui::text_center(cx, card.y + 88.0f,
                    TextFormat("MISION %02d · %s", weapons.mission.number,
                               weapons.mission.name.c_str()),
                    11.5f, theme::BONE, 1.4f);
    ui::hline(card.x + 28.0f, card.x + cw - 28.0f, card.y + 112.0f, theme::HAIRLINE);

    const int mkills = weapons.kills_air - weapons.mission.kills_start;
    const int msams  = weapons.sams_destroyed - weapons.mission.sams_start;
    const int mgrnd  = weapons.ground_destroyed - weapons.mission.ground_start;
    struct Row { const char* k; std::string v; Color c; };
    const Row rows[4] = {
        {"DERRIBOS EN MISION", TextFormat("%d", std::max(0, mkills)), theme::PHOS},
        {"SAM / BLANCOS SUPERFICIE", TextFormat("%d", std::max(0, msams + mgrnd)), theme::CYAN_},
        {"BONIFICACION DE MISION", TextFormat("+%d PTS", weapons.mission.bonus), theme::AMBER},
        {"PUNTUACION TOTAL", TextFormat("%d PTS", weapons.score), theme::BONE},
    };
    float ry = card.y + 126.0f;
    for (const Row& r : rows) {
        ui::text(card.x + 36.0f, ry, r.k, 10.5f, theme::STEEL, 1.0f);
        ui::text_right(card.x + cw - 36.0f, ry - 1.0f, r.v.c_str(), 13.0f,
                       r.c, 0.8f, ui::Weight::SemiBold);
        ry += 25.0f;
    }

    const float by = card.y + ch - 60.0f;
    const Rectangle b_next{cx - 170.0f, by, 210.0f, 38.0f};
    const Rectangle b_menu{cx + 52.0f,  by, 118.0f, 38.0f};
    const Vector2 mp = GetMousePosition();
    const bool h_next = CheckCollisionPointRec(mp, b_next);
    ui::glass(b_next, h_next ? 0.92f : 0.72f, 5.0f);
    ui::outline(b_next, h_next ? theme::PHOS : theme::PHOS_DIM, 5.0f, 1.5f);
    ui::hint(b_next.x + 18.0f, b_next.y + 11.0f, has_gp ? "A" : "ENT",
             "SIGUIENTE MISION", has_gp, theme::PHOS);
    if (h_next && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        dyn.fuel = CFG.fuel_capacity;
        weapons.reload();
        weapons.start_mission(weapons.mission.number + 1, dyn.pos, env.terrain);
        notify("NUEVA MISION");
    }

    const bool h_menu = CheckCollisionPointRec(mp, b_menu);
    ui::glass(b_menu, h_menu ? 0.90f : 0.68f, 5.0f);
    ui::outline(b_menu, h_menu ? theme::AMBER : theme::HAIRLINE, 5.0f);
    ui::hint(b_menu.x + 18.0f, b_menu.y + 11.0f, has_gp ? "B" : "ESC",
             "MENU", has_gp, theme::STEEL);
    if (h_menu && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) exit_to_menu = true;
}

}  // namespace su57
