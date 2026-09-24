#pragma once
// HUD y panel lateral.
//
// Traduccion de notocar/pygame/src/view/hud.py, con la misma jerarquia visual y los
// mismos simbolos.
//
// Los tres simbolos que importan:
//   CRUZ FIJA        hacia donde APUNTA el morro
//   CIRCULO CON ALAS hacia donde SE MUEVE de verdad
// La separacion vertical entre ambos ES el angulo de ataque, dibujado a
// escala. La horizontal es el derrape mas la deriva por viento. El avion
// nunca va exactamente a donde apunta, y eso es lo que el HUD hace visible.

#include <raylib.h>

#include "core/dynamics.hpp"
#include "view/renderer.hpp"
#include "view/units.hpp"

namespace su57 {

class Simulator;   // el HUD lee del simulador, nunca lo modifica

class Hud {
public:
    static constexpr int PANEL_W = 356;
    // El panel crece con la letra: si no, el texto ampliado se saldria por
    // el borde derecho justo donde estan los numeros.
    int panel_w() const { return PANEL_W + font_scale * 16; }
    // La parte de la pantalla que es MUNDO y no panel. Un solo sitio la
    // calcula. Antes el simulador usaba su propia cuenta con el ancho base
    // del panel, sin sumar el aumento de letra, y el radar, el sol y los
    // avisos se dibujaban 48 px dentro del panel; en modo superpuesto no se
    // enteraban de que la vista ocupaba toda la pantalla.
    Rectangle view_rect(bool overlay, int screen_w, int screen_h) const {
        const float x0 = (overlay || !show_panel)
                         ? 0.0f : static_cast<float>(panel_w());
        return Rectangle{x0, 0.0f, static_cast<float>(screen_w) - x0,
                         static_cast<float>(screen_h)};
    }

    int page = 0;    // 0 fuerzas, 1 aero, 2 energia, 3 sistemas
    // Puntos que se suman a CADA tamano de texto. El panel se diseno con una
    // tipografia de 9 a 13 px, que en una pantalla de 1600 de ancho se lee
    // justo; en una Retina grande, no. Sumar en vez de multiplicar mantiene
    // la jerarquia entre titulos y datos.
    int font_scale = 3;
    // El panel se puede quitar entero (tecla TAB) para volar a pantalla
    // completa sin nada delante.
    bool show_panel = true;

    void draw(const Simulator& sim, int screen_w, int screen_h);

private:
    void panel(const Simulator& sim, int h);
    void basics(const Telemetry& t, const UnitSystem& u, int& y);
    void page_forces(const Telemetry& t, int& y);
    void page_aero(const Telemetry& t, int& y);
    void page_energy(const Telemetry& t, const UnitSystem& u, int& y);
    void page_systems(const Simulator& sim, int& y);
    void alerts(const Telemetry& t, int h);

    void symbology(const Simulator& sim, Rectangle view);
    void tapes(const Telemetry& t, const UnitSystem& u, Rectangle view);
    void cockpit_panel(const Simulator& sim, Rectangle view);
    void gloc_overlay(const Telemetry& t, Rectangle view);
    void help_overlay(Rectangle view);

    // Primitivas de estilo, equivalentes a las de theme.py
    int row(int y, const char* label, const char* value, const char* unit,
            Color col);
    int vec_row(int y, Color c, const char* label, const char* value,
                const char* unit);
    int section(int y, const char* num, const char* title);
    int note(int y, const char* line);
    void seg_bar(int x, int y, int w, double frac, Color col,
                 double warn = 1.01, int segments = 26, int h = 4);
    void center_bar(int x, int y, int w, double frac, Color col);
};

}  // namespace su57
