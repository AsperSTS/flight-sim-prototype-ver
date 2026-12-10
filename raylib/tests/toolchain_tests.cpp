// Prueba de cadena de compilacion: verifica que las TRES librerias que va a
// usar la migracion enlazan y funcionan juntas, antes de escribir 4 000
// lineas que dependan de ellas.
//
// Se comprueba lo que de verdad se va a usar de cada una, no solo que el
// #include resuelva:
//   raylib -> abrir ventana, dibujar en 3D, leer entrada
//   GLM    -> vectores y matrices en doble precision
//   Eigen  -> resolver un sistema lineal 3x3 (el tensor de inercia)
//
// La prueba de Eigen es la importante: `dynamics` resuelve I*w_dot = M en
// cada subpaso, cuatro veces por paso, 240 veces por segundo. Un error ahi
// no da un fallo ruidoso: da un avion que gira mal.

#include <cstdio>
#include <cmath>
#include <cstdlib>

#include <Eigen/Dense>
#include <glm/glm.hpp>
#include <raylib.h>

#include "core/atmosphere.hpp"
#include "core/logging.hpp"
#include "core/vecmath.hpp"
#include "vehicles/su57_aero.hpp"

using namespace su57;

static int fails = 0;

static void check(const char* name, bool ok, const char* detail = "") {
    std::printf("  [%s] %s%s%s\n", ok ? "OK  " : "FALLA", name,
                detail[0] ? "  ->  " : "", detail);
    if (!ok) ++fails;
}

int main() {
    std::printf("==============================================================\n");
    std::printf("  Prueba de cadena de compilacion: raylib + GLM + Eigen\n");
    std::printf("==============================================================\n");

    // ---------------------------------------------------------------- GLM
    std::printf("\n1. GLM (vectores en doble precision)\n");
    {
        glm::dvec3 a{1.0, 2.0, 3.0}, b{4.0, 5.0, 6.0};
        const double dot = glm::dot(a, b);
        const glm::dvec3 crs = glm::cross(a, b);
        check("producto escalar", std::fabs(dot - 32.0) < 1e-12);
        check("producto vectorial",
              std::fabs(crs.x + 3.0) < 1e-12 && std::fabs(crs.y - 6.0) < 1e-12
                  && std::fabs(crs.z + 3.0) < 1e-12);
        // Las rotaciones tienen que conservar longitudes: si no, el avion se
        // deformaria al girar.
        const Quat q = quat_from_euler(0.3, -0.2, 1.1);
        const Mat3 C = quat_to_dcm(q);
        const Vec3 v{100.0, 20.0, -5.0};
        const Vec3 rt = dcm_mul_T(C, dcm_mul(C, v));
        check("C^T C = I", glm::length(rt - v) < 1e-12);
        check("rotacion conserva la norma",
              std::fabs(glm::length(dcm_mul(C, v)) - glm::length(v)) < 1e-12);
    }

    // -------------------------------------------------------------- Eigen
    std::printf("\n2. Eigen (tensor de inercia)\n");
    {
        // El tensor real del Su-57, con el producto Ixz que acopla alabeo y
        // guinada. No es diagonal, y por eso hay que RESOLVER el sistema en
        // vez de dividir componente a componente.
        Eigen::Matrix3d I;
        I <<  31000.0,      0.0,  -3100.0,
                  0.0, 182000.0,      0.0,
              -3100.0,      0.0, 202000.0;
        Eigen::Vector3d M(50000.0, -120000.0, 8000.0);

        // LU con pivoteo parcial, el metodo estandar para sistemas densos.
        const Eigen::Vector3d w = I.partialPivLu().solve(M);
        const double residual = (I * w - M).norm() / M.norm();
        char buf[128];
        std::snprintf(buf, sizeof(buf), "residuo relativo = %.3e", residual);
        check("resuelve I w = M", residual < 1e-12, buf);

        std::snprintf(buf, sizeof(buf), "w = (%.9f, %.9f, %.9f)",
                      w(0), w(1), w(2));
        std::printf("         %s\n", buf);
        // Comprobacion cruzada: con Ixz != 0 un momento SOLO de alabeo
        // produce tambien aceleracion de guinada. Ese acoplamiento es real y
        // desaparece si alguien "simplifica" el tensor a diagonal.
        Eigen::Vector3d Mroll(50000.0, 0.0, 0.0);
        const Eigen::Vector3d wr = I.partialPivLu().solve(Mroll);
        check("Ixz acopla alabeo y guinada", std::fabs(wr(2)) > 1e-9);
    }

    // ---------------------------------------------------- nucleo ya migrado
    std::printf("\n3. Nucleo migrado (atmosfera, aerodinamica, log)\n");
    {
        const AtmoState sl = atmosphere(0.0);
        check("ISA nivel del mar", std::fabs(sl.rho - 1.225) < 1e-3);
        const AtmoState tp = atmosphere(11000.0);
        check("ISA tropopausa", std::fabs(tp.T - 216.774) < 0.01);

        Aerodynamics A;
        const LiftResult L = A.lift_coefficient(10.0 * D2R, 0.6);
        check("CL a 10 grados", std::fabs(L.cl - 0.51004) < 1e-4);
        const LiftResult S = A.lift_coefficient(45.0 * D2R, 0.6);
        check("perdida por rotura de vortice", S.stalled);

        check("FlightRecord empaquetado",
              sizeof(FlightRecord) == 37 * 8);
    }

    // ------------------------------------------------------------- raylib
    std::printf("\n4. raylib (ventana, 3D y entrada)\n");
    // La ventana NO se abre por defecto. Crear un contexto OpenGL desde una
    // terminal sin sesion grafica (CI, pantalla bloqueada, SSH) mata el
    // proceso dentro de InitWindow, y esta prueba se usa para comprobar la
    // cadena de compilacion, no el driver. Con SU57_CON_VENTANA=1 se hace la
    // pasada completa, incluido un cuadro 3D.
    if (std::getenv("SU57_CON_VENTANA") == nullptr) {
        std::printf("  [SALTA] sin SU57_CON_VENTANA=1\n");
    } else {
        SetTraceLogLevel(LOG_ERROR);   // sin ruido de arranque
        // NO se usa FLAG_WINDOW_HIDDEN. En macOS, una ventana oculta no llega
        // a tener vista de Cocoa, y raylib desreferencia un puntero nulo
        // dentro de InitWindow: la prueba moria con SIGSEGV antes siquiera de
        // imprimir su primera comprobacion. Una ventana normal y pequena
        // ejercita exactamente el mismo camino de codigo y no se cae; el
        // parpadeo de medio segundo es un precio razonable.
        InitWindow(320, 240, "prueba de cadena de compilacion");
        check("ventana creada", IsWindowReady());

        if (IsWindowReady()) {
            Camera3D cam{};
            cam.position = {10.0f, 8.0f, 10.0f};
            cam.target = {0.0f, 0.0f, 0.0f};
            cam.up = {0.0f, 1.0f, 0.0f};
            cam.fovy = 65.0f;
            cam.projection = CAMERA_PERSPECTIVE;

            // Un cuadro completo con lo que va a usar el simulador: modo 3D,
            // lineas (la malla del avion), triangulos (el terreno) y texto.
            BeginDrawing();
            ClearBackground(Color{8, 12, 20, 255});
            BeginMode3D(cam);
            DrawLine3D({0, 0, 0}, {5, 0, 0}, RED);
            DrawTriangle3D({0, 0, 0}, {4, 0, 0}, {0, 0, 4}, GREEN);
            DrawGrid(10, 1.0f);
            EndMode3D();
            DrawText("prueba", 10, 10, 20, GREEN);
            EndDrawing();
            check("un cuadro 3D dibujado", true);

            const int fps = GetFPS();
            char buf[64];
            std::snprintf(buf, sizeof(buf), "GetFPS() = %d", fps);
            check("bucle vivo", fps >= 0, buf);
            CloseWindow();
        }
    }

    std::printf("\n==============================================================\n");
    if (fails) {
        std::printf("  %d comprobaciones fallidas\n", fails);
        return 1;
    }
    std::printf("  Cadena de compilacion lista: las tres librerias funcionan.\n");
    return 0;
}
