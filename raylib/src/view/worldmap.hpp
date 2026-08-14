#pragma once
// Mapa desplegable a pantalla completa.
//
// El radar de la esquina sirve para volar; este sirve para NAVEGAR. Son dos
// cosas distintas: el radar gira con el avion y cubre unos kilometros, y el
// mapa esta orientado al norte y cubre el escenario entero, con las pistas y
// los puntos de interes.
//
// El relieve se pinta muestreando el terreno en una rejilla y volcandola a
// una textura. Se hace UNA vez y se guarda: recalcular 200x200 alturas de
// ruido fractal por cuadro costaria mas que todo lo demas junto, y el
// relieve no cambia nunca.

#include <raylib.h>

#include <vector>

#include "combat/weapons.hpp"
#include "core/dynamics.hpp"
#include "core/world.hpp"

namespace su57 {

class WorldMap {
public:
    ~WorldMap();

    bool open = false;
    // Extension cubierta, en metros desde el origen. Abarca el escenario
    // entero: portaaviones, costa, volcan y cordillera.
    double half_extent = 60000.0;
    static constexpr int SAMPLES = 320;   // resolucion del relieve muestreado

    void toggle() { open = !open; }
    void zoom(double d);
    void draw(const Terrain& terrain, const Telemetry& tel, const Vec3& pos,
              const std::vector<Contact>& contacts,
              const std::vector<Vec3>& trail, Rectangle view);
    void unload();

private:
    Texture2D relief_{};
    bool has_ = false;
    double built_extent_ = -1.0;

    void build(const Terrain& terrain);
};

}  // namespace su57
