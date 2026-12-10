#pragma once

// Props: césped, rocas, pinos, abetos, cactus, nenúfares y arbustos.
//
// Dos formas de usarlos:
//   1. scatterProps(): coloca props automáticamente en un nodo del terreno, según el bioma.
//      Todos se juntan en una sola malla por nodo (rápido de dibujar).
//   2. PropLibrary::drawInstance(): dibuja un prop suelto en cualquier lugar. Lo usa el modo debug.
//
// Colocación (scatter):
//   - Cada tipo de prop tiene una rejilla de celdas en el mundo (por ejemplo, una cada 7 m para árboles).
//   - Cada celda calcula un hash fijo: posición dentro de la celda, giro, escala y si hay prop o no.
//   - La probabilidad sale del bioma (Surface) y de un ruido de "agrupamiento" (bosquecillos y claros).
//   - Como la rejilla es del mundo y no del nodo, los props no cambian al cambiar el LOD.

#include "view/pw/pw_biome.hpp"
#include "view/pw/pw_mesh_builder.hpp"
#include "view/pw/pw_world.hpp"

#include "raylib.h"

#include <cstdint>
#include <vector>

namespace su57 {
namespace pw {

class World;

enum class PropType {
    Grass, Rock, Pine, Fir, Cactus, LilyPad, Bush,
    Birch, Oak, Willow, Palm, Maple, Cedar, Sycamore, Spruce, Baobab, Elm
};
inline constexpr int PROP_TYPE_COUNT = 17;

// Nombre del prop, en español.
const char* propName(PropType type);

// Dibuja un prop en el builder, con el transform actual del builder.
//   variant: número que da variación (tamaño de las partes, flores, brazos del cactus...)
//   tint   : tono del bioma, para césped y arbustos
void buildProp(MeshBuilder& b, PropType type, uint32_t variant, Vector3 tint);

// Datos de la rejilla de un nodo, para colocar props sin volver a muestrear el mundo.
struct NodeGrid {
    float x0 = 0.0f;       // esquina del nodo
    float z0 = 0.0f;
    float spacing = 1.0f;  // metros entre vértices
    int count = 0;         // vértices por lado
    const std::vector<TerrainSample>* samples = nullptr;   // count * count
    const std::vector<Surface>* surfaces = nullptr;        // count * count

    // Altura del suelo en (x, z), interpolada entre los vértices del nodo.
    // Coincide con la malla dibujada, así los props no flotan ni se hunden.
    float heightAt(float x, float z) const;

    // Índice del vértice más cercano a (x, z).
    int nearest(float x, float z) const;
};

// Estado reanudable del reparto de props. Un nodo puede tener miles de celdas
// (el césped solo son 80x80); construirlas de golpe costaba hasta 25 ms y se
// notaba como tirón. Con este cursor se procesan por tandas entre fotogramas.
struct ScatterState {
    int rule = 0;
    int ci = 0;
    int cj = 0;
    bool started = false;
    bool done = false;
};

// Coloca los props de un nodo de lado "size" en el builder.
// Cada tipo tiene un tamaño máximo de nodo: lo pequeño (césped, rocas, arbustos) solo va
// en los nodos cercanos; los árboles llegan más lejos.
// detailScale multiplica esos máximos (ViewSettings::propsScale):
//   0.5 = pocos props (sin césped), 1 = normal, 2 = árboles hasta el doble de lejos.
void scatterProps(MeshBuilder& b, const World& world, const NodeGrid& grid, float size, float detailScale);

// Igual, pero procesa como máximo `maxCells` celdas y guarda el avance en
// `state`. Devuelve true cuando el nodo está completo.
bool scatterPropsChunk(MeshBuilder& b, const World& world, const NodeGrid& grid,
                       float size, float detailScale, ScatterState& state,
                       int maxCells);

// Un modelo de cada tipo, más el material compartido por todos los props.
class PropLibrary {
public:
    // Crea los modelos y el shader. Necesita la ventana abierta.
    PropLibrary();
    ~PropLibrary();

    PropLibrary(const PropLibrary&) = delete;
    PropLibrary& operator=(const PropLibrary&) = delete;

    // Material de los props (shader con niebla). Lo usa también el terreno para sus props.
    const Material& material() const { return material_; }

    // Pasa la posición de la cámara al shader, para la niebla. Llamar una vez por frame.
    void setViewPos(Vector3 p) const;

    // Pasa el tiempo (segundos) al shader, para el viento del césped. Una vez por frame.
    void setTime(float seconds) const;

    // Cambia las distancias de la niebla de los props (metros).
    void setFog(float start, float end) const;

    // Color de la niebla, en [0,1]: el horizonte del cielo del simulador.
    void setFogColor(Vector3 color) const;

    // Color y cantidad de luz del momento (dia/noche), para el shader.
    void setLightColor(Vector3 color) const;

    // Dibuja un prop suelto. Llamar dentro de BeginMode3D.
    void drawInstance(PropType type, Vector3 pos, float yaw, float scale) const;

private:
    Material material_{};
    int viewPosLoc_ = -1;
    int fogStartLoc_ = -1;
    int fogEndLoc_ = -1;
    int fogColorLoc_ = -1;
    int lightColorLoc_ = -1;
    int windTimeLoc_ = -1;
    Mesh meshes_[PROP_TYPE_COUNT] = {};
};

}  // namespace pw
}  // namespace su57
