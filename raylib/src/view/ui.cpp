#include "view/ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace su57 {
namespace ui {
namespace {

// Dos atlas por peso: uno para texto pequeno y otro para titulos. Un solo
// atlas obliga a elegir entre nitidez a 11 px o a 64 px; con dos, cada tamano
// se dibuja reduciendo desde una base cercana y la letra no se emborrona.
constexpr int BASES[2] = {36, 96};
constexpr int WEIGHTS = 3;

Font g_font[WEIGHTS][2]{};
bool g_ok[WEIGHTS][2]{};
bool g_loaded = false;
bool g_shadow = false;
Font g_fallback{};

const char* const NAMES[WEIGHTS] = {
    "BarlowCondensed-Regular.ttf",
    "BarlowCondensed-Medium.ttf",
    "BarlowCondensed-SemiBold.ttf",
};

const char* const DIRS[] = {
#ifdef RESOURCES_PATH
    RESOURCES_PATH "fonts/",
#endif
    "raylib/resources/fonts/",
    "resources/fonts/",
    "../resources/fonts/",
    "../../resources/fonts/",
};

int weight_index(Weight w) {
    const int i = static_cast<int>(w);
    return (i >= 0 && i < WEIGHTS) ? i : 0;
}

Font& pick(float size, Weight w) {
    const int wi = weight_index(w);
    const int base = (size < 30.0f) ? 0 : 1;
    if (g_ok[wi][base]) return g_font[wi][base];
    // Si falta un peso, se cae al Regular del mismo tamano; si tampoco, al
    // atlas pequeno; y como ultimo recurso, a la fuente de raylib.
    if (g_ok[0][base]) return g_font[0][base];
    if (g_ok[wi][0]) return g_font[wi][0];
    if (g_ok[0][0]) return g_font[0][0];
    return g_fallback;
}

// Barlow Condensed tiene trazo estrecho y altura de mayuscula 0.72*size:
// por debajo de 12 px se vuelve microscopica en pantallas HiDPI/Retina.
// Aplicamos un piso optico legible (12.5 px) y refuerzo suave para textos
// pequenos sin alterar los titulos o lecturas grandes (>= 22 px).
float optical_size(float size) {
    if (size <= 0.0f) return 0.0f;
    if (size >= 22.0f) return size;
    const float t = std::clamp((size - 8.0f) / 14.0f, 0.0f, 1.0f);
    return std::max(12.5f, size + (1.0f - t) * 4.5f);
}

float cap_height(float size) { return optical_size(size) * 0.72f; }

// Rango Latin-1 completo: el texto del programa usa acentos, grados y el
// punto medio heredado, y una fuente solo ASCII los convertiria en '?'.
void build_codepoints(int* cps, int& n) {
    n = 0;
    for (int c = 32; c <= 255; ++c) cps[n++] = c;
}

}  // namespace

void load() {
    if (g_loaded) return;
    g_fallback = GetFontDefault();

    static int cps[224];
    int n = 0;
    build_codepoints(cps, n);

    for (int wi = 0; wi < WEIGHTS; ++wi) {
        for (int b = 0; b < 2; ++b) {
            for (const char* dir : DIRS) {
                const std::string path = std::string(dir) + NAMES[wi];
                if (!FileExists(path.c_str())) continue;
                Font f = LoadFontEx(path.c_str(), BASES[b], cps, n);
                if (f.texture.id == 0 || f.glyphCount <= 0) continue;
                SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
                g_font[wi][b] = f;
                g_ok[wi][b] = true;
                break;
            }
        }
    }
    g_loaded = true;
}

void unload() {
    if (!g_loaded) return;
    for (int wi = 0; wi < WEIGHTS; ++wi)
        for (int b = 0; b < 2; ++b)
            if (g_ok[wi][b]) {
                UnloadFont(g_font[wi][b]);
                g_ok[wi][b] = false;
            }
    g_loaded = false;
}

bool ready() { return g_ok[0][0]; }

// --------------------------------------------------------------------------
float width(const char* s, float size, float tracking, Weight w) {
    if (!s || !*s || size <= 0.0f) return 0.0f;
    const float sz = optical_size(size);
    return MeasureTextEx(pick(sz, w), s, sz, tracking).x;
}

void text(float x, float y, const char* s, float size, Color c, float tracking,
          Weight w) {
    if (!s || !*s || size <= 0.0f) return;
    const float sz = optical_size(size);
    Font& f = pick(sz, w);
    if (g_shadow)
        DrawTextEx(f, s, Vector2{x + 1.2f, y + 1.2f}, sz, tracking,
                   Color{0, 0, 0, 165});
    DrawTextEx(f, s, Vector2{x, y}, sz, tracking, c);
}

void set_text_shadow(bool on) { g_shadow = on; }

void text_right(float right, float y, const char* s, float size, Color c,
                float tracking, Weight w) {
    text(right - width(s, size, tracking, w), y, s, size, c, tracking, w);
}

void text_center(float cx, float y, const char* s, float size, Color c,
                 float tracking, Weight w) {
    text(cx - width(s, size, tracking, w) * 0.5f, y, s, size, c, tracking, w);
}

void text_vmid(float x, float cy, const char* s, float size, Color c,
               float tracking, Weight w) {
    text(x, cy - cap_height(size) * 0.5f, s, size, c, tracking, w);
}

void text_right_vmid(float right, float cy, const char* s, float size, Color c,
                     float tracking, Weight w) {
    text(right - width(s, size, tracking, w), cy - cap_height(size) * 0.5f, s,
         size, c, tracking, w);
}

std::vector<std::string> wrap(const char* s, float size, float max_w,
                              float tracking, Weight w) {
    std::vector<std::string> out;
    if (!s || !*s) return out;
    std::string line;
    const char* p = s;
    while (*p) {
        if (*p == '\n') {
            out.push_back(line);
            line.clear();
            ++p;
            continue;
        }
        // Palabra completa (o espacio) de una vez.
        const char* q = p;
        while (*q && *q != ' ' && *q != '\n') ++q;
        const std::string word(p, static_cast<std::size_t>(q - p));
        const std::string probe = line.empty() ? word : line + " " + word;
        if (!line.empty() && width(probe, size, tracking, w) > max_w) {
            out.push_back(line);
            line = word;
        } else {
            line = probe;
        }
        p = q;
        while (*p == ' ') ++p;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}

// --------------------------------------------------------------------------
void glass(Rectangle r, float alpha, float radius) {
    if (r.width <= 0.0f || r.height <= 0.0f) return;
    const float half = std::min(r.width, r.height) * 0.5f;
    const float round = (half > 0.0f) ? std::min(1.0f, radius / half) : 0.0f;
    DrawRectangleRounded(r, round, 8,
                         theme::with_alpha(theme::INK,
                                           static_cast<unsigned char>(
                                               std::clamp(alpha, 0.0f, 1.0f)
                                               * 255.0f)));
    DrawRectangleRoundedLines(r, round, 8, 1.0f, theme::HAIRLINE);
}

void outline(Rectangle r, Color c, float radius, float thickness) {
    if (r.width <= 0.0f || r.height <= 0.0f) return;
    const float half = std::min(r.width, r.height) * 0.5f;
    const float round = (half > 0.0f) ? std::min(1.0f, radius / half) : 0.0f;
    DrawRectangleRoundedLines(r, round, 8, thickness, c);
}

void hline(float x0, float x1, float y, Color c) {
    if (x1 <= x0) return;
    DrawRectangle(static_cast<int>(std::round(x0)),
                  static_cast<int>(std::round(y)),
                  static_cast<int>(std::round(x1 - x0)), 1, c);
}

void vline(float x, float y0, float y1, Color c) {
    if (y1 <= y0) return;
    DrawRectangle(static_cast<int>(std::round(x)),
                  static_cast<int>(std::round(y0)), 1,
                  static_cast<int>(std::round(y1 - y0)), c);
}

void brackets(Rectangle r, float len, Color c, float thickness) {
    const float l = std::min(len, std::min(r.width, r.height) * 0.35f);
    const float t = thickness;
    auto box = [&](float x, float y, float w, float h) {
        DrawRectangle(static_cast<int>(x), static_cast<int>(y),
                      std::max(1, static_cast<int>(w)),
                      std::max(1, static_cast<int>(h)), c);
    };
    // Superior izquierda y superior derecha
    box(r.x, r.y, l, t);
    box(r.x, r.y, t, l);
    box(r.x + r.width - l, r.y, l, t);
    box(r.x + r.width - t, r.y, t, l);
    // Inferior izquierda y inferior derecha
    box(r.x, r.y + r.height - t, l, t);
    box(r.x, r.y + r.height - l, t, l);
    box(r.x + r.width - l, r.y + r.height - t, l, t);
    box(r.x + r.width - t, r.y + r.height - l, t, l);
}

void bar(Rectangle r, double frac, Color fill, Color track) {
    const float round = std::min(1.0f, r.height * 0.5f / (r.height * 0.5f + 0.001f));
    DrawRectangleRounded(r, round, 6, track);
    const float f = static_cast<float>(std::clamp(frac, 0.0, 1.0));
    if (f <= 0.0f) return;
    const float w = std::max(1.0f, r.width * f);
    DrawRectangleRounded(Rectangle{r.x, r.y, w, r.height}, round, 6, fill);
}

void bar_center(Rectangle r, double frac, Color fill, Color track) {
    DrawRectangleRounded(r, std::min(1.0f, r.height * 0.5f), 6, track);
    const float cx = r.x + r.width * 0.5f;
    const float f = static_cast<float>(std::clamp(frac, -1.0, 1.0));
    const float w = r.width * 0.5f * std::fabs(f);
    if (w < 0.5f) return;
    DrawRectangleRec(Rectangle{(f >= 0.0f) ? cx : cx - w, r.y, w, r.height},
                     fill);
}

void label_rule(float x, float y, float right, const char* s, Color c,
                Color rule_c) {
    text(x, y, s, 10.0f, c, 1.6f, Weight::SemiBold);
    const float end = x + width(s, 10.0f, 1.6f, Weight::SemiBold) + 10.0f;
    if (right > end) hline(end, right, y + 6.5f, rule_c);
}

}  // namespace ui
}  // namespace su57
