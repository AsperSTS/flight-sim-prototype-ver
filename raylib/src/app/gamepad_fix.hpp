#pragma once
// Auto-registro de mandos USB HID no incluidos en la tabla 2022 de GLFW 3.3.8
// (en particular GameSir G7 HE / G7 SE / Xbox One & Series HID en macOS).
//
// Raylib 5.0 enlaza GLFW estaticamente; cuando un mando esta conectado
// (`glfwJoystickPresent == 1`) pero su GUID no esta en `mappings.h`,
// `glfwGetGamepadState` devuelve todo ceros. Aqui construimos y registramos
// el mapeo SDL al vuelo via `SetGamepadMappings` usando el GUID real del mando.
//
// Los perfiles que conocemos de antemano viven en `gamepad_map.hpp`; las
// heuristicas por numero de ejes y botones quedan como red de seguridad para
// mandos que no estan en la lista.

#include <raylib.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "gamepad_map.hpp"

extern "C" {
int glfwJoystickPresent(int jid);
int glfwJoystickIsGamepad(int jid);
const char* glfwGetJoystickGUID(int jid);
const char* glfwGetJoystickName(int jid);
const float* glfwGetJoystickAxes(int jid, int* count);
const unsigned char* glfwGetJoystickButtons(int jid, int* count);
const unsigned char* glfwGetJoystickHats(int jid, int* count);
}

namespace su57 {

// Perfiles de reserva por forma del mando, para lo que no este en la lista.
inline std::string mapeo_por_forma(const std::string& cabecera,
                                   int n_axes, int n_btns, int n_hats,
                                   const char* plat) {
    if (n_btns >= 15 && n_axes >= 6 && n_hats >= 1) {
        // Perfil exacto de GameSir G7 HE / Xbox One & Series HID en macOS:
        // 15 botones (b0..b14), 1 hat (h0), 6 ejes (a0..a3 sticks, a4 RT, a5 LT)
        return cabecera +
            "a:b0,b:b1,back:b10,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,"
            "guide:b12,leftshoulder:b6,leftstick:b13,lefttrigger:a5,leftx:a0,lefty:a1,"
            "rightshoulder:b7,rightstick:b14,righttrigger:a4,rightx:a2,righty:a3,"
            "start:b11,x:b3,y:b4,platform:" + plat + ",";
    }
    if (n_btns >= 10 && n_axes >= 4) {
        // Perfil generico HID para mandos de 10-14 botones
        const char* trig = (n_axes >= 6) ? "lefttrigger:a4,righttrigger:a5,"
                                         : "lefttrigger:b6,righttrigger:b7,";
        const char* dpad = (n_hats >= 1)
            ? "dpdown:h0.4,dpleft:h0.8,dpright:h0.2,dpup:h0.1,"
            : "dpdown:b12,dpleft:b13,dpright:b14,dpup:b11,";
        return cabecera +
            "a:b0,b:b1,x:b2,y:b3,leftshoulder:b4,rightshoulder:b5,"
            "back:b8,start:b9,leftstick:b10,rightstick:b11," +
            std::string(dpad) + "leftx:a0,lefty:a1,rightx:a2,righty:a3," +
            trig + "platform:" + plat + ",";
    }
    return {};
}

inline void sync_unmapped_gamepads() {
#if defined(__APPLE__)
    const char* plat = "Mac OS X";
#elif defined(_WIN32)
    const char* plat = "Windows";
#else
    const char* plat = "Linux";
#endif

    for (int jid = 0; jid < 4; ++jid) {
        if (!glfwJoystickPresent(jid)) continue;
        // Si GLFW ya lo reconoce como gamepad (XInput en Windows, mandos con
        // GUID en la tabla) no se toca: es soporte nativo y andaba bien.
        if (glfwJoystickIsGamepad(jid)) continue;

        const char* guid = glfwGetJoystickGUID(jid);
        const char* name = glfwGetJoystickName(jid);
        if (!guid || !guid[0]) continue;

        int n_axes = 0, n_btns = 0, n_hats = 0;
        glfwGetJoystickAxes(jid, &n_axes);
        glfwGetJoystickButtons(jid, &n_btns);
        glfwGetJoystickHats(jid, &n_hats);

        std::string safe_name = (name && name[0]) ? name : "HID Gamepad";
        for (char& ch : safe_name) if (ch == ',') ch = ' ';
        const std::string cabecera = std::string(guid) + "," + safe_name + ",";

        // Candidatos en orden: perfil conocido del mando y luego forma.
        std::vector<PerfilMando> candidatos;
        PerfilMando conocido = perfil_conocido(guid, name, n_axes, n_btns, n_hats, plat);
        if (!conocido.mapping.empty()) candidatos.push_back(conocido);

        std::string por_forma = mapeo_por_forma(cabecera, n_axes, n_btns, n_hats, plat);
        if (!por_forma.empty()) {
            // No repetir el mismo texto dos veces.
            bool repetido = false;
            for (const PerfilMando& c : candidatos) if (c.mapping == por_forma) repetido = true;
            if (!repetido) candidatos.push_back({por_forma, "forma por ejes/botones"});
        }

        if (candidatos.empty()) {
            std::printf("MANDO: sin perfil para [%s] (guid=%s, ejes=%d, botones=%d, hats=%d)\n",
                        safe_name.c_str(), guid, n_axes, n_btns, n_hats);
            continue;
        }

        for (const PerfilMando& c : candidatos) {
            // Un indice fuera de rango hace que GLFW rechace el mapeo completo
            // y el mando se queda mudo, sin mensaje. Mejor saltarlo y probar
            // el siguiente candidato.
            if (!mapping_cabe_en(c.mapping, n_axes, n_btns, n_hats)) {
                std::printf("MANDO: perfil [%s] descartado, pide ejes/botones/hats que el mando no tiene\n",
                            c.nombre);
                continue;
            }
            const int ok = SetGamepadMappings(c.mapping.c_str());
            if (!ok) {
                std::printf("MANDO: mapeo FALLO para [%s] con perfil [%s]\n",
                            safe_name.c_str(), c.nombre);
                continue;
            }
            // Verificar que GLFW lo acepto de verdad, no solo que la cadena se
            // parseara.
            const bool activo = glfwJoystickIsGamepad(jid) != 0;
            std::printf("MANDO: mapeo %s para [%s] con perfil [%s] "
                        "(guid=%s, ejes=%d, botones=%d, hats=%d)\n",
                        activo ? "OK" : "SIN EFECTO", safe_name.c_str(), c.nombre,
                        guid, n_axes, n_btns, n_hats);
            if (activo) break;
        }
    }
}

inline int first_gamepad() {
    for (int i = 0; i < 4; ++i)
        if (IsGamepadAvailable(i)) return i;
    return -1;
}

}  // namespace su57
