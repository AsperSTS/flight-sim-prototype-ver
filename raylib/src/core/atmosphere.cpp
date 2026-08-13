#include "atmosphere.hpp"

#include <array>

namespace su57 {
namespace {

// Capas de la atmosfera: (altura_base_geopotencial, T_base, p_base, gradiente).
// El gradiente (lapse rate) es dT/dh en K/m. Valores identicos a los del
// Python: son datos de la norma, no parametros ajustables.
struct Layer { double hb, Tb, pb, lapse; };

constexpr std::array<Layer, 7> LAYERS = {{
    {0.0,     288.15, 101325.0,   -0.0065},   // Troposfera
    {11000.0, 216.65,  22632.06,   0.0},      // Tropopausa (isoterma)
    {20000.0, 216.65,   5474.889,  0.0010},   // Estratosfera baja
    {32000.0, 228.65,    868.0187, 0.0028},   // Estratosfera alta
    {47000.0, 270.65,    110.9063, 0.0},      // Estratopausa
    {51000.0, 270.65,     66.93887,-0.0028},  // Mesosfera baja
    {71000.0, 214.65,      3.956420,-0.0020}, // Mesosfera alta
}};

// SIN CACHE, a proposito.
//
// Una version anterior cacheaba en escalones de 25 m para ahorrar las 960
// evaluaciones por segundo que hace el RK4. Parecia gratis: el error en
// densidad era del 0.3 %, muy por debajo de la incertidumbre de los
// coeficientes aerodinamicos.
//
// El problema es otro. El Python NO cachea, asi que la version C++ cometia
// un error de discretizacion que el original no comete. Peor aun: el valor
// guardado para cada escalon dependia de QUE altura se consultase primero,
// asi que dos trayectorias casi identicas podian usar atmosferas distintas
// y separarse mas. Medido, esa era la mayor fuente de divergencia entre las
// dos implementaciones (0.18 % en alfa a los 20 s).
//
// Calcular la atmosfera son dos pow y una exp: ~40 ns. A 960 llamadas por
// segundo son 38 microsegundos por segundo simulado. No merece la pena
// perder reproducibilidad por eso.
AtmoState compute(double h_geometric) {
    const double h = geopotential(h_geometric > -1000.0 ? h_geometric : -1000.0);

    // Localiza la capa correspondiente
    Layer L = LAYERS[0];
    for (const auto& layer : LAYERS) {
        if (h >= layer.hb) L = layer;
        else break;
    }

    const double dh = h - L.hb;
    double T, p;
    if (std::fabs(L.lapse) > 1e-12) {
        T = L.Tb + L.lapse * dh;
        // Relacion barometrica con gradiente termico
        p = L.pb * std::pow(T / L.Tb, -G0 / (L.lapse * R_AIR));
    } else {
        T = L.Tb;
        // Capa isoterma: decaimiento exponencial puro
        p = L.pb * std::exp(-G0 * dh / (R_AIR * L.Tb));
    }

    if (T < 150.0) T = 150.0;
    AtmoState s;
    s.h = h_geometric;
    s.T = T;
    s.p = p;
    s.rho = p / (R_AIR * T);
    s.a = std::sqrt(GAMMA_AIR * R_AIR * T);
    s.mu = sutherland_viscosity(T);
    s.sigma = s.rho / RHO0;
    return s;
}

}  // namespace

AtmoState atmosphere(double h_geometric) {
    return compute(h_geometric);
}

}  // namespace su57
