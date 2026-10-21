#pragma once
// Simulador de vuelo: un aparato en un mundo.
//
// El bucle y la ventana viven en
// `App`; aqui solo esta la simulacion y su dibujo.

#include <raylib.h>

#include <string>
#include <vector>

#include "combat/weapons.hpp"
#include "control/fbw.hpp"
#include "core/dynamics.hpp"
#include "core/environment.hpp"
#include "core/logging.hpp"
#include "view/daynight.hpp"
#include "view/hud.hpp"
#include "view/radar.hpp"
#include "view/renderer.hpp"
#include "view/scenery.hpp"
#include "view/sky.hpp"
#include "view/airfields.hpp"
#include "view/terrain_mesh.hpp"
#include "view/weather_fx.hpp"
#include "view/worldmap.hpp"
#include "vehicles/su57_mesh.hpp"

namespace su57 {

// La fisica corre a 240 Hz pase lo que pase con los fotogramas. Si el dibujo
// se ralentiza se ejecutan mas subpasos, nunca un paso mas largo: un dt
// grande en un avion inestable con 250 gr/s de alabeo hace explotar la
// integracion.
inline constexpr double SIM_HZ = 240.0;
inline constexpr double SIM_DT = 1.0 / SIM_HZ;
inline constexpr int MAX_SUBSTEPS = 12;   // evita la espiral de la muerte

class Simulator {
public:
    Environment env;
    FlightDynamics dyn;
    FlyByWire fbw;
    ThrustVectoring tvc;
    Controls controls;
    TimeOfDay tod{10.0};

    FlightCamera cam;
    TerrainMesh terrain_mesh;
    PineForest forest;
    WireMesh mesh_air, mesh_gear;
    Hud hud;
    FlightLogger logger;
    WeaponSystem weapons;
    std::vector<Contact> contacts;
    Radar radar;
    WeatherFX fx;
    Airfields airfields;
    WorldMap map;
    bool show_radar = true;

    const UnitSystem* units = &METRICO;   // km/h por defecto

    bool paused = false;
    double time_scale = 1.0;
    bool show_forces = true;
    bool show_trail = true;
    bool show_help = false;
    bool show_wind_field = false;
    bool exit_to_menu = false;
    // Los ajustes se abren en marcha (tecla O, o el boton de arriba a la
    // derecha) y devuelven al vuelo, no al menu.
    bool open_settings = false;
    bool settings_in_flight = false;
    // Panel superpuesto sobre la vista completa, o partiendo la pantalla.
    bool panel_overlay = false;
    double panel_alpha = 0.70;
    std::string message;
    double message_t = 0.0;

    Simulator();

    void start(bool on_runway);
    void handle_input(double dt);
    void update(double frame_dt);
    void draw(int screen_w, int screen_h);
    // Avanzan solo la fisica: son publicas porque la corrida por lotes
    // las usa sin ventana, sin mandos y sin dibujo. `step_once` integra con
    // el paso que se le da; `physics` reparte un dt de fotograma en subpasos.
    void step_once(double h);
    void physics(double dt);
    void notify(const std::string& text) { message = text; message_t = 2.6; }
    // Zona pulsable de los ajustes, arriba a la derecha. La expone el
    // simulador y la dibuja el HUD: un solo sitio define donde esta.
    Rectangle settings_button() const;

    double fps_physics() const { return SIM_HZ; }

private:
    // El mundo se dibuja aqui y no directo a la pantalla: hace falta para
    // poder releerlo (desenfoque por G) sin traerlo a la CPU.
    RenderTexture2D scene_tex_{};
    bool scene_ready_ = false;
    // Tubo de rayos catodicos: se regenera solo si cambia el tamano de la vista.
    Texture2D crt_tex_{};
    bool crt_ready_ = false;

    std::vector<Vec3> trail_;
    double trail_acc_ = 0.0;
    double last_space_ = -9.9;

    void draw_scene(Rectangle view);
    void draw_status_bar(Rectangle view, int screen_h);
    void draw_crash_banner(Rectangle view);
    void draw_forces();
    void draw_wind_field();
    void draw_carrier();
    void draw_horizon();
    void draw_weapons();
    void key_events();
};

}  // namespace su57
