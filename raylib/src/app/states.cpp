#include "app/states.hpp"

#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "view/theme.hpp"
#include "view/units.hpp"

namespace su57 {
namespace {

void txt(int x, int y, const char* s, int size, Color c) {
    DrawText(s, x, y, size, c);
}
void txt_center(int cx, int y, const char* s, int size, Color c) {
    DrawText(s, cx - MeasureText(s, size) / 2, y, size, c);
}
void txt_right(int right, int y, const char* s, int size, Color c) {
    DrawText(s, right - MeasureText(s, size), y, size, c);
}
std::string fmt(const char* f, double a) {
    char b[128]; std::snprintf(b, sizeof(b), f, a); return b;
}
std::string fmt2(const char* f, int a, int b_) {
    char b[128]; std::snprintf(b, sizeof(b), f, a, b_); return b;
}

// Regla horizontal, la separacion mas discreta del tema.
void rule(int x0, int x1, int y, Color c) {
    DrawRectangle(x0, y, x1 - x0, 1, c);
}

// Barra de segmentos discretos, como el vumetro de diodos del panel.
void seg_bar(int x, int y, int w, double frac, Color col, int segments = 46,
             int h = 8) {
    // El hueco entre segmentos es lo que hace que la barra se LEA como
    // diodos y no como una linea de color. Sin el, los rectangulos se tocan
    // y el efecto se pierde.
    constexpr int GAP = 2;
    const double sw = (w - GAP * (segments - 1)) / static_cast<double>(segments);
    const int lit = static_cast<int>(std::round(clampd(frac, 0.0, 1.0) * segments));
    for (int i = 0; i < segments; ++i) {
        const int px = x + static_cast<int>(i * (sw + GAP));
        DrawRectangle(px, y, std::max(1, static_cast<int>(sw)), h,
                      i < lit ? col : theme::PHOS_LOW);
    }
}

// Indice del elemento mas proximo a `v` dentro de una tabla. Los ajustes
// ciclicos lo necesitan porque el valor real puede no estar exactamente en
// la lista (lo pudo cambiar una tecla del simulador).
template <std::size_t N>
int nearest(const double (&table)[N], double v) {
    int best = 0;
    for (std::size_t i = 1; i < N; ++i)
        if (std::fabs(table[i] - v) < std::fabs(table[best] - v))
            best = static_cast<int>(i);
    return best;
}

int wrap(int i, int n) { return ((i % n) + n) % n; }

}  // namespace

// ==========================================================================
void LoadingScreen::update(double dt) {
    elapsed_ += dt;
    if (done_ < tasks_.size()) {
        tasks_[done_].fn();
        ++done_;
    } else if (elapsed_ > MIN_TIME) {
        finished_ = true;
    }
}

void LoadingScreen::draw(int w, int h) const {
    const int cx = w / 2, cy = h / 2;
    // Isla central: el contenido se agrupa en un bloque con borde en vez de
    // flotar suelto sobre el negro. Una pantalla de carga sin marco parece
    // un error del programa, no una pantalla.
    const int bw = 720, bh = 470;
    const int bx = cx - bw / 2, by = cy - bh / 2;
    DrawRectangle(bx, by, bw, bh, theme::INK);
    DrawRectangleLines(bx, by, bw, bh, theme::PHOS_LOW);
    DrawRectangle(bx, by, bw, 6, theme::PHOS);

    txt_center(cx, by + 42, "SUKHOI 57", 62, theme::PHOS);
    txt_center(cx, by + 112, "SIMULADOR DE DINAMICA DE VUELO", 17,
               theme::PHOS_MID);
    rule(bx + 60, bx + bw - 60, by + 146, theme::PHOS_LOW);

    const double frac = tasks_.empty()
                        ? 1.0
                        : static_cast<double>(done_) / tasks_.size();
    seg_bar(bx + 60, by + 176, bw - 120, frac, theme::PHOS, 40, 12);
    txt_center(cx, by + 198, fmt("%3.0f %%", frac * 100).c_str(), 26,
               theme::BONE);

    // Lista de tareas, como el arranque de un sistema
    int y = by + 246;
    const std::size_t start = (done_ > 7) ? done_ - 7 : 0;
    for (std::size_t i = start; i < tasks_.size() && i <= done_; ++i) {
        const bool ok = i < done_;
        txt(bx + 60, y, ok ? "[ OK ]" : "[ .. ]", 15,
            ok ? theme::PHOS_DIM : theme::AMBER);
        txt(bx + 128, y, tasks_[i].label.c_str(), 15,
            ok ? theme::PHOS_DIM : theme::AMBER);
        y += 21;
    }

    if (finished_ && (static_cast<int>(GetTime() * 2.5) % 2) == 0)
        txt_center(cx, by + bh - 44, "LISTO · PULSA UNA TECLA O HAZ CLIC", 20,
                   theme::PHOS);
}

// ==========================================================================
namespace {
constexpr int MENU_ITEMS = 3;
const char* MENU_LABEL[MENU_ITEMS] = {"INICIO EN CUBIERTA", "INICIO EN EL AIRE",
                                      "AJUSTES"};
const char* MENU_HINT[MENU_ITEMS] = {
    "Arranque en la cubierta del portaaviones. Motores al ralenti.",
    "En vuelo a 2 600 m y 220 m/s, configuracion limpia.",
    "Meteorologia, ayudas de pilotaje y opciones de visualizacion."};
const char* MENU_DESC[MENU_ITEMS][2] = {
    {"Motores al ralenti, tren fuera, flaps desplegados y freno de",
     "estacionamiento puesto. Para practicar el despegue."},
    {"Configuracion limpia y gas al 65 %. Para ir directo a la fisica",
     "sin gastar dos minutos en despegar."},
    {"Todo se puede cambiar tambien en vuelo, sin volver aqui.",
     "Los ajustes escriben directamente en el simulador."}};
}  // namespace

void Menu::update(double dt) {
    t_ += dt;
    // El jet gira solo: una vuelta cada catorce segundos.
    const double yaw = 0.45 * t_;
    const double pitch = -24.0 * D2R;
    const double dist = 27.0;
    // Camara en coordenadas de raylib directamente: aqui no hay fisica, no
    // hace falta pasar por NED.
    cam_.position = Vector3{
        static_cast<float>(dist * std::cos(pitch) * std::cos(yaw)),
        static_cast<float>(-dist * std::sin(pitch)),
        static_cast<float>(dist * std::cos(pitch) * std::sin(yaw))};
    cam_.target = Vector3{0.0f, 0.0f, 0.0f};
    cam_.up = Vector3{0.0f, 1.0f, 0.0f};
    cam_.fovy = 42.0f;
    cam_.projection = CAMERA_PERSPECTIVE;
}

void Menu::unload() {
    if (has_tex_) { UnloadRenderTexture(tex_); has_tex_ = false; }
}

// Rectangulo de una opcion. Igual al dibujar y al pulsar.
Rectangle Menu::item_rect(int i, int w, int h) const {
    const int bw = 560, bh = 62;
    return Rectangle{static_cast<float>(w / 2 - bw / 2),
                     static_cast<float>(h / 2 - 96 + i * (bh + 14)),
                     static_cast<float>(bw), static_cast<float>(bh)};
}

void Menu::handle_keys() {
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W))
        sel = wrap(sel - 1, MENU_ITEMS);
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S))
        sel = wrap(sel + 1, MENU_ITEMS);
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)
        || IsKeyPressed(KEY_SPACE))
        action = static_cast<Action>(sel);
    for (int k = 0; k < MENU_ITEMS; ++k)
        if (IsKeyPressed(KEY_ONE + k)) { sel = k; action = static_cast<Action>(k); }

    // Raton: el foco sigue al puntero y el clic entra.
    const Vector2 m = GetMousePosition();
    const int w = GetScreenWidth(), h = GetScreenHeight();
    for (int i = 0; i < MENU_ITEMS; ++i) {
        if (!CheckCollisionPointRec(m, item_rect(i, w, h))) continue;
        sel = i;
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            action = static_cast<Action>(i);
        break;
    }
}

void Menu::draw(const WireMesh& jet, int w, int h) {
    const int cx = w / 2;

    const Vector2 mouse = GetMousePosition();

    // --- Cabecera ---------------------------------------------------------
    DrawRectangle(0, 0, w, 6, theme::PHOS);
    txt_center(cx, 54, "SUKHOI 57", 72, theme::PHOS);
    txt_center(cx, 132, "Su-57 FELON  ·  CAZA DE QUINTA GENERACION", 20,
               theme::BONE);
    txt_center(cx, 162, "SIMULADOR DE DINAMICA DE VUELO", 15, theme::PHOS_MID);

    // --- Opciones ---------------------------------------------------------
    // Islas grandes, con numero, titulo y una linea de que hace cada una.
    // El estado activo invierte el bloque entero: es el contraste maximo que
    // permite el tema, y no depende de distinguir dos verdes parecidos.
    for (int i = 0; i < MENU_ITEMS; ++i) {
        const Rectangle r = item_rect(i, w, h);
        const bool act = (i == sel);
        const bool hover = CheckCollisionPointRec(mouse, r);
        if (act) {
            DrawRectangleRec(r, theme::PHOS);
            DrawRectangle(static_cast<int>(r.x) + 5, static_cast<int>(r.y) + 5,
                          6, static_cast<int>(r.height) - 10, theme::VOID_);
        } else {
            DrawRectangleRec(r, hover ? theme::INK_HI : theme::INK);
            DrawRectangleLinesEx(r, hover ? 2.0f : 1.0f,
                                 hover ? theme::PHOS_MID : theme::PHOS_LOW);
        }
        const Color cl = act ? theme::VOID_
                             : (hover ? theme::BONE : theme::STEEL);
        const Color cd = act ? theme::rgb(0, 62, 27) : theme::STEEL_DIM;
        txt(static_cast<int>(r.x) + 24, static_cast<int>(r.y) + 12,
            TextFormat("%d", i + 1), 18, cd);
        txt(static_cast<int>(r.x) + 56, static_cast<int>(r.y) + 8,
            MENU_LABEL[i], 27, cl);
        txt(static_cast<int>(r.x) + 56, static_cast<int>(r.y) + 40,
            MENU_HINT[i], 13, cd);
    }

    // --- Descripcion de la opcion activa ----------------------------------
    const Rectangle last = item_rect(MENU_ITEMS - 1, w, h);
    int y = static_cast<int>(last.y + last.height) + 30;
    const int dw = 560, dx = cx - dw / 2;
    rule(dx, dx + dw, y, theme::PHOS_LOW);
    y += 14;
    for (int k = 0; k < 2; ++k) {
        txt(dx, y, MENU_DESC[sel][k], 15, theme::PHOS_DIM);
        y += 20;
    }

    // --- Ficha del jet, en su propia isla a la izquierda ------------------
    const int fw = 430, fx = 60, fy = h / 2 - 130;
    if (fx + fw < cx - 300) {
        DrawRectangle(fx, fy, fw, 260, theme::INK);
        DrawRectangleLines(fx, fy, fw, 260, theme::PHOS_LOW);
        DrawRectangle(fx, fy, fw, 26, theme::PHOS);
        txt(fx + 12, fy + 5, "FICHA DEL APARATO", 15, theme::VOID_);
        int fyy = fy + 40;
        struct Spec { const char* k; std::string v; };
        const Spec specs[6] = {
            {"MASA EN VACIO", fmt("%.0f kg", CFG.empty_mass)},
            {"COMBUSTIBLE", fmt("%.0f kg", CFG.fuel_capacity)},
            {"SUPERFICIE ALAR", fmt("%.1f m2", CFG.wing_area)},
            {"ENVERGADURA", fmt("%.2f m", CFG.span)},
            {"EMPUJE CON P.C.",
             fmt("%.0f kN", CFG.thrust_ab * CFG.engines / 1000.0)},
            {"LIMITE ESTRUCTURAL", std::string("+9 / -3 g")}};
        for (const Spec& s : specs) {
            txt(fx + 14, fyy, s.k, 14, theme::STEEL);
            txt_right(fx + fw - 14, fyy - 1, s.v.c_str(), 16, theme::CYAN_);
            fyy += 22;
        }
        fyy += 8;
        static const char* NOTES[3] = {
            "ESTABILIDAD RELAJADA · INESTABLE SIN COMPUTADORA",
            "EMPUJE VECTORIAL 3D · MANIOBRA POST-PERDIDA",
            "LIMITADOR DE ALFA DE TRES POSICIONES"};
        for (const char* n : NOTES) {
            txt(fx + 14, fyy, TextFormat("· %s", n), 11, theme::PHOS_DIM);
            fyy += 15;
        }
    }

    // --- Jet girando, a la derecha ---------------------------------------
    const int pw = 430, ph = 330;
    const int px = w - pw - 60, py = h / 2 - 130;
    if (pw >= 200 && px >= 60) {
        if (!has_tex_ || tex_.texture.width != pw || tex_.texture.height != ph) {
            if (has_tex_) UnloadRenderTexture(tex_);
            tex_ = LoadRenderTexture(pw, ph);
            has_tex_ = true;
        }
        BeginTextureMode(tex_);
        ClearBackground(theme::VOID_);
        BeginMode3D(cam_);
        // BeginMode3D calcula la relacion de aspecto con el tamano de la
        // VENTANA, que aqui no es el del destino. Y su plano lejano son
        // 1 000 m. Se reescribe con las dos cosas correctas.
        rlSetMatrixProjection(MatrixPerspective(
            cam_.fovy * DEG2RAD, static_cast<double>(pw) / ph, 0.5, 500.0));
        draw_wire_mesh(jet, Vec3{0.0, 0.0, 0.0}, Quat{});
        EndMode3D();
        EndTextureMode();
        // Altura negativa en el origen: las texturas de render salen con el
        // eje vertical invertido respecto a la pantalla.
        DrawTextureRec(tex_.texture,
                       Rectangle{0.0f, 0.0f, static_cast<float>(pw),
                                 -static_cast<float>(ph)},
                       Vector2{static_cast<float>(px), static_cast<float>(py)},
                       WHITE);
        DrawRectangleLines(px, py, pw, ph, theme::PHOS_LOW);
        DrawRectangle(px, py, pw, 26, theme::PHOS);
        txt(px + 12, py + 5, "VISTA GENERAL", 15, theme::VOID_);
    }

    // --- Pie --------------------------------------------------------------
    DrawRectangle(0, h - 48, w, 48, theme::INK);
    rule(0, w, h - 48, theme::PHOS_LOW);
    txt_center(cx, h - 32,
               "FLECHAS / W S  MOVER   ·   RATON  SENALAR Y HACER CLIC   ·   "
               "ENTRAR  SELECCIONAR   ·   ESC  SALIR",
               14, theme::STEEL);
}

// ==========================================================================
// Puente entre lo guardado y lo vivo.
void apply_config(const Config& c, Simulator& sim) {
    sim.terrain_mesh.levels = c.terrain_rings;
    sim.terrain_mesh.cell_base = c.terrain_cell;
    sim.terrain_mesh.texture = c.texture;
    sim.terrain_mesh.shading = c.shading;
    sim.terrain_mesh.haze = c.haze;
    sim.terrain_mesh.ambient_occlusion = c.ambient_occlusion;
    sim.terrain_mesh.color_levels = c.texture_bits;
    sim.forest.enabled = c.forest;
    sim.fx.clouds.enabled = c.clouds;

    sim.units = ALL_UNITS[((c.units % 3) + 3) % 3];
    sim.env.set_weather(c.weather);
    sim.tod.hour = c.hour;
    sim.dyn.g_tolerance = c.g_tolerance;

    sim.panel_overlay = c.panel_overlay;
    sim.panel_alpha = c.panel_alpha;
    sim.hud.font_scale = c.font_scale;
    sim.show_radar = c.show_radar;
    sim.show_forces = c.show_forces;
    sim.show_trail = c.show_trail;
    sim.cam.fov_effect = c.fov_effect;
}

// ==========================================================================
void Settings::build() {
    Simulator& s = sim_;
    Config& c = cfg_;
    // `w` reaplica y guarda. Cada fila lo llama al final, de modo que no hay
    // forma de cambiar un ajuste y olvidarse de persistirlo.
    auto w = [this] { apply_config(cfg_, sim_); persist(); };

    groups_.push_back({"PANTALLA Y RENDIMIENTO", 0, 0});
    rows_.push_back({
        "RESOLUCION",
        [&c] { return fmt2("%d x %d", c.width, c.height); },
        [&c, w](int d) {
            struct R { int w, h; };
            static const R T[5] = {{1280, 720}, {1440, 900}, {1600, 900},
                                   {1920, 1080}, {2560, 1440}};
            int i = 0;
            for (int k = 1; k < 5; ++k)
                if (std::abs(T[k].w - c.width) < std::abs(T[i].w - c.width)) i = k;
            const R r = T[wrap(i + d, 5)];
            c.width = r.w; c.height = r.h;
            SetWindowSize(c.width, c.height);
            w();
        },
        "Se aplica al momento. La ventana se puede redimensionar a mano."});

    rows_.push_back({
        "PANTALLA COMPLETA",
        [&c] { return std::string(c.fullscreen ? "SI" : "NO"); },
        [&c, w](int) { c.fullscreen = !c.fullscreen; ToggleFullscreen(); w(); },
        "Alterna entre ventana y pantalla completa."});

    rows_.push_back({
        "LIMITE DE FOTOGRAMAS",
        [&c] {
            return c.fps_limit == 0 ? std::string("SIN LIMITE")
                                    : fmt("%.0f fps", c.fps_limit);
        },
        [&c, w](int d) {
            static const double T[6] = {30, 60, 90, 120, 144, 0};
            c.fps_limit = static_cast<int>(
                T[wrap(nearest(T, c.fps_limit) + d, 6)]);
            SetTargetFPS(c.fps_limit);
            w();
        },
        "Menos fotogramas = menos calor y mas bateria en un portatil."});

    rows_.push_back({
        "SINCRONIA VERTICAL",
        [&c] { return std::string(c.vsync ? "ACTIVA" : "DESACTIVADA"); },
        [&c, w](int) { c.vsync = !c.vsync; w(); },
        "Evita el desgarro de imagen. Se aplica al reiniciar."});

    rows_.push_back({
        "SUAVIZADO DE BORDES",
        [&c] { return std::string(c.msaa > 0 ? "MSAA x4" : "SIN SUAVIZADO"); },
        [&c, w](int) { c.msaa = c.msaa > 0 ? 0 : 4; w(); },
        "Suaviza las lineas dentadas. Se aplica al reiniciar."});

    rows_.push_back({
        "NIVEL DE CALIDAD",
        [&c] {
            static const char* N[4] = {"BAJO", "MEDIO", "ALTO", "ULTRA"};
            return std::string(N[((c.quality % 4) + 4) % 4]);
        },
        [&c, w](int d) { c.quality = wrap(c.quality + d, 4); c.apply_quality(); w(); },
        "Preajuste: escribe de golpe distancia, detalle, bosque y texturas."});

    groups_.push_back({"MUNDO", static_cast<int>(rows_.size()), 0});
    rows_.push_back({
        "DISTANCIA DE VISION",
        [&s] { return fmt("%.0f km", s.terrain_mesh.view_distance() / 1000.0); },
        [&c, w](int d) {
            c.terrain_rings = static_cast<int>(clampd(
                c.terrain_rings + d, TerrainMesh::LEVELS_MIN,
                TerrainMesh::LEVELS_MAX));
            w();
        },
        "Cada paso DUPLICA el alcance sin costar mas triangulos."});

    rows_.push_back({
        "DETALLE CERCANO",
        [&c] { return fmt("%.0f m por celda", c.terrain_cell); },
        [&c, w](int d) {
            static const double T[5] = {14.0, 18.0, 24.0, 36.0, 56.0};
            c.terrain_cell = T[wrap(nearest(T, c.terrain_cell) + d, 5)];
            w();
        },
        "Triangulos mas pequenos cerca. Cuesta alcance, no rendimiento."});

    rows_.push_back({
        "PROFUNDIDAD DE TEXTURA",
        [&c] { return fmt("%.0f niveles de color", c.texture_bits); },
        [&c, w](int d) {
            static const double T[4] = {16, 32, 64, 256};
            c.texture_bits = static_cast<int>(
                T[wrap(nearest(T, c.texture_bits) + d, 4)]);
            w();
        },
        "Cuantiza el color del terreno. Menos niveles = aspecto mas duro."});

    rows_.push_back({
        "OCLUSION AMBIENTAL",
        [&c] { return std::string(c.ambient_occlusion ? "ACTIVA" : "SIN OCLUSION"); },
        [&c, w](int) { c.ambient_occlusion = !c.ambient_occlusion; w(); },
        "Oscurece valles y grietas: el relieve deja de verse plano."});

    rows_.push_back({
        "VEGETACION",
        [&c] { return std::string(c.forest ? "PINOS" : "SIN ARBOLES"); },
        [&c, w](int) { c.forest = !c.forest; w(); },
        "Bosque procedural: se genera a partir de la posicion, no se guarda."});

    rows_.push_back({
        "TEXTURA PROCEDURAL",
        [&c] { return std::string(c.texture ? "ACTIVA" : "COLOR PLANO"); },
        [&c, w](int) { c.texture = !c.texture; w(); },
        "Color por altura, pendiente, ruido y orientacion."});

    rows_.push_back({
        "SOMBREADO",
        [&c] { return std::string(c.shading ? "ACTIVO" : "PLANO"); },
        [&c, w](int) { c.shading = !c.shading; w(); },
        "Luz difusa del sol y oclusion ambiental por cara."});

    rows_.push_back({
        "BRUMA DE DISTANCIA",
        [&c] { return std::string(c.haze ? "ACTIVA" : "SIN BRUMA"); },
        [&c, w](int) { c.haze = !c.haze; w(); },
        "Perspectiva aerea: lo lejano tiende al color del cielo."});

    rows_.push_back({
        "NUBES",
        [&c] { return std::string(c.clouds ? "VISIBLES" : "OCULTAS"); },
        [&c, w](int) { c.clouds = !c.clouds; w(); },
        "Van con el aire: ensenan hacia donde sopla. Apagadas por defecto."});

    rows_.push_back({
        "METEOROLOGIA",
        [&s] { return std::string(s.env.weather_name()); },
        [&c, w](int d) { c.weather = wrap(c.weather + d, 5); w(); },
        "Cambia viento, turbulencia, nubes y densidad del aire."});

    rows_.push_back({
        "HORA DEL DIA",
        [&s] { return s.tod.preset_name(); },
        [&c, &s, w](int d) {
            int best = 0;
            double bd = 99.0;
            for (int k = 0; k < static_cast<int>(TimeOfDay::PRESETS.size()); ++k) {
                const double raw = std::fabs(s.tod.hour - TimeOfDay::PRESETS[k].hour);
                const double dd = std::min(raw, 24.0 - raw);
                if (dd < bd) { bd = dd; best = k; }
            }
            const int n = static_cast<int>(TimeOfDay::PRESETS.size());
            c.hour = TimeOfDay::PRESETS[wrap(best + d, n)].hour;
            w();
        },
        "El sol se calcula con astronomia real: latitud, fecha y hora."});

    groups_.push_back({"INTERFAZ", static_cast<int>(rows_.size()), 0});
    rows_.push_back({
        "PANEL DE DATOS",
        [&c] { return std::string(c.panel_overlay ? "SUPERPUESTO"
                                                  : "PARTE LA VISTA"); },
        [&c, w](int) { c.panel_overlay = !c.panel_overlay; w(); },
        "Superpuesto deja el simulador a pantalla completa detras."});

    rows_.push_back({
        "OPACIDAD DEL PANEL",
        [&c] { return fmt("%.0f %%", c.panel_alpha * 100.0); },
        [&c, w](int d) {
            static const double T[5] = {0.30, 0.50, 0.70, 0.85, 1.0};
            c.panel_alpha = T[wrap(nearest(T, c.panel_alpha) + d, 5)];
            w();
        },
        "Con el panel superpuesto, cuanto deja ver del mundo de detras."});

    rows_.push_back({
        "TAMANO DE LETRA",
        [&c] { return fmt("+%.0f px", c.font_scale); },
        [&c, w](int d) {
            c.font_scale = static_cast<int>(clampd(c.font_scale + d, 0, 8));
            w();
        },
        "Agranda todo el texto del HUD y del panel."});

    rows_.push_back({
        "UNIDADES",
        [&s] { return std::string(s.units->name); },
        [&c, w](int d) { c.units = wrap(c.units + d, 3); w(); },
        "Metrico (km/h), aeronautico (nudos y pies) o imperial."});

    rows_.push_back({
        "RADAR",
        [&c] { return std::string(c.show_radar ? "VISIBLE" : "OCULTO"); },
        [&c, w](int) { c.show_radar = !c.show_radar; w(); },
        "Radar de situacion abajo a la izquierda. Tecla F2."});

    rows_.push_back({
        "VECTORES DE FUERZA",
        [&c] { return std::string(c.show_forces ? "VISIBLES" : "OCULTOS"); },
        [&c, w](int) { c.show_forces = !c.show_forces; w(); },
        "Las flechas de sustentacion, resistencia, empuje y peso. Tecla H."});

    rows_.push_back({
        "TRAZA DE TRAYECTORIA",
        [&c] { return std::string(c.show_trail ? "VISIBLE" : "OCULTA"); },
        [&c, w](int) { c.show_trail = !c.show_trail; w(); },
        "La estela del camino recorrido. Tecla J."});

    groups_.push_back({"PILOTO", static_cast<int>(rows_.size()), 0});
    rows_.push_back({
        "CAMPO DE VISION DINAMICO",
        [&c] { return std::string(c.fov_effect ? "ACTIVO" : "FIJO"); },
        [&c, w](int) { c.fov_effect = !c.fov_effect; w(); },
        "El campo de vision se abre con la velocidad: se siente el empuje."});

    rows_.push_back({
        "TOLERANCIA A LA G",
        [&c] {
            if (c.g_tolerance < 1.25) return std::string("REAL");
            if (c.g_tolerance < 1.75) return std::string("ENTRENADO");
            if (c.g_tolerance < 2.5) return std::string("TRAJE ANTI-G");
            return std::string("ACROBACIA");
        },
        [&c, w](int d) {
            static const double T[4] = {1.0, 1.5, 2.0, 3.0};
            c.g_tolerance = T[wrap(nearest(T, c.g_tolerance) + d, 4)];
            w();
        },
        "Cuanto aguanta el piloto antes de perder la vision."});

    // Cierra el ultimo indice de cada grupo
    for (std::size_t g = 0; g < groups_.size(); ++g)
        groups_[g].last = (g + 1 < groups_.size())
                          ? groups_[g + 1].first - 1
                          : static_cast<int>(rows_.size()) - 1;
}

// --------------------------------------------------------------------------
namespace {
// Geometria de la lista. Se calcula igual al dibujar y al pulsar, para que
// el rectangulo que se ve y el que responde al raton sean SIEMPRE el mismo.
// Si se calcularan por separado, el foco acabaria una fila por encima del
// sitio donde el usuario cree que esta pulsando.
constexpr int SET_ROW_H = 34;
constexpr int SET_W = 860;
constexpr int SET_TOP = 146;
constexpr int SET_GROUP_H = 42;   // hueco reservado al titulo de grupo
}  // namespace

// Cada grupo se cobra su hueco ANTES de su primera fila. Contar cuantos
// grupos empiezan en la fila `i` o antes da el desplazamiento acumulado, y
// asi el titulo cae en espacio propio en vez de encima de la fila anterior.
Rectangle Settings::row_rect(int i, int w) const {
    int headers = 0;
    for (const Group& g : groups_)
        if (g.first <= i) ++headers;
    const int x = w / 2 - SET_W / 2;
    const int y = SET_TOP - scroll_ + i * (SET_ROW_H + 3)
                  + headers * SET_GROUP_H;
    return Rectangle{static_cast<float>(x), static_cast<float>(y),
                     static_cast<float>(SET_W), static_cast<float>(SET_ROW_H)};
}

void Settings::handle_keys() {
    const int n = static_cast<int>(rows_.size());
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) sel = wrap(sel - 1, n);
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) sel = wrap(sel + 1, n);
    if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)
        || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER))
        rows_[sel].cycle(+1);
    if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) rows_[sel].cycle(-1);
    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) close = true;

    // --- Raton ------------------------------------------------------------
    const int w = GetScreenWidth(), h = GetScreenHeight();
    const Vector2 m = GetMousePosition();
    for (int i = 0; i < n; ++i) {
        if (!CheckCollisionPointRec(m, row_rect(i, w)))
            continue;
        sel = i;   // el foco sigue al raton, como en cualquier lista
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) rows_[i].cycle(+1);
        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) rows_[i].cycle(-1);
        break;
    }
    const float wheel = GetMouseWheelMove();
    if (wheel != 0.0f) scroll_ -= static_cast<int>(wheel * 42.0f);

    // La lista se desplaza sola para que la fila activa nunca quede fuera
    const Rectangle r = row_rect(sel, w);
    if (r.y < SET_TOP) scroll_ -= static_cast<int>(SET_TOP - r.y);
    if (r.y + r.height > h - 96.0f)
        scroll_ += static_cast<int>(r.y + r.height - (h - 96.0f));
    const int total = n * (SET_ROW_H + 3)
                      + static_cast<int>(groups_.size()) * SET_GROUP_H;
    scroll_ = static_cast<int>(clampd(scroll_, 0,
                                      std::max(0, total - (h - 250))));
}

void Settings::draw(int w, int h) const {
    const int cx = w / 2;
    // Isla de fondo: separa la pantalla de ajustes de lo que haya detras.
    DrawRectangle(cx - SET_W / 2 - 26, 0, SET_W + 52, h,
                  Color{6, 9, 7, 246});
    DrawRectangle(cx - SET_W / 2 - 26, 0, 2, h, theme::PHOS_LOW);
    DrawRectangle(cx + SET_W / 2 + 24, 0, 2, h, theme::PHOS_LOW);

    DrawRectangle(0, 0, w, 5, theme::PHOS);
    txt_center(cx, 42, "AJUSTES", 42, theme::PHOS);
    txt_center(cx, 92, "SE GUARDAN SOLOS EN su57-ajustes.json", 14,
               theme::PHOS_MID);
    rule(cx - SET_W / 2, cx + SET_W / 2, 122, theme::PHOS_LOW);

    // Recorte: las filas que se salen por arriba o por abajo no deben pisar
    // ni la cabecera ni el pie.
    BeginScissorMode(0, 136, w, h - 226);
    const Vector2 m = GetMousePosition();
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        const Rectangle r = row_rect(i, w);
        if (r.y + r.height < 130.0f || r.y > static_cast<float>(h)) continue;
        const bool act = (i == sel);
        const bool hover = CheckCollisionPointRec(m, r);

        // Titulo del grupo que abre esta fila, en el hueco que `row_rect` ya
        // le ha reservado justo encima.
        for (const Group& g : groups_) {
            if (g.first != i) continue;
            const int gy = static_cast<int>(r.y) - SET_GROUP_H + 10;
            txt(static_cast<int>(r.x) + 4, gy, g.title, 17, theme::AMBER);
            rule(static_cast<int>(r.x) + 4 + MeasureText(g.title, 17) + 14,
                 static_cast<int>(r.x + r.width), gy + 9, theme::AMBER_DIM);
        }

        if (act || hover) {
            DrawRectangleRec(r, act ? theme::INK_HI : theme::INK);
            DrawRectangle(static_cast<int>(r.x), static_cast<int>(r.y), 5,
                          static_cast<int>(r.height),
                          act ? theme::PHOS : theme::PHOS_DIM);
        }
        txt(static_cast<int>(r.x) + 22, static_cast<int>(r.y) + 9,
            rows_[i].label, 16, act ? theme::BONE : theme::STEEL);
        const std::string v = rows_[i].value();
        txt_right(static_cast<int>(r.x + r.width) - 22,
                  static_cast<int>(r.y) + 8, v.c_str(), 18,
                  act ? theme::PHOS : theme::CYAN_DIM);
        // Flechas de que la fila es ciclable, solo en la activa
        if (act) {
            txt(static_cast<int>(r.x + r.width) - 14,
                static_cast<int>(r.y) + 9, ">", 16, theme::PHOS_DIM);
            txt_right(static_cast<int>(r.x) + 18, static_cast<int>(r.y) + 9,
                      "<", 16, theme::PHOS_DIM);
        }
    }
    EndScissorMode();

    // Pie fijo: ayuda de la fila activa, siempre en el mismo sitio.
    DrawRectangle(0, h - 90, w, 90, Color{6, 9, 7, 252});
    rule(cx - SET_W / 2, cx + SET_W / 2, h - 88, theme::PHOS_LOW);
    txt_center(cx, h - 72, rows_[sel].help, 15, theme::PHOS_DIM);
    txt_center(cx, h - 40,
               "FLECHAS  MOVER Y CAMBIAR   ·   RATON  CLIC IZQ / DER   ·   "
               "RUEDA  DESPLAZAR   ·   ESC  VOLVER",
               13, theme::STEEL);
}

}  // namespace su57
