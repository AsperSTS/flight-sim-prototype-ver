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
    half_extent = clampd(half_extent * (1.0 - d * 0.18), 6000.0, 220000.0);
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
            // Norte hacia ARRIBA: la fila 0 es el norte maximo.
            const double n = half_extent - py * step;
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
                // Mar, lago o rio: azul mas oscuro cuanto mas hondo. Asi los
                // rios del drenaje se leen en el mapa, no solo el mar.
                const double depth = clampd((W[i] - h) / 260.0, 0.0, 1.0);
                c = Color{
                    static_cast<unsigned char>(22.0 + 26.0 * depth),
                    static_cast<unsigned char>(92.0 - 58.0 * depth),
                    static_cast<unsigned char>(140.0 - 70.0 * depth), 255};
            } else {
                c = relief_color(h);
            }
            if (h > 0.0 && !water) {
                const std::size_t in =
                    static_cast<std::size_t>(std::max(py - 1, 0)) * SAMPLES + px;
                const std::size_t ie =
                    static_cast<std::size_t>(py) * SAMPLES + std::min(px + 1, SAMPLES - 1);
                const double dn = H[in] - h;
                const double de = H[ie] - h;
                // Iluminacion desde el noroeste, a 45 grados
                const double sh = clampd(1.0 + (dn - de) / (step * 0.9) * 0.55,
                                         0.55, 1.45);
                c.r = static_cast<unsigned char>(clampd(c.r * sh, 0, 255));
                c.g = static_cast<unsigned char>(clampd(c.g * sh, 0, 255));
                c.b = static_cast<unsigned char>(clampd(c.b * sh, 0, 255));
            }
            // Lineas de nivel cada 400 m: en un mapa monocromo son lo unico
            // que distingue una ladera suave de un farallon, porque la
            // luminancia sola no lleva esa informacion.
            const double band = std::fmod(std::fabs(h), 400.0);
            const double gain = (h > 0.0 && !water && band < 26.0) ? 1.55 : 1.0;
            c = to_phosphor(c, gain);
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
                    const std::vector<Vec3>& trail, Rectangle view,
                    const WeaponSystem* weapons) {
    if (!open) return;
    if (!has_ || built_extent_ != half_extent) build(terrain);

    // Cuadrado centrado: un mapa estirado miente sobre las distancias.
    const float side = std::min(view.width, view.height) - 120.0f;
    const Rectangle box{view.x + (view.width - side) * 0.5f,
                        view.y + (view.height - side) * 0.5f, side, side};

    // Velo muy tenue: rebaja el contraste del mundo lo justo para que el
    // reflejo se lea, sin llegar a ocultarlo. Con 232 de alfa, como antes,
    // esto no era un reflejo sino una pantalla opaca.
    // 150 y no 92: con el velo flojo, las montanas del mundo 3D se mezclaban
    // con el relieve del mapa y las etiquetas de bases quedaban ilegibles.
    // Sigue lejos del 232 que lo volvia una pantalla opaca.
    DrawRectangleRec(view, Color{2, 6, 4, 150});

    // Mezcla ADITIVA, que es como se compone un reflejo de verdad: la luz del
    // proyector se SUMA a la que llega del exterior. Por eso el mapa se ve
    // brillante sobre el cielo oscuro y casi transparente sobre el sol.
    BeginBlendMode(BLEND_ADDITIVE);
    DrawTexturePro(relief_, Rectangle{0, 0, static_cast<float>(SAMPLES),
                                      static_cast<float>(SAMPLES)},
                   box, Vector2{0, 0}, 0.0f, WHITE);

    // Lineas de barrido: un tubo de rayos catodicos no ilumina la pantalla
    // entera, la recorre. Es lo que hace que se lea como proyeccion y no
    // como una imagen pegada.
    for (int y = 0; y < static_cast<int>(side); y += 3)
        DrawRectangle(static_cast<int>(box.x), static_cast<int>(box.y) + y,
                      static_cast<int>(side), 1, Color{0, 40, 20, 42});
    EndBlendMode();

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
            ui::text(static_cast<float>(p.x) + 11.0f,
                     static_cast<float>(p.y) - 6.0f, c.label.c_str(), 11.0f,
                     col, 0.4f);
    }

    // --- Contactos tacticos en vivo (SAM + anillos, bandidos, ala, barcos) ---
    if (weapons) {
        BeginScissorMode(static_cast<int>(box.x), static_cast<int>(box.y),
                         static_cast<int>(side), static_cast<int>(side));
        for (const SamBattery& sb : weapons->sams) {
            if (!sb.alive) continue;
            const Vector2 p = to_map(sb.pos.x, sb.pos.y);
            const float sam_r = static_cast<float>(11500.0 * k);
            DrawCircleV(p, sam_r, Color{220, 45, 35, 22});
            DrawCircleLines(static_cast<int>(p.x), static_cast<int>(p.y), sam_r,
                            Color{235, 65, 50, 120});
            DrawTriangle({p.x, p.y - 5.0f}, {p.x - 4.5f, p.y + 4.0f},
                         {p.x + 4.5f, p.y + 4.0f}, theme::AMBER);
            ui::text(p.x + 8.0f, p.y - 5.0f, sb.label.c_str(), 9.0f, theme::AMBER, 0.4f);
        }
        for (const GroundTarget& gt : weapons->ground) {
            if (!gt.alive) continue;
            const Vector2 p = to_map(gt.pos.x, gt.pos.y);
            DrawRectangle(static_cast<int>(p.x) - 3, static_cast<int>(p.y) - 3, 6, 6, theme::AMBER);
        }
        for (const Bandit& bd : weapons->bandits) {
            if (!bd.alive) continue;
            const Vector2 p = to_map(bd.pos.x, bd.pos.y);
            const Color bc = bd.ally ? theme::CYAN_ : theme::RED_;
            const double bh = std::atan2(bd.vel.y, bd.vel.x);
            DrawLineV(p, {p.x + static_cast<float>(std::sin(bh) * 14.0),
                          p.y - static_cast<float>(std::cos(bh) * 14.0)}, bc);
            if (bd.ally) {
                DrawCircleV(p, 5.0f, bc);
            } else {
                DrawRectangle(static_cast<int>(p.x) - 4, static_cast<int>(p.y) - 4, 8, 8, bc);
            }
            ui::text(p.x + 8.0f, p.y - 5.0f, bd.label.c_str(), 9.5f, bc, 0.4f);
        }
        EndScissorMode();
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
    char buf[160];
    std::snprintf(buf, sizeof(buf),
                  "LADO %.0f km   /   N %+.1f km   E %+.1f km   /   "
                  "RUEDA ACERCAR   /   M CERRAR",
                  2.0 * half_extent / 1000.0, pos.x / 1000.0, pos.y / 1000.0);
    ui::text(box.x + 16.0f, box.y - 21.0f, buf, 9.5f, theme::PHOS_MID, 1.0f);

    // Rosa de los vientos: el mapa NO gira, y hay que decirlo.
    ui::text_center(box.x + side * 0.5f, box.y + 8.0f, "N", 15.0f, theme::AMBER,
                    1.0f, ui::Weight::SemiBold);
}

}  // namespace su57
