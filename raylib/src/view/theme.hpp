#pragma once
// Tema visual: cristal negro, menta de cabina y ambar de mando.
//
// La referencia es una cabina de quinta generacion: instrumentos proyectados
// sobre el cristal, hairlines de un pixel, tipografia condensada y paneles
// translucidos que dejan ver el mundo detras. Ya no es un teletipo de fosforo
// verde sobre negro absoluto, aunque conserve su regla de oro: la luz solo la
// emiten los datos.
//
// Reglas del estilo, para que todo el programa las respete:
//   1. Negro azulado de fondo. La interfaz es cristal, no una pared.
//   2. Tres tintas de dato: menta (nominal), ambar (atencion), rojo (peligro).
//      El azul de referencia solo para aire, viento y enlaces.
//   3. Nada de bloques invertidos ni bordes gruesos. Jerarquia por tamano,
//      tracking y opacidad.
//   4. Todo en mayusculas y sin acentos, como un rotulo de cabina.
//   5. Las barras son finas y continuas; los topes, marcas de un pixel.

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
constexpr Color VOID_     = rgb(4, 6, 10);       // fondo absoluto
constexpr Color INK       = rgb(11, 15, 20);     // relleno de cristal
constexpr Color INK_HI    = rgb(22, 28, 36);     // fila resaltada
constexpr Color GRID      = rgb(29, 37, 48);     // rejilla muy tenue

constexpr Color PHOS      = rgb(140, 255, 216);  // dato nominal (menta)
constexpr Color PHOS_MID  = rgb(87, 217, 178);
constexpr Color PHOS_DIM  = rgb(44, 138, 116);
constexpr Color PHOS_LOW  = rgb(18, 58, 49);

constexpr Color AMBER     = rgb(233, 180, 90);   // atencion / foco de menu
constexpr Color AMBER_DIM = rgb(122, 92, 42);

constexpr Color CYAN_     = rgb(120, 210, 240);  // referencia, aire
constexpr Color CYAN_DIM  = rgb(52, 100, 122);

constexpr Color RED_      = rgb(255, 92, 80);    // peligro
constexpr Color RED_DIM   = rgb(122, 42, 38);

constexpr Color BONE      = rgb(233, 242, 244);  // maxima jerarquia
constexpr Color STEEL     = rgb(147, 163, 178);  // texto secundario
constexpr Color STEEL_DIM = rgb(90, 104, 117);   // unidades

// Cristal: hairlines de la interfaz. Con alfa, para que se compongan sobre
// cualquier fondo sin tener que conocer su color.
constexpr Color HAIRLINE    = rgb(255, 255, 255, 22);
constexpr Color HAIRLINE_HI = rgb(255, 255, 255, 52);
constexpr Color SHADE       = rgb(0, 0, 0, 90);

// --- Cristal: tres niveles y no uno por pantalla -----------------------------
// Cada panel elegia su radio (3, 4, 5, 6) y su alfa (0.55 a 0.66) a ojo, y
// juntos en cabina parecian de tres programas distintos. Tres escalones
// bastan: lectura (caja pequena de dato), panel (bloque de informacion) y
// tarjeta modal (pide atencion y tapa el mundo).
// Esquinas casi rectas: las referencias (menu de hangar, pantallas de carga)
// usan marcos de linea fina, no botones de movil. Con 5-8 px de radio los
// paneles parecian una app; con 2-4 parecen instrumentos.
constexpr float R_READOUT = 2.0f;
constexpr float R_PANEL   = 3.0f;
constexpr float R_CARD    = 4.0f;

// Cualquier radio pedido se lleva al escalon mas cercano. Asi glass() y
// outline() coinciden siempre, y un panel nuevo no puede inventar un radio.
constexpr float snap_radius(float r) {
    return r <= 3.0f ? R_READOUT : (r <= 6.0f ? R_PANEL : R_CARD);
}
constexpr float A_READOUT = 0.60f;   // deja ver la regla, separa el numero
constexpr float A_PANEL   = 0.66f;   // texto pequeno legible sobre nieve
constexpr float A_CARD    = 0.90f;

// --- Vectores de fuerza (deben distinguirse sobre cielo y sobre negro) -----
constexpr Color C_LIFT    = rgb(107, 255, 196);  // sustentacion
constexpr Color C_DRAG    = rgb(255, 106, 94);   // resistencia
constexpr Color C_THRUST  = rgb(255, 192, 106);  // empuje
constexpr Color C_WEIGHT  = rgb(111, 216, 255);  // peso
constexpr Color C_NET     = rgb(233, 242, 244);  // resultante
constexpr Color C_CENTRI  = rgb(192, 140, 255);  // centripeta (violeta)
constexpr Color C_VEL     = rgb(92, 255, 228);   // vector velocidad
constexpr Color C_WIND    = rgb(62, 110, 134);   // viento

// --- Malla del avion -------------------------------------------------------
constexpr Color PART_FUSELAGE = rgb(143, 163, 180);
constexpr Color PART_WING     = rgb(111, 216, 255);
constexpr Color PART_LERX     = rgb(62, 127, 154);
constexpr Color PART_VTAIL    = rgb(255, 192, 106);
constexpr Color PART_STAB     = rgb(192, 140, 255);
constexpr Color PART_CANOPY   = rgb(92, 255, 228);
constexpr Color PART_NOZZLE   = rgb(255, 106, 94);
constexpr Color PART_GEAR     = rgb(233, 242, 244);
constexpr Color PART_INTAKE   = rgb(44, 138, 116);
constexpr Color PART_DETAIL   = rgb(62, 74, 86);

constexpr Color RUNWAY_COL = rgb(233, 242, 244);
constexpr Color STRUCTURE  = rgb(62, 126, 150);

// Escala un color por un factor [0,1]. Se usa para la atenuacion por
// distancia y para el sombreado.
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

// Mezcla lineal entre dos colores, incluida el alfa. Sirve para fundidos y
// para oscurecer un panel sin cambiar su tinte.
inline Color mix(Color a, Color b, double t) {
    const double k = (t < 0.0) ? 0.0 : (t > 1.0 ? 1.0 : t);
    auto f = [k](unsigned char x, unsigned char y) -> unsigned char {
        return static_cast<unsigned char>(x + (y - x) * k);
    };
    return Color{f(a.r, b.r), f(a.g, b.g), f(a.b, b.b), f(a.a, b.a)};
}

}  // namespace theme
}  // namespace su57
