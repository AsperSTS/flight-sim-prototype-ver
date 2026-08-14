#pragma once
// Maquina de estados de la aplicacion: CARGA -> MENU -> (AJUSTES) -> VUELO.
//
// Traduccion de pygame/src/app/states.py.
//
// Cada estado sabe actualizarse y dibujarse, y nada mas. El bucle principal
// solo pregunta cual esta activo. Anadir pantallas nuevas (seleccion de jet,
// informe de mision, editor de escenario) es escribir una clase mas, sin
// tocar ninguna de las existentes.

#include <raylib.h>

#include <functional>
#include <string>
#include <vector>

#include "app/sim_loop.hpp"

namespace su57 {

enum class AppState { LOADING, MENU, SETTINGS, FLIGHT };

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
// Menu de inicio: tres opciones, nada mas.
class Menu {
public:
    enum Action { NONE = -1, START_RUNWAY = 0, START_AIR = 1, OPEN_SETTINGS = 2 };

    int sel = 1;                     // por defecto: en el aire
    Action action = NONE;

    void update(double dt);
    void handle_keys();
    void draw(const WireMesh& jet, int w, int h);
    // Hay que llamarla ANTES de cerrar la ventana: la textura vive en la
    // GPU y liberarla sin contexto de OpenGL es un error.
    void unload();

private:
    double t_ = 0.0;
    Camera3D cam_{};
    // El jet se dibuja en su propia textura y no directamente en pantalla.
    // Si se dibujara en pantalla, la proyeccion usaria la relacion de
    // aspecto de la VENTANA y el recuadro solo recortaria un trozo de una
    // imagen centrada en otro sitio: el avion aparecia descuadrado y a
    // medias. Con textura propia, el encuadre es exacto.
    RenderTexture2D tex_{};
    bool has_tex_ = false;
};

// --------------------------------------------------------------------------
// Ajustes. Cada fila escribe DIRECTAMENTE en el simulador, sin copia
// intermedia: lo que se ve en pantalla es el estado real, no un reflejo que
// pueda desincronizarse.
class Settings {
public:
    explicit Settings(Simulator& sim) : sim_(sim) { build(); }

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

    Simulator& sim_;
    std::vector<Row> rows_;

    void build();
};

}  // namespace su57
