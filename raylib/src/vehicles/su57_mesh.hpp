#pragma once
// Malla alambrica del Su-57.
//
// Traduccion de notocar/pygame/src/vehicles/su57_mesh.py. Dimensiones reales:
// 20,1 m de largo y 14,1 m de envergadura. El origen esta en el centro de
// gravedad; el morro queda en x = +9,9 m.
//
// Depurar geometria en perspectiva es imposible. Para calibrarla se usan
// vistas ortogonales (planta, perfil, frontal) sobre una rejilla metrica:
// ver docs/vol-11-render-3d.md.

#include "view/geometry.hpp"

namespace su57 {

WireMesh build_su57();
WireMesh build_gear();   // se dibuja solo cuando esta extendido

}  // namespace su57
