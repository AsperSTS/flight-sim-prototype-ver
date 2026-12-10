// Prueba de la tabla de perfiles de mando. Sin mando, sin ventana y sin
// raylib: lo que se verifica es el texto SDL que se registra en GLFW.
//
// Importa porque un mapeo mal escrito no falla de forma visible: GLFW lo
// rechaza entero y el mando queda mudo, o lo acepta con los ejes cambiados y
// el avion responde a los controles equivocados. Aqui se fija por escrito que
// cada boton y cada eje cae donde se midio con el mando en la mano.

#include <cstdio>
#include <string>
#include <vector>

#include "app/gamepad_map.hpp"

using namespace su57;

static int fails = 0;

static void check(const char* nombre, bool ok) {
    std::printf("  [%s] %s\n", ok ? "OK  " : "FALLA", nombre);
    if (!ok) ++fails;
}

static bool contiene(const std::string& s, const char* trozo) {
    return s.find(trozo) != std::string::npos;
}

// Ninguna clave puede repetirse: si dos entradas escriben el mismo destino,
// la ultima gana y el resto se pierde sin avisar.
static bool sin_claves_repetidas(const std::string& m) {
    std::vector<std::string> vistas;
    std::size_t i = 0;
    while (i < m.size()) {
        std::size_t fin = m.find(',', i);
        if (fin == std::string::npos) fin = m.size();
        const std::size_t dp = m.find(':', i);
        if (dp != std::string::npos && dp < fin) {
            const std::string clave = m.substr(i, dp - i);
            for (const std::string& v : vistas)
                if (v == clave) return false;
            vistas.push_back(clave);
        }
        i = fin + 1;
    }
    return true;
}

int main() {
    std::printf("==============================================================\n");
    std::printf("  Perfiles de mando: GameSir X5 Lite en macOS y Windows\n");
    std::printf("==============================================================\n");

    // macOS: medido con el mando conectado. El GUID lleva la version 0x0100.
    const char* guid_mac = "03000000373500001611000000010000";
    const char* guid_win = "03000000373500001611000000000000";  // version 0x0000

    std::printf("\n-- macOS --\n");
    const PerfilMando mac = perfil_conocido(guid_mac, "GameSir-X5 Lite", 6, 23, 1, "Mac OS X");
    check("hay perfil", !mac.mapping.empty());
    check("A en b0", contiene(mac.mapping, "a:b0,"));
    check("B en b1", contiene(mac.mapping, "b:b1,"));
    check("X en b3", contiene(mac.mapping, "x:b3,"));
    check("Y en b4", contiene(mac.mapping, "y:b4,"));
    check("LB en b6", contiene(mac.mapping, "leftshoulder:b6,"));
    check("RB en b7", contiene(mac.mapping, "rightshoulder:b7,"));
    check("View en b10", contiene(mac.mapping, "back:b10,"));
    check("Menu en b11", contiene(mac.mapping, "start:b11,"));
    check("M en b12", contiene(mac.mapping, "guide:b12,"));
    check("L3 en b13", contiene(mac.mapping, "leftstick:b13,"));
    check("R3 en b14", contiene(mac.mapping, "rightstick:b14,"));
    check("stick izq en a0/a1", contiene(mac.mapping, "leftx:a0,lefty:a1,"));
    check("stick der en a2/a3", contiene(mac.mapping, "rightx:a2,righty:a3,"));
    check("gatillo izq analogico en a5", contiene(mac.mapping, "lefttrigger:a5,"));
    check("gatillo der analogico en a4", contiene(mac.mapping, "righttrigger:a4,"));
    check("cruz en el hat", contiene(mac.mapping, "dpup:h0.1,"));
    check("plataforma Mac OS X", contiene(mac.mapping, "platform:Mac OS X,"));
    check("sin claves repetidas", sin_claves_repetidas(mac.mapping));
    check("indices dentro de rango", mapping_cabe_en(mac.mapping, 6, 23, 1));

    // Windows: GLFW usa DirectInput, que manda Accelerator a la clase Y y
    // Brake a la clase Rz. Como X/Y y Z/Rz ya estan ocupados, los gatillos
    // acaban en ejes duplicados (lVY, lVRz), el stick derecho queda en a3/a4
    // y los gatillos solo son fiables como boton.
    std::printf("\n-- Windows --\n");
    const PerfilMando win = perfil_conocido(guid_win, "GameSir-X5 Lite", 6, 16, 1, "Windows");
    check("hay perfil", !win.mapping.empty());
    check("A en b0", contiene(win.mapping, "a:b0,"));
    check("View en b10", contiene(win.mapping, "back:b10,"));
    check("Menu en b11", contiene(win.mapping, "start:b11,"));
    check("stick izq en a0/a1", contiene(win.mapping, "leftx:a0,lefty:a1,"));
    check("stick der en a3/a4 (DirectInput)", contiene(win.mapping, "rightx:a3,righty:a4,"));
    check("gatillo izq en b8", contiene(win.mapping, "lefttrigger:b8,"));
    check("gatillo der en b9", contiene(win.mapping, "righttrigger:b9,"));
    check("plataforma Windows", contiene(win.mapping, "platform:Windows,"));
    check("sin claves repetidas", sin_claves_repetidas(win.mapping));
    check("indices dentro de rango", mapping_cabe_en(win.mapping, 6, 16, 1));

    // Si un driver no expone los ejes duplicados quedan cuatro ejes y el
    // stick derecho vuelve a a2/a3.
    const PerfilMando win4 = perfil_conocido(guid_win, "GameSir-X5 Lite", 4, 16, 1, "Windows");
    check("4 ejes: stick der en a2/a3", contiene(win4.mapping, "rightx:a2,righty:a3,"));
    check("4 ejes: indices dentro de rango", mapping_cabe_en(win4.mapping, 4, 16, 1));

    // El nombre sirve de respaldo si el driver cambia el GUID.
    const PerfilMando por_nombre = perfil_conocido("05000000000000000000000000000000",
                                                   "GameSir-X5 Lite", 6, 16, 1, "Windows");
    check("detecta por nombre si el GUID no casa", !por_nombre.mapping.empty());

    // La validacion tiene que cazar indices fuera de rango o el mando se muere.
    std::printf("\n-- Validacion --\n");
    check("eje fuera de rango rechazado", !mapping_cabe_en("x,leftx:a5,", 4, 16, 1));
    check("boton fuera de rango rechazado", !mapping_cabe_en("x,lefttrigger:b16,", 6, 16, 1));
    check("hat fuera de rango rechazado", !mapping_cabe_en("x,dpup:h1.1,", 6, 16, 1));
    check("limite aceptado", mapping_cabe_en("x,rightstick:b15,dpup:h0.1,", 6, 16, 1));
    check("cadena vacia rechazada", !mapping_cabe_en("", 6, 16, 1));

    // Nada de esto puede tocar al mando que ya tenia soporte nativo.
    std::printf("\n-- Sin regresiones --\n");
    check("GameSir G7 no cae en el perfil del X5 Lite",
          perfil_conocido("0300000037350000100f000000000000", "GameSir G7", 6, 15, 1, "Mac OS X")
              .mapping.empty());
    check("XInput no cae en el perfil del X5 Lite",
          perfil_conocido("78696e70757401000000000000000000", "XInput Pad", 6, 14, 0, "Windows")
              .mapping.empty());

    std::printf("\n==============================================================\n");
    if (fails) {
        std::printf("  %d comprobaciones fallidas\n", fails);
        return 1;
    }
    std::printf("  Perfiles de mando correctos.\n");
    return 0;
}
