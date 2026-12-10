#pragma once
// Entrada unificada para los menus.
//
// Antes cada pantalla leia el teclado, el raton y el mando por su cuenta, y
// los tres tenian huecos: el stick analogico no navegaba (solo la cruceta), no
// habia repeticion al mantener pulsado y el teclado exigia pulsar una vez por
// paso. Aqui se calcula UNA vez por fotograma un "pulso" por direccion que
// junta cruceta + stick, con repeticion, y todas las pantallas lo consultan
// a traves de `pad_pressed` y `key`.

#include <raylib.h>

#include <cmath>

namespace su57 {
namespace uin {

struct State {
    double t = 0.0;
    bool pulse[4] = {false, false, false, false};   // 0 arriba 1 abajo 2 izq 3 der
    bool down[4] = {false, false, false, false};
    double next[4] = {0.0, 0.0, 0.0, 0.0};
    Vector2 last_mouse{-1.0f, -1.0f};
    bool mouse_moved = false;
};

inline State& st() {
    static State s;
    return s;
}

constexpr double STICK_ON = 0.55;    // histeresis: se activa a 0.55...
constexpr double STICK_OFF = 0.35;   // ...y se suelta por debajo de 0.35
constexpr double REPEAT_FIRST = 0.38;
constexpr double REPEAT_NEXT = 0.10;

// Una vez por fotograma, al principio del bucle principal.
inline void poll(double dt) {
    State& s = st();
    s.t += dt;
    const bool gp = IsGamepadAvailable(0);
    double ax = 0.0, ay = 0.0;
    if (gp) {
        ax = GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_X);
        ay = GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_Y);
    }
    const bool want[4] = {
        gp && (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_UP)
               || ay < -(s.down[0] ? STICK_OFF : STICK_ON)),
        gp && (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_DOWN)
               || ay > (s.down[1] ? STICK_OFF : STICK_ON)),
        gp && (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_LEFT)
               || ax < -(s.down[2] ? STICK_OFF : STICK_ON)),
        gp && (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_RIGHT)
               || ax > (s.down[3] ? STICK_OFF : STICK_ON)),
    };
    for (int i = 0; i < 4; ++i) {
        s.pulse[i] = false;
        if (want[i]) {
            if (!s.down[i]) { s.pulse[i] = true; s.next[i] = s.t + REPEAT_FIRST; }
            else if (s.t >= s.next[i]) { s.pulse[i] = true; s.next[i] = s.t + REPEAT_NEXT; }
        }
        s.down[i] = want[i];
    }
    const Vector2 m = GetMousePosition();
    s.mouse_moved = (std::fabs(m.x - s.last_mouse.x) > 0.5f
                     || std::fabs(m.y - s.last_mouse.y) > 0.5f);
    s.last_mouse = m;
}

// Sustituye a IsGamepadButtonPressed(0, b) en los menus. La cruceta y el
// stick izquierdo valen igual y repiten; el resto de botones, sin cambios.
inline bool pad_pressed(int b) {
    if (!IsGamepadAvailable(0)) return false;
    const State& s = st();
    switch (b) {
    case GAMEPAD_BUTTON_LEFT_FACE_UP:    return s.pulse[0];
    case GAMEPAD_BUTTON_LEFT_FACE_DOWN:  return s.pulse[1];
    case GAMEPAD_BUTTON_LEFT_FACE_LEFT:  return s.pulse[2];
    case GAMEPAD_BUTTON_LEFT_FACE_RIGHT: return s.pulse[3];
    default: return IsGamepadButtonPressed(0, b);
    }
}

// Tecla con repeticion al mantenerla: flechas y borrar no pueden exigir una
// pulsacion por paso.
inline bool key(int k) { return IsKeyPressed(k) || IsKeyPressedRepeat(k); }

inline bool mouse_moved() { return st().mouse_moved; }

}  // namespace uin
}  // namespace su57
