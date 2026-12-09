#pragma once

// Biomas: qué tipo de suelo y qué props hay en cada punto.
//
// Hay dos cosas distintas:
//   1. computeSurface(): pesos SUAVES (de 0 a 1) para cada bioma, material y prop.
//      Son funciones continuas del clima y la altura. Así los bordes entre biomas
//      se mezclan poco a poco y no hay cortes duros.
//   2. classify(): el bioma "ganador" en un punto. Es solo una etiqueta,
//      para el HUD de debug y el mapa. No se usa para pintar.
//
// Tabla de clima (temperatura x humedad), simplificada:
//                seco         medio        húmedo
//   caliente   desierto      estepa        selva
//   templado   estepa       planicie   bosque / pantano
//   frío       ártico        ártico        ártico
// Además: montaña por altura, playa junto al mar, y ríos, lagos y mar por el agua.

#include "view/pw/pw_world.hpp"

#include "raylib.h"

namespace su57 {
namespace pw {

enum class Biome {
    Ocean, Beach, Plains, Swamp, Mountain, River, Lake,
    Desert, Jungle, Forest, Steppe, Arctic
};

struct Surface {
    // Materiales del suelo, de 0 a 1. El shader los usa como pesos.
    float rock = 0.0f;         // roca de pendiente o de montaña
    float sand = 0.0f;         // desierto, playas, orillas
    float snow = 0.0f;         // frío extremo
    float dirtBias = 0.5f;     // más de 0.5 = más parches de tierra
    float mudBias = 0.25f;     // más alto = más lodo (pantanos)
    float stoneBias = 0.35f;   // más alto = más suelo rocoso
    Vector3 grassTint{1.0f, 1.0f, 1.0f};   // tono del césped (verde, seco, oscuro...)

    // Props: probabilidad de que una celda de la rejilla de props tenga uno.
    float grass = 0.0f;
    float rocks = 0.0f;
    float pine = 0.0f;
    float fir = 0.0f;
    float birch = 0.0f;
    float oak = 0.0f;
    float willow = 0.0f;
    float palm = 0.0f;
    float maple = 0.0f;
    float cedar = 0.0f;
    float sycamore = 0.0f;
    float spruce = 0.0f;
    float baobab = 0.0f;
    float elm = 0.0f;
    float cactus = 0.0f;
    float lily = 0.0f;
    float bush = 0.0f;

    // Pesos de bioma (para classify).
    float desert = 0.0f, jungle = 0.0f, arctic = 0.0f, swamp = 0.0f;
    float steppe = 0.0f, forest = 0.0f, mountain = 0.0f, plains = 0.0f, beach = 0.0f;
};

// Pesos de superficie para un punto.
//   s  : datos del punto (altura, agua, clima)
//   ny : componente Y de la normal. 1 = plano. Menor = más pendiente.
Surface computeSurface(const TerrainSample& s, float ny);

// Bioma ganador en un punto.
Biome classify(const TerrainSample& s, const Surface& surf);

// Nombre del bioma, en español.
const char* biomeName(Biome b);

// Color del bioma en el mapa de debug.
Color biomeMapColor(Biome b);

}  // namespace pw
}  // namespace su57
