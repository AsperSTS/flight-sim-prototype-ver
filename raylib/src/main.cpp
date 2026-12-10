// su57-sim · punto de entrada.
//
// Aqui vive lo unico que el resto del programa no debe conocer: la ventana,
// el reloj y los argumentos de la linea de ordenes. La simulacion entera esta
// en `app/sim_loop`, y no sabe que existe una ventana.
//
// Dos modos:
//
//   su57-sim                      vuela, con ventana
//   su57-sim --log v.bin --segundos 20
//                                 corre la fisica sin ventana y escribe un
//                                 registro binario de tamano fijo (logging.hpp)
//
// El modo por lotes existe para que cualquier analisis de la fisica sea
// REPRODUCIBLE con el mismo binario que se vuela, y no con un programa
// auxiliar que podria haberse quedado atras.

#include <raylib.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

// `SetConsoleOutputCP` vive en kernel32. Se declara a mano en vez de incluir
// <windows.h>: esa cabecera define `CloseWindow`, `ShowCursor` y `Rectangle`
// con enlace C, y los tres nombres chocan con los de raylib dentro del mismo
// programa. Con una sola funcion no merece la pena arrastrarla.
#if defined(_WIN32)
extern "C" __declspec(dllimport) int __stdcall SetConsoleOutputCP(unsigned int cp);
// Codigo de pagina UTF-8 de Windows. Esta en <windows.h> como CP_UTF8.
#ifndef CP_UTF8
#define CP_UTF8 65001u
#endif
#endif

#include "app/config.hpp"
#include "app/display.hpp"
#include "app/uinput.hpp"
#include "app/gamepad_fix.hpp"
#include "app/save_game.hpp"
#include "app/sim_loop.hpp"
#include "app/states.hpp"
#include "view/paths.hpp"
#include "view/theme.hpp"
#include "view/ui.hpp"

namespace {

struct Args {
    int width = 1720;
    int height = 1000;
    std::string log;
    double seconds = 0.0;      // >0 = por lotes, sin ventana
    int decimation = 1;
    bool on_runway = false;
    std::string shot;          // captura del ultimo fotograma
    double hour = -1.0;        // <0 = la del simulador (10:00)
    int camera = -1;           // <0 = la de por defecto (persecucion)
    double alt = -1.0;         // altitud de arranque en el aire [m]
    double north = 1e30;       // posicion norte de arranque [m]
    std::string screen;        // estado inicial forzado
    int weather = -1;          // preset meteorologico (0..4)
    bool clouds = false;
    bool width_set = false, height_set = false;
    double throttle = -1.0;    // gas forzado, para medir prestaciones
    bool afterburner = false;
    bool demo_weapons = false;
    int page = -1;             // pagina del panel (0-3)
    int aircraft = -1;         // 0 = su57, 1 = f22
    int net_host = 0;          // >0 = abrir sala en ese puerto
    std::string net_join;      // IP del anfitrion al que unirse
    int net_port = 45871;
};

Args parse(int argc, char** argv) {
    Args a;
    auto next = [&](int& i) -> const char* {
        return (i + 1 < argc) ? argv[++i] : "";
    };
    for (int i = 1; i < argc; ++i) {
        const char* s = argv[i];
        if (!std::strcmp(s, "--ancho")) { a.width = std::atoi(next(i)); a.width_set = true; }
        else if (!std::strcmp(s, "--alto")) { a.height = std::atoi(next(i)); a.height_set = true; }
        else if (!std::strcmp(s, "--log")) a.log = next(i);
        else if (!std::strcmp(s, "--segundos")) a.seconds = std::atof(next(i));
        else if (!std::strcmp(s, "--decimacion")) a.decimation = std::atoi(next(i));
        else if (!std::strcmp(s, "--pista")) a.on_runway = true;
        else if (!std::strcmp(s, "--gas")) a.throttle = std::atof(next(i));
        else if (!std::strcmp(s, "--postcombustion")) a.afterburner = true;
        else if (!std::strcmp(s, "--captura")) a.shot = next(i);
        else if (!std::strcmp(s, "--hora")) a.hour = std::atof(next(i));
        else if (!std::strcmp(s, "--altitud")) a.alt = std::atof(next(i));
        else if (!std::strcmp(s, "--norte")) a.north = std::atof(next(i));
        else if (!std::strcmp(s, "--pantalla")) a.screen = next(i);
        else if (!std::strcmp(s, "--clima")) a.weather = std::atoi(next(i));
        else if (!std::strcmp(s, "--nubes")) a.clouds = true;
        else if (!std::strcmp(s, "--demo-armas")) a.demo_weapons = true;
        else if (!std::strcmp(s, "--pagina")) a.page = std::atoi(next(i));
        else if (!std::strcmp(s, "--avion")) a.aircraft = (std::strcmp(next(i), "f22") == 0) ? 1 : 0;
        else if (!std::strcmp(s, "--camara")) a.camera = std::atoi(next(i));
        else if (!std::strcmp(s, "--net-host")) a.net_host = std::atoi(next(i));
        else if (!std::strcmp(s, "--net-join")) a.net_join = next(i);
        else if (!std::strcmp(s, "--net-puerto")) a.net_port = std::atoi(next(i));
        else if (!std::strcmp(s, "--ayuda") || !std::strcmp(s, "-h")) {
            std::printf(
                "uso: su57-sim [--ancho N] [--alto N] [--pista]\n"
                "              [--log RUTA [--segundos S] [--decimacion N]]\n"
                "              [--net-host PUERTO | --net-join IP [--net-puerto P]]\n");
            std::exit(0);
        }
    }
    return a;
}

// Coloca el avion donde pide la linea de ordenes, pero nunca DENTRO del
// terreno. Pedir 500 m de altitud a 20 km al norte es pedir estar enterrado
// en la ladera de una cordillera de 3 200 m; la fisica lo detecta
// como impacto en el primer paso, pero es un error del que lo pide, no del
// vuelo, y merece un aviso claro en vez de un choque inexplicable.
void place(su57::Simulator& sim, const Args& a) {
    if (a.north < 1e29) sim.dyn.pos.x = a.north;
    if (a.alt > 0.0) sim.dyn.pos.z = -a.alt;
    const double ground =
        sim.env.terrain.deck_height(sim.dyn.pos.x, sim.dyn.pos.y);
    const double margin = 150.0;
    if (-sim.dyn.pos.z < ground + margin) {
        std::fprintf(stderr,
                     "aviso: %.0f m queda por debajo del terreno (%.0f m) en "
                     "ese punto; se sube a %.0f m\n",
                     -sim.dyn.pos.z, ground, ground + margin);
        sim.dyn.pos.z = -(ground + margin);
    }
    // La telemetria tiene que reflejar la posicion nueva antes del primer
    // paso, o la ley de mandos arrancaria leyendo la altitud vieja.
    sim.dyn.prime(sim.controls, sim.tvc);
}

// --------------------------------------------------------------------------
// Corrida por lotes: sin ventana, sin dibujo, paso fijo. Es el modo que
// produce el archivo de registro para analisis externo.
int batch(const Args& a) {
    su57::Simulator sim;
    sim.start(a.on_runway);
    if (a.throttle >= 0.0) sim.controls.throttle = a.throttle;
    if (a.afterburner) sim.controls.afterburner = true;
    if (a.alt > 0.0 || a.north < 1e29) place(sim, a);
    if (!sim.logger.open(a.log, a.decimation)) {
        std::fprintf(stderr, "no se pudo abrir %s\n", a.log.c_str());
        return 1;
    }
    // Paso fijo exacto a 240 Hz: nada de reloj de pared, y nada del reparto
    // de subpasos del bucle de fotogramas. Dos corridas con los mismos
    // argumentos dan el mismo archivo.
    while (sim.dyn.t < a.seconds && !sim.dyn.crashed) {
        // El gas forzado se mantiene: `step_once` no lee teclado, pero la
        // ley de control puede tocar los mandos y hay que reafirmarlo.
        if (a.throttle >= 0.0) sim.controls.throttle = a.throttle;
        if (a.afterburner) sim.controls.afterburner = true;
        sim.step_once(su57::SIM_DT);
    }
    sim.logger.close();
    std::printf("%zu registros · t = %.3f s · %s\n", sim.logger.count(),
                sim.dyn.t, a.log.c_str());
    if (sim.dyn.crashed)
        std::printf("el avion se perdio: %s\n", sim.dyn.crash_reason.c_str());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
#if defined(_WIN32)
    // La consola de Windows usa la pagina de codigos local; los mensajes del
    // simulador llevan acentos y grados. Sin esto se ve basura en cmd.exe.
    SetConsoleOutputCP(CP_UTF8);
#endif
    const Args a = parse(argc, argv);
    if (!a.log.empty() && a.seconds > 0.0) return batch(a);

    // FLAG_WINDOW_HIGHDPI NO ES OPCIONAL EN UN MAC.
    //
    // En una pantalla Retina, GLFW crea un framebuffer del DOBLE de tamano
    // que la ventana (1720x1000 puntos -> 3440x2000 pixeles). Sin este flag,
    // raylib fija el viewport al tamano en PUNTOS y dibuja todo el programa
    // en la esquina inferior izquierda del framebuffer: exactamente un cuarto
    // de la superficie, con el resto sin tocar mostrando basura del buffer
    // anterior. Ese es el "cuarto de pantalla" y las "pantallas fantasma".
    // Los ajustes guardados mandan sobre los predeterminados, y los
    // argumentos de la linea de ordenes mandan sobre los ajustes: lo mas
    // explicito gana siempre.
    su57::Config cfg;
    // Si no habia archivo, se escribe uno con los predeterminados: asi el
    // usuario tiene algo que mirar y editar a mano desde el primer arranque.
    if (!cfg.load()) cfg.save();
    // El tamano de --ancho/--alto es solo para esta corrida (capturas,
    // benchmarks). No se escribe en su57-ajustes.json, o cada captura
    // cambiaria el tamano de la ventana del juego para siempre.
    const int win_w = a.width_set ? a.width : cfg.width;
    const int win_h = a.height_set ? a.height : cfg.height;

    unsigned flags = su57::display::platform_flags();
    // El posproceso dibuja la escena en un FBO sin MSAA. Pedir MSAA en la
    // ventana no da antialiasing en ese camino y solo cuesta memoria y ancho
    // de banda. Se deja para cuando el post esta apagado.
    if (cfg.msaa > 0 && !cfg.flight_fx) flags |= FLAG_MSAA_4X_HINT;
    // FLAG_VSYNC_HINT no se usa: con el posproceso en un FBO, el driver de
    // macOS encola frames y luego bloquea en las subidas de buffer, con p99
    // de 28-30 ms. Se mide mejor con vsync apagado y limite 0, y el modo
    // "vsync" se implementa como limite a la frecuencia real del monitor.
    SetConfigFlags(flags);
    int init_w = win_w, init_h = win_h;
    // Una resolucion guardada en otro monitor mas grande dejaba la ventana
    // fuera de pantalla. InitWindow aun no conoce el monitor: se recorta
    // justo despues, con el monitor ya detectado.
    InitWindow(init_w, init_h, "su57-sim");
    {
        int cw = win_w, ch = win_h;
        su57::display::clamp_to_monitor(cw, ch);
        if (cw != win_w || ch != win_h) SetWindowSize(cw, ch);
    }
    // Icono de ventana. GLFW solo lo aplica en Windows y Linux: en macOS el
    // Dock toma el icono del bundle .app (logo.icns, ver compilar.sh final),
    // asi que aqui no hace nada y tampoco estorba.
    {
        const std::string ruta = su57::resource_path("ui/logo.png");
        if (!ruta.empty()) {
            Image icono = LoadImage(ruta.c_str());
            if (icono.data != nullptr) {
                SetWindowIcon(icono);
                UnloadImage(icono);
            }
        }
    }
    // No se llama a SetWindowSize despues de crear la ventana: en macOS
    // Retina eso deja el viewport desplazado y una banda negra arriba. La
    // ventana se crea directamente con el tamano de su57-ajustes.json.
    // El tamano recomendado es 1280x720 puntos, que cabe en el monitor.
    // La tipografia del programa se carga con el contexto de OpenGL ya
    // creado; sin ventana, LoadFontEx no tiene donde subir el atlas.
    su57::ui::load();
    // Registrar GameSir G7 HE y mandos HID no listados en la tabla 2022 de GLFW
    su57::sync_unmapped_gamepads();
    // ESC no cierra la ventana: abre/cierra la pausa o vuelve atras.
    SetExitKey(KEY_NULL);
    // "vsync" = limitar a la frecuencia real del monitor. Sin vsync, manda
    // fps_limit (0 = sin limite). Medido en M1: el mismo frame da 106 fps
    // estables sin vsync y 78 con FLAG_VSYNC_HINT, con p99 mucho peor.
    int target_fps = cfg.fps_limit;
    if (cfg.vsync) {
        const int hz = GetMonitorRefreshRate(GetCurrentMonitor());
        target_fps = (hz > 1) ? hz : 60;
    }
    SetTargetFPS(target_fps);
    if (cfg.fullscreen) ToggleFullscreen();

    su57::Simulator sim;
    // El dispositivo de audio se abre con la ventana ya creada y se cierra
    // antes de destruirla. `--segundos` ni siquiera pasa por aqui: el modo
    // por lotes no debe abrir tarjeta de sonido.
    sim.sound.init();
    su57::LoadingScreen loading;
    su57::Menu menu;
    su57::PauseMenu pause_menu;
    su57::MultiplayerScreen multiplayer;
    su57::Settings settings(sim, cfg);
    multiplayer.net = &sim.net;
    if (a.aircraft >= 0) cfg.aircraft = a.aircraft;
    menu.arcade_mode = cfg.arcade_mode;
    menu.aircraft = cfg.aircraft;
    menu.refresh_save();
    su57::AppState state = su57::AppState::LOADING;
    su57::apply_config(cfg, sim);

    // La carga hace trabajo de verdad. El relieve de 4 millones de celdas es
    // lo unico que cuesta de verdad, y se reparte en tres pasadas: alturas,
    // lagos y drenaje. La barra avanza porque el trabajo avanza, y cada pasada
    // cabe en unos cientos de milisegundos en vez de congelar el arranque
    // varios segundos antes de que se vea nada.
    loading.add("RELIEVE 1/4 · ALTURAS",
                [&sim] { sim.env.terrain.prepare(1); });
    loading.add("RELIEVE 2/4 · LAGOS",
                [&sim] { sim.env.terrain.prepare(1); });
    loading.add("RELIEVE 3/4 · RIOS Y COSTA",
                [&sim] { sim.env.terrain.prepare(1); });
    loading.add("RELIEVE 4/4 · LUZ Y SOMBRAS",
                [&sim] { sim.env.terrain.prepare(1); });
    loading.add("ATMOSFERA ISA Y MODELO TERMICO",
                [&sim] { sim.dyn.prime(sim.controls, sim.tvc); });
    loading.add("MALLA DEL AVION Y TREN", [] {});
    loading.add("LEY DE MANDOS ELECTRICOS", [&sim] { sim.fbw.reset(); });
    loading.add("AERODROMOS", [&sim] { sim.airfields.build(); });
    loading.add("CONTACTOS DEL ESCENARIO",
                [&sim] { sim.prepare_contacts(); });
    loading.add("MAPA DEL ESCENARIO",
                [&sim] { sim.map.prepare(sim.env.terrain); });
    loading.add("EFEMERIDES SOLARES Y LUNARES",
                [&sim] { sim.tod.update(0.0); });
    loading.add("TERRENO · MALLAS DE DETALLE",
                [&sim] { sim.terrain_mesh.prepare(sim.dyn.pos, sim.tod); });
    loading.add("SISTEMA DE ARMAS", [&sim] { sim.weapons.reload(); });
    loading.add("SHADERS, POSPROCESO Y EFECTOS", [&sim] { sim.prepare_effects(); });
    loading.add("LISTO PARA VOLAR", [] {});

    // Con argumentos de escenario se salta el menu: quien los escribe ya
    // sabe lo que quiere.
    if (a.alt > 0.0 || a.north < 1e29 || a.seconds > 0.0 || a.on_runway)
        state = su57::AppState::FLIGHT;
    if (a.screen == "carga") state = su57::AppState::LOADING;
    else if (a.screen == "menu") state = su57::AppState::MENU;
    else if (a.screen == "ajustes") state = su57::AppState::SETTINGS;
    else if (a.screen == "multijugador") state = su57::AppState::MULTIPLAYER;
    else if (a.screen == "pausa") state = su57::AppState::PAUSED;
    else if (a.screen == "vuelo") state = su57::AppState::FLIGHT;
    else if (a.screen == "ayuda") {
        state = su57::AppState::FLIGHT;
        sim.show_help = true;
    }
    else if (a.screen == "mapa") { state = su57::AppState::FLIGHT; sim.map.open = true; }
    // El arranque directo a multijugador tambien pasa por el aviso de
    // permisos y por el primer sondeo de salas.
    if (state == su57::AppState::MULTIPLAYER) multiplayer.reset();

    // Si no se va a ver la pantalla de carga, sus tareas se ejecutan ahora:
    // el mundo, los aerodromos y los contactos tienen que existir antes del
    // primer paso de fisica. En el arranque normal las ejecuta el bucle, una
    // por fotograma.
    if (state != su57::AppState::LOADING && !loading.finished())
        loading.run_all();

    sim.start(a.on_runway);
    // Reposicionar DESPUES de start(): `prime` ya dejo la telemetria
    // coherente y mover el avion unos kilometros no la invalida, porque la
    // atmosfera y los mandos se recalculan en el primer paso.
    if (a.alt > 0.0 || a.north < 1e29) place(sim, a);
    if (a.weather >= 0) sim.env.set_weather(a.weather);
    if (a.clouds) sim.fx.clouds.enabled = true;
    if (a.hour >= 0.0) sim.tod.hour = a.hour;
    if (a.page >= 0) sim.hud.page = a.page % 4;
    if (a.camera >= 0)
        sim.cam.mode = static_cast<su57::FlightCamera::Mode>(a.camera % 4);
    if (a.throttle >= 0.0) sim.controls.throttle = a.throttle;
    if (a.afterburner) {
        sim.controls.throttle = 1.0;
        sim.controls.afterburner = true;
    }
    if (!a.log.empty()) sim.logger.open(a.log, a.decimation);

    // Multijugador directo por linea de ordenes: sirve para probar el duelo
    // sin pasar por el menu y para arrancar dos instancias en el mismo equipo.
    if (a.net_host > 0 || !a.net_join.empty()) {
        bool ok = false;
        if (a.net_host > 0) {
            sim.net.set_name("ANFITRION");
            ok = sim.net.host(static_cast<std::uint16_t>(a.net_host));
        } else {
            sim.net.set_name("PILOTO");
            ok = sim.net.join(a.net_join, static_cast<std::uint16_t>(a.net_port));
        }
        if (ok) {
            sim.start_net();
            state = su57::AppState::FLIGHT;
        } else {
            std::fprintf(stderr, "multijugador: %s\n", sim.net.status().c_str());
        }
    }

    // `--segundos` sin `--log` cierra la ventana sola: sirve para comprobar
    // que el render arranca y sostiene fotogramas sin tener que estar
    // delante de la maquina.
    int demo_pico = 0, demo_total = 0;
    const double limite = a.seconds;
    long fotogramas = 0;
    const double t0 = GetTime();
    // El promedio esconde justo lo que se nota. Un tiron de 40 ms cada
    // segundo apenas mueve la media, pero se ve. Lo que hay que mirar es la
    // COLA de la distribucion: el percentil 99 y el peor fotograma.
    std::vector<double> marcos;
    marcos.reserve(4096);
    bool quit = false;
    double gp_poll_acc = 0.0;

    while (!quit && !WindowShouldClose()) {
        if (limite > 0.0 && GetTime() - t0 >= limite) break;        // El paso de dibujo se acota: si la ventana se arrastra o el portatil
        // se duerme, GetFrameTime devuelve segundos enteros y la fisica
        // intentaria recuperarlos de golpe.
        const double dt = std::min(static_cast<double>(GetFrameTime()), 0.10);
        su57::uin::poll(dt);
        gp_poll_acc += dt;
        if (gp_poll_acc >= 1.0) {
            gp_poll_acc = 0.0;
            su57::sync_unmapped_gamepads();
        }
        if (limite > 0.0) marcos.push_back(GetFrameTime() * 1000.0);
        const int w = GetScreenWidth(), h = GetScreenHeight();

        // Demostracion de armamento: lanza un misil pronto y dispara el
        // canon un rato, para poder ver el impacto en una captura sin tener
        // que estar delante pulsando teclas.
        if (a.demo_weapons && state == su57::AppState::FLIGHT) {
            const double te = GetTime() - t0;
            static bool lanzado = false;
            if (!lanzado && te > 0.6) {
                sim.weapons.launch_missile(sim.dyn);
                lanzado = true;
            }
            sim.weapons.trigger(te > 1.0 && te < 2.4, sim.dyn, dt);
            static int pico_blasts = 0, total_blasts = 0, prev = 0;
            const int nb = static_cast<int>(sim.weapons.blasts.size());
            if (nb > prev) total_blasts += nb - prev;
            prev = nb;
            pico_blasts = std::max(pico_blasts, nb);
            demo_pico = pico_blasts;
            demo_total = total_blasts;
        }

        switch (state) {
        case su57::AppState::LOADING:
            loading.update(dt);
            if (loading.finished() && (GetKeyPressed() != 0
                                       || IsMouseButtonPressed(MOUSE_BUTTON_LEFT)))
                state = su57::AppState::MENU;
            break;

        case su57::AppState::MENU:
            if (a.aircraft >= 0) cfg.aircraft = a.aircraft;
    menu.arcade_mode = cfg.arcade_mode;
            menu.aircraft = cfg.aircraft;
            menu.update(dt);
            menu.handle_keys();
            if (menu.mode_changed) {
                menu.mode_changed = false;
                cfg.arcade_mode = menu.arcade_mode;
                sim.set_arcade_mode(cfg.arcade_mode);
                cfg.save();
            }
            if (menu.aircraft_changed) {
                menu.aircraft_changed = false;
                cfg.aircraft = menu.aircraft;
                sim.model_su57.set_aircraft(cfg.aircraft);
                cfg.save();
            }
            if (menu.action == su57::Menu::EXIT) {
                quit = true;
            } else if (menu.action == su57::Menu::OPEN_SETTINGS) {
                settings.close = false;
                sim.settings_in_flight = false;
                sim.settings_from_pause = false;
                state = su57::AppState::SETTINGS;
            } else if (menu.action == su57::Menu::OPEN_MULTIPLAYER) {
                multiplayer.reset();
                state = su57::AppState::MULTIPLAYER;
            } else if (menu.action == su57::Menu::CONTINUE_SAVE) {
                sim.net_leave();
                if (su57::load_flight(sim)) {
                    sim.autosave_acc = 0.0;
                    state = su57::AppState::FLIGHT;
                }
            } else if (menu.action == su57::Menu::START_RUNWAY
                       || menu.action == su57::Menu::START_AIR) {
                sim.net_leave();
                sim.start(menu.action == su57::Menu::START_RUNWAY);
                sim.autosave_acc = 0.0;
                state = su57::AppState::FLIGHT;
            }
            menu.action = su57::Menu::NONE;
            // ESC en el menu principal NO cierra el juego (solo la opcion SALIR).
            break;

        case su57::AppState::MULTIPLAYER:
            multiplayer.update(dt);
            multiplayer.handle_keys();
            if (multiplayer.start_flight) {
                multiplayer.start_flight = false;
                sim.start_net();
                sim.autosave_acc = 0.0;
                state = su57::AppState::FLIGHT;
            } else if (multiplayer.close) {
                multiplayer.close = false;
                sim.net.close();
                state = su57::AppState::MENU;
            }
            break;

        case su57::AppState::SETTINGS:
            settings.handle_keys();
            if (sim.net_mode) sim.net_tick(dt);
            if (settings.close) {
                settings.close = false;
                if (sim.settings_from_pause) {
                    state = su57::AppState::PAUSED;
                } else {
                    state = sim.settings_in_flight ? su57::AppState::FLIGHT
                                                   : su57::AppState::MENU;
                }
                sim.settings_in_flight = false;
                sim.settings_from_pause = false;
            }
            break;

        case su57::AppState::PAUSED:
            pause_menu.update(dt);
            pause_menu.handle_keys();
            // La pausa congela la fisica, pero la red no puede congelarse: si
            // no se sigue latiendo, el rival da la sesion por perdida.
            if (sim.net_mode) sim.net_tick(dt);
            if (pause_menu.action == su57::PauseMenu::RESUME) {
                state = su57::AppState::FLIGHT;
            } else if (pause_menu.action == su57::PauseMenu::SAVE_NOW) {
                if (su57::save_flight(sim)) {
                    pause_menu.flash("PARTIDA GUARDADA");
                    menu.refresh_save();
                } else {
                    pause_menu.flash("NO SE PUEDE GUARDAR CON EL AVION AVERIADO");
                }
            } else if (pause_menu.action == su57::PauseMenu::OPEN_SETTINGS) {
                sim.settings_in_flight = true;
                sim.settings_from_pause = true;
                settings.close = false;
                state = su57::AppState::SETTINGS;
            } else if (pause_menu.action == su57::PauseMenu::RESTART) {
                sim.start(false);
                sim.autosave_acc = 0.0;
                state = su57::AppState::FLIGHT;
            } else if (pause_menu.action == su57::PauseMenu::MAIN_MENU) {
                if (!sim.dyn.crashed && !sim.net_mode) su57::save_flight(sim);
                sim.net_leave();
                menu.refresh_save();
                state = su57::AppState::MENU;
            } else if (pause_menu.action == su57::PauseMenu::QUIT_APP) {
                if (!sim.dyn.crashed && !sim.net_mode) su57::save_flight(sim);
                sim.net.close();
                quit = true;
            }
            pause_menu.action = su57::PauseMenu::NONE;
            break;

        case su57::AppState::FLIGHT:
            sim.update(dt);
            if (!sim.paused && !sim.dyn.crashed && !sim.net_mode) {
                sim.autosave_acc += dt;
                if (sim.autosave_acc >= 60.0) {
                    sim.autosave_acc = 0.0;
                    if (su57::save_flight(sim)) sim.notify("AUTOGUARDADO");
                }
            }
            if (sim.quick_save_req) {
                sim.quick_save_req = false;
                if (sim.net_mode) {
                    sim.notify("NO SE GUARDA EN MULTIJUGADOR");
                } else {
                    sim.notify(su57::save_flight(sim)
                                   ? "PARTIDA GUARDADA (F9)"
                                   : "NO SE PUEDE GUARDAR AVERIADO");
                }
            }
            if (sim.open_pause) {
                sim.open_pause = false;
                pause_menu.reset();
                state = su57::AppState::PAUSED;
            } else if (sim.exit_to_menu) {
                sim.exit_to_menu = false;
                if (!sim.dyn.crashed && !sim.net_mode) su57::save_flight(sim);
                sim.net_leave();
                menu.refresh_save();
                state = su57::AppState::MENU;
            } else if (sim.open_settings) {
                sim.open_settings = false;
                sim.settings_in_flight = true;
                sim.settings_from_pause = false;
                settings.close = false;
                state = su57::AppState::SETTINGS;
            }
            break;
        }

        // Fuera del vuelo no hay motor. Sin esto, el ultimo regimen se queda
        // sonando en el menu porque nadie vuelve a llamar a `update`.
        sim.sound.set_active(state == su57::AppState::FLIGHT);

        su57::display::watcher().update();
        BeginDrawing();
        ClearBackground(su57::theme::VOID_);
        switch (state) {
        case su57::AppState::LOADING: loading.draw(w, h); break;
        case su57::AppState::MENU:    menu.draw(sim.mesh_air, sim.model_su57, w, h); break;
        case su57::AppState::MULTIPLAYER: multiplayer.draw(w, h); break;
        case su57::AppState::PAUSED:
            sim.draw(w, h);
            pause_menu.draw(sim, w, h);
            break;
        case su57::AppState::SETTINGS:
            if (sim.settings_in_flight) sim.draw(w, h);
            settings.draw(w, h);
            break;
        case su57::AppState::FLIGHT: {
            sim.draw(w, h);
            break;
        }
        }
        EndDrawing();
        ++fotogramas;
        // La captura va DESPUES de EndDrawing y ANTES de salir: es el unico
        // momento en que el ultimo fotograma esta en el buffer que se lee.
        if (limite > 0.0 && GetTime() - t0 >= limite) {
            if (!a.shot.empty()) TakeScreenshot(a.shot.c_str());
            break;
        }
    }

    sim.logger.close();
    // Cerrar la red antes que la ventana: manda el aviso de salida al rival y
    // libera el puerto UDP en el acto. El destructor tambien lo haria, pero
    // aqui es explicito y no depende del orden de destruccion.
    sim.net.close();
    cfg.save();
    sim.sound.shutdown();
    sim.model_su57.unload();
    su57::unload_sky_dome();
    menu.unload();
    su57::ui::unload();          // el atlas vive en la GPU
    const double transcurrido = GetTime() - t0;
    CloseWindow();
    std::printf("%ld fotogramas en %.2f s · %.1f fps · vuelo de %.1f s\n",
                fotogramas, transcurrido,
                fotogramas / std::max(transcurrido, 1e-9), sim.dyn.t);
    if (a.demo_weapons)
        std::printf("  armas: %d balas y %d misiles restantes · %d explosiones "
                    "(pico simultaneo %d)\n",
                    sim.weapons.rounds, sim.weapons.missiles_left,
                    demo_total, demo_pico);
    if (marcos.size() > 20) {
        // Se descartan los primeros: el primer fotograma teje los siete
        // anillos de golpe y no representa el vuelo.
        std::vector<double> m(marcos.begin() + 10, marcos.end());
        std::sort(m.begin(), m.end());
        const auto pick = [&m](double q) {
            return m[static_cast<std::size_t>(q * (m.size() - 1))];
        };
        // Donde cae el peor fotograma importa tanto como su valor: uno solo
        // al arrancar es el coste de calentar la cache y no se vuelve a ver;
        // repartidos por todo el vuelo, son tirones de verdad.
        std::size_t peor_i = 0;
        for (std::size_t i = 0; i < marcos.size(); ++i)
            if (marcos[i] > marcos[peor_i]) peor_i = i;
        std::printf("  fotograma ms:  mediana %.1f · p99 %.1f · peor %.1f"
                    " (nº %zu de %zu)  ·  >20 ms: %.1f %%  ·  >33 ms: %.2f %%\n",
                    pick(0.50), pick(0.99), m.back(), peor_i, marcos.size(),
                    100.0 * static_cast<double>(
                        std::count_if(m.begin(), m.end(),
                                      [](double v) { return v > 20.0; }))
                        / m.size(),
                    100.0 * static_cast<double>(
                        std::count_if(m.begin(), m.end(),
                                      [](double v) { return v > 33.0; }))
                        / m.size());
    }
    return 0;
}
