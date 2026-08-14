#include "view/worldmap.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "view/theme.hpp"

namespace su57 {
namespace {

// Paleta hipsometrica: la de un mapa fisico de toda la vida. Azules bajo el
// mar, verdes en la llanura, ocres en la media montana y blanco en la nieve.
// Se lee sin leyenda porque es la convencion que todo el mundo ha visto en
// un atlas.
Color relief_color(double h) {
    struct Stop { double h; unsigned char r, g, b; };
    static const Stop S[] = {
        {-4000.0,  10,  28,  58}, {  -1.0,  22,  62, 110},
        {    2.0, 198, 186, 142}, {  60.0,  74, 122,  54},
        {  400.0,  96, 132,  56}, { 1000.0, 130, 126,  70},
        { 1900.0, 138, 118,  86}, { 2900.0, 152, 146, 138},
        { 4200.0, 224, 228, 234}, { 8000.0, 252, 253, 255}};
    constexpr int N = sizeof(S) / sizeof(S[0]);
    if (h <= S[0].h) return Color{S[0].r, S[0].g, S[0].b, 255};
    for (int i = 1; i < N; ++i) {
        if (h > S[i].h) continue;
        const double t = (h - S[i - 1].h) / (S[i].h - S[i - 1].h);
        return Color{
            static_cast<unsigned char>(S[i - 1].r + (S[i].r - S[i - 1].r) * t),
            static_cast<unsigned char>(S[i - 1].g + (S[i].g - S[i - 1].g) * t),
            static_cast<unsigned char>(S[i - 1].b + (S[i].b - S[i - 1].b) * t),
            255};
    }
    return Color{S[N - 1].r, S[N - 1].g, S[N - 1].b, 255};
}

}  // namespace

WorldMap::~WorldMap() { unload(); }

void WorldMap::unload() {
    if (has_) { UnloadTexture(relief_); has_ = false; }
}

void WorldMap::zoom(double d) {
    half_extent = clampd(half_extent * (1.0 - d * 0.18), 6000.0, 90000.0);
}

// --------------------------------------------------------------------------
void WorldMap::build(const Terrain& terrain) {
    unload();
    Image img = GenImageColor(SAMPLES, SAMPLES, BLACK);
    const double step = 2.0 * half_extent / SAMPLES;

    // Sombreado analitico del relieve, con el sol convencional de cartografia
    // al noroeste. Sin el, un mapa hipsometrico plano no deja distinguir una
    // ladera de una meseta a la misma altura.
    for (int py = 0; py < SAMPLES; ++py) {
        for (int px = 0; px < SAMPLES; ++px) {
            // Norte hacia ARRIBA: la fila 0 es el norte maximo.
            const double n = half_extent - py * step;
            const double e = -half_extent + px * step;
            const double h = terrain.height(n, e);
            Color c = relief_color(h);
            if (h > 0.0) {
                const double dn = terrain.height(n + step, e) - h;
                const double de = terrain.height(n, e + step) - h;
                // Iluminacion desde el noroeste, a 45 grados
                const double sh = clampd(1.0 + (dn - de) / (step * 0.9) * 0.55,
                                         0.55, 1.45);
                c.r = static_cast<unsigned char>(clampd(c.r * sh, 0, 255));
                c.g = static_cast<unsigned char>(clampd(c.g * sh, 0, 255));
                c.b = static_cast<unsigned char>(clampd(c.b * sh, 0, 255));
            }
            ImageDrawPixel(&img, px, py, c);
        }
    }
    relief_ = LoadTextureFromImage(img);
    UnloadImage(img);
    has_ = true;
    built_extent_ = half_extent;
}

// --------------------------------------------------------------------------
void WorldMap::draw(const Terrain& terrain, const Telemetry& tel,
                    const Vec3& pos, const std::vector<Contact>& contacts,
                    const std::vector<Vec3>& trail, Rectangle view) {
    if (!open) return;
    if (!has_ || built_extent_ != half_extent) build(terrain);

    // Cuadrado centrado: un mapa estirado miente sobre las distancias.
    const float side = std::min(view.width, view.height) - 120.0f;
    const Rectangle box{view.x + (view.width - side) * 0.5f,
                        view.y + (view.height - side) * 0.5f, side, side};

    DrawRectangleRec(view, Color{3, 5, 4, 232});
    DrawTexturePro(relief_, Rectangle{0, 0, static_cast<float>(SAMPLES),
                                      static_cast<float>(SAMPLES)},
                   box, Vector2{0, 0}, 0.0f, WHITE);
    DrawRectangleLinesEx(box, 2, theme::PHOS);

    // Mundo -> pantalla. Norte arriba, este a la derecha.
    const double k = side / (2.0 * half_extent);
    auto to_map = [&](double n, double e) {
        return Vector2{static_cast<float>(box.x + side * 0.5 + e * k),
                       static_cast<float>(box.y + side * 0.5 - n * k)};
    };

    // --- Rejilla de 10 km --------------------------------------------------
    // Da escala. Sin rejilla, un mapa no dice si algo esta a 2 km o a 40.
    for (double g = -half_extent; g <= half_extent; g += 10000.0) {
        const Vector2 a = to_map(g, -half_extent), b = to_map(g, half_extent);
        DrawLineV(a, b, Color{0, 88, 44, 90});
        const Vector2 c = to_map(-half_extent, g), d = to_map(half_extent, g);
        DrawLineV(c, d, Color{0, 88, 44, 90});
    }

    // --- Traza recorrida ---------------------------------------------------
    for (std::size_t i = 0; i + 1 < trail.size(); ++i)
        DrawLineV(to_map(trail[i].x, trail[i].y),
                  to_map(trail[i + 1].x, trail[i + 1].y),
                  Color{0, 220, 140, 130});

    // --- Puntos de interes -------------------------------------------------
    for (const Contact& c : contacts) {
        const Vector2 p = to_map(c.north, c.east);
        if (!CheckCollisionPointRec(p, box)) continue;
        Color col = theme::STEEL;
        float r = 4.0f;
        switch (c.kind) {
        case Contact::AIRFIELD: col = theme::PHOS;   r = 7.0f; break;
        case Contact::CARRIER:  col = theme::CYAN_;  r = 7.0f; break;
        case Contact::HOSTILE:  col = theme::RED_;   r = 5.0f; break;
        case Contact::NEUTRAL:  col = theme::CYAN_;  r = 4.0f; break;
        case Contact::WAYPOINT: col = theme::AMBER;  r = 4.0f; break;
        default:                col = theme::STRUCTURE; break;
        }
        if (c.kind == Contact::AIRFIELD) {
            // Simbolo de aerodromo: circulo con la pista cruzada dentro, que
            // es como se dibuja en una carta de navegacion real.
            DrawCircleLines(static_cast<int>(p.x), static_cast<int>(p.y), r, col);
            DrawLineV(Vector2{p.x - r, p.y + r}, Vector2{p.x + r, p.y - r}, col);
        } else if (c.kind == Contact::CARRIER) {
            DrawRectangleLines(static_cast<int>(p.x) - 6,
                               static_cast<int>(p.y) - 4, 12, 8, col);
        } else {
            DrawCircleV(p, r, col);
        }
        if (c.kind == Contact::AIRFIELD || c.kind == Contact::CARRIER)
            DrawText(c.label.c_str(), static_cast<int>(p.x) + 11,
                     static_cast<int>(p.y) - 6, 13, col);
    }

    // --- El avion -----------------------------------------------------------
    const Vector2 me = to_map(pos.x, pos.y);
    const double psi = tel.yaw;
    const Vector2 nose{me.x + static_cast<float>(std::sin(psi) * 15.0),
                       me.y - static_cast<float>(std::cos(psi) * 15.0)};
    const Vector2 l{me.x + static_cast<float>(std::sin(psi + 2.4) * 10.0),
                    me.y - static_cast<float>(std::cos(psi + 2.4) * 10.0)};
    const Vector2 r2{me.x + static_cast<float>(std::sin(psi - 2.4) * 10.0),
                     me.y - static_cast<float>(std::cos(psi - 2.4) * 10.0)};
    DrawTriangle(nose, l, r2, theme::BONE);
    DrawCircleLines(static_cast<int>(me.x), static_cast<int>(me.y), 3,
                    theme::VOID_);

    // --- Cartela -----------------------------------------------------------
    DrawRectangle(static_cast<int>(box.x), static_cast<int>(box.y) - 42,
                  static_cast<int>(side), 40, Color{6, 9, 7, 240});
    DrawText("MAPA DEL ESCENARIO", static_cast<int>(box.x) + 12,
             static_cast<int>(box.y) - 34, 20, theme::PHOS);
    char buf[160];
    std::snprintf(buf, sizeof(buf),
                  "LADO %.0f km   ·   N %+.1f km   E %+.1f km   ·   "
                  "RUEDA ACERCAR   ·   M CERRAR",
                  2.0 * half_extent / 1000.0, pos.x / 1000.0, pos.y / 1000.0);
    DrawText(buf, static_cast<int>(box.x) + 12, static_cast<int>(box.y) - 14,
             12, theme::PHOS_MID);

    // Rosa de los vientos: el mapa NO gira, y hay que decirlo.
    DrawText("N", static_cast<int>(box.x + side * 0.5) - 5,
             static_cast<int>(box.y) + 8, 20, theme::AMBER);
}

}  // namespace su57
