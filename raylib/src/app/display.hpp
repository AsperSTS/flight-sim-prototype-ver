#pragma once
// Ventana, DPI y resolucion.
//
// Por que existe este archivo. raylib 5.0 guarda su propia idea del tamano de
// la ventana y de la zona de dibujo (viewport), y la actualiza solo cuando GLFW
// avisa de un cambio de tamano. Si el framebuffer real no coincide con lo que
// raylib cree, el juego se dibuja en una porcion de la ventana y el raton
// apunta a otro sitio. Casos reales:
//
//  * Windows con FLAG_WINDOW_HIGHDPI: GLFW escala la ventana al DPI del monitor
//    (125 % -> una ventana de 1920x1080 pasa a 2400x1350, mas grande que el
//    monitor). raylib sigue creyendo 1920x1080: el menu sale cortado y en
//    vuelo el juego ocupa solo una esquina. Sin el flag, la ventana mide
//    exactamente lo pedido y todo coincide.
//  * macOS Retina: el framebuffer es el doble de la ventana. Aqui el flag SI
//    hace falta, pero raylib no recalcula el viewport hasta el primer evento de
//    tamano (el doble clic en la barra de titulo). Se provoca ese evento a
//    proposito unos fotogramas despues de crear la ventana.
//
// Las declaraciones de GLFW son las mismas que usa gamepad_fix.hpp: raylib
// enlaza GLFW estaticamente y no expone su cabecera.

#include <raylib.h>

#include <algorithm>

extern "C" {
void* glfwGetCurrentContext(void);
void glfwGetFramebufferSize(void* window, int* width, int* height);
void glfwGetWindowSize(void* window, int* width, int* height);
}

namespace su57 {
namespace display {

// Flags de ventana de ESTA plataforma. HIGHDPI solo en macOS (ver arriba).
inline unsigned platform_flags() {
    unsigned f = FLAG_WINDOW_RESIZABLE;
#if defined(__APPLE__)
    f |= FLAG_WINDOW_HIGHDPI;
#endif
    return f;
}

struct Sizes {
    int win_w = 0, win_h = 0;   // ventana, en unidades de GLFW
    int fb_w = 0, fb_h = 0;     // framebuffer real, en pixeles
};

inline Sizes query() {
    Sizes s;
    // GetWindowHandle() de raylib 5.0 devuelve el HWND/NSWindow nativo, no el
    // GLFWwindow*; el contexto actual si es el GLFWwindow.
    void* win = glfwGetCurrentContext();
    if (win == nullptr) return s;
    glfwGetWindowSize(win, &s.win_w, &s.win_h);
    glfwGetFramebufferSize(win, &s.fb_w, &s.fb_h);
    return s;
}

// Recorta una resolucion pedida a lo que cabe en el monitor actual. Una
// ventana mas grande que el monitor deja el menu cortado y es justo lo que
// ocurria con las resoluciones guardadas de otra maquina.
inline void clamp_to_monitor(int& w, int& h) {
    const int m = GetCurrentMonitor();
    const int mw = GetMonitorWidth(m), mh = GetMonitorHeight(m);
    if (mw <= 0 || mh <= 0) return;
    // Margen para el marco y la barra de titulo (no existe en pantalla completa).
    const int max_w = mw, max_h = std::max(480, mh - 80);
    if (w > max_w) w = max_w;
    if (h > max_h) h = max_h;
}

// Maquina de estados que repara el viewport de macOS. Se llama una vez por
// fotograma; cuando hay un cambio de resolucion pendiente tambien lo aplica,
// en dos tiempos, para que raylib reciba un evento de tamano de verdad.
struct Watcher {
    int frame = 0;
    int target_w = 0, target_h = 0;   // resolucion que se quiere
    int phase = 0;                    // 0 reposo, 1 empujada enviada
    int phase_frame = 0;
    bool log_done = false;
    int last_fix = -1000;

    // Pide una resolucion nueva. Se aplica en los proximos fotogramas.
    void request(int w, int h) {
        clamp_to_monitor(w, h);
        target_w = w; target_h = h;
        phase = 0; phase_frame = frame;
        pending = true;
    }
    // Pide solo reparar (sin cambiar el tamano).
    void request_fix() {
        const Sizes q = query();
        target_w = q.win_w > 0 ? q.win_w : GetScreenWidth();
        target_h = q.win_h > 0 ? q.win_h : GetScreenHeight();
        phase = 0; phase_frame = frame; pending = true;
    }

    void update() {
        ++frame;
        // Reparacion automatica: si el tamano real de la ventana difiere del
        // que cree raylib (macOS recorta la ventana al area visible sin avisar,
        // el usuario la arrastra a otro monitor...), se fuerza el evento. El
        // intervalo evita un bucle si el sistema se empena en otro tamano.
        if (!pending && !IsWindowFullscreen() && !IsWindowMinimized()
            && frame >= 3 && frame - last_fix >= 45) {
            const Sizes q = query();
            if (q.win_w > 0 && (q.win_w != GetScreenWidth() || q.win_h != GetScreenHeight())) {
                last_fix = frame;
                request_fix();
            }
        }
        if (!pending || IsWindowFullscreen()) {
            if (IsWindowFullscreen()) pending = false;
            report_once();
            return;
        }
        if (frame - phase_frame < 2) return;
        if (phase == 0) {
            // 1.er tiempo: un pixel de mas. Fuerza el evento de tamano.
            SetWindowSize(target_w + 1, target_h);
            phase = 1; phase_frame = frame;
        } else {
            // 2.o tiempo: el tamano pedido, ya con el viewport recalculado.
            SetWindowSize(target_w, target_h);
#if !defined(__APPLE__)
            // En Windows/Linux la ventana crece hacia abajo y a la derecha;
            // centrarla evita que el borde quede fuera del monitor.
            const int m = GetCurrentMonitor();
            const int mx = static_cast<int>(GetMonitorPosition(m).x);
            const int my = static_cast<int>(GetMonitorPosition(m).y);
            SetWindowPosition(mx + std::max(0, (GetMonitorWidth(m) - target_w) / 2),
                              my + std::max(0, (GetMonitorHeight(m) - target_h) / 2));
#endif
            phase = 0; pending = false;
            log_done = false;
        }
    }

    void report_once() {
        if (frame != 2 && frame != 12) return;
        const Sizes s = query();
        TraceLog(LOG_INFO,
                 "PANTALLA: ventana %dx%d, framebuffer %dx%d, raylib %dx%d (render %dx%d)",
                 s.win_w, s.win_h, s.fb_w, s.fb_h, GetScreenWidth(),
                 GetScreenHeight(), GetRenderWidth(), GetRenderHeight());
    }

private:
    bool pending = false;
};

inline Watcher& watcher() {
    static Watcher w;
    return w;
}

}  // namespace display
}  // namespace su57
