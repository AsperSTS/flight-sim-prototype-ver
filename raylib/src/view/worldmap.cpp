#include "view/worldmap.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "view/theme.hpp"
#include "view/ui.hpp"

namespace su57 {
namespace {

// Paleta hipsometrica: la de un mapa fisico de toda la vida. Azules bajo el
// mar, verdes en la llanura, ocres en la media montana y blanco en la nieve.
// Se lee sin leyenda porque es la convencion que todo el mundo ha visto en
// un atlas.
// El mapa no es una ventana a otra pantalla: es un REFLEJO proyectado sobre
// la burbuja de la cabina. Un reflejo no tapa lo que hay detras, se suma a
// ello, y por eso el relieve se tine de fosforo verde en vez de conservar sus
// colores: un proyector de cabina emite en un solo color, y la unica forma de
// representar altura con un solo color es la luminancia.
//
// Devuelve el color ya convertido a fosforo, con su luminancia.
Color to_phosphor(Color c, double gain) {
    // Luminancia perceptual: el ojo es mucho mas sensible al verde que al
    // azul, y usar la media aritmetica aplanaria el mar contra la montana.
    const double y = (0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b) / 255.0;
    const double k = clampd(std::pow(y, 0.85) * gain, 0.0, 1.0);
    return Color{static_cast<unsigned char>(24 * k),
                 static_cast<unsigned char>(255 * k),
                 static_cast<unsigned char>(205 * k),
                 static_cast<unsigned char>(clampd(150.0 * k + 26.0, 0, 255))};
}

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
    half_extent = clampd(half_extent * (1.0 - d * 0.18), 6000.0, 320000.0);
}

// --------------------------------------------------------------------------
void WorldMap::build(const Terrain& terrain) {
    unload();
    Image img = GenImageColor(SAMPLES, SAMPLES, BLACK);
    const double step = 2.0 * half_extent / SAMPLES;

    // Primera pasada: solo suelo y agua. `ground` evita el clima, que este
    // mapa no usa (la paleta es hipsometrica), y guardar la rejilla permite
    // sombrear el relieve con vecinos ya muestreados en vez de lanzar dos
    // consultas mas al ruido por pixel.
    constexpr std::size_t N = static_cast<std::size_t>(SAMPLES) * SAMPLES;
    std::vector<float> H(N);
    std::vector<float> W(N);            // nivel de agua, o NO_WATER
    std::vector<unsigned char> wet(N);
    for (int py = 0; py < SAMPLES; ++py) {
        for (int px = 0; px < SAMPLES; ++px) {
            // Norte hacia ARRIBA: la fila 0 es el norte maximo del teatro.
            const double n = center_n + half_extent - py * step;
            const double e = -half_extent + px * step;
            const WorldSample s = terrain.ground(n, e);
            const std::size_t i = static_cast<std::size_t>(py) * SAMPLES + px;
            H[i] = s.height;
            W[i] = s.water;
            wet[i] = s.underwater() ? 1 : 0;
        }
    }

    // Sombreado analitico del relieve, con el sol convencional de cartografia
    // al noroeste. Sin el, un mapa hipsometrico plano no deja distinguir una
    // ladera de una meseta a la misma altura.
    for (int py = 0; py < SAMPLES; ++py) {
        for (int px = 0; px < SAMPLES; ++px) {
            const std::size_t i = static_cast<std::size_t>(py) * SAMPLES + px;
            const double h = H[i];
            const bool water = wet[i] != 0;
            Color c;
            if (water) {
                // Carta tactica militar: oceano azul marino profundo con
                // batimetria suave cerca de la costa y rios legibles.
                const double depth = clampd((W[i] - h) / 260.0, 0.0, 1.0);
                c = Color{
                    static_cast<unsigned char>(30.0 - 12.0 * depth),
                    static_cast<unsigned char>(54.0 - 20.0 * depth),
                    static_cast<unsigned char>(78.0 - 22.0 * depth), 255};
            } else {
                // Paleta topografica natural (oliva -> ocre -> roca -> nieve alpina)
                if (h < 220.0) {
                    const double t = clampd(h / 220.0, 0.0, 1.0);
                    c = Color{
                        static_cast<unsigned char>(74.0 + 18.0 * t),
                        static_cast<unsigned char>(86.0 + 10.0 * t),
                        static_cast<unsigned char>(58.0 - 4.0 * t), 255};
                } else if (h < 1400.0) {
                    const double t = clampd((h - 220.0) / 1180.0, 0.0, 1.0);
                    c = Color{
                        static_cast<unsigned char>(92.0 + 26.0 * t),
                        static_cast<unsigned char>(96.0 - 8.0 * t),
                        static_cast<unsigned char>(54.0 + 12.0 * t), 255};
                } else if (h < 3200.0) {
                    const double t = clampd((h - 1400.0) / 1800.0, 0.0, 1.0);
                    c = Color{
                        static_cast<unsigned char>(118.0 + 22.0 * t),
                        static_cast<unsigned char>(88.0 + 38.0 * t),
                        static_cast<unsigned char>(66.0 + 54.0 * t), 255};
                } else {
                    const double t = clampd((h - 3200.0) / 2200.0, 0.0, 1.0);
                    c = Color{
                        static_cast<unsigned char>(140.0 + 82.0 * t),
                        static_cast<unsigned char>(126.0 + 98.0 * t),
                        static_cast<unsigned char>(120.0 + 108.0 * t), 255};
                }
            }
            if (h > 0.0 && !water) {
                const std::size_t in =
                    static_cast<std::size_t>(std::max(py - 1, 0)) * SAMPLES + px;
                const std::size_t ie =
                    static_cast<std::size_t>(py) * SAMPLES + std::min(px + 1, SAMPLES - 1);
                const double dn = H[in] - h;
                const double de = H[ie] - h;
                // Iluminacion desde el noroeste, a 45 grados
                const double sh = clampd(1.0 + (dn - de) / (step * 0.85) * 0.65,
                                         0.52, 1.42);
                c.r = static_cast<unsigned char>(clampd(c.r * sh, 0, 255));
                c.g = static_cast<unsigned char>(clampd(c.g * sh, 0, 255));
                c.b = static_cast<unsigned char>(clampd(c.b * sh, 0, 255));
            }
            // Curvas de nivel sutiles cada 500 m
            const double band = std::fmod(std::fabs(h), 500.0);
            if (h > 0.0 && !water && band < 24.0) {
                c.r = static_cast<unsigned char>(c.r * 0.82);
                c.g = static_cast<unsigned char>(c.g * 0.82);
                c.b = static_cast<unsigned char>(c.b * 0.82);
            }
            ImageDrawPixel(&img, px, py, c);
        }
    }
    relief_ = LoadTextureFromImage(img);
    SetTextureFilter(relief_, TEXTURE_FILTER_BILINEAR);
    UnloadImage(img);
    has_ = true;
    built_extent_ = half_extent;
}

// --------------------------------------------------------------------------
void WorldMap::draw(const Terrain& terrain, const Telemetry& tel,
                    const Vec3& pos, const std::vector<Contact>& contacts,
                    const std::vector<Vec3>& trail, Rectangle view,
                    const WeaponSystem* weapons,
                    const Airfields* airfields) {
    if (!open) return;
    if (!has_ || built_extent_ != half_extent) build(terrain);

    // Cuadrado centrado: un mapa estirado miente sobre las distancias.
    const float side = std::min(view.width, view.height) - 120.0f;
    const Rectangle box{view.x + (view.width - side) * 0.5f,
                        view.y + (view.height - side) * 0.5f, side, side};

    // Velo oscuro limpio detras de la carta tactica para que las bases,
    // anillos SAM y relieve se lean al instante sin ruido de la cabina 3D.
    DrawRectangleRec(view, Color{6, 10, 14, 185});
    DrawTexturePro(relief_, Rectangle{0, 0, static_cast<float>(SAMPLES),
                                      static_cast<float>(SAMPLES)},
                   box, Vector2{0, 0}, 0.0f, Color{255, 255, 255, 242});

    DrawRectangleLinesEx(box, 2, theme::with_alpha(theme::PHOS, 190));
    // Esquinas marcadas, como el encuadre de una mira: refuerzan el borde
    // sin necesidad de un marco opaco.
    const float m = 26.0f;
    for (int sx = 0; sx < 2; ++sx) {
        for (int sy = 0; sy < 2; ++sy) {
            const float x = sx ? box.x + side : box.x;
            const float y = sy ? box.y + side : box.y;
            const float dx = sx ? -m : m, dy = sy ? -m : m;
            DrawLineEx(Vector2{x, y}, Vector2{x + dx, y}, 3.0f, theme::PHOS);
            DrawLineEx(Vector2{x, y}, Vector2{x, y + dy}, 3.0f, theme::PHOS);
        }
    }

    // Mundo -> pantalla. Norte arriba, este a la derecha, centrado en `center_n`.
    const double k = side / (2.0 * half_extent);
    auto to_map = [&](double n, double e) {
        return Vector2{static_cast<float>(box.x + side * 0.5 + e * k),
                       static_cast<float>(box.y + side * 0.5 - (n - center_n) * k)};
    };

    // --- Rejilla tactica alfanumerica (A..J / 1..10) -----------------------
    {
        constexpr int CELLS = 10;
        const float cell_px = side / static_cast<float>(CELLS);
        for (int i = 1; i < CELLS; ++i) {
            const float x = box.x + i * cell_px;
            const float y = box.y + i * cell_px;
            DrawLineV({x, box.y}, {x, box.y + side}, Color{175, 200, 185, 42});
            DrawLineV({box.x, y}, {box.x + side, y}, Color{175, 200, 185, 42});
        }
        for (int i = 0; i < CELLS; ++i) {
            const char col_lbl[4] = {static_cast<char>('1' + (i % 9)), (i == 9 ? '0' : '\0'), '\0', '\0'};
            const char row_lbl[2] = {static_cast<char>('A' + i), '\0'};
            const char* ctxt = (i == 9) ? "10" : col_lbl;
            ui::text_center(box.x + (i + 0.5f) * cell_px, box.y + 4.0f,
                            ctxt, 9.0f, theme::with_alpha(theme::BONE, 155), 0.5f);
            ui::text(box.x + 5.0f, box.y + (i + 0.5f) * cell_px - 5.0f,
                     row_lbl, 9.0f, theme::with_alpha(theme::BONE, 155), 0.5f);
        }
    }

    // --- Zonas de control territorial (bases aliadas vs enemigas) ----------
    if (airfields) {
        BeginScissorMode(static_cast<int>(box.x), static_cast<int>(box.y),
                         static_cast<int>(side), static_cast<int>(side));
        const float zone_r = static_cast<float>(9500.0 * k);
        // Portaaviones: zona aliada en mar
        const Vector2 cp = to_map(0.0, 0.0);
        DrawCircleV(cp, zone_r * 0.85f, Color{50, 195, 245, 24});
        DrawCircleLines(static_cast<int>(cp.x), static_cast<int>(cp.y),
                        zone_r * 0.85f, Color{65, 210, 255, 75});
        for (const Airfield& f : airfields->all()) {
            const Vector2 fp = to_map(f.north, f.east);
            const Color fill = f.friendly ? Color{45, 210, 165, 28} : Color{235, 65, 55, 26};
            const Color edge = f.friendly ? Color{60, 235, 190, 95} : Color{245, 85, 70, 90};
            DrawCircleV(fp, zone_r, fill);
            DrawCircleLines(static_cast<int>(fp.x), static_cast<int>(fp.y), zone_r, edge);
        }
        EndScissorMode();
    }

    // --- Traza recorrida ---------------------------------------------------
    for (std::size_t i = 0; i + 1 < trail.size(); ++i)
        DrawLineV(to_map(trail[i].x, trail[i].y),
                  to_map(trail[i + 1].x, trail[i + 1].y),
                  Color{0, 220, 140, 130});

    // --- Puntos de interes (portaaviones y bases con estado de territorio) ---
    for (const Contact& c : contacts) {
        const Vector2 p = to_map(c.north, c.east);
        if (!CheckCollisionPointRec(p, box)) continue;
        if (c.kind == Contact::AIRFIELD && airfields) continue; // dibujadas abajo con estado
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
        if (c.kind == Contact::CARRIER) {
            // Estrella / cubierta de portaaviones
            DrawPolyLinesEx(p, 5, 8.5f, -18.0f, 1.8f, col);
            ui::text(p.x + 11.0f, p.y - 6.0f, c.label.c_str(), 10.5f, col, 0.4f, ui::Weight::SemiBold);
        } else if (c.kind == Contact::AIRFIELD) {
            DrawCircleLines(static_cast<int>(p.x), static_cast<int>(p.y), r, col);
            DrawLineV({p.x - r, p.y + r}, {p.x + r, p.y - r}, col);
            ui::text(p.x + 11.0f, p.y - 6.0f, c.label.c_str(), 10.5f, col, 0.4f);
        } else {
            DrawCircleV(p, r, col);
        }
    }
    if (airfields) {
        for (const Airfield& f : airfields->all()) {
            const Vector2 p = to_map(f.north, f.east);
            if (!CheckCollisionPointRec(p, box)) continue;
            const Color col = f.friendly ? theme::CYAN_ : Color{250, 205, 65, 255};
            // Icono de pista / avion (estilo carta tactica)
            DrawLineEx({p.x - 7.0f, p.y}, {p.x + 7.0f, p.y}, 2.2f, col);
            DrawLineEx({p.x, p.y - 6.0f}, {p.x, p.y + 6.0f}, 2.0f, col);
            DrawLineEx({p.x - 3.5f, p.y + 5.0f}, {p.x + 3.5f, p.y + 5.0f}, 1.5f, col);
            ui::text(p.x + 10.0f, p.y - 6.0f, f.name, 10.0f, col, 0.4f, ui::Weight::SemiBold);
        }
    }

    // --- Contactos tacticos en vivo (SAM + anillos, bunkers, barcos, bandidos) ---
    if (weapons) {
        BeginScissorMode(static_cast<int>(box.x), static_cast<int>(box.y),
                         static_cast<int>(side), static_cast<int>(side));
        for (const SamBattery& sb : weapons->sams) {
            if (!sb.alive) continue;
            const Vector2 p = to_map(sb.pos.x, sb.pos.y);
            const float sam_r = static_cast<float>(11500.0 * k);
            DrawCircleV(p, sam_r, Color{235, 115, 40, 18});
            DrawCircleLines(static_cast<int>(p.x), static_cast<int>(p.y), sam_r,
                            Color{245, 130, 50, 110});
            DrawRectangleLinesEx({p.x - 5.0f, p.y - 5.0f, 10.0f, 10.0f}, 1.8f, Color{250, 145, 55, 255});
            if (half_extent < 85000.0) {
                const std::string short_lbl = sb.label.substr(0, 5);
                ui::text(p.x + 8.0f, p.y - 5.0f, short_lbl.c_str(), 8.5f, Color{250, 175, 95, 255}, 0.4f);
            }
        }
        for (const GroundTarget& gt : weapons->ground) {
            if (!gt.alive) continue;
            const Vector2 p = to_map(gt.pos.x, gt.pos.y);
            if (gt.kind == GroundTarget::RADAR) {
                DrawTriangleLines({p.x, p.y - 6.0f}, {p.x - 5.5f, p.y + 5.0f},
                                  {p.x + 5.5f, p.y + 5.0f}, theme::PHOS);
            } else if (gt.kind == GroundTarget::SHIP) {
                DrawTriangleLines({p.x, p.y - 6.0f}, {p.x - 5.0f, p.y + 5.0f},
                                  {p.x + 5.0f, p.y + 5.0f}, theme::RED_);
            } else {
                DrawCircleLines(static_cast<int>(p.x), static_cast<int>(p.y), 4.5f, Color{215, 95, 235, 255});
            }
        }
        if (weapons->mission.has_objective && weapons->mission.phase != MissionPhase::DEBRIEF) {
            const Vector2 op = to_map(weapons->mission.objective_pos.x, weapons->mission.objective_pos.y);
            const float pulse = 9.0f + 3.0f * static_cast<float>(std::sin(GetTime() * 5.0));
            DrawPolyLinesEx(op, 4, pulse, 0.0f, 2.0f, theme::AMBER);
            ui::text(op.x + 12.0f, op.y - 6.0f, weapons->mission.objective_name.c_str(),
                     9.5f, theme::AMBER, 0.6f, ui::Weight::SemiBold);
        }
        for (const Bandit& bd : weapons->bandits) {
            if (!bd.alive) continue;
            const Vector2 p = to_map(bd.pos.x, bd.pos.y);
            const Color bc = (bd.ally || bd.friendly) ? theme::CYAN_ : theme::RED_;
            const double bh = std::atan2(bd.vel.y, bd.vel.x);
            DrawLineV(p, {p.x + static_cast<float>(std::sin(bh) * 14.0),
                          p.y - static_cast<float>(std::cos(bh) * 14.0)}, bc);
            if (bd.ally || bd.friendly) {
                DrawCircleV(p, 5.0f, bc);
            } else {
                DrawRectangle(static_cast<int>(p.x) - 4, static_cast<int>(p.y) - 4, 8, 8, bc);
            }
            ui::text(p.x + 8.0f, p.y - 5.0f, bd.label.c_str(), 9.0f, bc, 0.4f);
        }
        EndScissorMode();
    }

    // --- Leyenda tactica compacta (arriba izquierda, estilo carta militar) ---
    {
        const Rectangle leg{box.x + 18.0f, box.y + 22.0f, 162.0f, 118.0f};
        ui::glass(leg, 0.78f, 4.0f);
        ui::outline(leg, theme::HAIRLINE_HI, 4.0f);
        const struct { const char* lbl; Color col; int sym; } items[6] = {
            {"BASE ALIADA",   theme::CYAN_,                0},
            {"BASE HOSTIL",   Color{250, 205, 65, 255},    0},
            {"SITIO SAM",     Color{250, 145, 55, 255},    1},
            {"RADAR / BUNKER",theme::PHOS,                 2},
            {"BUQUE / CONVOY",theme::RED_,                 2},
            {"PORTAAVIONES",  theme::CYAN_,                3},
        };
        for (int i = 0; i < 6; ++i) {
            const float iy = leg.y + 10.0f + i * 17.5f;
            const float ix = leg.x + 14.0f;
            const Color c = items[i].col;
            if (items[i].sym == 0) {
                DrawLineEx({ix - 5, iy + 4}, {ix + 5, iy + 4}, 1.8f, c);
                DrawLineEx({ix, iy}, {ix, iy + 8}, 1.8f, c);
            } else if (items[i].sym == 1) {
                DrawRectangleLinesEx({ix - 4, iy, 8, 8}, 1.5f, c);
            } else if (items[i].sym == 2) {
                DrawTriangleLines({ix, iy}, {ix - 4.5f, iy + 8}, {ix + 4.5f, iy + 8}, c);
            } else {
                DrawPolyLinesEx({ix, iy + 4}, 5, 5.0f, -18.0f, 1.5f, c);
            }
            ui::text(ix + 12.0f, iy - 1.0f, items[i].lbl, 8.5f, theme::BONE, 0.6f);
        }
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
    const Rectangle head{box.x, box.y - 54.0f, side, 48.0f};
    ui::glass(head, theme::A_PANEL, theme::R_PANEL);
    ui::brackets(head, 12.0f, theme::with_alpha(theme::PHOS, 110));
    ui::text(box.x + 16.0f, box.y - 44.0f, "MAPA DEL ESCENARIO", 15.0f,
             theme::PHOS, 2.2f, ui::Weight::SemiBold);
    char buf[192];
    const int cap_n = airfields ? airfields->captured_count() : 0;
    const int tot_n = airfields ? static_cast<int>(airfields->all().size()) : 0;
    std::snprintf(buf, sizeof(buf),
                  "TEATRO %.0f km   /   TERRITORIO %d/%d BASES   /   N %+.1f  E %+.1f km   /   RUEDA ZOOM   /   M CERRAR",
                  2.0 * half_extent / 1000.0, cap_n, tot_n, pos.x / 1000.0, pos.y / 1000.0);
    ui::text(box.x + 16.0f, box.y - 21.0f, buf, 9.5f, theme::PHOS_MID, 1.0f);

    // Rosa de los vientos: el mapa NO gira, y hay que decirlo.
    ui::text_center(box.x + side * 0.5f, box.y + 8.0f, "N", 15.0f, theme::AMBER,
                    1.0f, ui::Weight::SemiBold);
}

}  // namespace su57
