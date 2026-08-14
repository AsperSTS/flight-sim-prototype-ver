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
    txt_center(cx, cy - 150, "SUKHOI 57", 52, theme::PHOS);
    txt_center(cx, cy - 96, "SIMULADOR DE DINAMICA DE VUELO", 13,
               theme::PHOS_MID);

    const double frac = tasks_.empty()
                        ? 1.0
                        : static_cast<double>(done_) / tasks_.size();
    seg_bar(cx - 230, cy - 34, 460, frac, theme::PHOS);
    txt_center(cx, cy - 12, fmt("%3.0f %%", frac * 100).c_str(), 18,
               theme::BONE);

    // Lista de tareas, como el arranque de un sistema
    int y = cy + 24;
    const std::size_t start = (done_ > 7) ? done_ - 7 : 0;
    for (std::size_t i = start; i < tasks_.size() && i <= done_; ++i) {
        const bool ok = i < done_;
        txt(cx - 210, y, ok ? "[ OK ]" : "[ .. ]", 11,
            ok ? theme::PHOS_DIM : theme::AMBER);
        txt(cx - 150, y, tasks_[i].label.c_str(), 11,
            ok ? theme::PHOS_DIM : theme::AMBER);
        y += 15;
    }

    if (finished_ && (static_cast<int>(GetTime() * 2.5) % 2) == 0)
        txt_center(cx, cy + 170, "LISTO · PULSA UNA TECLA", 16, theme::PHOS);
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
}

void Menu::draw(const WireMesh& jet, int w, int h) {
    const int cx = w / 2;

    // --- Cabecera ---------------------------------------------------------
    DrawRectangle(0, 0, w, 4, theme::PHOS);
    txt_center(cx, 74, "SUKHOI 57", 52, theme::PHOS);
    txt_center(cx, 132, "Su-57 FELON", 22, theme::BONE);
    txt_center(cx, 162, "SIMULADOR DE DINAMICA DE VUELO", 13, theme::PHOS_MID);
    rule(cx - 250, cx + 250, 186, theme::PHOS_LOW);

    // --- Opciones ---------------------------------------------------------
    int y = 224;
    for (int i = 0; i < MENU_ITEMS; ++i) {
        const bool act = (i == sel);
        const int bw = 470, bh = 46, x = cx - bw / 2;
        if (act) {
            DrawRectangle(x, y, bw, bh, theme::PHOS);
            DrawRectangle(x + 4, y + 4, 5, bh - 8, theme::VOID_);
        } else {
            DrawRectangle(x, y, bw, bh, theme::INK);
            DrawRectangleLines(x, y, bw, bh, theme::PHOS_LOW);
        }
        const Color cl = act ? theme::VOID_ : theme::STEEL;
        const Color cd = act ? theme::rgb(0, 60, 26) : theme::STEEL_DIM;
        txt(x + 18, y + 8, TextFormat("%d", i + 1), 13, cd);
        txt(x + 40, y + 5, MENU_LABEL[i], 20, cl);
        txt(x + 40, y + 29, MENU_HINT[i], 10, cd);
        y += bh + 12;
    }

    // --- Descripcion de la opcion activa ----------------------------------
    y += 12;
    rule(cx - 250, cx + 250, y, theme::PHOS_LOW);
    y += 12;
    for (int k = 0; k < 2; ++k) {
        txt(cx - 235, y, MENU_DESC[sel][k], 12, theme::PHOS_DIM);
        y += 16;
    }

    // --- Ficha del jet ----------------------------------------------------
    y += 22;
    DrawRectangle(cx - 235, y, 26, 15, theme::PHOS);
    txt(cx - 230, y + 1, "AP", 12, theme::VOID_);
    txt(cx - 200, y + 1, "JET", 12, theme::PHOS);
    rule(cx - 165, cx + 235, y + 7, theme::PHOS_LOW);
    y += 22;
    struct Spec { const char* k; std::string v; };
    const Spec specs[6] = {
        {"MASA EN VACIO", fmt("%.0f kg", CFG.empty_mass)},
        {"COMBUSTIBLE INTERNO", fmt("%.0f kg", CFG.fuel_capacity)},
        {"SUPERFICIE ALAR", fmt("%.1f m2", CFG.wing_area)},
        {"ENVERGADURA", fmt("%.2f m", CFG.span)},
        {"EMPUJE CON POSTCOMBUSTION",
         fmt("%.0f kN", CFG.thrust_ab * CFG.engines / 1000.0)},
        {"LIMITE ESTRUCTURAL",
         fmt("+9 / -3 g", 0.0)}};
    for (const Spec& s : specs) {
        txt(cx - 235, y, s.k, 12, theme::STEEL);
        txt_right(cx + 235, y - 1, s.v.c_str(), 14, theme::CYAN_);
        y += 16;
    }
    y += 8;
    static const char* NOTES[3] = {
        "ESTABILIDAD RELAJADA · INESTABLE SIN COMPUTADORA",
        "EMPUJE VECTORIAL 3D · MANIOBRA POST-PERDIDA",
        "LIMITADOR DE ALFA DE TRES POSICIONES"};
    for (const char* n : NOTES) {
        txt(cx - 235, y, TextFormat("· %s", n), 10, theme::PHOS_DIM);
        y += 13;
    }

    // --- Jet girando, a la derecha ---------------------------------------
    const int pw = 470, ph = 380;
    const int px = w - pw - 60, py = h - ph - 130;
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
        txt(px + 8, py + ph - 18, "SUKHOI Su-57  ·  CAZA DE QUINTA GENERACION",
            10, theme::PHOS_DIM);
    }

    // --- Pie --------------------------------------------------------------
    txt_center(cx, h - 34,
               "FLECHAS / W S  MOVER      ENTRAR  SELECCIONAR      ESC  SALIR",
               11, theme::STEEL_DIM);
}

// ==========================================================================
void Settings::build() {
    Simulator& s = sim_;

    rows_.push_back({
        "DISTANCIA DE VISION",
        [&s] {
            return fmt("%.0f km", s.terrain_mesh.view_distance() / 1000.0);
        },
        [&s](int d) {
            s.terrain_mesh.levels = static_cast<int>(clampd(
                s.terrain_mesh.levels + d, TerrainMesh::LEVELS_MIN,
                TerrainMesh::LEVELS_MAX));
        },
        "Cada paso DUPLICA el alcance sin costar mas triangulos."});

    rows_.push_back({
        "DETALLE CERCANO",
        [&s] { return fmt("%.0f m por celda", s.terrain_mesh.cell_base); },
        [&s](int d) {
            static const double T[4] = {25.0, 40.0, 60.0, 90.0};
            s.terrain_mesh.cell_base =
                T[wrap(nearest(T, s.terrain_mesh.cell_base) + d, 4)];
        },
        "Celda mas pequena = mas detalle y mas sensacion de velocidad."});

    rows_.push_back({
        "VEGETACION",
        [&s] { return std::string(s.forest.enabled ? "PINOS" : "SIN ARBOLES"); },
        [&s](int) { s.forest.enabled = !s.forest.enabled; },
        "Bosque procedural: se genera a partir de la posicion, no se guarda."});

    rows_.push_back({
        "TEXTURA PROCEDURAL",
        [&s] { return std::string(s.terrain_mesh.texture ? "ACTIVA"
                                                         : "COLOR PLANO"); },
        [&s](int) { s.terrain_mesh.texture = !s.terrain_mesh.texture; },
        "Color por altura, pendiente, ruido y orientacion."});

    rows_.push_back({
        "SOMBREADO",
        [&s] { return std::string(s.terrain_mesh.shading ? "ACTIVO" : "PLANO"); },
        [&s](int) { s.terrain_mesh.shading = !s.terrain_mesh.shading; },
        "Luz difusa del sol y oclusion ambiental por cara."});

    rows_.push_back({
        "BRUMA DE DISTANCIA",
        [&s] { return std::string(s.terrain_mesh.haze ? "ACTIVA" : "SIN BRUMA"); },
        [&s](int) { s.terrain_mesh.haze = !s.terrain_mesh.haze; },
        "Perspectiva aerea: lo lejano tiende al color del cielo."});

    rows_.push_back({
        "NUBES",
        [&s] { return std::string(s.fx.clouds.enabled ? "VISIBLES" : "OCULTAS"); },
        [&s](int) { s.fx.clouds.enabled = !s.fx.clouds.enabled; },
        "Van con el aire: ensenan hacia donde sopla. Apagadas por defecto."});

    rows_.push_back({
        "UNIDADES",
        [&s] { return std::string(s.units->name); },
        [&s](int d) {
            int i = 0;
            for (int k = 0; k < 3; ++k)
                if (ALL_UNITS[k] == s.units) i = k;
            s.units = ALL_UNITS[wrap(i + d, 3)];
        },
        "Metrico (km/h), aeronautico (nudos y pies) o imperial."});

    rows_.push_back({
        "METEOROLOGIA",
        [&s] { return std::string(s.env.weather_name()); },
        [&s](int d) { s.env.set_weather(wrap(s.env.weather + d, 5)); },
        "Cambia viento, turbulencia y densidad del aire."});

    rows_.push_back({
        "HORA DEL DIA",
        [&s] { return s.tod.preset_name(); },
        [&s](int d) {
            // Salta entre tramos con nombre, no hora a hora
            int best = 0;
            double bd = 99.0;
            for (int k = 0; k < static_cast<int>(TimeOfDay::PRESETS.size()); ++k) {
                const double raw = std::fabs(s.tod.hour - TimeOfDay::PRESETS[k].hour);
                const double dd = std::min(raw, 24.0 - raw);
                if (dd < bd) { bd = dd; best = k; }
            }
            s.tod.set_preset(best + d);
        },
        "El sol se calcula con astronomia real: latitud, fecha y hora."});

    rows_.push_back({
        "AVANCE DEL RELOJ",
        [&s] {
            return s.tod.rate == 0.0 ? std::string("PARADO")
                                     : fmt("x%.0f REAL", s.tod.rate * 3600.0);
        },
        [&s](int d) {
            static const double T[4] = {0.0, 0.05, 0.25, 1.0};
            s.tod.rate = T[wrap(nearest(T, s.tod.rate) + d, 4)];
        },
        "Deja correr el tiempo para ver amanecer o anochecer."});

    rows_.push_back({
        "TOLERANCIA A LA G",
        [&s] {
            const double g = s.dyn.g_tolerance;
            if (g < 1.25) return std::string("REAL");
            if (g < 1.75) return std::string("ENTRENADO");
            if (g < 2.5) return std::string("TRAJE ANTI-G");
            return std::string("ACROBACIA");
        },
        [&s](int d) {
            static const double T[4] = {1.0, 1.5, 2.0, 3.0};
            s.dyn.g_tolerance = T[wrap(nearest(T, s.dyn.g_tolerance) + d, 4)];
        },
        "Cuanto aguanta el piloto antes de perder la vision."});

    rows_.push_back({
        "VECTORES DE FUERZA",
        [&s] { return std::string(s.show_forces ? "VISIBLES" : "OCULTOS"); },
        [&s](int) { s.show_forces = !s.show_forces; },
        "Las flechas de sustentacion, resistencia, empuje y peso. Tecla H."});

    rows_.push_back({
        "TRAZA DE TRAYECTORIA",
        [&s] { return std::string(s.show_trail ? "VISIBLE" : "OCULTA"); },
        [&s](int) { s.show_trail = !s.show_trail; },
        "La estela del camino recorrido. Tecla J."});

    rows_.push_back({
        "CAMPO DE VIENTO",
        [&s] { return std::string(s.show_wind_field ? "VISIBLE" : "OCULTO"); },
        [&s](int) { s.show_wind_field = !s.show_wind_field; },
        "Rejilla de flechas con la direccion del aire. Tecla F7."});
}

void Settings::handle_keys() {
    const int n = static_cast<int>(rows_.size());
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) sel = wrap(sel - 1, n);
    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) sel = wrap(sel + 1, n);
    if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D)
        || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER))
        rows_[sel].cycle(+1);
    if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A)) rows_[sel].cycle(-1);
    if (IsKeyPressed(KEY_ESCAPE)) close = true;
}

void Settings::draw(int w, int h) const {
    const int cx = w / 2;
    DrawRectangle(0, 0, w, 4, theme::PHOS);
    txt_center(cx, 40, "AJUSTES", 34, theme::PHOS);
    txt_center(cx, 82, "TODO SE PUEDE CAMBIAR TAMBIEN EN VUELO", 11,
               theme::PHOS_MID);
    rule(cx - 330, cx + 330, 104, theme::PHOS_LOW);

    int y = 128;
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
        const bool act = (i == sel);
        const int bw = 660, bh = 30, x = cx - bw / 2;
        if (act) {
            DrawRectangle(x, y, bw, bh, theme::INK_HI);
            DrawRectangle(x, y, 4, bh, theme::PHOS);
        }
        txt(x + 18, y + 8, rows_[i].label, 13,
            act ? theme::BONE : theme::STEEL);
        const std::string v = rows_[i].value();
        txt_right(x + bw - 18, y + 7, v.c_str(), 15,
                  act ? theme::PHOS : theme::CYAN_DIM);
        y += bh + 2;
    }

    // Ayuda de la fila activa: una linea, siempre en el mismo sitio, para
    // que la vista no tenga que buscarla.
    y += 14;
    rule(cx - 330, cx + 330, y, theme::PHOS_LOW);
    txt_center(cx, y + 12, rows_[sel].help, 12, theme::PHOS_DIM);

    txt_center(cx, h - 34,
               "FLECHAS  MOVER Y CAMBIAR      ESC  VOLVER", 11,
               theme::STEEL_DIM);
}

}  // namespace su57
