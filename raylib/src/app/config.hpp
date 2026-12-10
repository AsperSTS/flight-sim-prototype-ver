#pragma once
// Ajustes persistentes.
//
// Se guardan en un archivo JSON plano junto al ejecutable. Es JSON escrito y
// leido a mano, sin biblioteca: el archivo son dos docenas de pares clave
// valor de tipos escalares, y arrastrar una dependencia entera para eso
// costaria mas de lo que ahorra.
//
// REGLA DEL MODULO: aqui NO se decide nada. Este archivo solo recuerda lo que
// el usuario eligio. Quien aplica cada valor es el modulo al que pertenece
// (la ventana, el terreno, el HUD), y por eso `apply` vive fuera.

#include <string>

namespace su57 {

struct Config {
    // --- Ventana y rendimiento -------------------------------------------
    int width = 1280;
    int height = 720;
    int fps_limit = 60;          // 0 = sin limite
    bool vsync = true;
    int msaa = 4;                // 0 o 4
    bool fullscreen = false;

    // --- Mundo ------------------------------------------------------------
    int terrain_rings = 7;       // distancia de vision
    double terrain_cell = 24.0;  // detalle cercano [m] (sin uso: lo fija el quadtree)
    bool texture = true;
    bool shading = true;
    bool haze = true;
    bool forest = true;
    bool clouds = true;
    int texture_bits = 32;       // profundidad de color de la textura
    int world_preset = 0;        // 0 cordillera, 1 himalaya, 2 canon rojo, 3 archipielago
    unsigned int world_seed = 1337u;

    // --- Vuelo ------------------------------------------------------------
    int units = 0;               // 0 metrico, 1 aeronautico, 2 imperial
    int weather = 0;
    double hour = 15.6;          // tarde dorada-azul con sombras dramaticas y brillo solar
    double g_tolerance = 1.0;
    bool arcade_mode = false;    // false = simulacion realista, true = arcade
    int aircraft = 0;            // 0 = Su-57 Felon, 1 = F-22 Raptor
    int ai_difficulty = 1;       // 0 = cadete, 1 = piloto, 2 = veterano, 3 = as

    // --- Interfaz ----------------------------------------------------------
    bool hud_panel = false;      // panel lateral visible al entrar en vuelo
    double panel_alpha = 0.62;   // opacidad del panel [0,1]
    double fov = 65.0;           // campo de vision base [grados]
    double cockpit_shift = 0.0;  // ojo en cabina: + adelante, - atras [m]
    int font_scale = 3;          // puntos anadidos a cada texto del HUD
    bool show_radar = true;
    bool show_forces = true;
    bool show_trail = true;

    // --- Audio ------------------------------------------------------------
    // El sonido no decide nada de la fisica: solo lee telemetria. Estos tres
    // volumenes existen porque el motor y la voz se juzgan por separado.
    double volume_master = 0.85;
    double volume_engine = 0.55;
    double volume_voice = 1.00;
    bool muted = false;
    int voice_language = 0;      // 0 ruso, 1 ingles, 2 sin voz

    // --- Calidad ----------------------------------------------------------
    // Preajuste de hardware. Escribe de golpe los campos de arriba, para que
    // nadie tenga que saber que significa cada uno para elegir bien.
    int quality = 2;             // 0 bajo, 1 medio, 2 alto, 3 ultra
    bool ambient_occlusion = true;
    bool ibl_reflections = true; // reflejos del cielo en cupula y titanio
    bool flight_fx = true;       // vortices de puntas y cono transonico Mach
    bool aa = true;              // FXAA en el posproceso (coste medido: ~2 fps)
    bool fov_effect = true;      // el campo de vision se abre con la velocidad

    // --- Mando / Gamepad (ej. GameSir G7 HE) -------------------------------
    bool gamepad_enabled = true;
    bool gamepad_invert_pitch = true; // tirar atras = morro arriba (real)
    double gamepad_sensitivity = 1.0; // 0.5 .. 1.6
    double gamepad_deadzone = 0.06;   // Hall Effect: zona muerta muy pequena

    static std::string path();
    bool load(const std::string& file = path());
    bool save(const std::string& file = path()) const;

    // Aplica el preajuste `quality` sobre los campos que dependen de el.
    void apply_quality();
};

}  // namespace su57
