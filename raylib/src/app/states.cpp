#include "app/states.hpp"

#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "app/display.hpp"
#include "app/osk.hpp"
#include "app/uinput.hpp"
#include "view/paths.hpp"
#include "view/theme.hpp"
#include "view/ui.hpp"
#include "view/videobg.hpp"
#include "view/units.hpp"

namespace su57 {
namespace {

std::string fmt(const char* f, double a) {
    char b[128]; std::snprintf(b, sizeof(b), f, a); return b;
}
std::string fmt2(const char* f, int a, int b_) {
    char b[128]; std::snprintf(b, sizeof(b), f, a, b_); return b;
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

// Los ajustes guardan el valor como texto ("SI", "APAGADOS"...). Para dibujar
// un interruptor hace falta saber si es booleano y en que estado; se deduce
// del propio texto en vez de anadir un tipo a cada fila de Settings::Row, que
// obligaria a tocar app/states.hpp y los ~40 constructores de filas.
bool bool_state(const std::string& v, bool& on) {
    static const char* const ON[] = {"SI", "ACTIVA", "ACTIVO", "ACTIVOS"};
    static const char* const OFF[] = {"NO", "DESACTIVADA", "APAGADA", "APAGADO",
                                      "APAGADOS", "SIN BRUMA"};
    for (const char* t : ON)  if (v == t) { on = true;  return true; }
    for (const char* t : OFF) if (v == t) { on = false; return true; }
    return false;
}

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

void LoadingScreen::run_all() {
    while (done_ < tasks_.size()) {
        tasks_[done_].fn();
        ++done_;
    }
    finished_ = true;
}

namespace {
// Video del menu principal. Estatico de archivo y no miembro de Menu para no
// tocar app/states.hpp por un detalle de presentacion; solo el menu lo usa.
// Un video por aparato; al cambiar de jet se funde del anterior al nuevo.
VideoBg g_menu_video[2];       // 0 = Su-57, 1 = F-22
bool g_menu_video_tried = false;
int g_vid_cur = 0, g_vid_prev = 0;
float g_vid_fade = 1.0f;       // 0 = solo el anterior, 1 = solo el actual
// Foto de la pantalla de carga (se carga en el primer cuadro y no se libera:
// 4 MB de VRAM durante toda la sesion no justifican la logica de descarga).
Texture2D g_loading_bg{};
bool g_loading_bg_tried = false;

// Fondo de las pantallas de aplicacion: gradiente casi negro, una rejilla
// apenas visible y un halo frio. El negro plano se lee como un fallo de
// video; el degradado da profundidad sin competir con el contenido.
void screen_bg(int w, int h) {
    const Color top = theme::rgb(9, 13, 18), bot = theme::rgb(3, 5, 8);
    constexpr int BANDS = 32;
    for (int i = 0; i < BANDS; ++i) {
        const double t = BANDS > 1 ? i / static_cast<double>(BANDS - 1) : 0.0;
        const Color c = theme::mix(top, bot, t);
        DrawRectangle(0, i * h / BANDS, w, h / BANDS + 1, c);
    }
    DrawCircleGradient(static_cast<int>(w * 0.76f), static_cast<int>(h * 0.42f),
                       static_cast<float>(h) * 0.62f,
                       theme::with_alpha(theme::PHOS, 9), BLANK);
    const Color g = theme::with_alpha(theme::BONE, 8);
    for (int x = 0; x < w; x += 96) ui::vline(static_cast<float>(x), 0.0f,
                                              static_cast<float>(h), g);
    for (int y = 0; y < h; y += 96) ui::hline(0.0f, static_cast<float>(w),
                                              static_cast<float>(y), g);
}

// Silueta del aparato vista desde arriba, en lineas. Es el unico dibujo
// "tecnico" de la interfaz y sirve para llenar la pantalla de carga sin una
// foto: un plano de tres cuartos, como la referencia.
void jet_top_view(float cx, float cy, float length, Color c, bool vertical = false) {
    // Mitad de estribor, de morro a tobera. x hacia delante, y hacia fuera.
    static const float HALF[][2] = {
        {11.8f, 0.00f}, {8.0f, 0.50f},  {5.2f, 0.85f},  {1.6f, 1.15f},
        {2.2f, 2.10f},  {-2.6f, 6.90f}, {-3.4f, 7.00f}, {-2.3f, 2.80f},
        {-4.6f, 1.80f}, {-5.6f, 4.70f}, {-8.0f, 4.70f}, {-7.2f, 1.90f},
        {-8.4f, 1.20f}, {-8.6f, 0.45f}};
    constexpr int N = sizeof(HALF) / sizeof(HALF[0]);
    constexpr float SPAN_UNITS = 20.6f;
    const float k = length / SPAN_UNITS;
    // (x adelante, y lateral) -> pantalla. Horizontal: morro a la derecha.
    // Vertical: morro arriba, como el icono de la referencia de carga.
    auto P = [&](float x, float y) {
        return vertical ? Vector2{cx + y * k, cy - x * k}
                        : Vector2{cx + x * k, cy + y * k};
    };
    std::vector<Vector2> pts;
    pts.reserve(2 * N + 1);
    for (int i = 0; i < N; ++i) pts.push_back(P(HALF[i][0], -HALF[i][1]));
    for (int i = N - 1; i >= 0; --i) pts.push_back(P(HALF[i][0], HALF[i][1]));
    pts.push_back(pts.front());
    DrawLineStrip(pts.data(), static_cast<int>(pts.size()), c);
    DrawLineEx(P(13.0f, 0.0f), P(-9.2f, 0.0f), 1.0f, c);
    // Cabina: una elipse de lineas sobre el morro
    const float ax = 4.4f, rx = 1.6f, ry = 0.55f;
    for (int i = 0; i < 24; ++i) {
        const float a0 = 2.0f * PI * i / 24.0f, a1 = 2.0f * PI * (i + 1) / 24.0f;
        DrawLineEx(P(ax + rx * std::cos(a0), ry * std::sin(a0)),
                   P(ax + rx * std::cos(a1), ry * std::sin(a1)), 1.0f, c);
    }
}
}  // namespace

void LoadingScreen::draw(int w, int h) const {
    if (!g_loading_bg_tried) {
        g_loading_bg_tried = true;
        g_loading_bg = load_jpeg_texture("ui/loading-bg.jpg");
    }
    const float W = static_cast<float>(w), H = static_cast<float>(h);
    const bool photo = g_loading_bg.id != 0;
    if (photo) {
        draw_cover(g_loading_bg, w, h);
        // Cielo: un velo leve arriba. Suelo: degradado largo hacia casi negro,
        // que es donde viven el briefing y la barra. Sin el degradado el texto
        // blanco competiria con la nieve iluminada de la pista.
        DrawRectangleGradientV(0, 0, w, static_cast<int>(H * 0.22f),
                               Color{4, 6, 10, 120}, Color{4, 6, 10, 0});
        DrawRectangleGradientV(0, static_cast<int>(H * 0.50f), w,
                               static_cast<int>(H * 0.50f),
                               Color{4, 6, 10, 0}, Color{4, 6, 10, 238});
    } else {
        screen_bg(w, h);
    }
    const float x0 = std::max(48.0f, W * 0.052f), x1 = W - x0;

    const double frac = tasks_.empty()
                        ? 1.0
                        : static_cast<double>(done_) / tasks_.size();
    const float bar_y = H - 78.0f;

    // --- Briefing, abajo a la izquierda ------------------------------------
    // Icono vertical del aparato + titulo + objetivos, como la referencia.
    // Los datos tecnicos (fisica, mundo) bajan a una linea tenue: son
    // informacion de ingenieria, no de mision, y no deben ganar al titulo.
    const float by = bar_y - 150.0f;
    jet_top_view(x0 + 44.0f, by + 62.0f, 112.0f, theme::with_alpha(theme::BONE, 225), true);
    const float tx = x0 + 120.0f;
    ui::text(tx, by + 2.0f, "BRIEFING OPERATIVO", 10.0f, theme::PHOS_MID, 3.0f,
             ui::Weight::SemiBold);
    ui::text(tx, by + 20.0f, "OPERACION: PRUEBA DE VUELO", 25.0f, theme::BONE, 1.2f,
             ui::Weight::Medium);
    ui::text(tx, by + 58.0f, "Domina tu caza en el sector 04.", 14.0f, theme::STEEL, 0.4f);
    ui::text(tx, by + 78.0f, "Asegura el espacio aereo.", 14.0f, theme::STEEL, 0.4f);
    ui::text(tx, by + 108.0f,
             "SU-57 / F-22   /   DINAMICA 6 GDL   /   FISICA 240 HZ   /   MUNDO 256 KM",
             9.5f, theme::STEEL, 1.4f);

    // --- Consejo de vuelo, arriba a la izquierda ----------------------------
    // El juego es didactico: la espera es el mejor momento para una idea de
    // fisica de vuelo. Se elige uno por carga (no por cuadro, o cambiaria
    // cada fraccion de segundo y no daria tiempo a leerlo).
    static const char* const TIPS[] = {
        "La sustentacion depende del angulo de ataque, no solo de la velocidad: "
        "pasado el angulo critico el ala entra en perdida aunque vueles rapido.",
        "El empuje vectorial da control a baja velocidad, cuando las superficies "
        "aerodinamicas casi no tienen aire que desviar.",
        "Energia = altura + velocidad. Cambiar una por otra sin perderla es la "
        "base de toda maniobra de combate.",
        "Un giro cerrado multiplica tu peso aparente (factor de carga, en g). "
        "Cuanto mas cierras, mas sufre la estructura y el piloto.",
        "A mayor altitud el aire es menos denso: la velocidad indicada baja "
        "aunque la velocidad verdadera siga subiendo.",
        "La postcombustion gasta combustible muy deprisa. Usala para ganar "
        "energia, no para el crucero.",
    };
    static const int tip_idx = static_cast<int>(
        static_cast<long long>(GetTime() * 1000.0) % (sizeof(TIPS) / sizeof(TIPS[0])));
    {
        const float tw = std::min(540.0f, W * 0.42f);
        const auto lines = ui::wrap(TIPS[tip_idx], 13.0f, tw - 44.0f, 0.3f);
        const float th = 44.0f + 19.0f * static_cast<float>(lines.size());
        const Rectangle tb{x0, 40.0f, tw, th};
        ui::glass(tb, 0.50f, theme::R_PANEL);
        ui::brackets(tb, 12.0f, theme::with_alpha(theme::PHOS, 110));
        ui::text(tb.x + 22.0f, tb.y + 16.0f, "CONSEJO DE VUELO", 9.5f, theme::AMBER,
                 2.6f, ui::Weight::SemiBold);
        float ly = tb.y + 38.0f;
        for (const std::string& ln : lines) {
            ui::text(tb.x + 22.0f, ly, ln.c_str(), 13.0f, theme::BONE, 0.3f);
            ly += 19.0f;
        }
    }

    // --- Barra de progreso --------------------------------------------------
    // Halo ancho y tenue debajo de la linea y un punto luminoso en la cabeza:
    // la barra "emite" luz como el resto de la interfaz, y la cabeza marca
    // exactamente hasta donde llego el trabajo.
    const float bw = x1 - x0;
    const float fx = x0 + static_cast<float>(frac) * bw;
    ui::bar(Rectangle{x0, bar_y, bw, 3.0f}, 1.0, theme::with_alpha(theme::PHOS_LOW, 170),
            theme::with_alpha(theme::PHOS_LOW, 170));
    DrawRectangle(static_cast<int>(x0), static_cast<int>(bar_y) - 3,
                  static_cast<int>(fx - x0), 9, theme::with_alpha(theme::PHOS, 30));
    DrawRectangle(static_cast<int>(x0), static_cast<int>(bar_y),
                  static_cast<int>(fx - x0), 3, theme::PHOS);
    DrawCircleGradient(static_cast<int>(fx), static_cast<int>(bar_y) + 1, 14.0f,
                       theme::with_alpha(theme::PHOS, 110), BLANK);
    DrawCircleV(Vector2{fx, bar_y + 1.5f}, 3.0f, theme::BONE);

    ui::text(x0, bar_y + 14.0f,
             TextFormat("CARGANDO DATOS DE MISION  /  %.0f%%", frac * 100.0),
             13.0f, theme::PHOS_MID, 1.6f, ui::Weight::Medium);
    // Solo la tarea en curso, a la derecha: cinco lineas de historial eran
    // ruido de depuracion para quien solo espera.
    if (!tasks_.empty() && !finished_ && done_ > 0) {
        ui::text_right(x1, bar_y + 14.0f, tasks_[done_ - 1].label.c_str(), 11.0f,
                       theme::AMBER, 1.2f);
    }

    if (finished_ && (static_cast<int>(GetTime() * 2.5) % 2) == 0)
        ui::text_center(W * 0.5f, bar_y - 44.0f,
                        "PULSA UNA TECLA O HAZ CLIC PARA CONTINUAR", 13.0f,
                        theme::PHOS, 2.2f, ui::Weight::SemiBold);

}

// ==========================================================================
namespace {
constexpr int MENU_ITEMS = 6;
const char* MENU_LABEL[MENU_ITEMS] = {
    "CONTINUAR VUELO", "CUBIERTA", "EN VUELO", "MULTIJUGADOR", "AJUSTES", "SALIR"};
const char* MENU_HINT[MENU_ITEMS] = {
    "Retomar la ultima partida guardada o autoguardada.",
    "Arranque en la cubierta del portaaviones.",
    "En vuelo a 2 600 m y 220 m/s, limpio.",
    "Duelo 1 contra 1 por red local.",
    "Meteorologia, mundo, mando, interfaz y audio.",
    "Cerrar el simulador."};
const char* MENU_DESC[MENU_ITEMS][2] = {
    {"Restaura posicion exacta, altitud, combustible, armamento y hora",
     "del ultimo guardado manual (F9 / Pausa) o autoguardado."},
    {"Motores al ralenti, tren fuera, flaps desplegados y freno de",
     "estacionamiento puesto. Para practicar el despegue."},
    {"Configuracion limpia y gas al 65 %. Para ir directo a la fisica",
     "sin gastar dos minutos en despegar."},
    {"Crea una sala o unete a la de otro piloto con su IP.",
     "Los dos equipos en la misma red: un duelo sin bots."},
    {"Todo se puede cambiar tambien en vuelo, sin volver aqui.",
     "Los ajustes escriben directamente en el simulador."},
    {"Se guardan los ajustes y se cierra la ventana.", ""}};
}  // namespace

void Menu::refresh_save() {
    saved = peek_save();
    if (saved.valid) {
        if (sel == START_AIR) sel = CONTINUE_SAVE;
    } else if (sel == CONTINUE_SAVE) {
        sel = START_AIR;
    }
}

void Menu::update(double dt) {
    t_ += dt;
    // El jet gira solo: una vuelta cada catorce segundos.
    const double yaw = 0.45 * t_;
    const double pitch = -16.0 * D2R;
    const double dist = 23.0;
    // Camara en coordenadas de raylib directamente: aqui no hay fisica, no
    // hace falta pasar por NED.
    cam_.position = Vector3{
        static_cast<float>(dist * std::cos(pitch) * std::cos(yaw)),
        static_cast<float>(-dist * std::sin(pitch)),
        static_cast<float>(dist * std::cos(pitch) * std::sin(yaw))};
    cam_.target = Vector3{0.0f, 0.0f, 0.0f};
    cam_.up = Vector3{0.0f, 1.0f, 0.0f};
    cam_.fovy = 34.0f;
    cam_.projection = CAMERA_PERSPECTIVE;
}

void Menu::unload() {
    if (has_tex_) { UnloadRenderTexture(tex_); has_tex_ = false; }
}

// Rectangulo de una opcion. Igual al dibujar y al pulsar.
Rectangle Menu::jet_pill_rect(int idx, int w, int h) const {
    const float fx = static_cast<float>(w) - 360.0f - 56.0f;
    const float fy = 46.0f;
    const float pw = 176.0f;
    return Rectangle{idx == 1 ? (fx + pw + 8.0f) : fx, fy, pw, 32.0f};
}

Rectangle Menu::mode_pill_rect(bool arcade, int w, int h) const {
    const float x = static_cast<float>(std::max(56, w / 22));
    const float top = std::max(114.0f, static_cast<float>(h) * 0.5f - 208.0f);
    const float pw = 190.0f;
    return Rectangle{arcade ? (x + pw + 8.0f) : x, top, pw, 32.0f};
}

Rectangle Menu::item_rect(int i, int w, int h) const {
    const float bw = 388.0f, bh = 46.0f;
    const float x = static_cast<float>(std::max(56, w / 22));
    const float top = std::max(158.0f, static_cast<float>(h) * 0.5f - 164.0f);
    return Rectangle{x, top + static_cast<float>(i) * bh, bw, bh};
}

void Menu::handle_keys() {
    const bool gp = IsGamepadAvailable(0);
    auto step_sel = [&](int dir) {
        sel = wrap(sel + dir, MENU_ITEMS);
        if (!saved.valid && sel == CONTINUE_SAVE) sel = wrap(sel + dir, MENU_ITEMS);
    };
    if (uin::key(KEY_UP) || uin::key(KEY_W)
        || (gp && uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_UP)))
        step_sel(-1);
    if (uin::key(KEY_DOWN) || uin::key(KEY_S)
        || (gp && uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_DOWN)))
        step_sel(1);
    // Selector Realista / Arcade con IZQ/DER, A/D, TAB o LB/RB del mando
    if (uin::key(KEY_LEFT) || uin::key(KEY_A)
        || (gp && uin::pad_pressed(GAMEPAD_BUTTON_LEFT_TRIGGER_1))) {
        if (arcade_mode) { arcade_mode = false; mode_changed = true; }
    }
    if (uin::key(KEY_RIGHT) || uin::key(KEY_D)
        || (gp && uin::pad_pressed(GAMEPAD_BUTTON_RIGHT_TRIGGER_1))) {
        if (!arcade_mode) { arcade_mode = true; mode_changed = true; }
    }
    if (IsKeyPressed(KEY_TAB)) {
        arcade_mode = !arcade_mode;
        mode_changed = true;
    }
    if (IsKeyPressed(KEY_Q)) {
        if (aircraft != 0) { aircraft = 0; aircraft_changed = true; }
    }
    if (IsKeyPressed(KEY_E)) {
        if (aircraft != 1) { aircraft = 1; aircraft_changed = true; }
    }
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)
        || IsKeyPressed(KEY_SPACE)
        || (gp && uin::pad_pressed(GAMEPAD_BUTTON_RIGHT_FACE_DOWN))) {
        if (sel != CONTINUE_SAVE || saved.valid)
            action = static_cast<Action>(sel);
    }
    for (int k = 0; k < MENU_ITEMS; ++k)
        if (IsKeyPressed(KEY_ONE + k) && (k != CONTINUE_SAVE || saved.valid)) {
            sel = k; action = static_cast<Action>(k);
        }

    // Raton: selector de modo + lista de opciones
    const Vector2 m = GetMousePosition();
    const int w = GetScreenWidth(), h = GetScreenHeight();
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        if (CheckCollisionPointRec(m, mode_pill_rect(false, w, h))) {
            if (arcade_mode) { arcade_mode = false; mode_changed = true; }
            return;
        }
        if (CheckCollisionPointRec(m, mode_pill_rect(true, w, h))) {
            if (!arcade_mode) { arcade_mode = true; mode_changed = true; }
            return;
        }
        if (CheckCollisionPointRec(m, jet_pill_rect(0, w, h))) {
            if (aircraft != 0) { aircraft = 0; aircraft_changed = true; }
            return;
        }
        if (CheckCollisionPointRec(m, jet_pill_rect(1, w, h))) {
            if (aircraft != 1) { aircraft = 1; aircraft_changed = true; }
            return;
        }
    }
    for (int i = 0; i < MENU_ITEMS; ++i) {
        if (i == CONTINUE_SAVE && !saved.valid) continue;
        if (!CheckCollisionPointRec(m, item_rect(i, w, h))) continue;
        if (uin::mouse_moved() || IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) sel = i;
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            action = static_cast<Action>(i);
        break;
    }
}

void Menu::draw(const WireMesh& jet, Su57Model& model, int w, int h) {
    // El video se intenta abrir una sola vez: si faltan los fotogramas se
    // vuelve al gradiente de siempre sin reintentar la busqueda cada cuadro.
    if (!g_menu_video_tried) {
        g_menu_video_tried = true;
        g_menu_video[0].open("su57");
        g_menu_video[1].open("f22");
        g_vid_cur = g_vid_prev = (aircraft == 1) ? 1 : 0;
    }
    // Si falta el video del aparato elegido se usa el otro antes que nada.
    int want = (aircraft == 1) ? 1 : 0;
    if (!g_menu_video[want].ready()) want = 1 - want;
    const bool vid = g_menu_video[want].ready();
    if (vid) {
        if (want != g_vid_cur) {
            g_vid_prev = g_vid_cur;
            g_vid_cur = want;
            g_vid_fade = 0.0f;
        }
        // 0.5 s: lo bastante lento para leerse como fundido y lo bastante
        // corto para que el menu no parezca ir con retraso.
        g_vid_fade = std::min(1.0f, g_vid_fade + GetFrameTime() / 0.5f);
        const double now = GetTime();
        if (g_vid_fade < 1.0f) {
            g_menu_video[g_vid_prev].update(now);
            g_menu_video[g_vid_prev].draw(w, h);
        }
        g_menu_video[g_vid_cur].update(now);
        g_menu_video[g_vid_cur].draw(
            w, h, static_cast<unsigned char>(g_vid_fade * 255.0f));
        DrawRectangle(0, 0, w, h, Color{4, 6, 10, 46});
        // Sombra lateral: la lista de opciones vive pegada a la izquierda y
        // el cielo de la foto es claro. El degradado muere antes de llegar al
        // avion para no apagarlo, y una viñeta inferior asienta la barra de
        // estado.
        DrawRectangleGradientH(0, 0, static_cast<int>(w * 0.62f), h,
                               Color{4, 6, 10, 232}, Color{4, 6, 10, 0});
        DrawRectangleGradientV(0, h - 140, w, 140, Color{4, 6, 10, 0},
                               Color{4, 6, 10, 170});
    } else {
        screen_bg(w, h);
    }
    const Vector2 mouse = GetMousePosition();

    // --- Jet, a la derecha ------------------------------------------------
    // En su propia textura con fondo transparente: asi flota sobre el
    // degradado en vez de quedar dentro de un rectangulo negro. Con el video
    // de fondo se omite: el video ya trae su propio Su-57 y dos aviones
    // superpuestos se leerian como un error.
    if (!vid) {
    const float dest_x = static_cast<float>(w) * 0.40f;
    const float dest_w = static_cast<float>(w) - dest_x;
    const int rw = std::max(320, std::min(820, static_cast<int>(dest_w)));
    const int rh = std::max(240, std::min(
        h, static_cast<int>(rw * static_cast<float>(h) / std::max(dest_w, 1.0f))));
    if (!has_tex_ || tex_.texture.width != rw || tex_.texture.height != rh) {
        if (has_tex_) UnloadRenderTexture(tex_);
        tex_ = LoadRenderTexture(rw, rh);
        has_tex_ = true;
    }
    BeginTextureMode(tex_);
    ClearBackground(BLANK);
    BeginMode3D(cam_);
    // BeginMode3D calcula la relacion de aspecto con el tamano de la
    // VENTANA, que aqui no es el del destino, y su plano lejano son 1 000 m.
    rlSetMatrixProjection(MatrixPerspective(
        cam_.fovy * DEG2RAD, static_cast<double>(rw) / rh, 0.5, 500.0));
    if (model.ensure_loaded()) {
        Su57Pose demo{};
        demo.elevator    = 0.25 * std::sin(t_ * 0.9);
        demo.aileron     = 0.30 * std::sin(t_ * 0.6);
        demo.rudder      = 0.25 * std::cos(t_ * 0.7);
        demo.tvc_pitch   = 0.14 * std::sin(t_ * 0.9);
        demo.throttle    = 0.95;
        demo.afterburner = 0.45 + 0.25 * std::sin(t_ * 1.5);
        demo.gear        = 0.0;
        demo.time        = t_;
        TimeOfDay showcase_tod(14.0);
        model.draw_exterior(demo, cam_, showcase_tod, 200.0f, 500.0f);
    } else {
        draw_wire_mesh(jet, Vec3{0.0, 0.0, 0.0}, Quat{});
    }
    EndMode3D();
    EndTextureMode();
    DrawTexturePro(tex_.texture,
                   Rectangle{0.0f, 0.0f, static_cast<float>(rw),
                             -static_cast<float>(rh)},
                   Rectangle{dest_x, 0.0f, dest_w, static_cast<float>(h)},
                   Vector2{0.0f, 0.0f}, 0.0f, WHITE);
    }  // !vid

    // --- Encabezado + selector de aeronave (Su-57 Felon / F-22 Raptor) ----
    const bool is_f22 = (aircraft == 1);
    const float mx = static_cast<float>(std::max(56, w / 22));
    const char* jet_main = is_f22 ? "F-22" : "SU-57";
    const char* jet_sub  = is_f22 ? "RAPTOR" : "FELON";
    ui::text(mx, 46.0f, jet_main, 31.0f, theme::BONE, 3.4f,
             ui::Weight::SemiBold);
    ui::text(mx + ui::width(jet_main, 31.0f, 3.4f, ui::Weight::SemiBold) + 11.0f,
             58.0f, jet_sub, 12.0f, is_f22 ? theme::CYAN_ : theme::PHOS_MID, 3.2f,
             ui::Weight::SemiBold);
    ui::text(mx, 86.0f, "SIMULADOR DE DINAMICA DE VUELO", 10.5f, theme::STEEL,
             2.6f);

    // Selector de caza arriba a la derecha (clic o teclas Q / E)
    for (int j = 0; j < 2; ++j) {
        const Rectangle jr = jet_pill_rect(j, w, h);
        const bool active = (aircraft == j);
        const bool hover = CheckCollisionPointRec(mouse, jr);
        ui::glass(jr, active ? 0.75f : (hover ? 0.45f : 0.25f), 4.0f);
        const Color jc = (j == 1) ? theme::CYAN_ : theme::PHOS;
        ui::outline(jr, active ? jc : theme::HAIRLINE, 4.0f);
        ui::text_center(jr.x + jr.width * 0.5f, jr.y + 9.0f,
                        j == 1 ? "F-22 RAPTOR [E]" : "SU-57 FELON [Q]",
                        10.5f, active ? jc : theme::STEEL, 1.3f,
                        active ? ui::Weight::SemiBold : ui::Weight::Regular);
    }

    // --- Selector de modo de vuelo (Realista vs Arcade) -------------------
    for (int m_idx = 0; m_idx < 2; ++m_idx) {
        const bool is_arc = (m_idx == 1);
        const Rectangle pr = mode_pill_rect(is_arc, w, h);
        const bool active = (arcade_mode == is_arc);
        const bool hover = CheckCollisionPointRec(mouse, pr);
        ui::glass(pr, active ? 0.72f : (hover ? 0.42f : 0.24f), 4.0f);
        const Color ac = is_arc ? theme::AMBER : theme::PHOS;
        ui::outline(pr, active ? ac : theme::HAIRLINE, 4.0f);
        ui::text_center(pr.x + pr.width * 0.5f, pr.y + 9.0f,
                        is_arc ? "MODO ARCADE" : "SIMULACION",
                        10.5f, active ? ac : theme::STEEL, 1.3f,
                        active ? ui::Weight::SemiBold : ui::Weight::Regular);
    }

    // --- Opciones ---------------------------------------------------------
    // Lista vertical pegada al borde izquierdo, como la referencia: el peso
    // visual esta en la palabra activa, no en cuatro cajas compitiendo.
    for (int i = 0; i < MENU_ITEMS; ++i) {
        const Rectangle r = item_rect(i, w, h);
        const bool disabled = (i == CONTINUE_SAVE && !saved.valid);
        const bool act = (i == sel) && !disabled;
        const bool hover = !disabled && CheckCollisionPointRec(mouse, r);
        ui::row_highlight(r, act, hover);
        const Color cl = disabled ? theme::STEEL_DIM
                       : (act ? (i == CONTINUE_SAVE ? theme::PHOS : theme::BONE)
                              : (hover ? theme::BONE : theme::STEEL));
        ui::text(r.x + 18.0f, r.y + 5.0f, MENU_LABEL[i], 21.0f, cl, 1.8f,
                 act ? ui::Weight::SemiBold : ui::Weight::Regular);
        std::string hint_str = MENU_HINT[i];
        if (i == CONTINUE_SAVE) {
            hint_str = saved.valid
                ? std::string(TextFormat("Alt %.0f m / %.0f km/h (M %.2f) / N%.0f E%.0f km",
                                         saved.altitude_m, saved.tas_kmh, saved.mach,
                                         saved.north_km, saved.east_km))
                : "Sin partida guardada todavia.";
        }
        ui::text(r.x + 18.0f, r.y + 29.0f, hint_str.c_str(), 9.0f,
                 act ? theme::STEEL : theme::STEEL_DIM, 0.8f);
        ui::hline(r.x, r.x + r.width, r.y + r.height, theme::HAIRLINE);
    }

    // --- Descripcion de la opcion activa ----------------------------------
    const Rectangle last = item_rect(MENU_ITEMS - 1, w, h);
    float y = last.y + last.height + 26.0f;
    ui::hline(mx, mx + 372.0f, y, theme::HAIRLINE);
    y += 14.0f;
    for (int k = 0; k < 2; ++k) {
        if (!MENU_DESC[sel][k][0]) continue;
        ui::text(mx, y, MENU_DESC[sel][k], 11.0f, theme::STEEL, 0.6f);
        y += 17.0f;
    }

    // --- Ficha compacta, abajo a la derecha -------------------------------
    const float fw = 360.0f;
    const float fx = static_cast<float>(w) - fw - 56.0f;
    const float fy = static_cast<float>(h) - 208.0f;
    ui::glass(Rectangle{fx, fy, fw, 152.0f}, 0.34f, 4.0f);
    ui::text(fx + 18.0f, fy + 13.0f, "FICHA DEL APARATO", 9.0f, theme::PHOS_MID,
             2.2f, ui::Weight::SemiBold);
    ui::hline(fx + 18.0f, fx + fw - 18.0f, fy + 31.0f, theme::HAIRLINE);
    struct Spec { const char* k; std::string v; };
    const Spec specs[4] = {
        {"MASA EN VACIO", is_f22 ? std::string("19700 kg") : fmt("%.0f kg", CFG.empty_mass)},
        {"EMPUJE CON P.C.", is_f22 ? std::string("312 kN (2D)") : fmt("%.0f kN (3D)", CFG.thrust_ab * CFG.engines / 1000.0)},
        {"ENVERGADURA", is_f22 ? std::string("13.6 m") : fmt("%.1f m", CFG.span)},
        {"LIMITE ESTRUCTURAL", std::string("+9 / -3 g")}};
    float sy = fy + 42.0f;
    for (const Spec& s : specs) {
        ui::text(fx + 18.0f, sy + 1.0f, s.k, 9.5f, theme::STEEL, 1.2f);
        ui::text_right(fx + fw - 18.0f, sy - 2.0f, s.v.c_str(), 12.5f,
                       theme::PHOS, 0.6f, ui::Weight::Medium);
        sy += 25.0f;
    }

    // --- Pie --------------------------------------------------------------
    ui::hline(mx, static_cast<float>(w) - 56.0f,
              static_cast<float>(h) - 52.0f, theme::HAIRLINE);
    {
        const bool gp = IsGamepadAvailable(0);
        const std::vector<ui::Hint> hs = gp
            ? std::vector<ui::Hint>{{{"DPAD"}, "MOVER"}, {{"LB", "RB"}, "MODO"}, {{"A"}, "ELEGIR"}}
            : std::vector<ui::Hint>{{{"UP", "DOWN"}, "MOVER"}, {{"LEFT", "RIGHT"}, "MODO"},
                                    {{"ENTER"}, "ELEGIR"}};
        ui::hint_bar(mx, static_cast<float>(h) - 46.0f, hs, gp);
    }
    ui::text_right(static_cast<float>(w) - 56.0f,
                   static_cast<float>(h) - 38.0f,
                   (aircraft == 1 ? "v0.7   /   CABINA F-22   /   240 HZ"
                                   : "v0.7   /   CABINA SU-57   /   240 HZ"), 9.5f,
                   theme::STEEL, 1.6f);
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
    sim.ibl_reflections = c.ibl_reflections;
    sim.flight_fx = c.flight_fx;
    sim.aa = c.aa;
    sim.gamepad_enabled = c.gamepad_enabled;
    sim.gamepad_invert_pitch = c.gamepad_invert_pitch;
    sim.gamepad_sensitivity = c.gamepad_sensitivity;
    sim.gamepad_deadzone = c.gamepad_deadzone;
    sim.terrain_mesh.color_levels = c.texture_bits;
    sim.terrain_mesh.forest = c.forest;
    sim.fx.clouds.enabled = c.clouds;
    sim.rebuild_world(c.world_seed, c.world_preset);

    sim.units = ALL_UNITS[((c.units % 3) + 3) % 3];
    sim.env.set_weather(c.weather);
    sim.tod.hour = c.hour;
    sim.dyn.g_tolerance = c.g_tolerance;
    sim.set_arcade_mode(c.arcade_mode);
    sim.model_su57.set_aircraft(c.aircraft);
    sim.weapons.set_ai_difficulty(c.ai_difficulty);

    sim.hud.show_panel = c.hud_panel;
    sim.panel_alpha = c.panel_alpha;
    sim.hud.font_scale = c.font_scale;
    sim.cam.fov = c.fov;
    sim.cam.eye_offset.x = FlightCamera::EYE_X_BASE + c.cockpit_shift;
    sim.show_radar = c.show_radar;
    sim.show_forces = c.show_forces;
    sim.show_trail = c.show_trail;
    sim.cam.fov_effect = c.fov_effect;
    sim.sound.master = c.volume_master;
    sim.sound.engine_volume = c.volume_engine;
    sim.sound.voice_volume = c.volume_voice;
    sim.sound.muted = c.muted;
    sim.sound.set_voice_language(c.voice_language);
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
            static const R T[] = {{1280, 720}, {1366, 768}, {1440, 900},
                                  {1600, 900}, {1920, 1080}, {2560, 1440},
                                  {3840, 2160}};
            // Solo las que caben en el monitor: una ventana mayor que la
            // pantalla era justo la "ventana cortada".
            const int mon = GetCurrentMonitor();
            const int mw = GetMonitorWidth(mon), mh = GetMonitorHeight(mon);
            std::vector<R> ok;
            for (const R& r : T)
                if (r.w <= mw && r.h <= mh) ok.push_back(r);
            if (ok.empty()) ok.push_back(R{1280, 720});
            const int n = static_cast<int>(ok.size());
            int i = 0;
            for (int k = 1; k < n; ++k)
                if (std::abs(ok[k].w - c.width) < std::abs(ok[i].w - c.width)) i = k;
            const R r = ok[wrap(i + d, n)];
            c.width = r.w; c.height = r.h;
            // Se aplica en vivo. El vigilante de pantalla lo hace en dos
            // tiempos para que raylib recalcule su viewport y el raton siga
            // apuntando donde se ve (ver app/display.hpp). En pantalla
            // completa solo se guarda: manda la resolucion del monitor.
            if (!IsWindowFullscreen()) display::watcher().request(r.w, r.h);
            w();
        },
        "Se aplica al momento. Solo salen las que caben en tu monitor."});

    rows_.push_back({
        "PANTALLA COMPLETA",
        [&c] { return std::string(c.fullscreen ? "SI" : "NO"); },
        [&c, w](int) {
            c.fullscreen = !c.fullscreen;
            ToggleFullscreen();
            // Al volver a ventana se recupera el tamano elegido; al entrar o
            // salir, raylib necesita un evento de tamano para reajustar.
            if (!c.fullscreen) display::watcher().request(c.width, c.height);
            else display::watcher().request_fix();
            w();
        },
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
        [&c, w](int) {
            c.vsync = !c.vsync;
            // Vsync = limitar a la frecuencia real del monitor (ver main.cpp).
            if (c.vsync) {
                const int hz = GetMonitorRefreshRate(GetCurrentMonitor());
                SetTargetFPS(hz > 1 ? hz : 60);
            } else {
                SetTargetFPS(c.fps_limit);
            }
            w();
        },
        "Evita el desgarro de imagen. Se aplica al momento."});

    rows_.push_back({
        "SUAVIZADO DE VENTANA (MSAA)",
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
        "TEATRO / PREAJUSTE",
        [&c] { return std::string(world_preset_name(c.world_preset)); },
        [&c, w](int d) {
            c.world_preset = wrap(c.world_preset + d, 4);
            w();
        },
        "Cambia el tipo de mundo: Cordillera (volcanes 6800m), Himalaya (8000m), Canon Rojo (Colorado) o Archipielago. Se sincroniza en multijugador."});

    rows_.push_back({
        "SEMILLA DEL MUNDO",
        [&c] { return fmt("#%u", c.world_seed); },
        [&c, w](int d) {
            const int step = (d >= 0) ? 101 : -101;
            int next = static_cast<int>(c.world_seed) + step;
            if (next < 100) next = 9999;
            if (next > 9999) next = 100;
            c.world_seed = static_cast<unsigned int>(next);
            w();
        },
        "Genera un mundo distinto o conserva tu semilla favorita (se guarda automaticamente y se comparte con el invitado en multijugador)."});
    rows_.push_back({
        "DISTANCIA DE VISION",
        [&s] { return fmt("%.0f km", s.terrain_mesh.view_distance() / 1000.0); },
        [&c, w](int d) {
            c.terrain_rings = static_cast<int>(clampd(
                c.terrain_rings + d, TerrainMesh::LEVELS_MIN,
                TerrainMesh::LEVELS_MAX));
            w();
        },
        "Cada paso duplica la distancia de carga. El quadtree reparte el detalle."});

    rows_.push_back({
        "DETALLE CERCANO",
        [&c] { return fmt("%.0f m por celda", c.terrain_cell); },
        [&c, w](int d) {
            static const double T[5] = {14.0, 18.0, 24.0, 36.0, 56.0};
            c.terrain_cell = T[wrap(nearest(T, c.terrain_cell) + d, 5)];
            w();
        },
        "Nodo mas pequeno del arbol: mas detalle cerca, mas nodos que generar."});

    rows_.push_back({
        "VEGETACION",
        [&c] { return std::string(c.forest ? "PINOS" : "SIN ARBOLES"); },
        [&c, w](int) { c.forest = !c.forest; w(); },
        "Vegetacion procedural: arboles, arbustos y cesped por bioma."});

    rows_.push_back({
        "SOMBREADO",
        [&c] { return std::string(c.shading ? "ACTIVO" : "PLANO"); },
        [&c, w](int) { c.shading = !c.shading; w(); },
        "Luz difusa del sol sobre el relieve."});

    rows_.push_back({
        "OCLUSION AMBIENTAL",
        [&c] { return std::string(c.ambient_occlusion ? "ACTIVA" : "APAGADA"); },
        [&c, w](int) { c.ambient_occlusion = !c.ambient_occlusion; w(); },
        "Sombras suaves en valles, grietas, bajos del caza y cabina."});

    rows_.push_back({
        "REFLEJOS IBL",
        [&c] { return std::string(c.ibl_reflections ? "ACTIVOS" : "APAGADOS"); },
        [&c, w](int) { c.ibl_reflections = !c.ibl_reflections; w(); },
        "Reflejo del cielo sobre la cupula dorada ITO y el titanio."});

    rows_.push_back({
        "EFECTOS DE VUELO",
        [&c] { return std::string(c.flight_fx ? "ACTIVOS" : "APAGADOS"); },
        [&c, w](int) { c.flight_fx = !c.flight_fx; w(); },
        "Estelas de vortice en altos G y cono de vapor transonico Mach 1."});

    rows_.push_back({
        "ANTIALIASING FXAA",
        [&c] { return std::string(c.aa ? "ACTIVO" : "APAGADO"); },
        [&c, w](int) { c.aa = !c.aa; w(); },
        "FXAA de calidad + nitidez leve sobre la escena. Recomendado en ACTIVO."});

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

    groups_.push_back({"MANDO", static_cast<int>(rows_.size()), 0});
    rows_.push_back({
        "DISPOSITIVO DETECTADO",
        [] {
            for (int i = 0; i < 4; ++i)
                if (IsGamepadAvailable(i)) {
                    const char* nm = GetGamepadName(i);
                    return std::string(nm && nm[0] ? nm : "GAMEPAD CONECTADO");
                }
            return std::string("NO CONECTADO");
        },
        [](int) {},
        "Mando Xbox / GameSir G7 HE: Stick izq alabeo/cabeceo, RT gas/AB, LT freno, LB/RB timon, A canon, X misil, Y camara, B AB."});

    rows_.push_back({
        "USAR MANDO",
        [&c] { return std::string(c.gamepad_enabled ? "ACTIVO" : "APAGADO"); },
        [&c, w](int) { c.gamepad_enabled = !c.gamepad_enabled; w(); },
        "Activa el control analogico por gamepad (Hall Effect compatible)."});

    rows_.push_back({
        "INVERTIR CABECEO",
        [&c] { return std::string(c.gamepad_invert_pitch ? "SI (AVION)" : "NO (ARCADE)"); },
        [&c, w](int) { c.gamepad_invert_pitch = !c.gamepad_invert_pitch; w(); },
        "En un avion real, tirar del stick hacia atras sube el morro."});

    rows_.push_back({
        "SENSIBILIDAD MANDO",
        [&c] { return fmt("%.2f x", c.gamepad_sensitivity); },
        [&c, w](int d) {
            static const double T[7] = {0.5, 0.7, 0.85, 1.0, 1.2, 1.4, 1.6};
            c.gamepad_sensitivity = T[wrap(nearest(T, c.gamepad_sensitivity) + d, 7)];
            w();
        },
        "Ganancia de los sticks analogicos con curva exponencial suave."});

    rows_.push_back({
        "ZONA MUERTA (HALL)",
        [&c] { return fmt("%.0f %%", c.gamepad_deadzone * 100.0); },
        [&c, w](int d) {
            static const double T[6] = {0.02, 0.04, 0.06, 0.08, 0.12, 0.16};
            c.gamepad_deadzone = T[wrap(nearest(T, c.gamepad_deadzone) + d, 6)];
            w();
        },
        "6% recomendado para sticks Hall Effect (GameSir G7 HE). Sube si hay deriva."});

    groups_.push_back({"INTERFAZ", static_cast<int>(rows_.size()), 0});
    rows_.push_back({
        "PANEL LATERAL",
        [&c] { return std::string(c.hud_panel ? "VISIBLE" : "OCULTO"); },
        [&c, w](int) { c.hud_panel = !c.hud_panel; w(); },
        "Panel de datos a la izquierda. En vuelo se enciende y se apaga con TAB."});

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
        "CAMPO DE VISION (FOV)",
        [&c] { return fmt("%.0f grados", c.fov); },
        [&c, w](int d) {
            c.fov = clampd(c.fov + d * 5.0, 40.0, 110.0);
            w();
        },
        "Cuanto abre la camara. Mas grados = ves mas, pero todo se aleja."});

    rows_.push_back({
        "CABINA ADELANTE / ATRAS",
        [&c] { return fmt("%+.2f m", c.cockpit_shift); },
        [&c, w](int d) {
            c.cockpit_shift = clampd(c.cockpit_shift + d * 0.05, -0.8, 0.8);
            w();
        },
        "Mueve el ojo del piloto. Negativo = mas atras (cabina mas lejos)."});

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

    groups_.push_back({"AUDIO", static_cast<int>(rows_.size()), 0});
    rows_.push_back({
        "VOLUMEN GENERAL",
        [&c] { return fmt("%.0f %%", c.volume_master * 100.0); },
        [&c, w](int d) {
            static const double T[5] = {0.0, 0.25, 0.50, 0.75, 1.0};
            c.volume_master = T[wrap(nearest(T, c.volume_master) + d, 5)];
            w();
        },
        "El motor y la voz se mezclan despues: aqui solo se escala la suma."});

    rows_.push_back({
        "VOLUMEN DEL MOTOR",
        [&c] { return fmt("%.0f %%", c.volume_engine * 100.0); },
        [&c, w](int d) {
            static const double T[5] = {0.0, 0.25, 0.50, 0.75, 1.0};
            c.volume_engine = T[wrap(nearest(T, c.volume_engine) + d, 5)];
            w();
        },
        "Nucleo de turbina. En cabina se filtra, no se apaga."});

    rows_.push_back({
        "VOLUMEN DE VOCES",
        [&c] { return fmt("%.0f %%", c.volume_voice * 100.0); },
        [&c, w](int d) {
            static const double T[5] = {0.0, 0.25, 0.50, 0.75, 1.0};
            c.volume_voice = T[wrap(nearest(T, c.volume_voice) + d, 5)];
            w();
        },
        "Avisos de Rita. Mientras habla, el motor baja 6 dB."});

    rows_.push_back({
        "VOZ DE AVISOS",
        [&c] {
            static const char* N[3] = {"RUSO", "INGLES", "SIN VOZ"};
            return std::string(N[((c.voice_language % 3) + 3) % 3]);
        },
        [&c, w](int d) {
            c.voice_language = wrap(c.voice_language + d, 3);
            w();
        },
        "RI-65 simulado: ruso original, version en ingles o muda."});

    rows_.push_back({
        "SILENCIO",
        [&c] { return std::string(c.muted ? "SI" : "NO"); },
        [&c, w](int) { c.muted = !c.muted; w(); },
        "Corta la salida sin cerrar el dispositivo: volver es instantaneo."});

    groups_.push_back({"PILOTO", static_cast<int>(rows_.size()), 0});
    rows_.push_back({
        "AERONAVE",
        [&c] { return std::string(c.aircraft == 1 ? "F-22 RAPTOR" : "SU-57 FELON"); },
        [&c, w](int) { c.aircraft = (c.aircraft == 1) ? 0 : 1; w(); },
        "Cambia al instante entre el Su-57 Felon (toberas 3D) y el F-22 Raptor (toberas 2D Have Glass V)."});

    rows_.push_back({
        "MODO DE VUELO",
        [&c] { return std::string(c.arcade_mode ? "ARCADE" : "REALISTA"); },
        [&c, w](int) { c.arcade_mode = !c.arcade_mode; w(); },
        "Realista: fisica fiel 6-DOF con limites estructurales. Arcade: mas agilidad, empuje x1.45, 80 misiles autorecargables y sin roturas en aire."});

    rows_.push_back({
        "DIFICULTAD IA",
        [&c] {
            static const char* const N[4] = {"CADETE", "PILOTO", "VETERANO", "AS"};
            return std::string(N[wrap(c.ai_difficulty, 4)]);
        },
        [&c, w](int d) {
            c.ai_difficulty = wrap(c.ai_difficulty + d, 4);
            w();
        },
        "Controla la agresividad, maniobras de dogfight (yo-yo, tijeras, ruptura), punteria y disciplina de bengalas de los bandidos."});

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
constexpr int SET_ROW_H = 50;
constexpr int SET_GAP = 4;
constexpr int SET_W = 860;
constexpr int SET_TOP = 200;
constexpr int LIST_W = 500;
constexpr int INFO_W = SET_W - LIST_W - 20;
constexpr int INFO_X = LIST_W + 20;
constexpr int TAB_Y = 108;
constexpr int TAB_H = 48;

Rectangle tab_rect(int i, int n, int w) {
    const float x = static_cast<float>(w / 2 - SET_W / 2);
    const float tw = static_cast<float>(SET_W) / std::max(n, 1);
    return Rectangle{x + i * tw, static_cast<float>(TAB_Y), tw,
                     static_cast<float>(TAB_H)};
}
}  // namespace

// Solo se dibujan y se navegan las filas del grupo activo: la lista deja de
// ser un rollo continuo y cabe entera de un vistazo.
Rectangle Settings::row_rect(int i, int w) const {
    const Group& g = groups_[tab_];
    const int k = i - g.first;
    const int x = w / 2 - SET_W / 2 + 1;
    const int y = SET_TOP + k * (SET_ROW_H + SET_GAP) - scroll_;
    return Rectangle{static_cast<float>(x), static_cast<float>(y),
                     static_cast<float>(LIST_W), static_cast<float>(SET_ROW_H)};
}

void Settings::handle_keys() {
    const int ng = static_cast<int>(groups_.size());
    // TAB cambia de seccion; el cursor se queda en la primera fila de la
    // nueva, para no arrastrar un foco que ya no pertenece a lo que se ve.
    if (IsKeyPressed(KEY_TAB) || IsKeyPressed(KEY_E)
        || (IsGamepadAvailable(0) && uin::pad_pressed(GAMEPAD_BUTTON_RIGHT_TRIGGER_1))) {
        tab_ = wrap(tab_ + 1, ng);
        sel = groups_[tab_].first;
        scroll_ = 0;
    }
    if (IsKeyPressed(KEY_Q)
        || (IsGamepadAvailable(0) && uin::pad_pressed(GAMEPAD_BUTTON_LEFT_TRIGGER_1))) {
        tab_ = wrap(tab_ - 1, ng);
        sel = groups_[tab_].first;
        scroll_ = 0;
    }
    const Group& g = groups_[tab_];
    if (uin::key(KEY_UP) || uin::key(KEY_W)
        || (IsGamepadAvailable(0) && uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_UP)))
        sel = (sel <= g.first) ? g.last : sel - 1;
    if (uin::key(KEY_DOWN) || uin::key(KEY_S)
        || (IsGamepadAvailable(0) && uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_DOWN)))
        sel = (sel >= g.last) ? g.first : sel + 1;
    if (IsGamepadAvailable(0) && uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_LEFT))
        rows_[sel].cycle(-1);
    if (IsGamepadAvailable(0) && (uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_RIGHT)
        || uin::pad_pressed(GAMEPAD_BUTTON_RIGHT_FACE_DOWN)))
        rows_[sel].cycle(1);
    if (IsGamepadAvailable(0) && uin::pad_pressed(GAMEPAD_BUTTON_RIGHT_FACE_RIGHT))
        close = true;
    if (uin::key(KEY_RIGHT) || uin::key(KEY_D)
        || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER))
        rows_[sel].cycle(+1);
    if (uin::key(KEY_LEFT) || uin::key(KEY_A)) rows_[sel].cycle(-1);
    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) close = true;

    // --- Raton ------------------------------------------------------------
    const int w = GetScreenWidth();
    const Vector2 m = GetMousePosition();
    for (int t = 0; t < ng; ++t) {
        if (!CheckCollisionPointRec(m, tab_rect(t, ng, w))) continue;
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            tab_ = t;
            sel = groups_[t].first;
            scroll_ = 0;
        }
        break;
    }
    for (int i = g.first; i <= g.last; ++i) {
        if (!CheckCollisionPointRec(m, row_rect(i, w))) continue;
        // El foco sigue al raton SOLO si se mueve o se pulsa: un raton
        // quieto encima de una fila no debe deshacer lo que hace el teclado.
        if (uin::mouse_moved() || IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) sel = i;
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) rows_[i].cycle(+1);
        if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) rows_[i].cycle(-1);
        break;
    }
}

void Settings::draw(int w, int h) const {
    // En vuelo, el mundo se ve detras y solo se oscurece lo justo; desde el
    // menu no hay nada detras, asi que se pinta el mismo fondo que las demas
    // pantallas de aplicacion.
    if (sim_.settings_in_flight)
        DrawRectangle(0, 0, w, h, theme::rgb(4, 6, 10, 208));
    else
        screen_bg(w, h);

    const int ng = static_cast<int>(groups_.size());
    const float x = static_cast<float>(w / 2 - SET_W / 2);

    // --- Cabecera ---------------------------------------------------------
    ui::text(x, 38.0f, "AJUSTES", 30.0f, theme::BONE, 3.0f,
             ui::Weight::SemiBold);
    ui::text(x, 74.0f, "SE GUARDAN SOLOS EN TU CARPETA DE USUARIO", 10.0f,
             theme::STEEL_DIM, 1.8f);
    ui::hint_bar_right(x + SET_W, 38.0f,
                       {{{IsGamepadAvailable(0) ? "B" : "ESC"}, "VOLVER"}},
                       IsGamepadAvailable(0));

    // --- Pestanas ---------------------------------------------------------
    ui::glass(Rectangle{x, static_cast<float>(TAB_Y), static_cast<float>(SET_W),
                        static_cast<float>(TAB_H)},
              0.55f, 4.0f);
    for (int t = 0; t < ng; ++t) {
        const Rectangle r = tab_rect(t, ng, w);
        const bool act = (t == tab_);
        const Color c = act ? theme::AMBER : theme::STEEL;
        ui::text_center(r.x + r.width * 0.5f, r.y + 15.0f, groups_[t].title,
                        11.0f, c, 1.8f,
                        act ? ui::Weight::SemiBold : ui::Weight::Regular);
        if (act)
            DrawRectangle(static_cast<int>(r.x) + 12,
                          static_cast<int>(r.y + r.height) - 3,
                          static_cast<int>(r.width) - 24, 2, theme::AMBER);
    }
    ui::hline(x, x + SET_W, TAB_Y + TAB_H + 0.5f, theme::HAIRLINE);

    const Group& g = groups_[tab_];
    const int nrows = g.last - g.first + 1;
    const float list_h = nrows * (SET_ROW_H + SET_GAP) + 20.0f;
    const Rectangle list{x, SET_TOP - 12.0f - scroll_,
                         static_cast<float>(LIST_W), list_h};
    ui::glass(list, 0.52f, 4.0f);
    const Rectangle info{x + INFO_X, SET_TOP - 12.0f - scroll_,
                         static_cast<float>(INFO_W), list_h};
    ui::glass(info, 0.40f, 4.0f);
    DrawRectangle(static_cast<int>(info.x), static_cast<int>(info.y) + 10, 2,
                  static_cast<int>(info.height) - 20,
                  theme::with_alpha(theme::AMBER, 170));

    // --- Filas ------------------------------------------------------------
    const Vector2 m = GetMousePosition();
    for (int i = g.first; i <= g.last; ++i) {
        const Rectangle r = row_rect(i, w);
        const bool act = (i == sel);
        const bool hover = CheckCollisionPointRec(m, r);
        ui::row_highlight(r, act, hover);
        ui::text(r.x + 20.0f, r.y + 12.0f, rows_[i].label, 14.5f,
                 act ? theme::BONE : theme::STEEL, 0.8f);
        const std::string v = rows_[i].value();
        const float vr = r.x + r.width - 20.0f;
        const float vcy = r.y + r.height * 0.5f - 3.0f;
        bool on = false;
        if (bool_state(v, on)) {
            // Interruptor: la lectura de un golpe, sin leer la palabra.
            const float tw = 38.0f, th = 18.0f;
            const Rectangle tr{vr - tw, vcy - th * 0.5f, tw, th};
            const Color accent = act ? theme::AMBER : theme::PHOS_MID;
            DrawRectangleRounded(tr, 1.0f, 12,
                                 on ? theme::with_alpha(accent, 70)
                                    : Color{255, 255, 255, 14});
            DrawRectangleRoundedLines(tr, 1.0f, 12, 1.0f,
                                      on ? accent : theme::HAIRLINE_HI);
            const float kx = on ? tr.x + tw - th * 0.5f : tr.x + th * 0.5f;
            DrawCircleV(Vector2{kx, vcy}, th * 0.5f - 3.5f,
                        on ? accent : theme::STEEL_DIM);
        } else {
            // Chip con el valor. Las flechas solo aparecen en la fila activa:
            // avisan de que izquierda/derecha cambian el valor.
            const float cw = ui::width(v.c_str(), 14.0f, 0.6f, ui::Weight::Medium) + 28.0f;
            const Rectangle chip{vr - cw, vcy - 14.0f, cw, 28.0f};
            const Color accent = act ? theme::AMBER : theme::PHOS_MID;
            DrawRectangleRounded(chip, 0.25f, 8, Color{255, 255, 255, 10});
            DrawRectangleRoundedLines(chip, 0.25f, 8, 1.0f,
                                      act ? theme::with_alpha(accent, 190)
                                          : theme::HAIRLINE);
            ui::text_center(chip.x + cw * 0.5f, chip.y + 5.0f, v.c_str(), 14.0f,
                            accent, 0.6f, ui::Weight::Medium);
            if (act) {
                for (int sdir : {-1, 1}) {
                    const float ax = sdir < 0 ? chip.x - 12.0f : chip.x + cw + 12.0f;
                    DrawLineEx(Vector2{ax + sdir * -3.0f, vcy - 5.0f},
                               Vector2{ax + sdir * 3.0f, vcy}, 1.5f, accent);
                    DrawLineEx(Vector2{ax + sdir * 3.0f, vcy},
                               Vector2{ax + sdir * -3.0f, vcy + 5.0f}, 1.5f, accent);
                }
            }
        }
        ui::hline(r.x + 20.0f, r.x + r.width - 20.0f, r.y + r.height,
                  theme::HAIRLINE);
    }

    // --- Panel de explicacion ---------------------------------------------
    float iy = info.y + 18.0f;
    ui::text(info.x + 20.0f, iy, g.title, 9.0f, theme::AMBER, 2.0f,
             ui::Weight::SemiBold);
    iy += 26.0f;
    ui::text(info.x + 20.0f, iy, rows_[sel].label, 15.5f, theme::BONE, 0.8f,
             ui::Weight::Medium);
    iy += 30.0f;
    ui::hline(info.x + 20.0f, info.x + info.width - 20.0f, iy, theme::HAIRLINE);
    iy += 14.0f;
    for (const std::string& line :
         ui::wrap(rows_[sel].help, 11.0f, info.width - 40.0f, 0.4f)) {
        ui::text(info.x + 20.0f, iy, line.c_str(), 11.0f, theme::STEEL, 0.4f);
        iy += 17.0f;
    }
    ui::text(info.x + 20.0f, info.y + info.height - 28.0f,
             "ENTER / CLIC PARA CAMBIAR", 9.0f, theme::STEEL_DIM, 1.4f,
             ui::Weight::SemiBold);

    // --- Pie fijo ---------------------------------------------------------
    const float fy = static_cast<float>(h) - 54.0f;
    ui::hline(x, x + SET_W, fy, theme::HAIRLINE);
    {
        const bool gp = IsGamepadAvailable(0);
        const std::vector<ui::Hint> hs = gp
            ? std::vector<ui::Hint>{{{"LB", "RB"}, "SECCION"}, {{"DPAD"}, "MOVER"},
                                    {{"DPADH"}, "CAMBIAR"}, {{"B"}, "VOLVER"}}
            : std::vector<ui::Hint>{{{"TAB"}, "SECCION"}, {{"UP", "DOWN"}, "MOVER"},
                                    {{"LEFT", "RIGHT"}, "CAMBIAR"}, {{"ESC"}, "VOLVER"}};
        ui::hint_bar_center(static_cast<float>(w) * 0.5f, fy + 10.0f, hs, gp);
    }
}

// ==========================================================================
// Menu de pausa en vuelo (ESC / Start).
namespace {
constexpr int PAUSE_ITEMS = 6;
const char* PAUSE_LABEL[PAUSE_ITEMS] = {
    "CONTINUAR VUELO",
    "GUARDAR PARTIDA",
    "AJUSTES",
    "REINICIAR VUELO",
    "MENU PRINCIPAL",
    "SALIR DEL SIMULADOR"
};
const char* PAUSE_HINT[PAUSE_ITEMS] = {
    "Volver inmediatamente a la cabina (ESC).",
    "Guardar posicion, altitud, combustible y armas actuales.",
    "Cambiar graficos, clima, mando o sonido en vivo.",
    "Reiniciar en vuelo limpio desde cero.",
    "Autoguarda la partida actual y regresa al inicio.",
    "Autoguarda y cierra el simulador."
};
}  // namespace

Rectangle PauseMenu::item_rect(int i, int w, int h) const {
    const float bw = 380.0f, bh = 46.0f;
    const float cx = static_cast<float>(w) * 0.5f;
    const float top = static_cast<float>(h) * 0.5f - 134.0f;
    return Rectangle{cx - bw * 0.5f, top + static_cast<float>(i) * bh, bw, bh};
}

void PauseMenu::update(double dt) {
    if (status_t > 0.0) status_t = std::max(0.0, status_t - dt);
}

void PauseMenu::handle_keys() {
    const bool gp = IsGamepadAvailable(0);
    if (IsKeyPressed(KEY_ESCAPE)
        || (gp && (uin::pad_pressed(GAMEPAD_BUTTON_RIGHT_FACE_RIGHT)
                   || uin::pad_pressed(GAMEPAD_BUTTON_MIDDLE_RIGHT)))) {
        action = RESUME;
        return;
    }
    if (uin::key(KEY_UP) || uin::key(KEY_W)
        || (gp && uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_UP)))
        sel = wrap(sel - 1, PAUSE_ITEMS);
    if (uin::key(KEY_DOWN) || uin::key(KEY_S)
        || (gp && uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_DOWN)))
        sel = wrap(sel + 1, PAUSE_ITEMS);
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)
        || IsKeyPressed(KEY_SPACE)
        || (gp && uin::pad_pressed(GAMEPAD_BUTTON_RIGHT_FACE_DOWN))) {
        action = static_cast<Action>(sel);
        return;
    }
    const Vector2 m = GetMousePosition();
    const int w = GetScreenWidth(), h = GetScreenHeight();
    for (int i = 0; i < PAUSE_ITEMS; ++i) {
        if (!CheckCollisionPointRec(m, item_rect(i, w, h))) continue;
        if (uin::mouse_moved() || IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) sel = i;
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            action = static_cast<Action>(i);
        break;
    }
}

void PauseMenu::draw(const Simulator& sim, int w, int h) const {
    DrawRectangle(0, 0, w, h, theme::with_alpha(theme::VOID_, 178));
    const float cx = static_cast<float>(w) * 0.5f;
    const float cy = static_cast<float>(h) * 0.5f;
    const Rectangle card{cx - 224.0f, cy - 216.0f, 448.0f, 434.0f};
    ui::glass(card, 0.90f, 6.0f);
    ui::brackets(card, 14.0f, theme::with_alpha(theme::PHOS, 130));

    ui::text_center(cx, card.y + 18.0f, "VUELO EN PAUSA", 22.0f, theme::BONE,
                    2.6f, ui::Weight::SemiBold);
    const std::string loc = TextFormat("ALT %.0f M  /  %.0f KM/H (M %.2f)  /  N%.1f E%.1f KM",
                                       sim.dyn.tel.altitude, sim.dyn.tel.tas * 3.6,
                                       sim.dyn.tel.mach,
                                       sim.dyn.pos.x / 1000.0, sim.dyn.pos.y / 1000.0);
    ui::text_center(cx, card.y + 49.0f, loc.c_str(), 10.0f, theme::PHOS_MID, 1.0f);
    ui::hline(card.x + 24.0f, card.x + card.width - 24.0f, card.y + 70.0f,
              theme::HAIRLINE);

    const Vector2 mouse = GetMousePosition();
    for (int i = 0; i < PAUSE_ITEMS; ++i) {
        const Rectangle r = item_rect(i, w, h);
        const bool act = (i == sel);
        const bool hover = CheckCollisionPointRec(mouse, r);
        ui::row_highlight(r, act, hover);
        const Color col = (i == QUIT_APP && act) ? theme::RED_
                        : (act ? theme::BONE : (hover ? theme::BONE : theme::STEEL));
        ui::text(r.x + 18.0f, r.y + 6.0f, PAUSE_LABEL[i], 17.0f, col, 1.6f,
                 act ? ui::Weight::SemiBold : ui::Weight::Regular);
        ui::text(r.x + 18.0f, r.y + 27.0f, PAUSE_HINT[i], 9.0f,
                 act ? theme::STEEL : theme::STEEL_DIM, 0.7f);
        ui::hline(r.x, r.x + r.width, r.y + r.height, theme::HAIRLINE);
    }

    if (status_t > 0.0) {
        ui::text_center(cx, card.y + card.height - 44.0f, status_msg.c_str(),
                        11.5f, theme::PHOS, 1.6f, ui::Weight::SemiBold);
    } else {
        const bool gp = IsGamepadAvailable(0);
        ui::hint_bar_center(cx, card.y + card.height - 50.0f,
                            {{{gp ? "B" : "ESC"}, "CONTINUAR"}, {{"F9"}, "GUARDADO RAPIDO"}},
                            gp);
    }
}

// ==========================================================================
// Multijugador: dos pestanas (CREAR SALA / UNIRSE) y de ahi al vuelo.
//
// El lobby no simula nada: abre un socket UDP y ensena su estado real. Lo que
// se ve -- "esperando rival", la IP propia, las salas, los jugadores -- sale
// de la sesion de red, no de un temporizador decorativo.
// Todo se calcula a partir del tamano de la ventana, y el dibujo y el raton
// usan los mismos rectangulos (`layout`), asi lo que se ve es lo que responde.
namespace {

constexpr float MP_TAB_Y = 132.0f;
constexpr float MP_TAB_H = 40.0f;
constexpr float CONTENT_TOP = 188.0f;
constexpr float CARD_PITCH = 56.0f;
constexpr float FORM_PITCH = 40.0f;

Color mode_color(NetMode m) {
    return m == NetMode::COOP ? theme::PHOS : (m == NetMode::VERSUS ? theme::RED_ : theme::AMBER);
}

// Casillas de jugador: llena = ocupada.
void player_pips(float right, float cy, int n, int max_n, Color c) {
    for (int i = max_n - 1; i >= 0; --i) {
        const float x = right - 8.0f - static_cast<float>(max_n - 1 - i) * 18.0f;
        if (i < n) DrawCircleV({x, cy}, 6.0f, c);
        else DrawCircleLines(static_cast<int>(x), static_cast<int>(cy), 6.0f,
                             theme::with_alpha(theme::STEEL_DIM, 200));
    }
}

#if defined(__APPLE__)
// El cortafuegos de macOS con "bloquear todas las conexiones entrantes" tira
// el UDP que llega sin haberlo pedido: justo lo que pasa cuando el OTRO crea
// la sala. Se lee una vez al abrir el lobby para avisar con la causa real en
// vez de dejar al jugador con un "buscando" eterno.
bool macos_bloquea_todo() {
    FILE* f = popen("/usr/libexec/ApplicationFirewall/socketfilterfw --getblockall 2>/dev/null", "r");
    if (f == nullptr) return false;
    char buf[256];
    std::string out;
    while (std::fgets(buf, sizeof(buf), f) != nullptr) out += buf;
    pclose(f);
    return out.find("is blocking all") != std::string::npos
        && out.find("not blocking") == std::string::npos
        && out.find("DISABLED") == std::string::npos;
}
#endif

}  // namespace

// Cuantas salas caben en la lista segun el alto de la ventana.
int MultiplayerScreen::session_slots(int h) const {
    const float bottom = static_cast<float>(h) - 70.0f;
    // nombre + etiqueta + hueco + 4 filas manuales (IP, PUERTO, UNIRSE, VOLVER)
    const float fixed = FORM_PITCH + 28.0f + 8.0f + 4.0f * FORM_PITCH;
    const int n = static_cast<int>((bottom - CONTENT_TOP - fixed) / CARD_PITCH);
    return std::max(1, std::min(5, n));
}

std::vector<MultiplayerScreen::Item> MultiplayerScreen::items(int h) const {
    std::vector<Item> v;
    v.push_back({K_TAB, 0});
    if (tab == Tab::CREATE) {
        v.push_back({K_NAME, 0});
        v.push_back({K_MODE, 0});
        v.push_back({K_PORT, 0});
        v.push_back({K_HOST, 0});
        v.push_back({K_FLY, 0});
        v.push_back({K_BACK, 0});
    } else {
        v.push_back({K_NAME, 0});
        const int n = std::min<int>(static_cast<int>(found_.size()), session_slots(h));
        for (int i = 0; i < n; ++i) v.push_back({K_SESSION, i});
        v.push_back({K_IP, 0});
        v.push_back({K_PORT, 0});
        v.push_back({K_JOIN, 0});
        v.push_back({K_BACK, 0});
    }
    return v;
}

MultiplayerScreen::Layout MultiplayerScreen::layout(int w, int h) const {
    Layout L;
    const float W = static_cast<float>(w), H = static_cast<float>(h);
    const float margin = std::max(28.0f, W * 0.04f);
    const float colw = std::min(620.0f, (W - margin * 3.0f) * 0.56f);
    const float gap = std::max(24.0f, W * 0.03f);
    const float bottom = H - 70.0f;
    L.tab[0] = Rectangle{margin, MP_TAB_Y, colw * 0.5f - 3.0f, MP_TAB_H};
    L.tab[1] = Rectangle{margin + colw * 0.5f + 3.0f, MP_TAB_Y, colw * 0.5f - 3.0f, MP_TAB_H};
    L.right = Rectangle{margin + colw + gap, MP_TAB_Y, W - (margin + colw + gap) - margin,
                        bottom - MP_TAB_Y};
    L.slots = session_slots(h);
    const auto its = items(h);
    L.r.assign(its.size(), Rectangle{});
    float y = CONTENT_TOP;
    if (tab == Tab::CREATE) {
        const float pitch = std::min(56.0f, (bottom - CONTENT_TOP) / 6.0f);
        for (std::size_t i = 0; i < its.size(); ++i) {
            if (its[i].kind == K_TAB) { L.r[i] = Rectangle{margin, MP_TAB_Y, colw, MP_TAB_H}; continue; }
            L.r[i] = Rectangle{margin, y, colw, pitch - 6.0f};
            y += pitch;
        }
    } else {
        for (std::size_t i = 0; i < its.size(); ++i) {
            const Item& it = its[i];
            if (it.kind == K_TAB) { L.r[i] = Rectangle{margin, MP_TAB_Y, colw, MP_TAB_H}; continue; }
            if (it.kind == K_NAME) {
                L.r[i] = Rectangle{margin, y, colw, FORM_PITCH - 6.0f};
                y += FORM_PITCH;
                L.list_label_y = y + 4.0f;
                y += 28.0f;
                L.list = Rectangle{margin, y, colw, static_cast<float>(L.slots) * CARD_PITCH - 6.0f};
                continue;
            }
            if (it.kind == K_SESSION) {
                L.r[i] = Rectangle{margin, L.list.y + static_cast<float>(it.index) * CARD_PITCH,
                                   colw, CARD_PITCH - 6.0f};
                continue;
            }
            if (it.kind == K_IP) y = L.list.y + static_cast<float>(L.slots) * CARD_PITCH + 8.0f;
            L.r[i] = Rectangle{margin, y, colw, FORM_PITCH - 6.0f};
            y += FORM_PITCH;
        }
    }
    return L;
}

bool MultiplayerScreen::item_enabled(const Item& it) const {
    const bool es_host = (net != nullptr && net->is_host());
    switch (it.kind) {
    case K_NAME: case K_IP: case K_PORT: return offline();
    case K_MODE: return !ready();
    case K_FLY: return ready() && es_host;
    case K_SESSION: {
        if (!offline() || it.index >= static_cast<int>(found_.size())) return false;
        const DiscoveredSession& s = found_[static_cast<std::size_t>(it.index)];
        return !s.in_game && s.players < s.max_players;
    }
    default: return true;
    }
}

void MultiplayerScreen::clamp_sel(int h) {
    const int n = static_cast<int>(items(h).size());
    if (sel >= n) sel = n - 1;
    if (sel < 0) sel = 0;
}

void MultiplayerScreen::select_kind(Kind k, int h) {
    const auto its = items(h);
    for (std::size_t i = 0; i < its.size(); ++i)
        if (its[i].kind == k) { sel = static_cast<int>(i); return; }
    sel = 0;
}

void MultiplayerScreen::cycle_mode(int dir) {
    // Solo mientras nadie se ha conectado: cambiar el modo con un rival
    // dentro lo dejaria jugando otra partida.
    if (net != nullptr && net->connected()) return;
    const int m = (static_cast<int>(mode) + dir + 3) % 3;
    mode = static_cast<NetMode>(m);
    if (net != nullptr && net->is_host()) net->set_mode(mode);
}

std::uint16_t MultiplayerScreen::current_port() const {
    const int p = std::atoi(port_text.c_str());
    return static_cast<std::uint16_t>(std::max(1024, std::min(65535, p)));
}

void MultiplayerScreen::set_tab(Tab t, int h) {
    if (t == tab) return;
    if (!offline()) {
        msg_ = "SAL DE LA SALA ANTES DE CAMBIAR DE PESTANA.";
        return;
    }
    // Cerrar el socket al salir de UNIRSE: el puerto solo esta abierto
    // mientras se busca de verdad.
    if (net != nullptr) net->close();
    tab = t;
    msg_.clear();
    found_.clear();
    scan_acc_ = 10.0;               // sondeo inmediato al entrar en UNIRSE
    select_kind(t == Tab::CREATE ? K_HOST : K_NAME, h);
    if (t == Tab::JOIN && !found_.empty()) select_kind(K_SESSION, h);
}

void MultiplayerScreen::reset() {
    if (net != nullptr) net->close();
    tab = Tab::CREATE;
    sel = 0;
    close = false;
    start_flight = false;
    scan_acc_ = 10.0;
    msg_.clear();
    found_.clear();
    has_target_ = false;
    osk_ = Osk{};
    osk_row_ = -1;
#if defined(__APPLE__)
    fw_block_ = macos_bloquea_todo();
#endif
    // Aviso de permisos antes de abrir nada: la primera vez por ejecucion.
    if (!permiso_visto_) {
        permiso_visto_ = true;
        permiso_modal = true;
    }
    select_kind(K_HOST, std::max(GetScreenHeight(), 720));
}

void MultiplayerScreen::update(double dt) {
    t_ += dt;
    if (osk_.active()) osk_.update(dt);
    if (net == nullptr) return;
    if (net->role() == NetRole::CLIENT && !net->connected()) wait_t_ += dt;
    else wait_t_ = 0.0;
    // Mientras el aviso de permisos este en pantalla no se abre nada.
    if (permiso_modal) return;
    net->poll();
    // El anfitrion decide cuando se despega; el invitado lo recibe como un
    // evento (por triplicado) o, si se perdieron los tres, al ver llegar
    // su estado de vuelo.
    if (net->role() == NetRole::CLIENT && net->connected()) {
        for (const NetEvent& e : net->events())
            if (e.kind == NetEvent::START) start_flight = true;
        if (net->remote_ready()) start_flight = true;
    }
    // Un rival que se va deja la sesion a medias (el socket sigue abierto):
    // el invitado vuelve a la lista y el anfitrion a "esperando rival".
    if (net->just_disconnected() && net->role() == NetRole::CLIENT) {
        msg_ = "EL ANFITRION SE DESCONECTO.";
        net->close();
        has_target_ = false;
        scan_acc_ = 10.0;
    }
    if (net->role() != NetRole::OFFLINE) {
        found_.clear();
        return;
    }
    if (tab != Tab::JOIN) return;
    scan_acc_ += dt;
    if (scan_acc_ >= 1.5) {
        scan_acc_ = 0.0;
        net->scan(current_port());
    }
    found_ = net->fresh_sessions(4.0);
}

void MultiplayerScreen::join_session(const DiscoveredSession& s) {
    if (net == nullptr || s.in_game || s.players >= s.max_players) return;
    ip = s.address;
    port_text = std::to_string(static_cast<int>(s.port));
    target_ = s;
    has_target_ = true;
    net->set_name(name);
    msg_.clear();
    wait_t_ = 0.0;
    if (!net->join(ip, s.port)) {
        msg_ = "NO SE PUDO ABRIR LA CONEXION: " + net->status();
        has_target_ = false;
    }
}

// Solo el anfitrion despega: su evento START arrastra al invitado. Dos
// pilotos despegando por separado acababan en partidas distintas.
void MultiplayerScreen::begin_flight_if_host() {
    if (net == nullptr || !net->connected() || !net->is_host()) return;
    NetEvent e;
    e.kind = NetEvent::START;
    net->send_event(e);
    start_flight = true;
}

void MultiplayerScreen::begin_host() {
    if (net == nullptr) return;
    msg_.clear();
    net->set_name(name);
    net->set_mode(mode);
    if (!net->host(current_port())) {
        msg_ = "NO SE PUDO CREAR LA SALA: " + net->status() + ". PRUEBA OTRO PUERTO.";
    }
}

void MultiplayerScreen::begin_join() {
    if (net == nullptr) return;
    if (ip.empty()) {
        msg_ = "ESCRIBE LA IP DEL ANFITRION O ELIGE UNA SALA DE LA LISTA.";
        return;
    }
    msg_.clear();
    has_target_ = false;
    wait_t_ = 0.0;
    net->set_name(name);
    if (!net->join(ip, current_port()))
        msg_ = "NO SE PUDO CONECTAR: " + net->status();
}

void MultiplayerScreen::open_editor(Kind k, int first_char) {
    osk_row_ = static_cast<int>(k);
    if (k == K_NAME) osk_.open("NOMBRE DEL PILOTO", name, Osk::Kind::NAME);
    else if (k == K_IP) osk_.open("IP DEL ANFITRION", ip, Osk::Kind::IP);
    else osk_.open("PUERTO", port_text, Osk::Kind::PORT);
    if (first_char > 0) osk_.type_char(first_char);
}

void MultiplayerScreen::activate(const Item& it, int h) {
    if (!item_enabled(it)) return;
    switch (it.kind) {
    case K_TAB: set_tab(tab == Tab::CREATE ? Tab::JOIN : Tab::CREATE, h); break;
    case K_NAME: case K_IP: case K_PORT: open_editor(it.kind); break;
    case K_HOST:
        // Segunda pulsacion con la sala abierta = cerrarla.
        if (net != nullptr && net->role() == NetRole::HOST) net->close();
        else begin_host();
        break;
    case K_SESSION:
        if (it.index < static_cast<int>(found_.size()))
            join_session(found_[static_cast<std::size_t>(it.index)]);
        break;
    case K_JOIN:
        if (net != nullptr && net->role() == NetRole::CLIENT) { net->close(); has_target_ = false; }
        else begin_join();
        break;
    case K_MODE: cycle_mode(+1); break;
    case K_FLY: begin_flight_if_host(); break;
    case K_BACK: close = true; break;
    }
}

void MultiplayerScreen::handle_keys() {
    const bool gp = IsGamepadAvailable(0);
    const int w = GetScreenWidth(), h = GetScreenHeight();

    if (permiso_modal) {
        const bool aceptar = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)
            || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ESCAPE)
            || IsMouseButtonPressed(MOUSE_BUTTON_LEFT)
            || (gp && uin::pad_pressed(GAMEPAD_BUTTON_RIGHT_FACE_DOWN));
        if (aceptar) permiso_modal = false;
        return;
    }

    // El teclado en pantalla se actualiza en `update`; aqui solo se recoge
    // su resultado cuando se cierra.
    if (osk_.finished) {
        osk_.finished = false;
        if (osk_.accepted) {
            if (osk_row_ == K_NAME) name = osk_.text().empty() ? std::string("PILOTO") : osk_.text();
            else if (osk_row_ == K_IP) ip = osk_.text();
            else if (osk_row_ == K_PORT)
                port_text = osk_.text().empty() ? std::string("45871") : osk_.text();
            msg_.clear();
        }
        osk_row_ = -1;
        return;
    }
    if (osk_.active()) return;

    clamp_sel(h);
    if (IsKeyPressed(KEY_ESCAPE) || (gp && uin::pad_pressed(GAMEPAD_BUTTON_RIGHT_FACE_RIGHT))) {
        close = true;
        return;
    }

    // Pestanas: LB/RB, RePag/AvPag, o izquierda/derecha sobre la barra.
    if (IsKeyPressed(KEY_PAGE_UP) || (gp && uin::pad_pressed(GAMEPAD_BUTTON_LEFT_TRIGGER_1)))
        set_tab(Tab::CREATE, h);
    if (IsKeyPressed(KEY_PAGE_DOWN) || (gp && uin::pad_pressed(GAMEPAD_BUTTON_RIGHT_TRIGGER_1)))
        set_tab(Tab::JOIN, h);

    auto its = items(h);
    const int n = static_cast<int>(its.size());
    // W/S no navegan aqui: en las filas de texto son letras y empiezan a
    // escribir. Flechas, TAB y cruceta/stick mueven la seleccion.
    int step = 0;
    if (uin::key(KEY_UP) || uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_UP)) step = -1;
    if (uin::key(KEY_DOWN) || uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_DOWN)) step = 1;
    if (IsKeyPressed(KEY_TAB))
        step = (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) ? -1 : 1;
    if (step != 0) sel = (sel + step + n) % n;

    const Item cur = its[static_cast<std::size_t>(sel)];
    const bool left = uin::key(KEY_LEFT) || uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_LEFT);
    const bool right = uin::key(KEY_RIGHT) || uin::pad_pressed(GAMEPAD_BUTTON_LEFT_FACE_RIGHT);
    if (cur.kind == K_MODE) {
        if (left) cycle_mode(-1);
        if (right) cycle_mode(+1);
    } else if (cur.kind == K_TAB) {
        if (left) set_tab(Tab::CREATE, h);
        if (right) set_tab(Tab::JOIN, h);
    }

    // Empezar a teclear sobre una fila de texto abre el editor con esa letra.
    if (is_text_kind(cur.kind) && item_enabled(cur)) {
        const int ch = GetCharPressed();
        if (ch > 32) { open_editor(cur.kind, ch); return; }
        while (GetCharPressed() > 0) {}
    } else {
        while (GetCharPressed() > 0) {}
    }

    const bool enter = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)
        || IsKeyPressed(KEY_SPACE)
        || (gp && uin::pad_pressed(GAMEPAD_BUTTON_RIGHT_FACE_DOWN));
    if (enter) { activate(cur, h); return; }

    // Raton: seguir el puntero solo si se mueve; clic activa.
    const Layout L = layout(w, h);
    const Vector2 m = GetMousePosition();
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        for (int t = 0; t < 2; ++t)
            if (CheckCollisionPointRec(m, L.tab[t])) {
                sel = 0;
                set_tab(t == 0 ? Tab::CREATE : Tab::JOIN, h);
                return;
            }
    }
    for (int i = 1; i < n; ++i) {
        if (!CheckCollisionPointRec(m, L.r[static_cast<std::size_t>(i)])) continue;
        if (uin::mouse_moved()) sel = i;
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { sel = i; activate(its[static_cast<std::size_t>(i)], h); }
        return;
    }
}

// --------------------------------------------------------------------------
void MultiplayerScreen::draw_tabs(const Layout& L, bool focus) const {
    const Vector2 mouse = GetMousePosition();
    static const char* const NAMES[2] = {"CREAR SALA", "UNIRSE"};
    for (int t = 0; t < 2; ++t) {
        const bool on = (static_cast<int>(tab) == t);
        const bool hover = CheckCollisionPointRec(mouse, L.tab[t]);
        ui::glass(L.tab[t], on ? 0.70f : (hover ? 0.42f : 0.24f), 4.0f);
        if (on) DrawRectangle(static_cast<int>(L.tab[t].x), static_cast<int>(L.tab[t].y + L.tab[t].height - 3.0f),
                              static_cast<int>(L.tab[t].width), 3, theme::AMBER);
        ui::text_center(L.tab[t].x + L.tab[t].width * 0.5f, L.tab[t].y + 14.0f, NAMES[t], 14.0f,
                        on ? theme::BONE : theme::STEEL, 1.6f, ui::Weight::SemiBold);
    }
    if (focus)
        ui::outline(Rectangle{L.tab[0].x - 2.0f, L.tab[0].y - 2.0f,
                              L.tab[1].x + L.tab[1].width - L.tab[0].x + 4.0f, MP_TAB_H + 4.0f},
                    theme::PHOS, 5.0f, 2.0f);
}

void MultiplayerScreen::draw_item(const Item& it, Rectangle r, bool act, bool hover) const {
    const bool on = item_enabled(it);
    ui::glass(r, act ? 0.68f : (hover ? 0.45f : 0.28f), 4.0f);
    ui::row_highlight(r, act, false);
    const bool es_host = (net != nullptr && net->is_host());
    const NetMode shown = (net != nullptr && net->role() == NetRole::CLIENT) ? net->mode() : mode;

    const char* label = "";
    std::string value;
    Color vc = theme::BONE;
    bool field = false;
    switch (it.kind) {
    case K_NAME: label = "NOMBRE DEL PILOTO"; value = name; field = true; break;
    case K_MODE: label = "MODO DE JUEGO"; break;
    case K_PORT: label = "PUERTO"; value = port_text; field = true; break;
    case K_HOST: label = es_host ? "CERRAR SALA" : "ABRIR SALA"; break;
    case K_FLY: label = "DESPEGAR"; break;
    case K_IP:
        label = "IP DEL ANFITRION";
        value = ip.empty() ? "OPCIONAL: ESCRIBE LA IP" : ip; field = true;
        if (ip.empty()) vc = theme::STEEL_DIM;
        break;
    case K_JOIN:
        label = (net != nullptr && net->role() == NetRole::CLIENT) ? "SALIR DE LA SALA" : "UNIRSE POR IP";
        break;
    default: label = "VOLVER"; break;
    }
    const Color lc = !on ? theme::STEEL_DIM : (act ? theme::BONE : theme::STEEL);
    ui::text_vmid(r.x + 18.0f, r.y + r.height * 0.5f, label, 14.0f, lc, 1.2f,
                  act ? ui::Weight::SemiBold : ui::Weight::Medium);
    if (field) {
        const float fw = std::min(250.0f, r.width * 0.5f);
        const Rectangle fr{r.x + r.width - fw - 12.0f, r.y + 5.0f, fw, r.height - 10.0f};
        DrawRectangleRec(fr, theme::with_alpha(theme::VOID_, on ? 170 : 90));
        ui::outline(fr, act && on ? theme::PHOS : theme::with_alpha(theme::PHOS_DIM, on ? 160 : 60), 2.0f);
        ui::text_vmid(fr.x + 10.0f, fr.y + fr.height * 0.5f, value.c_str(), 13.0f,
                      on ? vc : theme::STEEL_DIM, 1.0f, ui::Weight::Medium);
    } else if (it.kind == K_MODE) {
        ui::text_right_vmid(r.x + r.width - 16.0f, r.y + r.height * 0.5f,
                            TextFormat("<  %s  >", net_mode_name(shown)), 14.0f,
                            on ? mode_color(shown) : theme::STEEL_DIM, 1.4f, ui::Weight::SemiBold);
    }
}

void MultiplayerScreen::draw_session_card(const DiscoveredSession& s, Rectangle r, bool act,
                                          bool hover) const {
    const bool full = s.in_game || s.players >= s.max_players;
    ui::glass(r, act ? 0.68f : (hover ? 0.45f : 0.30f), 4.0f);
    ui::row_highlight(r, act, false);
    DrawRectangle(static_cast<int>(r.x), static_cast<int>(r.y + 6.0f), 3,
                  static_cast<int>(r.height - 12.0f), full ? theme::STEEL_DIM : mode_color(s.mode));
    ui::text(r.x + 18.0f, r.y + 9.0f, s.name.c_str(), 14.0f,
             full ? theme::STEEL_DIM : theme::BONE, 1.0f, ui::Weight::SemiBold);
    ui::text(r.x + 18.0f, r.y + 31.0f,
             TextFormat("%s   %s:%d", net_mode_name(s.mode), s.address.c_str(),
                        static_cast<int>(s.port)),
             10.0f, full ? theme::STEEL_DIM : mode_color(s.mode), 0.8f, ui::Weight::Medium);
    player_pips(r.x + r.width - 110.0f, r.y + r.height * 0.5f, s.players, s.max_players,
                full ? theme::STEEL_DIM : theme::PHOS);
    ui::text_right_vmid(r.x + r.width - 14.0f, r.y + r.height * 0.5f,
                        s.in_game ? "EN PARTIDA" : (full ? "LLENA" : "LIBRE"), 10.0f,
                        full ? theme::RED_ : theme::PHOS, 1.0f, ui::Weight::SemiBold);
}

void MultiplayerScreen::draw_warnings(float x, float y, float w) const {
    std::string txt;
    const int fv = (net != nullptr) ? net->foreign_version() : 0;
    if (fv != 0)
        txt = "HAY UN JUGADOR EN LA RED CON OTRA VERSION DEL JUEGO (PROTOCOLO " + std::to_string(fv)
              + ", EL TUYO ES " + std::to_string(NetSession::protocol_version())
              + "). ACTUALIZAD LOS DOS A LA MISMA COMPILACION.";
    else if (fw_block_)
        txt = "EL CORTAFUEGOS DE macOS BLOQUEA TODO LO ENTRANTE: NO LLEGARAN SALAS NI RIVALES. "
              "AJUSTES > RED > CORTAFUEGOS > OPCIONES: DESACTIVA 'BLOQUEAR TODAS LAS CONEXIONES ENTRANTES'.";
#if defined(_WIN32)
    else txt = "SI WINDOWS PREGUNTA, PERMITE EL JUEGO EN REDES PRIVADAS Y PUBLICAS.";
#elif defined(__APPLE__)
    else txt = "SI macOS PIDE PERMISO DE RED PARA LA APP, ACEPTA.";
#endif
    if (txt.empty()) return;
    const auto lines = ui::wrap(txt.c_str(), 9.0f, w, 0.5f);
    for (std::size_t k = 0; k < lines.size() && k < 4; ++k)
        ui::text(x, y + static_cast<float>(k) * 13.0f, lines[k].c_str(), 9.0f,
                 (fw_block_ || fv != 0) ? theme::RED_ : theme::AMBER, 0.5f);
}

void MultiplayerScreen::draw_create_panel(const Layout& L) const {
    const Rectangle P = L.right;
    ui::glass(P, 0.40f, 4.0f);
    ui::outline(P, theme::with_alpha(theme::PHOS, 70), 4.0f);
    const float x = P.x + 22.0f, iw = P.width - 44.0f;
    float y = P.y + 16.0f;
    const bool es_host = (net != nullptr && net->is_host());
    const bool connected = ready();
    ui::text(x, y, "TU SALA", 9.5f, theme::AMBER, 1.8f, ui::Weight::SemiBold);
    y += 22.0f;
    ui::text(x, y, name.c_str(), 20.0f, theme::BONE, 1.2f, ui::Weight::SemiBold);
    const std::string st = es_host ? net->status() : std::string("SALA CERRADA");
    ui::text_right(P.x + P.width - 22.0f, y + 4.0f, st.c_str(), 11.0f,
                   connected ? theme::PHOS : (es_host ? theme::AMBER : theme::STEEL), 1.0f,
                   ui::Weight::SemiBold);
    y += 36.0f;
    ui::hline(x, x + iw, y, theme::HAIRLINE);
    y += 12.0f;

    const NetMode m = mode;
    ui::text(x, y, "MODO", 9.0f, theme::STEEL_DIM, 1.4f, ui::Weight::SemiBold);
    ui::text(x + 70.0f, y - 2.0f, net_mode_name(m), 14.0f, mode_color(m), 1.2f, ui::Weight::SemiBold);
    y += 22.0f;
    for (const std::string& ln : ui::wrap(net_mode_desc(m), 10.5f, iw, 0.4f)) {
        ui::text(x, y, ln.c_str(), 10.5f, theme::STEEL, 0.4f);
        y += 15.0f;
    }
    y += 10.0f;

    ui::text(x, y, "JUGADORES", 9.0f, theme::STEEL_DIM, 1.4f, ui::Weight::SemiBold);
    ui::text_right(P.x + P.width - 22.0f, y, TextFormat("%d / 2", es_host ? (connected ? 2 : 1) : 0),
                   10.5f, theme::BONE, 1.0f, ui::Weight::SemiBold);
    y += 20.0f;
    for (int i = 0; i < 2; ++i) {
        const Rectangle sr{x, y, iw, 32.0f};
        ui::glass(sr, 0.30f, 3.0f);
        std::string nm, tag;
        Color dot = theme::STEEL_DIM, tc = theme::STEEL_DIM;
        if (i == 0) {
            nm = name; tag = "ANFITRION"; dot = es_host ? theme::PHOS : theme::STEEL_DIM;
            tc = theme::STEEL;
        } else if (connected) {
            nm = net->remote_name(); dot = theme::PHOS; tc = theme::PHOS;
            const double ms = net->ping_ms();
            tag = ms < 0.0 ? std::string("-- ms") : std::string(TextFormat("%.0f ms", ms));
        } else if (es_host) {
            const int d = static_cast<int>(t_ * 2.5) % 4;
            nm = "ESPERANDO RIVAL" + std::string(static_cast<std::size_t>(d), '.');
            dot = theme::AMBER; tc = theme::AMBER;
        } else {
            nm = "VACIO";
        }
        DrawCircleV({sr.x + 16.0f, sr.y + sr.height * 0.5f}, 5.0f, dot);
        ui::text_vmid(sr.x + 32.0f, sr.y + sr.height * 0.5f, nm.c_str(), 12.0f,
                      (i == 1 && !connected) ? theme::STEEL : theme::BONE, 0.8f, ui::Weight::Medium);
        if (!tag.empty())
            ui::text_right_vmid(sr.x + sr.width - 12.0f, sr.y + sr.height * 0.5f, tag.c_str(), 9.5f,
                                tc, 0.8f, ui::Weight::SemiBold);
        y += 38.0f;
    }
    y += 6.0f;

    if (!msg_.empty()) {
        for (const std::string& ln : ui::wrap(msg_.c_str(), 10.0f, iw, 0.5f)) {
            ui::text(x, y, ln.c_str(), 10.0f, theme::RED_, 0.5f);
            y += 14.0f;
        }
    } else if (es_host) {
        ui::text(x, y, TextFormat("TU IP: %s   PUERTO: %d", net->local_address().c_str(),
                                  static_cast<int>(net->port())), 11.5f, theme::CYAN_, 1.0f);
        ui::text(x, y + 20.0f, connected ? "RIVAL CONECTADO: ELIGE DESPEGAR." :
                 "LA SALA YA SE VE EN LA RED LOCAL. TAMBIEN PUEDES DARLE TU IP.", 9.5f,
                 connected ? theme::PHOS : theme::STEEL, 0.6f, ui::Weight::SemiBold);
    } else {
        ui::text(x, y, "ABRIR SALA abre el puerto UDP y la anuncia por la red local.", 10.0f,
                 theme::STEEL, 0.5f);
    }
    draw_warnings(x, P.y + P.height - 58.0f, iw);
}

void MultiplayerScreen::draw_join_panel(const Layout& L, int sel_session) const {
    const Rectangle P = L.right;
    ui::glass(P, 0.40f, 4.0f);
    ui::outline(P, theme::with_alpha(theme::PHOS, 70), 4.0f);
    const float x = P.x + 22.0f, iw = P.width - 44.0f;
    float y = P.y + 16.0f;
    const bool client = (net != nullptr && net->role() == NetRole::CLIENT);
    const bool connected = ready();

    if (client) {
        ui::text(x, y, "CONEXION", 9.5f, theme::AMBER, 1.8f, ui::Weight::SemiBold);
        y += 22.0f;
        const std::string who = connected ? net->remote_name()
            : (has_target_ ? target_.name : std::string("ANFITRION"));
        ui::text(x, y, who.c_str(), 20.0f, theme::BONE, 1.2f, ui::Weight::SemiBold);
        ui::text_right(P.x + P.width - 22.0f, y + 4.0f, net->status().c_str(), 11.0f,
                       connected ? theme::PHOS : theme::AMBER, 1.0f, ui::Weight::SemiBold);
        y += 36.0f;
        ui::hline(x, x + iw, y, theme::HAIRLINE);
        y += 12.0f;
        const NetMode m = connected ? net->mode() : (has_target_ ? target_.mode : mode);
        ui::text(x, y, "MODO", 9.0f, theme::STEEL_DIM, 1.4f, ui::Weight::SemiBold);
        ui::text(x + 70.0f, y - 2.0f, net_mode_name(m), 14.0f, mode_color(m), 1.2f, ui::Weight::SemiBold);
        y += 22.0f;
        for (const std::string& ln : ui::wrap(net_mode_desc(m), 10.5f, iw, 0.4f)) {
            ui::text(x, y, ln.c_str(), 10.5f, theme::STEEL, 0.4f);
            y += 15.0f;
        }
        y += 8.0f;
        ui::text(x, y, TextFormat("ANFITRION: %s", net->peer_address().c_str()), 11.0f,
                 theme::CYAN_, 0.8f);
        y += 22.0f;
        if (connected) {
            const double ms = net->ping_ms();
            ui::text(x, y, TextFormat("JUGADORES 2 / 2   PING %s",
                                      ms < 0.0 ? "-- ms" : TextFormat("%.0f ms", ms)),
                     11.0f, theme::PHOS, 0.8f, ui::Weight::SemiBold);
            ui::text(x, y + 22.0f, "CONECTADO. ESPERANDO A QUE EL ANFITRION DESPEGUE.", 10.0f,
                     theme::BONE, 0.6f, ui::Weight::SemiBold);
        } else if (wait_t_ > 6.0) {
            ui::text(x, y, "NO SE PUDO CONECTAR. REVISA:", 10.0f, theme::RED_, 0.8f,
                     ui::Weight::SemiBold);
            static const char* const TIPS[] = {
                "1) Misma red Wi-Fi/cable que el anfitrion.",
                "2) Que la sala siga abierta (el anfitrion no la cerro).",
                "3) Cortafuegos del anfitrion: debe permitir el juego.",
                "4) Si hay VPN o red de invitados, desactivala."};
            for (int k = 0; k < 4; ++k)
                ui::text(x, y + 18.0f + static_cast<float>(k) * 14.0f, TIPS[k], 9.5f,
                         theme::STEEL, 0.4f);
        } else {
            const int d = static_cast<int>(t_ * 2.5) % 4;
            ui::text(x, y, TextFormat("CONECTANDO%s", std::string(static_cast<std::size_t>(d), '.').c_str()),
                     11.0f, theme::AMBER, 1.0f, ui::Weight::SemiBold);
        }
    } else if (sel_session >= 0 && sel_session < static_cast<int>(found_.size())) {
        const DiscoveredSession& s = found_[static_cast<std::size_t>(sel_session)];
        const bool full = s.in_game || s.players >= s.max_players;
        ui::text(x, y, "DETALLE DE LA SALA", 9.5f, theme::AMBER, 1.8f, ui::Weight::SemiBold);
        y += 22.0f;
        ui::text(x, y, s.name.c_str(), 20.0f, theme::BONE, 1.2f, ui::Weight::SemiBold);
        ui::text_right(P.x + P.width - 22.0f, y + 4.0f,
                       s.in_game ? "EN PARTIDA" : (full ? "LLENA" : "LIBRE"), 11.0f,
                       full ? theme::RED_ : theme::PHOS, 1.0f, ui::Weight::SemiBold);
        y += 36.0f;
        ui::hline(x, x + iw, y, theme::HAIRLINE);
        y += 12.0f;
        ui::text(x, y, "MODO", 9.0f, theme::STEEL_DIM, 1.4f, ui::Weight::SemiBold);
        ui::text(x + 70.0f, y - 2.0f, net_mode_name(s.mode), 14.0f, mode_color(s.mode), 1.2f,
                 ui::Weight::SemiBold);
        y += 22.0f;
        for (const std::string& ln : ui::wrap(net_mode_desc(s.mode), 10.5f, iw, 0.4f)) {
            ui::text(x, y, ln.c_str(), 10.5f, theme::STEEL, 0.4f);
            y += 15.0f;
        }
        y += 10.0f;
        ui::text(x, y, "JUGADORES", 9.0f, theme::STEEL_DIM, 1.4f, ui::Weight::SemiBold);
        ui::text_right(P.x + P.width - 22.0f, y,
                       TextFormat("%d / %d", s.players, s.max_players), 10.5f, theme::BONE, 1.0f,
                       ui::Weight::SemiBold);
        y += 20.0f;
        for (int i = 0; i < s.max_players && i < 2; ++i) {
            const Rectangle sr{x, y, iw, 32.0f};
            ui::glass(sr, 0.30f, 3.0f);
            const bool occ = i < s.players;
            DrawCircleV({sr.x + 16.0f, sr.y + sr.height * 0.5f}, 5.0f,
                        occ ? theme::PHOS : theme::STEEL_DIM);
            const char* nm = (i == 0) ? s.name.c_str() : (occ ? "RIVAL" : "LIBRE PARA TI");
            ui::text_vmid(sr.x + 32.0f, sr.y + sr.height * 0.5f, nm, 12.0f,
                          occ ? theme::BONE : theme::STEEL, 0.8f, ui::Weight::Medium);
            if (i == 0)
                ui::text_right_vmid(sr.x + sr.width - 12.0f, sr.y + sr.height * 0.5f, "ANFITRION",
                                    9.5f, theme::STEEL, 0.8f, ui::Weight::SemiBold);
            y += 38.0f;
        }
        y += 6.0f;
        ui::text(x, y, TextFormat("DIRECCION  %s:%d", s.address.c_str(), static_cast<int>(s.port)),
                 11.0f, theme::CYAN_, 0.8f);
        if (!full)
            ui::text(x, y + 22.0f, "ENTER / A / CLIC PARA UNIRTE", 10.0f, theme::PHOS, 1.0f,
                     ui::Weight::SemiBold);
    } else {
        ui::text(x, y, "SALAS DE LA RED", 9.5f, theme::AMBER, 1.8f, ui::Weight::SemiBold);
        y += 26.0f;
        const char* help = found_.empty()
            ? "No hay salas visibles. Pide al otro piloto que abra una desde CREAR SALA, o escribe su IP en la fila de abajo y pulsa UNIRSE POR IP."
            : "Elige una sala de la lista para ver su modo y sus jugadores.";
        for (const std::string& ln : ui::wrap(help, 10.5f, iw, 0.4f)) {
            ui::text(x, y, ln.c_str(), 10.5f, theme::STEEL, 0.4f);
            y += 15.0f;
        }
        y += 8.0f;
        if (net != nullptr)
            ui::text(x, y, TextFormat("TU IP EN ESTA RED: %s", net->local_address().c_str()), 10.5f,
                     theme::CYAN_, 0.8f);
    }
    if (!msg_.empty() && !client) {
        float my = P.y + P.height - 92.0f;
        for (const std::string& ln : ui::wrap(msg_.c_str(), 10.0f, iw, 0.5f)) {
            ui::text(x, my, ln.c_str(), 10.0f, theme::RED_, 0.5f);
            my += 14.0f;
        }
    }
    draw_warnings(x, P.y + P.height - 58.0f, iw);
}

void MultiplayerScreen::draw(int w, int h) {
    screen_bg(w, h);
    clamp_sel(h);
    const Vector2 mouse = GetMousePosition();
    const Layout L = layout(w, h);
    const auto its = items(h);
    const float left = L.tab[0].x;
    const float rightx = L.right.x + L.right.width;

    ui::text(left, 54.0f, "MULTIJUGADOR", 28.0f, theme::BONE, 2.8f, ui::Weight::SemiBold);
    ui::text(left, 92.0f, "RED LOCAL  |  2 PILOTOS  |  DUELO, COOPERATIVO O ENEMIGOS", 10.5f,
             theme::AMBER, 1.8f, ui::Weight::SemiBold);
    ui::hline(left, rightx, 120.0f, theme::HAIRLINE);

    draw_tabs(L, !its.empty() && its[static_cast<std::size_t>(sel)].kind == K_TAB);

    if (tab == Tab::JOIN) {
        const bool client = (net != nullptr && net->role() == NetRole::CLIENT);
        ui::text(left, L.list_label_y + 4.0f,
                 client ? "SALA ELEGIDA" : "SALAS EN LA RED", 9.5f, theme::AMBER, 1.8f,
                 ui::Weight::SemiBold);
        if (!client)
            ui::text_right(left + L.tab[0].width * 2.0f + 6.0f, L.list_label_y + 4.0f,
                           TextFormat("%d ENCONTRADAS", static_cast<int>(found_.size())), 9.0f,
                           theme::STEEL_DIM, 1.0f, ui::Weight::SemiBold);
        if (client) {
            const Rectangle c{L.list.x, L.list.y, L.list.width, CARD_PITCH - 6.0f};
            ui::glass(c, 0.45f, 4.0f);
            ui::outline(c, theme::with_alpha(theme::PHOS, 120), 4.0f);
            ui::text_vmid(c.x + 18.0f, c.y + c.height * 0.5f,
                          ready() ? "CONECTADO A LA SALA" : "CONECTANDO A LA SALA", 13.0f,
                          ready() ? theme::PHOS : theme::AMBER, 1.2f, ui::Weight::SemiBold);
        } else if (found_.empty()) {
            const int dots = static_cast<int>(t_ * 3.0) % 4;
            std::string espera = "BUSCANDO SALAS";
            for (int i = 0; i < dots; ++i) espera += ".";
            ui::glass(Rectangle{L.list.x, L.list.y, L.list.width, CARD_PITCH - 6.0f}, 0.22f, 4.0f);
            ui::text_vmid(L.list.x + 18.0f, L.list.y + (CARD_PITCH - 6.0f) * 0.5f, espera.c_str(),
                          11.0f, theme::STEEL, 0.8f);
        }
    }

    int sel_session = -1;
    for (std::size_t i = 1; i < its.size(); ++i) {
        const Item& it = its[i];
        const bool act = (static_cast<int>(i) == sel);
        const bool hover = CheckCollisionPointRec(mouse, L.r[i]);
        if (it.kind == K_SESSION) {
            if (it.index < static_cast<int>(found_.size()))
                draw_session_card(found_[static_cast<std::size_t>(it.index)], L.r[i], act, hover);
            if (act || (hover && sel_session < 0)) sel_session = it.index;
        } else {
            draw_item(it, L.r[i], act, hover);
        }
    }
    // Sin salas elegidas, el detalle muestra la primera para no quedar vacio.
    if (sel_session < 0 && !found_.empty() && its[static_cast<std::size_t>(sel)].kind == K_SESSION)
        sel_session = 0;

    if (tab == Tab::CREATE) draw_create_panel(L);
    else draw_join_panel(L, sel_session);

    const float fy = static_cast<float>(h) - 52.0f;
    ui::hline(left, rightx, fy, theme::HAIRLINE);
    {
        const bool gp = IsGamepadAvailable(0);
        const std::vector<ui::Hint> hs = gp
            ? std::vector<ui::Hint>{{{"DPAD"}, "ELEGIR"}, {{"A"}, "ACEPTAR"},
                                    {{"LB", "RB"}, "PESTANA"}, {{"B"}, "VOLVER"}}
            : std::vector<ui::Hint>{{{"UP", "DOWN"}, "ELEGIR"}, {{"ENTER"}, "ACEPTAR"},
                                    {{"LEFT", "RIGHT"}, "PESTANA / MODO"}, {{"ESC"}, "VOLVER"}};
        ui::hint_bar_center(static_cast<float>(w) * 0.5f, fy + 10.0f, hs, gp);
    }

    // Aviso de permisos. Explica por que el sistema va a preguntar y deja
    // claro que el puerto solo vive mientras el juego este abierto.
    if (permiso_modal) {
        DrawRectangle(0, 0, w, h, theme::with_alpha(theme::VOID_, 180));
        const float cx = static_cast<float>(w) * 0.5f;
        const float cy = static_cast<float>(h) * 0.5f;
        const Rectangle mbox{cx - 320.0f, cy - 108.0f, 640.0f, 216.0f};
        ui::glass(mbox, 0.95f, 6.0f);
        ui::brackets(mbox, 16.0f, theme::AMBER);
        ui::text_center(cx, mbox.y + 22.0f, "PERMISO DE RED", 20.0f, theme::BONE, 2.2f,
                        ui::Weight::SemiBold);
        ui::text_center(cx, mbox.y + 56.0f,
                        "El multijugador abre un puerto UDP mientras esta pantalla este abierta:",
                        11.0f, theme::STEEL, 0.6f);
        ui::text_center(cx, mbox.y + 74.0f,
                        TextFormat("busca salas en la red local y escucha en el %d al crear una.",
                                   static_cast<int>(current_port())),
                        11.0f, theme::STEEL, 0.6f);
        ui::text_center(cx, mbox.y + 94.0f, "Se cierra al volver al menu o al cerrar el juego.",
                        11.0f, theme::STEEL, 0.6f);
#if defined(_WIN32)
        ui::text_center(cx, mbox.y + 112.0f, "SI WINDOWS PREGUNTA, PERMITE LA RED PRIVADA.", 11.0f,
                        theme::AMBER, 1.2f, ui::Weight::SemiBold);
#else
        ui::text_center(cx, mbox.y + 112.0f, "SI macOS PIDE PERMISO PARA LA APP, ACEPTA.", 11.0f,
                        theme::AMBER, 1.2f, ui::Weight::SemiBold);
#endif
        ui::text_center(cx, mbox.y + 168.0f, "[ENTER / CLIC]  CONTINUAR", 10.5f, theme::PHOS, 1.6f,
                        ui::Weight::SemiBold);
    }

    osk_.draw(w, h);
}

}  // namespace su57
