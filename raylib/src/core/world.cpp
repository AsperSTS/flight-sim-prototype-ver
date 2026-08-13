#include "core/world.hpp"

#include <algorithm>

namespace su57 {
namespace {

// Constantes de las octavas de ruido.
//
// El Python las genera con numpy.random.default_rng(3), que es un PCG64.
// Reimplementar ese generador en C++ para obtener los mismos 18 numeros
// seria trabajo considerable y una dependencia fragil: cualquier cambio de
// version de numpy podria alterar la secuencia y, con ella, el terreno.
//
// En vez de eso se extraen los valores UNA vez y se fijan aqui con 17
// digitos significativos (los que necesita un double para redondear al
// mismo bit). El terreno pasa a ser explicito, identico en ambas
// implementaciones y sin depender de ningun generador.
//
// Si algun dia hace falta otro escenario, se vuelve a ejecutar el generador
// y se pegan los valores nuevos.
struct OctaveInit { double amp, freq, ca, sa, px, py; };

constexpr OctaveInit OCTAVES[6] = {
    {1, 7.1428571428571434e-05, 0.99908316765213834, 0.04281149511719106,
     1.4871699814235062, 5.0320036414961731},
    {0.46999999999999997, 0.000155, 0.54778578099991793, 0.83661863362843525,
     0.59112787326970695, 2.7200371846850557},
    {0.22089999999999999, 0.00033634999999999996, -0.068675225377966775,
     0.99763906971373439, 1.0031603839208534, 4.6131445108498674},
    {0.10382299999999998, 0.00072987949999999985, -0.55306588014742009,
     0.83313752299170851, 2.4569130363127578, 3.2451283468621641},
    {0.048796809999999989, 0.0015838385149999996, -0.99203744166372421,
     0.12594329810392033, 3.6850950286315238, 4.633621304194766},
    {0.022934500699999992, 0.0034369295775499992, -0.67003456769916547,
     -0.74232989841996289, 1.7847833083424103, 4.0728764604613019},
};

inline double clamp01(double v) { return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v); }

}  // namespace

Terrain::Terrain(unsigned /*seed*/) {
    for (int i = 0; i < 6; ++i) {
        const OctaveInit& o = OCTAVES[i];
        octaves_[i] = Octave{o.amp, o.freq, o.ca, o.sa, o.px, o.py};
    }
}

// Ruido fractal en [-1, 1]. Suma de senos rotados.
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

double Terrain::height(double north, double east) const {
    const double n = north, e = east;
    const double base = fbm(n, e);

    // --- 1. Mar y costa ---------------------------------------------------
    // La costa no es recta: se ondula con el propio ruido, lo que da
    // entrantes y salientes sin necesidad de dibujarlos.
    const double coast = COAST_X + 1800.0 * fbm(n * 0.35 + 9000.0, e * 0.35);
    double land = clamp01((n - coast) / BEACH_W);
    land = land * land * (3.0 - 2.0 * land);      // suavizado

    // Fondo marino: baja hacia el sur, no es un plano
    double sea = -60.0 - 240.0 * clamp01((coast - n) / 24000.0);
    sea = sea + 25.0 * base;

    // --- 2. Llanura costera ----------------------------------------------
    const double inland = clamp01((n - coast) / 16000.0);
    const double plain = 40.0 + 620.0 * inland + 190.0 * base * (0.4 + inland);

    // --- 3. Volcan --------------------------------------------------------
    // Cono con perfil concavo (exponente > 1), como un estratovolcan.
    const double dv = std::hypot(n - VOLCANO_X, e - VOLCANO_Y);
    const double cone = std::pow(clamp01(1.0 - dv / VOLCANO_BASE), 1.55);
    // Barrancos radiales, como los del Fuji
    const double gullies =
        1.0 + 0.06 * std::sin(std::atan2(e - VOLCANO_Y, n - VOLCANO_X) * 22.0);
    double volcano = VOLCANO_PEAK * cone * gullies;
    // Crater: hunde la cima
    const double crater = std::pow(clamp01(1.0 - dv / 620.0), 0.6);
    volcano -= 260.0 * crater;

    // --- 4. Cordillera ----------------------------------------------------
    // Cresta alargada con perfil gaussiano transversal. Los picos salen del
    // ruido longitudinal, por eso no son todos iguales.
    const double axis = RANGE_X + 4200.0 * fbm(e * 0.6, 400.0);
    const double across = std::fabs(n - axis) / RANGE_WIDTH;
    const double ridge = std::exp(-across * across * 2.6);
    const double peaks = 0.55 + 0.45 * fbm(e * 2.4 + 1000.0, n * 0.5);
    double mountains = RANGE_PEAK * ridge * peaks;
    // Rugosidad de alta frecuencia solo en la montana: aristas y circos
    mountains += 900.0 * ridge * fbm(n * 3.1, e * 3.1);

    // --- 5. Valle del rio -------------------------------------------------
    // Serpentea desde la costa hasta la base del volcan. Es el "sendero" por
    // el que se vuela bajo.
    const double river_y = 1500.0 * std::sin((n - coast) / 5200.0) + 900.0;
    const double dr = std::fabs(e - river_y);
    const double in_river = std::exp(-(dr / RIVER_W) * (dr / RIVER_W));
    const double reach = clamp01((n - coast) / 1500.0)
                         * clamp01((VOLCANO_X - 2000.0 - n) / 4000.0);
    const double carve = in_river * reach;

    // --- Composicion ------------------------------------------------------
    double h = plain + volcano + mountains;
    h = h * (1.0 - 0.72 * carve);          // el rio hunde el terreno
    h = (land > 0.0) ? (h * land + sea * (1.0 - land)) : sea;

    // Zona plana alrededor del portaaviones: mar liso para operar
    const double d0 = std::hypot(n, e);
    const double calm = std::exp(-(d0 / 2600.0) * (d0 / 2600.0));
    h = h * (1.0 - calm) + (-80.0) * calm;
    return h;
}

}  // namespace su57
