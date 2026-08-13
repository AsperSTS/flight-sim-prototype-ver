#include "atmosphere.hpp"

#include <array>
#include <unordered_map>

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

// Cache en escalones de 25 m, igual que el Python.
//
// El integrador RK4 evalua las derivadas 4 veces por paso a 240 Hz: 960
// consultas por segundo, casi siempre a la misma altura (el avion no sube un
// metro entre subpasos). Recalcular exponenciales y potencias mil veces por
// segundo para el mismo resultado es desperdicio.
//
// El error que introduce es ~0.3 % en densidad, muy por debajo de la
// incertidumbre de los coeficientes aerodinamicos. Es un intercambio
// deliberado, y esta aqui tambien para que las dos implementaciones cometan
// EL MISMO error de discretizacion y sigan siendo comparables.
std::unordered_map<int, AtmoState>& cache() {
    static std::unordered_map<int, AtmoState> c;
    return c;
}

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
    const int key = static_cast<int>(h_geometric / 25.0);
    auto& c = cache();
    auto it = c.find(key);
    if (it != c.end()) return it->second;
    AtmoState s = compute(h_geometric);
    if (c.size() < 8192) c.emplace(key, s);
    return s;
}

}  // namespace su57
