#pragma once
// Puente entre el renderizador procedural copiado de minimal3d y el mundo
// del simulador.
//
// En minimal3d, `World` era el generador (alturas, rios, clima, sombras) y
// `Terrain` el que lo dibujaba. Aqui el generador ya existe: es
// `su57::ProceduralWorld`, envuelto por `su57::Terrain` para poner el origen
// en el portaaviones. Este adaptador presenta la interfaz que espera el
// codigo copiado, en coordenadas del ESCENARIO (sur/norte = x, este = z),
// que es justo la convencion de raylib.
//
// La direccion del sol no se lee de una constante: la escribe el simulador
// cada fotograma desde su modelo de hora, asi que amanecer y atardecer
// iluminan como deben.

#include <cstdint>

#include "raylib.h"

#include "core/procedural_world.hpp"
#include "core/world.hpp"

namespace su57 {
namespace pw {

// El codigo copiado llama `TerrainSample` a lo que aqui se llama WorldSample.
using TerrainSample = WorldSample;

class World {
public:
    explicit World(const su57::Terrain& terrain) : terrain_(&terrain) {}

    // Muestreo completo (suelo, agua y clima) en coordenadas del escenario.
    WorldSample sample(float x, float z) const {
        return terrain_->sample(static_cast<double>(x), static_cast<double>(z));
    }

    // Sombra de montana y oclusion ambiental, horneadas en la rejilla gruesa
    // del generador. 1 = sol/abierto.
    float shadowAt(float x, float z) const {
        return terrain_->shadow_at(static_cast<double>(x), static_cast<double>(z));
    }
    float aoAt(float x, float z) const {
        return terrain_->ao_at(static_cast<double>(x), static_cast<double>(z));
    }

    uint32_t seed() const { return terrain_->world().params().seed; }

    // Rectangulo del escenario cubierto por el mundo generado, en metros.
    // El quadtree coloca sus nodos a partir de estas dos esquinas.
    float halfExtent() const {
        return terrain_->world().half_extent();
    }
    // El origen del escenario es el portaaviones: sim = mundo - origen, asi
    // que la esquina -half del mundo cae en sim = -half - origen. Con el
    // fondeadero 109 km al sur del centro, el mundo empieza 18 km al sur del
    // portaaviones y acaba 237 km al norte.
    float minX() const {
        return -halfExtent() - static_cast<float>(terrain_->origin_n());
    }
    float minZ() const {
        return -halfExtent() - static_cast<float>(terrain_->origin_e());
    }

    // Direccion del sol (raylib: x norte, y arriba, z este).
    Vector3 sun() const { return sun_; }
    void setSun(Vector3 s) { sun_ = s; }

private:
    const su57::Terrain* terrain_;
    Vector3 sun_{0.6f, 0.7f, 0.4f};
};

}  // namespace pw
}  // namespace su57
