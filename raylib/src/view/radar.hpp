#pragma once
// Radar circular de situacion, al estilo del minimapa de un GTA.
//
// Traduccion de pygame/src/view/radar.py.
//
// CONVENIO: el radar gira con el avion, de modo que ARRIBA es siempre "hacia
// donde apunto". Es lo que hace util un minimapa: no obliga a traducir
// mentalmente entre el mapa y lo que se ve por la ventanilla. La rosa de los
// vientos gira dentro para no perder la referencia absoluta.
//
// Los contactos vienen de fuera (combat/weapons), no de aqui. Cuando exista
// la IA de combate, bastara con que empuje contactos a esa lista: ni el
// radar ni el HUD tendran que cambiar.

#include <raylib.h>

#include <array>
#include <vector>

#include "combat/weapons.hpp"
#include "core/dynamics.hpp"
#include "core/world.hpp"

namespace su57 {

class Radar {
public:
    // Escalas seleccionables [m de radio]
    static constexpr std::array<double, 4> SCALES = {1500.0, 4000.0, 12000.0,
                                                     40000.0};

    int radius = 92;
    int scale_idx = 1;

    double range_m() const { return SCALES[scale_idx]; }
    void cycle_scale(int d = 1) {
        const int n = static_cast<int>(SCALES.size());
        scale_idx = ((scale_idx + d) % n + n) % n;
    }

    void draw(Rectangle view, const Telemetry& tel, const Vec3& pos_ned,
              const Terrain& terrain, const std::vector<Contact>& contacts,
              bool locked, const Vec3& lock_pos) const;

private:
    // Rota un punto del mundo al marco del radar (arriba = morro).
    Vector2 to_radar(double n, double e, const Vec3& pos, double psi, double k,
                     float cx, float cy) const;
    void terrain_ring(float cx, float cy, const Vec3& pos, double psi,
                      double k, const Terrain& terrain) const;
};

}  // namespace su57
