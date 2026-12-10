#pragma once
// Perfiles SDL para mandos que no vienen en la tabla que trae GLFW.
//
// Este archivo es puro: no incluye raylib ni toca GLFW. Asi se puede probar
// el mapeo sin abrir ventana ni tener el mando conectado.
//
// El orden de los ejes NO es el mismo en cada plataforma, y para este mando
// la diferencia es grande:
//
//   macOS (IOKit)   los ejes llegan ordenados por usage: X, Y, Z, Rz, Brake,
//                   Accelerator. Es decir: sticks en a0..a3 y gatillos
//                   analogicos en a4 (derecho) y a5 (izquierdo).
//
//   Windows         GLFW enumera con DirectInput, y DirectInput decide el
//                   destino de cada eje por su "clase" (GUID_XAxis, GUID_YAxis,
//                   GUID_ZAxis, GUID_RxAxis, GUID_RyAxis, GUID_RzAxis). El
//                   descriptor de este mando trae X, Y, Z, Rz mas Brake y
//                   Accelerator de la pagina Simulation. DirectInput asigna
//                   Accelerator a la clase Y y Brake a la clase Rz, que ya
//                   estan ocupadas, asi que los manda a los duplicados lVY y
//                   lVRz. Resultado: seis ejes donde a1/a2 son el mismo Y y
//                   a4/a5 el mismo Rz, el stick derecho queda en a3/a4 y los
//                   gatillos solo son fiables como botones (b8 y b9).
//
// Por eso en Windows se usan los botones digitales del gatillo y el stick
// derecho en a3/a4, y en macOS los ejes analogicos.

#include <cstring>
#include <string>

namespace su57 {

struct PerfilMando {
    std::string mapping;    // cadena SDL_GameControllerDB, vacia si no hay perfil
    const char* nombre;     // nombre corto del perfil, para el registro
};

inline bool guid_empieza_por(const char* guid, const char* prefijo) {
    return std::strncmp(guid, prefijo, std::strlen(prefijo)) == 0;
}

// Comprueba que todos los indices de boton, eje y hat que usa la cadena
// existen en el mando. GLFW rechaza el mapeo entero si alguno se sale, y
// entonces el mando queda muerto sin decir por que.
inline bool mapping_cabe_en(const std::string& m, int ejes, int botones, int hats) {
    if (m.empty()) return false;
    std::size_t i = 0;
    while (i < m.size()) {
        // Cada entrada va separada por comas: "leftx:a0", "dpup:h0.1", ...
        std::size_t fin = m.find(',', i);
        if (fin == std::string::npos) fin = m.size();
        const std::size_t dos_puntos = m.find(':', i);
        if (dos_puntos != std::string::npos && dos_puntos < fin) {
            std::size_t j = dos_puntos + 1;
            if (j < fin && (m[j] == 'a' || m[j] == 'b' || m[j] == 'h')) {
                const char tipo = m[j++];
                if (j < fin && m[j] >= '0' && m[j] <= '9') {
                    int valor = 0;
                    while (j < fin && m[j] >= '0' && m[j] <= '9')
                        valor = valor * 10 + (m[j++] - '0');
                    if (tipo == 'a' && valor >= ejes) return false;
                    if (tipo == 'b' && valor >= botones) return false;
                    if (tipo == 'h' && valor >= hats) return false;
                }
            }
        }
        i = fin + 1;
    }
    return true;
}

// Devuelve el perfil del mando, o vacio si no lo conocemos y hay que usar las
// heuristicas por numero de ejes y botones.
inline PerfilMando perfil_conocido(const char* guid, const char* nombre_mando,
                                   int ejes, int botones, int hats,
                                   const char* plataforma) {
    // botones y hats se dejan como parametros para que la firma no cambie si
    // algun perfil futuro necesita distinguir variantes; hoy manda el GUID.
    (void)botones;
    (void)hats;
    if (!guid || !guid[0]) return {};

    std::string nombre = (nombre_mando && nombre_mando[0]) ? nombre_mando : "HID Gamepad";
    // Las comas rompen el formato CSV de la base de datos de SDL.
    for (char& c : nombre) if (c == ',') c = ' ';

    const std::string cabecera = std::string(guid) + "," + nombre + ",";

    // GameSir X5 Lite (incluye la edicion Zenless Zone Zero). El prefijo cubre
    // las dos versiones del GUID: macOS usa 0x0100 de version y Windows 0x0000.
    // El nombre entra como respaldo por si un driver cambia el GUID.
    const bool es_x5 = guid_empieza_por(guid, "03000000373500001611") ||
                       (nombre_mando && std::strstr(nombre_mando, "X5 Lite") != nullptr);
    if (es_x5) {
        if (std::strcmp(plataforma, "Windows") == 0) {
            // DirectInput: stick derecho en a3/a4 y gatillos como boton.
            // Si el sistema no expone los ejes duplicados solo habra cuatro
            // ejes y el stick derecho vuelve a a2/a3.
            const bool seis_ejes = (ejes >= 5);
            std::string m = cabecera +
                "a:b0,b:b1,back:b10,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,"
                "guide:b12,leftshoulder:b6,leftstick:b13,lefttrigger:b8,"
                "leftx:a0,lefty:a1,rightshoulder:b7,rightstick:b14,righttrigger:b9,";
            m += seis_ejes ? "rightx:a3,righty:a4," : "rightx:a2,righty:a3,";
            m += "start:b11,x:b3,y:b4,platform:Windows,";
            return {m, "GameSir X5 Lite (Windows)"};
        }

        // macOS medido: ejes X, Y, Z, Rz, Brake, Accelerator y gatillos
        // analogicos en a4 (derecho) y a5 (izquierdo).
        std::string m = cabecera +
            "a:b0,b:b1,back:b10,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,"
            "guide:b12,leftshoulder:b6,leftstick:b13,lefttrigger:a5,"
            "leftx:a0,lefty:a1,rightshoulder:b7,rightstick:b14,righttrigger:a4,"
            "rightx:a2,righty:a3,start:b11,x:b3,y:b4,platform:Mac OS X,";
        return {m, "GameSir X5 Lite (macOS)"};
    }

    return {};
}

}  // namespace su57
