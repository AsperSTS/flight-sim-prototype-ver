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
#include "net/net.hpp"
#include "sound/sound.hpp"
#include "view/daynight.hpp"
#include "view/hud.hpp"
#include "view/radar.hpp"
#include "view/renderer.hpp"
#include "view/sky.hpp"
#include "view/airfields.hpp"
#include "view/terrain_mesh.hpp"
#include "view/weather_fx.hpp"
#include "view/worldmap.hpp"
#include "vehicles/su57_mesh.hpp"
#include "vehicles/su57_model.hpp"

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
    // Reflejo del otro piloto humano para la IA del anfitrion (bots, SAM).
    // Solo lo rellena la red; la fisica propia nunca lo integra.
    FlightDynamics peer_dyn_;
    FlyByWire fbw;
    ThrustVectoring tvc;
    Controls controls;
    TimeOfDay tod{10.0};

    FlightCamera cam;
    TerrainMesh terrain_mesh;
    WireMesh mesh_air, mesh_gear;
    Su57Model model_su57;
    bool show_wireframe = false;
    bool ibl_reflections = true;
    bool flight_fx = true;
    bool aa = false;
    // Mando / Gamepad (GameSir G7 HE y mandos Xbox/estandar)
    bool gamepad_enabled = true;
    bool gamepad_invert_pitch = true;
    double gamepad_sensitivity = 1.0;
    double gamepad_deadzone = 0.06;
    bool arcade_mode = false;
    void set_arcade_mode(bool on);
    Hud hud;
    FlightLogger logger;
    WeaponSystem weapons;
    std::vector<Contact> contacts;
    Radar radar;
    WeatherFX fx;
    Airfields airfields;
    WorldMap map;
    SoundManager sound;
    bool show_radar = true;

    const UnitSystem* units = &METRICO;   // km/h por defecto

    bool paused = false;
    double time_scale = 1.0;
    bool show_forces = true;
    bool show_trail = true;
    bool show_help = false;
    bool show_wind_field = false;
    bool exit_to_menu = false;
    bool open_pause = false;
    bool quick_save_req = false;
    bool open_settings = false;
    bool settings_in_flight = false;
    bool settings_from_pause = false;
    double autosave_acc = 0.0;
    double panel_alpha = 0.62;
    std::string message;
    double message_t = 0.0;

    Simulator();

    // --- Multijugador ------------------------------------------------------
    // La sesion la posee el simulador para que el lobby y el vuelo compartan
    // el mismo socket. `start_net` arranca un duelo sin IA y separa a los dos
    // aviones; `net_tick` manda el estado propio y coloca al rival.
    NetSession net;
    bool net_mode = false;
    NetMode net_kind() const { return net.mode(); }
    // Marcador del duelo / por equipos (el cooperativo usa el de `weapons`).
    int net_kills = 0;
    int net_deaths = 0;
    void start_net();
    // Sale de la red y deja el simulador listo para volar en solitario.
    void net_leave();
    void net_tick(double dt);

    // Rellena la lista de contactos (portaaviones, torres, blancos, pistas).
    // Se llama desde la carga, cuando el relieve ya existe.
    void prepare_contacts();
    // Regenera el mundo con nueva semilla o preajuste (y sincroniza red).
    void rebuild_world(std::uint32_t seed, int preset);

    // Compila shaders y crea texturas de efectos antes del primer vuelo. Sin
    // esto, el primer disparo o el primer fotograma con post compilan en
    // mitad de la accion y se nota como un tiron.
    void prepare_effects();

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
    Shader blast_shader_{};
    Model blast_sphere_{};
    bool blast_gfx_ready_ = false;
    int loc_blast_view_ = -1;
    int loc_blast_time_ = -1;
    int loc_blast_prog_ = -1;
    std::size_t prev_blasts_ = 0;
    bool was_supersonic_ = false;
    bool prev_rwr_track_ = false;
    bool prev_locked_ = false;
    bool prev_flaps_ = false;
    bool prev_eng_fail_[2] = {false, false};
    int dmg_voice_stage_ = 0;        // 0 sano, 1 <65%, 2 <45%, 3 <25%
    bool out_ammo_said_ = false;
    bool out_msl_said_ = false;
    double rearm_cd_ = 0.0;
    double death_t_ = 0.0;
    double debrief_t_ = 0.0;
    double smoke_acc_ = 0.0;
    // Multijugador: estado del rival y temporizadores.
    int net_remote_id_ = 0;
    bool net_remote_was_alive_ = false;
    bool net_was_connected_ = false;
    double net_fire_acc_ = 0.0;
    double net_respawn_t_ = 0.0;
    int net_next_bot_ = 100;
    double net_bots_t_[2] = {0.0, 0.0};
    bool net_dead_ = false;
    double net_bot_fire_acc_ = 0.0;
    bool net_bots_seen_ = false;
    std::vector<Vec3> net_bot_prev_;
    void net_host_bots(double dt);
    void net_client_bots(double dt);
    void net_sync_peer_dyn();
    void net_ensure_remote();
    void net_strip_ai();
    void net_place_squad();
    void net_respawn();
    // Particulas: textura suave compartida por humo, fuego y destellos.
    Texture2D puff_tex_{};
    bool puff_ready_ = false;
    Shader post_shader_{};
    bool post_ready_ = false;
    int loc_post_[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
    // Bloom a media resolucion: bright pass + blur horizontal + blur vertical.
    Shader bloom_shader_{};
    RenderTexture2D bloom_a_{};
    RenderTexture2D bloom_b_{};
    bool bloom_ready_ = false;
    int loc_bloom_mode_ = -1;
    int loc_bloom_texel_ = -1;
    int loc_post_bloom_tex_ = -1;
    void draw_particles();
    void draw_fighter(const Bandit& bd);
    void draw_missile_model(const Vec3& pos, const Vec3& vel, int style);
    void draw_ground_targets();
    void draw_combat_ui(Rectangle view);
    void draw_death_screen(Rectangle view);
    void draw_debrief(Rectangle view);
    void ensure_post(int w, int h);
    void prepare_blast();
    void prepare_puff();

    std::vector<Vec3> trail_;
    double trail_acc_ = 0.0;
    struct VortexNode { Vec3 L, R; double strength; };
    std::vector<VortexNode> vortices_;
    double vortex_acc_ = 0.0;
    double last_space_ = -9.9;
    bool crash_sounded_ = false;
    bool shift_used_combo_ = false;
    bool gp_rt_seen_neg_ = false;
    bool gp_lt_seen_neg_ = false;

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
