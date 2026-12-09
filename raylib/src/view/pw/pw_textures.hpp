#pragma once

// Texturas procedurales para el suelo: hierba, tierra, roca y lodo.
//
// Cada textura es un cuadrado de 128x128 que se repite sobre el terreno.
// Todas se generan en código, así no hace falta cargar archivos de imagen.
//
// Cómo se generan:
//   1. Un ruido tileable (fbmPeriodic) da el tono base, con manchas grandes y pequeñas.
//   2. Una rampa de colores convierte ese ruido en tonos de la paleta.
//   3. Se añaden detalles encima: hojas, piedritas, grietas.
//
// Como el ruido es tileable, el borde derecho encaja con el izquierdo.
// Al repetir la textura no se ven costuras.

#include "raylib.h"

#include <cstdint>

namespace su57 {
namespace pw {

// Hierba con hojas sueltas y algunas motas secas.
Texture2D makeGrassTexture(uint32_t seed);

// Tierra con piedritas y huecos oscuros.
Texture2D makeDirtTexture(uint32_t seed);

// Roca con grietas finas.
Texture2D makeRockTexture(uint32_t seed);

// Lodo oscuro con brillos húmedos y grietas de secado.
Texture2D makeMudTexture(uint32_t seed);

// Arena clara con ondas de viento y granos oscuros (desierto y playas).
Texture2D makeSandTexture(uint32_t seed);

}  // namespace pw
}  // namespace su57
