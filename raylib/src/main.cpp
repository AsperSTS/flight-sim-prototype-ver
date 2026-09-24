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
//                                 registro binario que se lee de un tiron
//                                 con numpy.fromfile
//
// El modo por lotes existe para que cualquier analisis de la fisica sea
// REPRODUCIBLE con el mismo binario que se vuela, y no con un programa
// auxiliar que podria haberse quedado atras. Con el se valido la migracion
// contra el Python (1.7e-13 %) antes de congelarlo en notocar/.

#include <raylib.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>
#include <vector>

#include "app/config.hpp"
#include "app/sim_loop.hpp"
#include "app/states.hpp"
#include "view/theme.hpp"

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
        else if (!std::strcmp(s, "--camara")) a.camera = std::atoi(next(i));
        else if (!std::strcmp(s, "--ayuda") || !std::strcmp(s, "-h")) {
            std::printf(
                "uso: su57-sim [--ancho N] [--alto N] [--pista]\n"
                "              [--log RUTA [--segundos S] [--decimacion N]]\n");
            std::exit(0);
        }
    }
    return a;
}

// Coloca el avion donde pide la linea de ordenes, pero nunca DENTRO del
// terreno. Pedir 500 m de altitud a 20 km al norte es pedir estar enterrado
// en la ladera del volcan, que alli se eleva a 2 300 m; la fisica lo detecta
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
// produce el archivo que se compara con el Python.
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
    // de subpasos del bucle de fotogramas. El Python se conduce igual, asi
    // que las dos integraciones ven el mismo h y la comparacion significa
    // algo. Dos corridas con los mismos argumentos dan el mismo archivo.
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
    if (a.width_set) cfg.width = a.width;
    if (a.height_set) cfg.height = a.height;

    unsigned flags = FLAG_WINDOW_RESIZABLE | FLAG_WINDOW_HIGHDPI;
    if (cfg.msaa > 0) flags |= FLAG_MSAA_4X_HINT;
    if (cfg.vsync) flags |= FLAG_VSYNC_HINT;
    SetConfigFlags(flags);
    InitWindow(cfg.width, cfg.height, "su57-sim");
    // ESC no cierra la ventana: dentro del simulador vuelve al menu.
    SetExitKey(KEY_NULL);
    SetTargetFPS(cfg.fps_limit);
    if (cfg.fullscreen) ToggleFullscreen();

    su57::Simulator sim;
    su57::LoadingScreen loading;
    su57::Menu menu;
    su57::Settings settings(sim, cfg);
    su57::AppState state = su57::AppState::LOADING;
    su57::apply_config(cfg, sim);

    // La carga hace trabajo de verdad. El terreno y el bosque son lo unico
    // que cuesta: tejer la malla y subirla a la GPU. Hacerlo aqui, con la
    // barra a la vista, evita el tiron del primer fotograma de vuelo.
    loading.add("ATMOSFERA ISA Y MODELO TERMICO",
                [&sim] { sim.dyn.prime(sim.controls, sim.tvc); });
    loading.add("RELIEVE PROCEDURAL",
                [&sim] { sim.env.terrain.height(0.0, 0.0); });
    loading.add("MALLA DEL AVION Y TREN", [] {});
    loading.add("LEY DE MANDOS ELECTRICOS", [&sim] { sim.fbw.reset(); });
    loading.add("CONTACTOS DEL ESCENARIO",
                [&sim] { sim.contacts = su57::world_contacts(sim.env.terrain); });
    loading.add("EFEMERIDES SOLARES Y LUNARES",
                [&sim] { sim.tod.update(0.0); });
    loading.add("SISTEMA DE ARMAS", [&sim] { sim.weapons.reload(); });
    loading.add("LISTO PARA VOLAR", [] {});

    sim.start(a.on_runway);
    // Con argumentos de escenario se salta el menu: quien los escribe ya
    // sabe lo que quiere.
    if (a.alt > 0.0 || a.north < 1e29 || a.seconds > 0.0 || a.on_runway)
        state = su57::AppState::FLIGHT;
    if (a.screen == "carga") state = su57::AppState::LOADING;
    else if (a.screen == "menu") state = su57::AppState::MENU;
    else if (a.screen == "ajustes") state = su57::AppState::SETTINGS;
    else if (a.screen == "vuelo") state = su57::AppState::FLIGHT;
    else if (a.screen == "mapa") { state = su57::AppState::FLIGHT; sim.map.open = true; }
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
    if (!a.log.empty()) sim.logger.open(a.log, a.decimation);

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

    while (!WindowShouldClose()) {
        if (limite > 0.0 && GetTime() - t0 >= limite) break;
        // El paso de dibujo se acota: si la ventana se arrastra o el portatil
        // se duerme, GetFrameTime devuelve segundos enteros y la fisica
        // intentaria recuperarlos de golpe.
        const double dt = std::min(static_cast<double>(GetFrameTime()), 0.10);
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
            menu.update(dt);
            menu.handle_keys();
            if (menu.action == su57::Menu::OPEN_SETTINGS) {
                settings.close = false;
                state = su57::AppState::SETTINGS;
            } else if (menu.action != su57::Menu::NONE) {
                sim.start(menu.action == su57::Menu::START_RUNWAY);
                state = su57::AppState::FLIGHT;
            }
            menu.action = su57::Menu::NONE;
            if (IsKeyPressed(KEY_ESCAPE)) CloseWindow();
            break;

        case su57::AppState::SETTINGS:
            settings.handle_keys();
            if (settings.close) {
                settings.close = false;
                // Se vuelve a donde se venia: al menu antes de volar, al
                // vuelo si se abrio en marcha.
                state = sim.settings_in_flight ? su57::AppState::FLIGHT
                                               : su57::AppState::MENU;
                sim.settings_in_flight = false;
            }
            break;

        case su57::AppState::FLIGHT:
            sim.update(dt);
            if (sim.exit_to_menu) {
                sim.exit_to_menu = false;
                state = su57::AppState::MENU;
            } else if (sim.open_settings) {
                sim.open_settings = false;
                sim.settings_in_flight = true;
                settings.close = false;
                state = su57::AppState::SETTINGS;
            }
            break;
        }

        BeginDrawing();
        ClearBackground(su57::theme::VOID_);
        switch (state) {
        case su57::AppState::LOADING: loading.draw(w, h); break;
        case su57::AppState::MENU:    menu.draw(sim.mesh_air, w, h); break;
        case su57::AppState::SETTINGS:
            // Los ajustes abiertos en vuelo se dibujan SOBRE el mundo
            // congelado: se ve el efecto de cada cambio sin volver atras.
            if (sim.settings_in_flight) {
                sim.draw(w, h);
                DrawRectangle(0, 0, w, h, Color{3, 5, 4, 214});
            }
            settings.draw(w, h);
            break;
        case su57::AppState::FLIGHT: {
            sim.draw(w, h);
            // Con la sincronia vertical activada los fotogramas por segundo
            // estan clavados en 60 pase lo que pase, asi que NO sirven para
            // ver si un ajuste ha hecho algo. El tiempo de fotograma y el
            // numero de triangulos si: son la carga real.
            const double ms = GetFrameTime() * 1000.0;
            const Color c = ms > 20.0 ? su57::theme::RED_
                          : (ms > 14.0 ? su57::theme::AMBER
                                       : su57::theme::PHOS);
            DrawText(TextFormat("%2.0f FPS   %4.1f ms   %d k tri",
                                1.0 / std::max(GetFrameTime(), 1e-6f), ms,
                                sim.terrain_mesh.triangle_count() / 1000),
                     w - 260, 8, 16, c);
            break;
        }
        }
        EndDrawing();
        ++fotogramas;
        // La captura va DESPUES de EndDrawing: antes, el fotograma todavia
        // no esta en el buffer que se lee.
        if (!a.shot.empty() && limite > 0.0 && GetTime() - t0 >= limite)
            TakeScreenshot(a.shot.c_str());
    }

    sim.logger.close();
    cfg.save();
    menu.unload();
    const double transcurrido = GetTime() - t0;
    menu.unload();               // la textura del jet vive en la GPU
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
