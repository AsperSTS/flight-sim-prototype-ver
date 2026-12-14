#pragma once
// Maquina de estados de la aplicacion: CARGA -> MENU -> (AJUSTES) -> VUELO.
//
// Cada estado sabe actualizarse y dibujarse, y nada mas. El bucle principal
// solo pregunta cual esta activo. Anadir pantallas nuevas (seleccion de jet,
// informe de mision, editor de escenario) es escribir una clase mas, sin
// tocar ninguna de las existentes.

#include <raylib.h>

#include <functional>
#include <string>
#include <vector>

#include "app/config.hpp"
#include "app/osk.hpp"
#include "app/save_game.hpp"
#include "app/sim_loop.hpp"
#include "net/net.hpp"

namespace su57 {

enum class AppState { LOADING, MENU, SETTINGS, FLIGHT, PAUSED, MULTIPLAYER };

// Vuelca los ajustes guardados sobre los modulos vivos. Es el UNICO sitio que
// sabe que campo de `Config` corresponde a que objeto: si el mapeo estuviera
// repartido, cada opcion nueva habria que recordarla en dos lugares.
void apply_config(const Config& c, Simulator& sim);

// --------------------------------------------------------------------------
// Pantalla de carga. Construye DE VERDAD lo que dice que construye: ejecuta
// una tarea por cuadro, de modo que la barra avanza porque el trabajo avanza,
// y no como animacion decorativa mientras el proceso esta bloqueado.
class LoadingScreen {
public:
    struct Task { std::string label; std::function<void()> fn; };

    void add(const std::string& label, std::function<void()> fn) {
        tasks_.push_back({label, std::move(fn)});
    }
    void update(double dt);
    // Ejecuta todas las tareas pendientes sin esperar fotogramas. Lo usa el
    // arranque con argumentos, que se salta la pantalla de carga pero
    // necesita el mundo igual.
    void run_all();
    void draw(int w, int h) const;
    bool finished() const { return finished_; }
    void reset() { done_ = 0; finished_ = false; elapsed_ = 0.0; }

private:
    std::vector<Task> tasks_;
    std::size_t done_ = 0;
    bool finished_ = false;
    double elapsed_ = 0.0;
    // Aunque cargue al instante, la pantalla se sostiene lo justo para
    // poder leerse. Un destello de 40 ms no informa de nada.
    static constexpr double MIN_TIME = 1.1;
};

// --------------------------------------------------------------------------
// Menu de inicio: continuar partida, cubierta, vuelo, multijugador, ajustes y salir.
class Menu {
public:
    enum Action {
        NONE = -1,
        CONTINUE_SAVE = 0,
        START_RUNWAY = 1,
        START_AIR = 2,
        OPEN_MULTIPLAYER = 3,
        OPEN_SETTINGS = 4,
        EXIT = 5
    };

    int sel = 2;                     // por defecto: en el aire (o continuar si hay partida)
    Action action = NONE;
    SaveSummary saved{};
    bool arcade_mode = false;
    bool mode_changed = false;
    int aircraft = 0;                // 0 = Su-57 Felon, 1 = F-22 Raptor
    bool aircraft_changed = false;

    void refresh_save();
    void update(double dt);
    void handle_keys();
    void draw(const WireMesh& jet, Su57Model& model, int w, int h);
    Rectangle item_rect(int i, int w, int h) const;
    Rectangle mode_pill_rect(bool arcade, int w, int h) const;
    Rectangle jet_pill_rect(int idx, int w, int h) const;
    void unload();

private:
    double t_ = 0.0;
    Camera3D cam_{};
    RenderTexture2D tex_{};
    bool has_tex_ = false;
};

// --------------------------------------------------------------------------
// Menu de pausa en vuelo (ESC / Start). Se dibuja sobre la escena congelada
// y se cierra de nuevo con ESC.
class PauseMenu {
public:
    enum Action {
        NONE = -1,
        RESUME = 0,
        SAVE_NOW = 1,
        OPEN_SETTINGS = 2,
        RESTART = 3,
        MAIN_MENU = 4,
        QUIT_APP = 5
    };

    int sel = 0;
    Action action = NONE;
    std::string status_msg;
    double status_t = 0.0;

    void reset() { sel = 0; action = NONE; }
    void flash(const std::string& msg) { status_msg = msg; status_t = 2.6; }
    void update(double dt);
    void handle_keys();
    void draw(const Simulator& sim, int w, int h) const;
    Rectangle item_rect(int i, int w, int h) const;
};

// --------------------------------------------------------------------------
// Pantalla de multijugador, en dos pestanas: CREAR SALA y UNIRSE.
//
// La sesion de red de verdad vive en el `Simulator` (`net`), y esta pantalla
// solo la abre, la consulta y la cierra. Asi el vuelo y el lobby no tienen
// dos sockets que se pisen: cuando se empieza a volar, el mismo socket pasa a
// mandar estados sin reconectar.
//
// Todo es navegable con mando: cada pestana es una lista de "items" que se
// recorre con arriba/abajo, y la lista de salas descubiertas es parte de esa
// misma lista (cada sala es un item), asi que no hace falta raton ni teclado.
class MultiplayerScreen {
public:
    NetSession* net = nullptr;   // la sesion la posee el simulador

    enum class Tab { CREATE = 0, JOIN = 1 };
    enum Kind { K_TAB, K_NAME, K_MODE, K_PORT, K_HOST, K_FLY, K_SESSION, K_IP, K_JOIN, K_BACK };
    struct Item { Kind kind; int index; };

    Tab tab = Tab::CREATE;
    int sel = 0;                 // posicion dentro de items()
    NetMode mode = NetMode::COOP;
    std::string name = "PILOTO";
    std::string ip;              // vacia hasta que se escriba la del anfitrion
    std::string port_text = "45871";
    bool close = false;
    bool start_flight = false;   // el bucle principal arranca el vuelo
    bool permiso_modal = false;  // aviso de puerto antes de abrir la red

    void reset();
    void update(double dt);
    void handle_keys();
    void draw(int w, int h);

private:
    struct Layout {
        std::vector<Rectangle> r;    // un rectangulo por item
        Rectangle tab[2]{};
        Rectangle list{};            // zona de salas (pestana UNIRSE)
        Rectangle right{};           // panel de detalle
        float list_label_y = 0.0f;
        int slots = 1;
    };

    double t_ = 0.0;
    double scan_acc_ = 0.0;
    bool permiso_visto_ = false;   // el aviso de permisos sale una vez
    bool fw_block_ = false;        // macOS: "bloquear todas las conexiones entrantes"
    std::vector<DiscoveredSession> found_;
    DiscoveredSession target_;     // sala a la que se intenta entrar
    bool has_target_ = false;
    Osk osk_;
    int osk_row_ = -1;             // item (Kind) al que pertenece el teclado abierto
    std::string msg_;              // ultimo aviso local (IP vacia, etc.)
    double wait_t_ = 0.0;          // segundos intentando unirse sin respuesta
    bool ready() const { return net != nullptr && net->connected(); }
    bool offline() const { return net == nullptr || net->role() == NetRole::OFFLINE; }
    int session_slots(int h) const;
    std::vector<Item> items(int h) const;
    Layout layout(int w, int h) const;
    void clamp_sel(int h);
    void select_kind(Kind k, int h);
    bool item_enabled(const Item& it) const;
    static bool is_text_kind(Kind k) { return k == K_NAME || k == K_IP || k == K_PORT; }
    std::uint16_t current_port() const;
    void set_tab(Tab t, int h);
    void join_session(const DiscoveredSession& s);
    void activate(const Item& it, int h);
    void open_editor(Kind k, int first_char = 0);
    void cycle_mode(int dir);
    void begin_host();
    void begin_flight_if_host();
    void begin_join();
    void draw_tabs(const Layout& L, bool focus) const;
    void draw_item(const Item& it, Rectangle r, bool act, bool hover) const;
    void draw_session_card(const DiscoveredSession& s, Rectangle r, bool act, bool hover) const;
    void draw_create_panel(const Layout& L) const;
    void draw_join_panel(const Layout& L, int sel_session) const;
    void draw_warnings(float x, float y, float w) const;
};

// --------------------------------------------------------------------------
// Ajustes. Cada fila escribe DIRECTAMENTE en el simulador, sin copia
// intermedia: lo que se ve en pantalla es el estado real, no un reflejo que
// pueda desincronizarse.
class Settings {
public:
    Settings(Simulator& sim, Config& cfg) : sim_(sim), cfg_(cfg) { build(); }

    int sel = 0;
    bool close = false;
    void handle_keys();
    void draw(int w, int h) const;

private:
    struct Row {
        const char* label;
        std::function<std::string()> value;
        std::function<void(int)> cycle;
        const char* help;
    };

    struct Group { const char* title; int first, last; };

    Simulator& sim_;
    Config& cfg_;
    std::vector<Row> rows_;
    std::vector<Group> groups_;
    int tab_ = 0;        // grupo visible en la barra de pestanas
    int scroll_ = 0;

    void build();
    // Rectangulo de una fila. Lo usan el dibujo Y el raton, para que lo que
    // se ve y lo que responde sean el mismo rectangulo.
    Rectangle row_rect(int i, int w) const;
    // Reescribe el archivo. Se llama en cada cambio: son unos cientos de
    // bytes y evita perder los ajustes si el programa se cierra de golpe.
    void persist() const { cfg_.save(); }
};

}  // namespace su57
