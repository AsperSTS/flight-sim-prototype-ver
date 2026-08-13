#include "core/world.hpp"

#include <algorithm>
#include <cmath>
#include <random>

namespace su57 {

namespace {
double clamp01(double v) { return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v); }
}  // namespace

Terrain::Terrain(unsigned seed) {
    (void)seed;
    // Octavas TABULADAS, no sorteadas.
    //
    // El Python las genera con numpy.random.default_rng(3), que usa el
    // motor PCG64. Reimplementarlo en C++ para obtener la misma secuencia
    // seria absurdo, y usar cualquier otro generador pondria las montanas
    // en otro sitio: entonces ninguna comparacion de trayectorias cerca del
    // suelo tendria sentido, porque los dos aviones volarian sobre
    // orografias distintas.
    //
    // La solucion correcta es reconocer que el terreno es un DATO del
    // escenario, no algo que deba variar entre implementaciones. Estos son
    // los valores exactos que produce el Python, extraidos con
    // "%.17g" para no perder ni un bit.
    //
    // Formato: {amplitud, frecuencia, cos(angulo), sin(angulo), fase_x, fase_y}
    octaves_ = {{
        {1.0,                    7.1428571428571434e-05,  0.99908316765213834,   0.04281149511719106,  1.4871699814235062, 5.0320036414961731},
        {0.46999999999999997,    0.000155,                0.54778578099991793,   0.83661863362843525,  0.59112787326970695, 2.7200371846850557},
        {0.22089999999999999,    0.00033634999999999996, -0.068675225377966775,  0.99763906971373439,  1.0031603839208534, 4.6131445108498674},
        {0.10382299999999998,    0.00072987949999999985, -0.55306588014742009,   0.83313752299170851,  2.4569130363127578, 3.2451283468621641},
        {0.048796809999999989,   0.0015838385149999996,  -0.99203744166372421,   0.12594329810392033,  3.6850950286315238, 4.633621304194766},
        {0.022934500699999992,   0.0034369295775499992,  -0.67003456769916547,  -0.74232989841996289,  1.7847833083424103, 4.0728764604613019},
    }};
}

double Terrain::fbm(double n, double e) const {
    double out = 0.0, norm = 0.0;
    for (const Octave& o : octaves_) {
        const double u = (n * o.ca - e * o.sa) * o.freq;
        const double v = (n * o.sa + e * o.ca) * o.freq;
        out += o.amp * std::sin(u + o.px) * std::cos(v + o.py);
        norm += o.amp;
    }
    return out / norm;
}

double Terrain::height(double n, double e) const {
    const double base = fbm(n, e);

    // --- 1. Mar y costa ---------------------------------------------------
    // La costa no es recta: se ondula con el propio ruido, lo que da
    // entrantes y salientes sin necesidad de dibujarlos.
    const double coast = COAST_X + 1800.0 * fbm(n * 0.35 + 9000.0, e * 0.35);
    double land = clamp01((n - coast) / BEACH_W);
    land = land * land * (3.0 - 2.0 * land);        // suavizado suave

    // Fondo marino: baja hacia el sur, no es un plano
    double sea = -60.0 - 240.0 * clamp01((coast - n) / 24000.0);
    sea += 25.0 * base;

    // --- 2. Llanura costera -----------------------------------------------
    const double inland = clamp01((n - coast) / 16000.0);
    const double plain = 40.0 + 620.0 * inland + 190.0 * base * (0.4 + inland);

    // --- 3. Volcan ---------------------------------------------------------
    // Cono de revolucion con perfil concavo, tipico de un estratovolcan:
    // el exponente > 1 hace las laderas curvas, no rectas.
    const double dv = std::hypot(n - VOLCANO_N, e - VOLCANO_E);
    const double cone = std::pow(clamp01(1.0 - dv / VOLCANO_BASE), 1.55);
    // Barrancos radiales, como los del Fuji
    const double gullies =
        1.0 + 0.06 * std::sin(std::atan2(e - VOLCANO_E, n - VOLCANO_N) * 22.0);
    double volcano = VOLCANO_PEAK * cone * gullies;
    // Crater: hunde la cima
    volcano -= 260.0 * std::pow(clamp01(1.0 - dv / 620.0), 0.6);

    // --- 4. Cordillera ------------------------------------------------------
    // Cresta alargada con perfil gaussiano transversal. Los picos salen del
    // ruido longitudinal: por eso no son todos iguales.
    const double axis = RANGE_X + 4200.0 * fbm(e * 0.6, 400.0);
    const double across = std::fabs(n - axis) / RANGE_WIDTH;
    const double ridge = std::exp(-across * across * 2.6);
    const double peaks = 0.55 + 0.45 * fbm(e * 2.4 + 1000.0, n * 0.5);
    double mountains = RANGE_PEAK * ridge * peaks;
    // Rugosidad de alta frecuencia solo en la montana: aristas y circos
    mountains += 900.0 * ridge * fbm(n * 3.1, e * 3.1);

    // --- 5. Valle del rio ---------------------------------------------------
    // Serpentea de la costa a la base del volcan: el "sendero" por el que se
    // vuela bajo.
    const double river_y = 1500.0 * std::sin((n - coast) / 5200.0) + 900.0;
    const double dr = std::fabs(e - river_y);
    const double in_river = std::exp(-std::pow(dr / RIVER_W, 2.0));
    const double reach = clamp01((n - coast) / 1500.0)
                         * clamp01((VOLCANO_N - 2000.0 - n) / 4000.0);
    const double carve = in_river * reach;

    // --- Composicion --------------------------------------------------------
    double h = plain + volcano + mountains;
    h *= (1.0 - 0.72 * carve);            // el rio hunde el terreno
    h = (land > 0.0) ? (h * land + sea * (1.0 - land)) : sea;

    // Zona plana alrededor del portaaviones: mar liso para operar
    const double d0 = std::hypot(n, e);
    const double calm = std::exp(-std::pow(d0 / 2600.0, 2.0));
    h = h * (1.0 - calm) + (-80.0) * calm;
    return h;
}

}  // namespace su57
