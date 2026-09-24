#pragma once
// Tema visual: terminal de fosforo, brutalismo sovietico.
//
// Traduccion de notocar/pygame/src/view/theme.py. Los valores RGB son identicos.
//
// Reglas del estilo, para que todo el programa las respete:
//   1. Negro absoluto de fondo. La luz solo la emiten los datos.
//   2. Cuatro tintas y ninguna mas: fosforo verde (nominal), ambar
//      (atencion), cian (referencia y aire), rojo (peligro). Hueso para
//      titulos.
//   3. Nada de esquinas redondeadas ni degradados suaves. Rectangulos,
//      reglas y bloques.
//   4. Todo en mayusculas y sin acentos, como un teletipo de 1980.
//   5. Las barras no son continuas: son segmentos discretos, como un
//      vumetro de diodos.

#include <raylib.h>

namespace su57 {
namespace theme {

// Se declaran como funciones constexpr y no como constantes globales porque
// `Color` de raylib se inicializa con lista y algunos compiladores se quejan
// de constantes globales no triviales en cabeceras.
constexpr Color rgb(unsigned char r, unsigned char g, unsigned char b,
                    unsigned char a = 255) {
    return Color{r, g, b, a};
}

// --- Tintas ---------------------------------------------------------------
constexpr Color VOID_     = rgb(3, 5, 4);        // fondo absoluto
constexpr Color INK       = rgb(8, 11, 9);       // fondo de panel
constexpr Color INK_HI    = rgb(14, 20, 16);     // fila resaltada
constexpr Color GRID      = rgb(18, 26, 21);     // rejilla muy tenue

constexpr Color PHOS      = rgb(0, 255, 102);    // valor nominal
constexpr Color PHOS_MID  = rgb(0, 176, 74);
constexpr Color PHOS_DIM  = rgb(0, 104, 46);
constexpr Color PHOS_LOW  = rgb(0, 58, 28);

constexpr Color AMBER     = rgb(255, 178, 0);    // atencion
constexpr Color AMBER_DIM = rgb(150, 104, 0);

constexpr Color CYAN_     = rgb(0, 212, 255);    // referencia, aire
constexpr Color CYAN_DIM  = rgb(0, 112, 136);

constexpr Color RED_      = rgb(255, 48, 32);    // peligro
constexpr Color RED_DIM   = rgb(140, 26, 18);

constexpr Color BONE      = rgb(226, 230, 214);  // maxima jerarquia
constexpr Color STEEL     = rgb(92, 106, 98);    // texto secundario
constexpr Color STEEL_DIM = rgb(52, 62, 57);     // unidades

// --- Vectores de fuerza (deben distinguirse sobre negro) ------------------
constexpr Color C_LIFT    = rgb(0, 255, 102);    // sustentacion
constexpr Color C_DRAG    = rgb(255, 48, 32);    // resistencia
constexpr Color C_THRUST  = rgb(255, 178, 0);    // empuje
constexpr Color C_WEIGHT  = rgb(0, 212, 255);    // peso
constexpr Color C_NET     = rgb(226, 230, 214);  // resultante
constexpr Color C_CENTRI  = rgb(208, 96, 255);   // centripeta (violeta)
constexpr Color C_VEL     = rgb(0, 255, 210);    // vector velocidad
constexpr Color C_WIND    = rgb(0, 112, 136);    // viento

// --- Malla del avion -------------------------------------------------------
constexpr Color PART_FUSELAGE = rgb(150, 166, 156);
constexpr Color PART_WING     = rgb(0, 212, 255);
constexpr Color PART_LERX     = rgb(0, 132, 168);
constexpr Color PART_VTAIL    = rgb(255, 178, 0);
constexpr Color PART_STAB     = rgb(208, 96, 255);
constexpr Color PART_CANOPY   = rgb(0, 255, 210);
constexpr Color PART_NOZZLE   = rgb(255, 48, 32);
constexpr Color PART_GEAR     = rgb(226, 230, 214);
constexpr Color PART_INTAKE   = rgb(0, 104, 46);
constexpr Color PART_DETAIL   = rgb(60, 72, 66);

constexpr Color RUNWAY_COL = rgb(226, 230, 214);
constexpr Color STRUCTURE  = rgb(0, 112, 136);

// Escala un color por un factor [0,1]. Se usa para la atenuacion por
// distancia y para el sombreado, igual que en el Python.
inline Color scale(Color c, double k) {
    auto f = [k](unsigned char v) -> unsigned char {
        double x = v * k;
        if (x < 0.0) x = 0.0;
        if (x > 255.0) x = 255.0;
        return static_cast<unsigned char>(x);
    };
    return Color{f(c.r), f(c.g), f(c.b), c.a};
}

inline Color with_alpha(Color c, unsigned char a) {
    return Color{c.r, c.g, c.b, a};
}

}  // namespace theme
}  // namespace su57
