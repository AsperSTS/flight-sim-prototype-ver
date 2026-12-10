#pragma once
// Radar circular de situacion, al estilo del minimapa de un GTA.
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
    // Escalas seleccionables [m de radio]. La ultima cubre el continente
    // entero: en un mundo de 256 km, 40 km se queda en un barrio.
    static constexpr std::array<double, 5> SCALES = {4000.0, 12000.0, 25000.0,
                                                     60000.0, 140000.0};

    int radius = 92;
    int scale_idx = 2;

    double range_m() const { return SCALES[scale_idx]; }
    void cycle_scale(int d = 1) {
        const int n = static_cast<int>(SCALES.size());
        scale_idx = ((scale_idx + d) % n + n) % n;
    }

    void draw(Rectangle view, const Telemetry& tel, const Vec3& pos_ned,
              const Terrain& terrain, const std::vector<Contact>& contacts,
              bool locked, const Vec3& lock_pos,
              const WeaponSystem* weapons = nullptr) const;

private:
    // Rota un punto del mundo al marco del radar (arriba = morro).
    Vector2 to_radar(double n, double e, const Vec3& pos, double psi, double k,
                     float cx, float cy) const;
    void terrain_ring(float cx, float cy, const Vec3& pos, double psi,
                      double k, const Terrain& terrain) const;

    // Cache del relieve.
    //
    // Muestrear el terreno aqui cuesta N^2 evaluaciones de ruido fractal, y
    // se hacia CADA fotograma: 841 a 60 Hz son 50 000 por segundo solo para
    // pintar un disco de 180 pixeles. Se guarda y se rehace solo al cruzar de
    // celda, igual que los anillos del terreno.
    //
    // Y hay una segunda razon, mas importante que la velocidad: anclando la
    // rejilla al MUNDO y no al avion, los puntos de muestreo dejan de
    // deslizarse bajo el aparato. Muestrear un relieve en puntos que se mueven
    // hace que las manchas cambien de forma solas, que es el mismo error que
    // habia en la malla del terreno.
    static constexpr int GRID = 29;
    mutable std::vector<double> relief_;
    // Banderas de agua (mar, lago, rio) de la misma rejilla. Sin ellas el
    // radar pintaba un rio o un lago como si fuera tierra baja, porque solo
    // miraba la cota del terreno y no el nivel del agua que lo cubre.
    mutable std::vector<unsigned char> water_;
    mutable long key_i_ = 1L << 40, key_j_ = 1L << 40;
    mutable double key_range_ = -1.0;
};

}  // namespace su57
