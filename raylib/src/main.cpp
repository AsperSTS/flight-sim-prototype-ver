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
//                                 corre la fisica sin ventana y escribe el
//                                 registro binario que valida la migracion
//                                 contra el Python (numpy.fromfile)
//
// El modo por lotes existe para que la validacion sea REPRODUCIBLE con el
// mismo binario que se vuela, y no con un programa auxiliar que podria
// haberse quedado atras.

#include <raylib.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>

#include "app/sim_loop.hpp"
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
};

Args parse(int argc, char** argv) {
    Args a;
    auto next = [&](int& i) -> const char* {
        return (i + 1 < argc) ? argv[++i] : "";
    };
    for (int i = 1; i < argc; ++i) {
        const char* s = argv[i];
        if (!std::strcmp(s, "--ancho")) a.width = std::atoi(next(i));
        else if (!std::strcmp(s, "--alto")) a.height = std::atoi(next(i));
        else if (!std::strcmp(s, "--log")) a.log = next(i);
        else if (!std::strcmp(s, "--segundos")) a.seconds = std::atof(next(i));
        else if (!std::strcmp(s, "--decimacion")) a.decimation = std::atoi(next(i));
        else if (!std::strcmp(s, "--pista")) a.on_runway = true;
        else if (!std::strcmp(s, "--captura")) a.shot = next(i);
        else if (!std::strcmp(s, "--hora")) a.hour = std::atof(next(i));
        else if (!std::strcmp(s, "--altitud")) a.alt = std::atof(next(i));
        else if (!std::strcmp(s, "--norte")) a.north = std::atof(next(i));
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

// --------------------------------------------------------------------------
// Corrida por lotes: sin ventana, sin dibujo, paso fijo. Es el modo que
// produce el archivo que se compara con el Python.
int batch(const Args& a) {
    su57::Simulator sim;
    sim.start(a.on_runway);
    if (!sim.logger.open(a.log, a.decimation)) {
        std::fprintf(stderr, "no se pudo abrir %s\n", a.log.c_str());
        return 1;
    }
    // Paso fijo exacto a 240 Hz: nada de reloj de pared, y nada del reparto
    // de subpasos del bucle de fotogramas. El Python se conduce igual, asi
    // que las dos integraciones ven el mismo h y la comparacion significa
    // algo. Dos corridas con los mismos argumentos dan el mismo archivo.
    while (sim.dyn.t < a.seconds && !sim.dyn.crashed)
        sim.step_once(su57::SIM_DT);
    sim.logger.close();
    std::printf("%zu registros · t = %.3f s · %s\n", sim.logger.count(),
                sim.dyn.t, a.log.c_str());
    if (sim.dyn.crashed)
        std::printf("el avion se perdio: %s\n", sim.dyn.crash_reason.c_str());
    return 0;
}

// --------------------------------------------------------------------------
// Pantalla de carga. No hay nada que cargar que tarde (la malla del avion se
// construye en microsegundos), pero el primer terreno SI cuesta: se teje y se
// sube a la GPU dentro del primer draw. Mostrar algo antes evita que el
// programa parezca colgado.
void loading_screen(int w, int h) {
    BeginDrawing();
    ClearBackground(su57::theme::VOID_);
    const char* t1 = "SUKHOI SU-57";
    const char* t2 = "SISTEMA DE ANALISIS DE DINAMICA DE VUELO";
    const char* t3 = "TEJIENDO EL TERRENO";
    DrawText(t1, w / 2 - MeasureText(t1, 46) / 2, h / 2 - 70, 46,
             su57::theme::PHOS);
    DrawText(t2, w / 2 - MeasureText(t2, 12) / 2, h / 2 - 14, 12,
             su57::theme::PHOS_MID);
    DrawRectangle(w / 2 - 180, h / 2 + 20, 360, 1, su57::theme::PHOS_LOW);
    DrawText(t3, w / 2 - MeasureText(t3, 11) / 2, h / 2 + 34, 11,
             su57::theme::STEEL);
    EndDrawing();
}

}  // namespace

int main(int argc, char** argv) {
    const Args a = parse(argc, argv);
    if (!a.log.empty() && a.seconds > 0.0) return batch(a);

    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE);
    InitWindow(a.width, a.height, "su57-sim");
    SetTargetFPS(60);
    // ESC no cierra la ventana: dentro del simulador vuelve al menu.
    SetExitKey(KEY_NULL);

    loading_screen(GetScreenWidth(), GetScreenHeight());

    su57::Simulator sim;
    sim.start(a.on_runway);
    // Reposicionar DESPUES de start(): `prime` ya dejo la telemetria
    // coherente y mover el avion unos kilometros no la invalida, porque la
    // atmosfera y los mandos se recalculan en el primer paso.
    if (a.alt > 0.0) sim.dyn.pos.z = -a.alt;
    if (a.north < 1e29) sim.dyn.pos.x = a.north;
    if (a.hour >= 0.0) sim.tod.hour = a.hour;
    if (a.camera >= 0)
        sim.cam.mode = static_cast<su57::FlightCamera::Mode>(a.camera % 4);
    if (!a.log.empty()) sim.logger.open(a.log, a.decimation);

    // `--segundos` sin `--log` cierra la ventana sola: sirve para comprobar
    // que el render arranca y sostiene fotogramas sin tener que estar
    // delante de la maquina.
    const double limite = a.seconds;
    long fotogramas = 0;
    const double t0 = GetTime();

    while (!WindowShouldClose()) {
        if (limite > 0.0 && GetTime() - t0 >= limite) break;
        // El paso de dibujo se acota: si la ventana se arrastra o el portatil
        // se duerme, GetFrameTime devuelve segundos enteros y la fisica
        // intentaria recuperarlos de golpe.
        const double dt = std::min(static_cast<double>(GetFrameTime()), 0.10);
        sim.update(dt);
        if (sim.exit_to_menu) {
            sim.exit_to_menu = false;   // el menu llega en el siguiente paso
        }
        BeginDrawing();
        ClearBackground(su57::theme::VOID_);
        sim.draw(GetScreenWidth(), GetScreenHeight());
        DrawFPS(GetScreenWidth() - 88, 8);
        EndDrawing();
        ++fotogramas;
        // La captura va DESPUES de EndDrawing: antes, el fotograma todavia
        // no esta en el buffer que se lee.
        if (!a.shot.empty() && limite > 0.0 && GetTime() - t0 >= limite)
            TakeScreenshot(a.shot.c_str());
    }

    sim.logger.close();
    const double transcurrido = GetTime() - t0;
    CloseWindow();
    std::printf("%ld fotogramas en %.2f s · %.1f fps · vuelo de %.1f s\n",
                fotogramas, transcurrido,
                fotogramas / std::max(transcurrido, 1e-9), sim.dyn.t);
    return 0;
}
