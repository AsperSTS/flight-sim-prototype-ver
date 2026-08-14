#include "view/radar.hpp"

#include <cmath>
#include <cstdio>

#include "view/theme.hpp"

namespace su57 {
namespace {

Color kind_color(Contact::Kind k) {
    switch (k) {
    case Contact::HOSTILE: return theme::RED_;
    case Contact::NEUTRAL: return theme::AMBER;
    case Contact::GROUND:  return theme::STEEL;
    default:               return theme::PHOS_MID;
    }
}

// Color del relieve por franjas de altura. Es la misma escala del terreno,
// reducida a lo que un mapa necesita: donde hay mar, donde hay tierra y
// donde hay montana (que en un radar significa "peligro").
Color band_color(double h) {
    if (h < 0.0)    return Color{10, 30, 56, 255};    // mar
    if (h < 60.0)   return Color{62, 58, 44, 255};    // costa
    if (h < 900.0)  return Color{26, 48, 24, 255};    // tierra baja
    if (h < 2200.0) return Color{54, 48, 36, 255};    // media montana
    if (h < 3400.0) return Color{62, 58, 52, 255};    // alta
    return Color{86, 88, 92, 255};                    // nieve
}

}  // namespace

Vector2 Radar::to_radar(double n, double e, const Vec3& pos, double psi,
                        double k, float cx, float cy) const {
    const double dn = n - pos.x, de = e - pos.y;
    const double c = std::cos(-psi), s = std::sin(-psi);
    const double x = de * c - dn * s;
    const double y = de * s + dn * c;
    return Vector2{cx + static_cast<float>(x * k),
                   cy - static_cast<float>(y * k)};
}

// Relieve dentro del radar: una rejilla muestreada del terreno y pintada por
// franjas de altura. La rejilla se alinea al MUNDO y se gira al dibujar; si
// se alineara al avion, el relieve "resbalaria" al virar en vez de quedarse
// quieto donde esta.
void Radar::terrain_ring(float cx, float cy, const Vec3& pos, double psi,
                         double k, const Terrain& terrain) const {
    constexpr int N = 21;
    const double step = (2.0 * range_m()) / N;
    const float cell = std::max(2.0f, radius * 2.0f / N + 1.0f);
    const double c = std::cos(-psi), s = std::sin(-psi);
    const float lim = (radius - 3) * (radius - 3);
    for (int i = 0; i < N; ++i) {
        for (int j = 0; j < N; ++j) {
            const double dn = (i - (N - 1) / 2.0) * step;
            const double de = (j - (N - 1) / 2.0) * step;
            const double x = de * c - dn * s;
            const double y = de * s + dn * c;
            const float px = cx + static_cast<float>(x * k);
            const float py = cy - static_cast<float>(y * k);
            if ((px - cx) * (px - cx) + (py - cy) * (py - cy) > lim) continue;
            const Color col = band_color(terrain.height(pos.x + dn, pos.y + de));
            DrawRectangle(static_cast<int>(px - cell * 0.5f),
                          static_cast<int>(py - cell * 0.5f),
                          static_cast<int>(cell), static_cast<int>(cell), col);
        }
    }
}

void Radar::draw(Rectangle view, const Telemetry& tel, const Vec3& pos,
                 const Terrain& terrain, const std::vector<Contact>& contacts,
                 bool locked, const Vec3& lock_pos) const {
    const float R = static_cast<float>(radius);
    const float cx = view.x + R + 26.0f;
    const float cy = view.y + view.height - R - 62.0f;
    const double rng = range_m();
    const double k = R / rng;                // pixeles por metro
    const double psi = tel.yaw;              // el radar gira con el avion

    // --- Fondo, relieve y anillos -----------------------------------------
    DrawCircleV(Vector2{cx, cy}, R, theme::VOID_);
    // El recorte circular es lo que permite dibujar el relieve y la cubierta
    // sin comprobar a mano si cada trozo cae dentro del disco.
    BeginScissorMode(static_cast<int>(cx - R), static_cast<int>(cy - R),
                     static_cast<int>(2 * R), static_cast<int>(2 * R));
    terrain_ring(cx, cy, pos, psi, k, terrain);

    // Cubierta del portaaviones, a escala y en su sitio
    {
        const double L = Terrain::CARRIER_LEN, W = Terrain::CARRIER_HALF_W;
        const Vector2 p0 = to_radar(-60.0, -W, pos, psi, k, cx, cy);
        const Vector2 p1 = to_radar(L, -W, pos, psi, k, cx, cy);
        const Vector2 p2 = to_radar(L, W, pos, psi, k, cx, cy);
        const Vector2 p3 = to_radar(-60.0, W, pos, psi, k, cx, cy);
        DrawLineV(p0, p1, theme::PHOS_MID);
        DrawLineV(p1, p2, theme::PHOS_MID);
        DrawLineV(p2, p3, theme::PHOS_MID);
        DrawLineV(p3, p0, theme::PHOS_MID);
    }
    EndScissorMode();

    DrawCircleLinesV(Vector2{cx, cy}, R * 0.33f, theme::PHOS_LOW);
    DrawCircleLinesV(Vector2{cx, cy}, R * 0.66f, theme::PHOS_LOW);
    DrawCircleLinesV(Vector2{cx, cy}, R, theme::PHOS_DIM);
    DrawCircleLinesV(Vector2{cx, cy}, R - 1.0f, theme::PHOS_DIM);

    // --- Contactos ---------------------------------------------------------
    for (const Contact& ct : contacts) {
        Vector2 p = to_radar(ct.north, ct.east, pos, psi, k, cx, cy);
        const float dx = p.x - cx, dy = p.y - cy;
        const float d = std::sqrt(dx * dx + dy * dy);
        const Color col = kind_color(ct.kind);
        if (d > R - 6.0f) {
            // Fuera de alcance: se ancla al borde, mas pequeno. Que un
            // contacto desaparezca sin avisar es peor que aproximarlo.
            if (d < 1e-6f) continue;
            const float f = (R - 6.0f) / d;
            p = Vector2{cx + dx * f, cy + dy * f};
            DrawCircleV(p, 2.0f, theme::scale(col, 0.5));
            continue;
        }
        if (ct.kind == Contact::HOSTILE || ct.kind == Contact::NEUTRAL)
            DrawCircleLinesV(p, 4.0f, col);
        else
            DrawRectangleLines(static_cast<int>(p.x) - 2,
                               static_cast<int>(p.y) - 2, 4, 4, col);
    }

    // Blanco enganchado: se marca aparte, mas visible que un contacto normal
    if (locked) {
        Vector2 p = to_radar(lock_pos.x, lock_pos.y, pos, psi, k, cx, cy);
        const float dx = p.x - cx, dy = p.y - cy;
        const float d = std::sqrt(dx * dx + dy * dy);
        if (d <= R - 6.0f) {
            DrawCircleLinesV(p, 7.0f, theme::RED_);
            DrawLineV(Vector2{cx, cy}, p, theme::RED_DIM);
        }
    }

    // --- Avion propio, siempre en el centro y apuntando arriba -------------
    DrawTriangle(Vector2{cx, cy - 9.0f}, Vector2{cx - 6.0f, cy + 7.0f},
                 Vector2{cx, cy + 3.0f}, theme::BONE);
    DrawTriangle(Vector2{cx, cy - 9.0f}, Vector2{cx, cy + 3.0f},
                 Vector2{cx + 6.0f, cy + 7.0f}, theme::BONE);

    // --- Vector de traza sobre el suelo ------------------------------------
    // No coincide con el morro: la diferencia entre los dos ES la deriva por
    // viento, y en el radar se ve de un vistazo.
    const double vh = std::hypot(tel.v_ned.x, tel.v_ned.y);
    if (vh > 4.0) {
        const double trk = std::atan2(tel.v_ned.y, tel.v_ned.x) - psi;
        const double L = clampd(vh * 12.0 * k, 12.0, R * 0.8);
        DrawLineEx(Vector2{cx, cy},
                   Vector2{cx + static_cast<float>(L * std::sin(trk)),
                           cy - static_cast<float>(L * std::cos(trk))},
                   2.0f, theme::PHOS);
    }

    // --- Rosa de los vientos ----------------------------------------------
    static const char* CARD[4] = {"N", "E", "S", "O"};
    for (int i = 0; i < 4; ++i) {
        const double a = i * 90.0 * D2R - psi;
        const float x = cx + (R - 13.0f) * static_cast<float>(std::sin(a));
        const float y = cy - (R - 13.0f) * static_cast<float>(std::cos(a));
        const Color col = (i == 0) ? theme::RED_ : theme::PHOS_DIM;
        DrawText(CARD[i], static_cast<int>(x) - MeasureText(CARD[i], 10) / 2,
                 static_cast<int>(y) - 5, 10, col);
    }
    // Marca fija de proa, arriba: la unica que no gira
    DrawTriangle(Vector2{cx, cy - R - 1.0f}, Vector2{cx - 5.0f, cy - R - 10.0f},
                 Vector2{cx + 5.0f, cy - R - 10.0f}, theme::BONE);

    // --- Lecturas ----------------------------------------------------------
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.1f KM", rng / 1000.0);
    DrawText(buf, static_cast<int>(cx) - MeasureText(buf, 10) / 2,
             static_cast<int>(cy + R) + 8, 10, theme::PHOS_MID);

    const double hdg = std::fmod(tel.yaw * R2D + 360.0, 360.0);
    std::snprintf(buf, sizeof(buf), "%03.0f", hdg);
    const int hw = MeasureText(buf, 13);
    DrawRectangle(static_cast<int>(cx) - hw / 2 - 5,
                  static_cast<int>(cy - R) - 28, hw + 10, 16, theme::PHOS);
    DrawText(buf, static_cast<int>(cx) - hw / 2,
             static_cast<int>(cy - R) - 26, 13, theme::VOID_);
}

}  // namespace su57
