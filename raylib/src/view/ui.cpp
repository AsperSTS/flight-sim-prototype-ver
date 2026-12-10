#include "view/ui.hpp"

#include "view/paths.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>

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
bool g_glow = false;
Font g_fallback{};

const char* const NAMES[WEIGHTS] = {
    "BarlowCondensed-Regular.ttf",
    "BarlowCondensed-Medium.ttf",
    "BarlowCondensed-SemiBold.ttf",
};

int weight_index(Weight w) {    const int i = static_cast<int>(w);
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

// --- Iconos de teclas y mandos -----------------------------------------
// Se cargan todos al arrancar (la carpeta es de ~90 PNG de 128 px) y no bajo
// demanda: una carga a mitad de cuadro seria un tiron visible justo cuando
// aparece un aviso, que es cuando el jugador mas mira la pantalla.
std::unordered_map<std::string, Texture2D> g_prompts;

// Leyenda del juego -> nombre de archivo, sin extension. Vacio si no hay.
// En mando las cuatro caras llevan su color de consola; el resto son
// siluetas blancas que se tiñen con la paleta del HUD.
std::string prompt_key(const char* label, bool pad) {
    std::string l(label);
    for (char& c : l) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    auto low = [](std::string t) {
        for (char& c : t) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return t;
    };
    if (pad) {
        if (l == "A" || l == "B" || l == "X" || l == "Y")
            return "xbox_button_color_" + low(l);
        if (l == "LT" || l == "RT" || l == "LB" || l == "RB" || l == "LS" || l == "RS")
            return "xbox_" + low(l);
        if (l == "DPAD") return "xbox_dpad_vertical";
        if (l == "DPADH") return "xbox_dpad_horizontal";
        if (l == "L3") return "xbox_stick_l_press";
        if (l == "R3") return "xbox_stick_r_press";
        if (l == "START" || l == "MENU") return "xbox_button_menu";
        if (l == "BACK" || l == "VIEW") return "xbox_button_view";
        return "";
    }
    if (l == "ENT" || l == "ENTER") return "keyboard_enter";
    if (l == "ESC") return "keyboard_escape";
    if (l == "ESPACIO" || l == "SPACE" || l == "ESP") return "keyboard_space";
    if (l == "SHF") return "keyboard_shift";
    if (l == "BKS" || l == "BKSP" || l == "BACKSPACE" || l == "RETROCESO")
        return "keyboard_backspace";
    if (l == "DEL" || l == "SUPR") return "keyboard_delete";
    if (l == "INS") return "keyboard_insert";
    if (l == "HOME") return "keyboard_home";
    if (l == "END" || l == "FIN") return "keyboard_end";
    if (l == "PGUP") return "keyboard_page_up";
    if (l == "PGDN") return "keyboard_page_down";
    if (l == "CAPS") return "keyboard_capslock";
    if (l == ".") return "keyboard_period";
    if (l == ",") return "keyboard_comma";
    if (l == "UP") return "keyboard_arrow_up";
    if (l == "DOWN") return "keyboard_arrow_down";
    if (l == "LEFT") return "keyboard_arrow_left";
    if (l == "RIGHT") return "keyboard_arrow_right";
    if (l == "TAB") return "keyboard_tab";
    if (l == "SHIFT") return "keyboard_shift";
    if (l == "CTRL") return "keyboard_ctrl";
    if (l == "+") return "keyboard_plus";
    if (l == "-") return "keyboard_minus";
    if (l.size() == 1 && std::isalnum(static_cast<unsigned char>(l[0])))
        return "keyboard_" + low(l);
    if (l.size() >= 2 && l[0] == 'F' && std::isdigit(static_cast<unsigned char>(l[1])))
        return "keyboard_" + low(l);
    return "";
}

const Texture2D* prompt_tex(const char* label, bool pad) {
    const std::string k = prompt_key(label, pad);
    if (k.empty()) return nullptr;
    const auto it = g_prompts.find(k);
    return it == g_prompts.end() ? nullptr : &it->second;
}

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
            for (const std::string& raiz : resource_roots()) {
                const std::string path = raiz + "fonts/" + NAMES[wi];
                if (!FileExists(path.c_str())) continue;
                Font f = LoadFontEx(path.c_str(), BASES[b], cps, n);
                if (f.texture.id == 0 || f.glyphCount <= 0) continue;
                // El atlas de 36 px se dibuja a 12-14 px en 720p: reducir
                // casi tres veces con bilineal salta texeles y la letra sale
                // dentada, como de mapa de bits. Con mipmaps la GPU muestrea
                // del nivel mas cercano y el coste es nulo por cuadro.
                GenTextureMipmaps(&f.texture);
                SetTextureFilter(f.texture, TEXTURE_FILTER_TRILINEAR);
                g_font[wi][b] = f;
                g_ok[wi][b] = true;
                break;
            }
        }
    }
    // Iconos: la misma busqueda de carpetas que las fuentes, cambiando el
    // ultimo tramo. Si la carpeta no esta, keycap/pad_button siguen
    // dibujandose en vectorial y el juego es igual de usable.
    for (const std::string& raiz : resource_roots()) {
        const std::string d = raiz + "prompts/";
        if (!DirectoryExists(d.c_str())) continue;
        FilePathList fl = LoadDirectoryFilesEx(d.c_str(), ".png", false);
        for (unsigned i = 0; i < fl.count; ++i) {
            Texture2D t = LoadTexture(fl.paths[i]);
            if (t.id == 0) continue;
            // Se dibujan a 18-22 px desde 128: sin mipmaps saldrian con
            // escalones, igual que la tipografia pequena.
            GenTextureMipmaps(&t);
            SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
            g_prompts[GetFileNameWithoutExt(fl.paths[i])] = t;
        }
        UnloadDirectoryFiles(fl);
        if (!g_prompts.empty()) break;
    }
    g_loaded = true;
}

void unload() {
    if (!g_loaded) return;
    for (auto& kv : g_prompts) UnloadTexture(kv.second);
    g_prompts.clear();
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
    // Origen en pixel entero: con coordenadas fraccionarias el filtro reparte
    // cada trazo entre dos columnas y la letra pequena pierde el borde.
    const float px = std::round(x), py = std::round(y);
    // Sombra a un pixel exacto y menos opaca. A 1.2 px caia entre pixeles y,
    // escalada en HiDPI, se leia como un contorno negro que ensuciaba la
    // letra en vez de separarla del cielo.
    if (g_shadow)
        DrawTextEx(f, s, Vector2{px + 1.0f, py + 1.0f}, sz, tracking,
                   Color{0, 0, 0, static_cast<unsigned char>(c.a * 0.55f)});
    // Resplandor suave del color del propio texto, como los HUD de Ace
    // Combat: dos anillos de copias desplazadas y muy translucidas. No se
    // aplica a texto casi negro ni a lo ya muy transparente, y se limita a
    // tamanos de HUD (un parrafo largo de ayuda no necesita brillo).
    if (g_glow && c.a > 40 && (c.r + c.g + c.b) > 200 && sz < 40.0f) {
        const unsigned char a1 = static_cast<unsigned char>(c.a * 0.20f);
        const unsigned char a2 = static_cast<unsigned char>(c.a * 0.07f);
        const Color g1{c.r, c.g, c.b, a1}, g2{c.r, c.g, c.b, a2};
        const float d1 = 1.1f, d2 = 2.3f;
        const float o1[4][2] = {{d1, 0}, {-d1, 0}, {0, d1}, {0, -d1}};
        const float o2[4][2] = {{d2, d2}, {-d2, d2}, {d2, -d2}, {-d2, -d2}};
        for (const auto& o : o2)
            DrawTextEx(f, s, Vector2{px + o[0], py + o[1]}, sz, tracking, g2);
        for (const auto& o : o1)
            DrawTextEx(f, s, Vector2{px + o[0], py + o[1]}, sz, tracking, g1);
    }
    DrawTextEx(f, s, Vector2{px, py}, sz, tracking, c);
}

void set_text_shadow(bool on) { g_shadow = on; }
void set_text_glow(bool on) { g_glow = on; }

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
    radius = theme::snap_radius(radius);
    const float half = std::min(r.width, r.height) * 0.5f;
    const float round = (half > 0.0f) ? std::min(1.0f, radius / half) : 0.0f;
    const float a = std::clamp(alpha, 0.0f, 1.0f);
    // Sombra de caida: un rectangulo mas, desplazado 2 px, separa el panel
    // del mundo y le da el relieve de una capa flotante. Es lo que distingue
    // un panel actual de una caja plana pintada sobre la imagen.
    DrawRectangleRounded(Rectangle{r.x, r.y + 2.0f, r.width, r.height}, round, 8,
                         Color{0, 0, 0, static_cast<unsigned char>(70.0f * a)});
    DrawRectangleRounded(r, round, 8,
                         theme::with_alpha(theme::INK,
                                           static_cast<unsigned char>(a * 255.0f)));
    // Cuerpo con degradado vertical: arriba un poco mas claro y azulado,
    // abajo mas oscuro. Una caja de un solo tono se lee como terminal.
    if (r.height > 14.0f && r.width > 2.0f * radius)
        DrawRectangleGradientV(static_cast<int>(r.x + 1.0f), static_cast<int>(r.y + radius * 0.5f),
                               static_cast<int>(r.width - 2.0f),
                               static_cast<int>(r.height - radius),
                               Color{70, 110, 140, static_cast<unsigned char>(22.0f * a)},
                               Color{0, 0, 0, static_cast<unsigned char>(40.0f * a)});
    // Brillo superior: degradado de 12 px dentro del radio, de blanco tenue a
    // nada. Simula la luz cayendo sobre el cristal sin dibujar otro borde.
    // Se omite en cajas bajas, donde el degradado ocuparia todo el panel.
    const float gh = std::min(12.0f, r.height * 0.4f);
    if (r.width > 2.0f * radius && gh > 3.0f)
        DrawRectangleGradientV(static_cast<int>(r.x + radius),
                               static_cast<int>(r.y + 1.0f),
                               static_cast<int>(r.width - 2.0f * radius),
                               static_cast<int>(gh),
                               Color{255, 255, 255, 16}, Color{255, 255, 255, 0});
    DrawRectangleRoundedLines(r, round, 8, 1.0f, theme::HAIRLINE);
    // Filo superior mas claro que el resto del borde: acento de una linea.
    if (r.width > 2.0f * radius)
        hline(r.x + radius, r.x + r.width - radius, r.y, theme::HAIRLINE_HI);
}

void outline(Rectangle r, Color c, float radius, float thickness) {
    if (r.width <= 0.0f || r.height <= 0.0f) return;
    radius = theme::snap_radius(radius);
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

void row_highlight(Rectangle r, bool active, bool hover, Color accent) {
    if (!active && !hover) return;
    const int x = static_cast<int>(r.x), y = static_cast<int>(r.y);
    const int w = static_cast<int>(r.width), h = static_cast<int>(r.height);
    if (active) {
        // El degradado muere hacia la derecha: la fila se lee como una luz
        // que sale de la barra, no como una caja encendida.
        DrawRectangleGradientH(x, y, w, h, theme::with_alpha(accent, 46),
                               theme::with_alpha(accent, 0));
        // Halo de la barra (mas ancho y tenue) y barra solida encima.
        DrawRectangle(x, y + 3, 7, h - 6, theme::with_alpha(accent, 38));
        DrawRectangle(x, y + 3, 3, h - 6, accent);
        // Filo inferior que se desvanece, como la linea de la referencia.
        DrawRectangleGradientH(x, y + h - 1, w, 1, theme::with_alpha(accent, 190),
                               theme::with_alpha(accent, 0));
    } else {
        DrawRectangle(x, y, w, h, Color{255, 255, 255, 8});
        DrawRectangle(x, y + 4, 2, h - 8, theme::with_alpha(accent, 90));
    }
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

float prompt(float x, float y, const char* label, bool pad, float h, Color tint) {
    const Texture2D* t = prompt_tex(label, pad);
    if (!t) return 0.0f;
    // Las cuatro caras del mando ya traen su color: teñirlas lo estropearia.
    const bool colored = pad && std::string(label).size() == 1;
    const Rectangle src{0, 0, static_cast<float>(t->width), static_cast<float>(t->height)};
    // Sombra de un pixel: una silueta blanca sobre cielo claro desaparece.
    DrawTexturePro(*t, src, Rectangle{std::round(x) + 1.0f, std::round(y) + 1.0f, h, h},
                   Vector2{0, 0}, 0.0f, Color{0, 0, 0, 120});
    DrawTexturePro(*t, src, Rectangle{std::round(x), std::round(y), h, h},
                   Vector2{0, 0}, 0.0f, colored ? WHITE : tint);
    return h;
}

float prompt_width(const char* label, bool pad, float size) {
    if (prompt_tex(label, pad)) return size * 1.9f;
    if (pad) {
        const bool face = label[1] == 0 &&
            (label[0] == 'A' || label[0] == 'B' || label[0] == 'X' || label[0] == 'Y');
        return face ? size * 1.9f : width(label, size, 0.8f, Weight::SemiBold) + size * 1.4f;
    }
    return std::max(size * 1.9f, width(label, size, 0.8f, Weight::SemiBold) + size * 1.1f);
}

float keycap(float x, float y, const char* label, float size, Color tint) {
    if (const float w = prompt(x, y, label, false, size * 1.9f, tint)) return w;
    const float tw = width(label, size, 0.8f, Weight::SemiBold);
    const float w = std::max(size * 1.9f, tw + size * 1.1f);
    const float h = size * 1.9f;
    const Rectangle body{x, y, w, h};
    // Cara oscura, sombra inferior y hairline: la tecla "sobresale" 2 px.
    DrawRectangleRounded(Rectangle{x, y + 2.0f, w, h}, 0.28f, 6, Color{0, 0, 0, 120});
    DrawRectangleRounded(body, 0.28f, 6, Color{26, 32, 40, 235});
    DrawRectangleRounded(Rectangle{x + 1.5f, y + 1.5f, w - 3.0f, h * 0.55f}, 0.4f, 6,
                         Color{255, 255, 255, 14});
    DrawRectangleRoundedLines(body, 0.28f, 6, 1.0f, theme::with_alpha(tint, 150));
    text_center(x + w * 0.5f, y + (h - cap_height(size)) * 0.5f - 0.5f, label, size, tint,
                0.8f, Weight::SemiBold);
    return w;
}

float pad_button(float x, float y, const char* label, float size) {
    if (const float w = prompt(x, y, label, true, size * 1.9f, theme::BONE)) return w;
    const float h = size * 1.9f;
    Color c{233, 242, 244, 255};
    const char l = label[0];
    const bool face = label[1] == 0 && (l == 'A' || l == 'B' || l == 'X' || l == 'Y');
    if (face) {
        if (l == 'A') c = Color{110, 220, 130, 255};
        else if (l == 'B') c = Color{240, 96, 88, 255};
        else if (l == 'X') c = Color{96, 160, 240, 255};
        else c = Color{244, 200, 70, 255};
        const float r = h * 0.5f;
        DrawCircle(static_cast<int>(x + r), static_cast<int>(y + r), r, theme::with_alpha(c, 50));
        DrawCircleLines(static_cast<int>(x + r), static_cast<int>(y + r), r, c);
        text_center(x + r, y + (h - cap_height(size)) * 0.5f - 0.5f, label, size, c, 0.0f,
                    Weight::SemiBold);
        return h;
    }
    // Gatillos y palancas: pildora.
    const float tw = width(label, size, 0.8f, Weight::SemiBold);
    const float w = tw + size * 1.4f;
    const Rectangle r{x, y, w, h};
    DrawRectangleRounded(r, 1.0f, 8, Color{40, 50, 62, 235});
    DrawRectangleRoundedLines(r, 1.0f, 8, 1.0f, theme::with_alpha(c, 150));
    text_center(x + w * 0.5f, y + (h - cap_height(size)) * 0.5f - 0.5f, label, size, c, 0.8f,
                Weight::SemiBold);
    return w;
}

namespace {
constexpr float HINT_KEY_GAP = 3.0f;    // entre iconos de una misma ayuda
constexpr float HINT_GAP = 24.0f;       // entre ayudas distintas
}  // namespace

float hint_bar_width(const std::vector<Hint>& hints, bool pad, float size) {
    float w = 0.0f;
    for (std::size_t i = 0; i < hints.size(); ++i) {
        const Hint& h = hints[i];
        for (std::size_t k = 0; k < h.keys.size(); ++k)
            w += prompt_width(h.keys[k], pad, size) + (k ? HINT_KEY_GAP : 0.0f);
        w += 7.0f + width(h.action, size, 1.2f, Weight::Medium);
        if (i + 1 < hints.size()) w += HINT_GAP;
    }
    return w;
}

void hint_bar(float x, float y, const std::vector<Hint>& hints, bool pad, Color action_c,
              float size) {
    const float ih = size * 1.9f;
    for (const Hint& h : hints) {
        for (std::size_t k = 0; k < h.keys.size(); ++k) {
            const float kw = pad ? pad_button(x, y, h.keys[k], size)
                                 : keycap(x, y, h.keys[k], size);
            x += kw + HINT_KEY_GAP;
        }
        x += 7.0f - HINT_KEY_GAP;
        // -2: el texto se posiciona por su caja de linea, no por la mayuscula.
        text(x, y + (ih - cap_height(size)) * 0.5f - 2.0f, h.action, size, action_c, 1.2f,
             Weight::Medium);
        x += width(h.action, size, 1.2f, Weight::Medium) + HINT_GAP;
    }
}

void hint_bar_center(float cx, float y, const std::vector<Hint>& hints, bool pad,
                     Color action_c, float size) {
    hint_bar(cx - hint_bar_width(hints, pad, size) * 0.5f, y, hints, pad, action_c, size);
}

void hint_bar_right(float right, float y, const std::vector<Hint>& hints, bool pad,
                    Color action_c, float size) {
    hint_bar(right - hint_bar_width(hints, pad, size), y, hints, pad, action_c, size);
}

float hint(float x, float y, const char* key, const char* action, bool pad, Color action_c) {
    const float w = pad ? pad_button(x, y, key) : keycap(x, y, key);
    const float h = 19.0f;
    // -2: el texto se posiciona por su caja de linea y no por la mayuscula;
    // sin el ajuste el rotulo queda ~3 px por debajo del centro del icono.
    text(x + w + 6.0f, y + (h - cap_height(10.0f)) * 0.5f - 2.0f, action, 10.0f, action_c, 1.2f,
         Weight::Medium);
    return w + 6.0f + width(action, 10.0f, 1.2f, Weight::Medium) + 16.0f;
}

void icon(Icon i, float cx, float cy, float s, Color c) {
    const float h = s * 0.5f;
    switch (i) {
    case Icon::Missile: {
        // Cuerpo, ojiva y aletas.
        DrawRectangle(static_cast<int>(cx - h), static_cast<int>(cy - 1.5f),
                      static_cast<int>(s * 0.7f), 3, c);
        DrawTriangle(Vector2{cx - h + s * 0.7f, cy - 2.0f}, Vector2{cx + h, cy},
                     Vector2{cx - h + s * 0.7f, cy + 2.0f}, c);
        DrawTriangle(Vector2{cx - h, cy}, Vector2{cx - h - 1.0f, cy - 4.0f}, Vector2{cx - h + 4.0f, cy}, c);
        DrawTriangle(Vector2{cx - h, cy}, Vector2{cx - h + 4.0f, cy}, Vector2{cx - h - 1.0f, cy + 4.0f}, c);
        break;
    }
    case Icon::Flare: {
        DrawCircle(static_cast<int>(cx), static_cast<int>(cy), 2.4f, c);
        for (int k = 0; k < 8; ++k) {
            const float a = k * 0.7853982f;
            DrawLine(static_cast<int>(cx + std::cos(a) * 4.0f), static_cast<int>(cy + std::sin(a) * 4.0f),
                     static_cast<int>(cx + std::cos(a) * h), static_cast<int>(cy + std::sin(a) * h), c);
        }
        break;
    }
    case Icon::Bullet: {
        DrawRectangle(static_cast<int>(cx - 2.0f), static_cast<int>(cy - 1.0f), 4, static_cast<int>(h), c);
        DrawTriangle(Vector2{cx - 2.0f, cy - 1.0f}, Vector2{cx, cy - h}, Vector2{cx + 2.0f, cy - 1.0f}, c);
        DrawRectangle(static_cast<int>(cx - 3.0f), static_cast<int>(cy + h * 0.55f), 6, 2, c);
        break;
    }
    case Icon::Hull: {
        // Escudo.
        DrawTriangle(Vector2{cx - h, cy - h * 0.7f}, Vector2{cx, cy + h}, Vector2{cx + h, cy - h * 0.7f}, theme::with_alpha(c, 70));
        DrawLineEx(Vector2{cx - h, cy - h * 0.7f}, Vector2{cx, cy + h}, 1.3f, c);
        DrawLineEx(Vector2{cx + h, cy - h * 0.7f}, Vector2{cx, cy + h}, 1.3f, c);
        DrawLineEx(Vector2{cx - h, cy - h * 0.7f}, Vector2{cx + h, cy - h * 0.7f}, 1.3f, c);
        break;
    }
    case Icon::Fuel: {
        DrawRectangleLines(static_cast<int>(cx - h * 0.7f), static_cast<int>(cy - h), static_cast<int>(h * 1.1f), static_cast<int>(s), c);
        DrawRectangle(static_cast<int>(cx - h * 0.4f), static_cast<int>(cy - h * 0.7f), static_cast<int>(h * 0.5f), 3, c);
        DrawLine(static_cast<int>(cx + h * 0.4f), static_cast<int>(cy - h * 0.3f), static_cast<int>(cx + h), static_cast<int>(cy + h * 0.1f), c);
        break;
    }
    case Icon::Target: {
        DrawCircleLines(static_cast<int>(cx), static_cast<int>(cy), h, c);
        DrawCircleLines(static_cast<int>(cx), static_cast<int>(cy), h * 0.45f, c);
        DrawLine(static_cast<int>(cx - h - 2), static_cast<int>(cy), static_cast<int>(cx - h * 0.45f), static_cast<int>(cy), c);
        DrawLine(static_cast<int>(cx + h * 0.45f), static_cast<int>(cy), static_cast<int>(cx + h + 2), static_cast<int>(cy), c);
        break;
    }
    case Icon::Wing: {
        DrawTriangle(Vector2{cx + h, cy}, Vector2{cx - h, cy - h * 0.9f}, Vector2{cx - h * 0.4f, cy}, c);
        DrawTriangle(Vector2{cx + h, cy}, Vector2{cx - h * 0.4f, cy}, Vector2{cx - h, cy + h * 0.9f}, theme::with_alpha(c, 170));
        break;
    }
    case Icon::Skull: {
        DrawCircle(static_cast<int>(cx), static_cast<int>(cy - 1.0f), h * 0.8f, c);
        DrawRectangle(static_cast<int>(cx - h * 0.4f), static_cast<int>(cy + h * 0.4f), static_cast<int>(h * 0.8f), static_cast<int>(h * 0.6f), c);
        DrawCircle(static_cast<int>(cx - h * 0.3f), static_cast<int>(cy - 1.0f), h * 0.22f, Color{0, 0, 0, 220});
        DrawCircle(static_cast<int>(cx + h * 0.3f), static_cast<int>(cy - 1.0f), h * 0.22f, Color{0, 0, 0, 220});
        break;
    }
    case Icon::Check: {
        DrawLineEx(Vector2{cx - h * 0.8f, cy}, Vector2{cx - h * 0.2f, cy + h * 0.6f}, 2.2f, c);
        DrawLineEx(Vector2{cx - h * 0.2f, cy + h * 0.6f}, Vector2{cx + h * 0.9f, cy - h * 0.7f}, 2.2f, c);
        break;
    }
    }
}

void pips(float x, float y, int have, int max, float pw, float ph, Color on, Color off,
          float gap) {
    for (int i = 0; i < max; ++i) {
        const Rectangle r{x + i * (pw + gap), y, pw, ph};
        DrawRectangleRounded(r, 0.5f, 4, i < have ? on : off);
    }
}

}  // namespace ui
}  // namespace su57
