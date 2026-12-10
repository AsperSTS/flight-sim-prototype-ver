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
#include "view/airfields.hpp"

namespace su57 {

class WorldMap {
public:
    ~WorldMap();

    bool open = false;
    // Extension inicial enfocada en el teatro tactico de 40-60 km: centrada
    // 28 km al norte del portaaviones para abarcar costa, bases y cordillera
    // sin desperdiciar media carta en mar vacio al sur.
    double half_extent = 50000.0;
    double center_n = 28000.0;
    static constexpr int SAMPLES = 384;   // resolucion del relieve muestreado

    void toggle() { open = !open; }
    void zoom(double d);
    // Pinta el mapa una vez que el terreno existe. Se llama desde la carga
    // para que el primer despliegue no congele un fotograma mientras muestrea
    // 100 000 puntos del relieve.
    void prepare(const Terrain& terrain) {
        if (!has_) build(terrain);
    }
    void draw(const Terrain& terrain, const Telemetry& tel, const Vec3& pos,
              const std::vector<Contact>& contacts,
              const std::vector<Vec3>& trail, Rectangle view,
              const WeaponSystem* weapons = nullptr,
              const Airfields* airfields = nullptr);
    void unload();

private:
    Texture2D relief_{};
    bool has_ = false;
    double built_extent_ = -1.0;

    void build(const Terrain& terrain);
};

}  // namespace su57
