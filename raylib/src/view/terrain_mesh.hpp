#pragma once
// Terreno del escenario.
//
// El renderizador NO es el de anillos de este proyecto: es el quadtree de
// `proceduralworldrust` (minimal3d), copiado tal cual. La razon es que la
// malla de anillos y la suya resolvian el mismo problema de forma distinta y
// al mezclarlas aparecian costuras, losas de agua y paredes verticales en las
// orillas. El quadtree ya estaba probado: nodos de 32x32 cuadrados, faldones
// en los bordes, props repartidos por bioma y shaders de terreno, agua y
// vegetacion.
//
// Lo unico que se sustituyo es el generador de mundo: en vez del `World` de
// minimal3d (16 km) usa el `ProceduralWorld` de 256 km de este simulador.
//
// Aqui queda solo el adaptador: traduce la camara en NED al convenio de
// raylib, ajusta niebla, luz y distancia de carga, y reparte el dibujo entre
// opaco y agua.

#include <raylib.h>

#include <memory>

#include "core/vecmath.hpp"
#include "core/world.hpp"
#include "view/daynight.hpp"
#include "view/pw/pw_props.hpp"
#include "view/pw/pw_terrain.hpp"
#include "view/pw/pw_world.hpp"

namespace su57 {

class TerrainMesh {
public:
    explicit TerrainMesh(Terrain& terrain);
    ~TerrainMesh();

    static constexpr int LEVELS_MAX = 9;
    static constexpr int LEVELS_MIN = 3;

    // Nivel de detalle. Ya no hay anillos, pero el numero sigue mandando en
    // la distancia de carga: cada nivel la duplica. Con 7 se cargan 120 km
    // alrededor del avion; con 8, el continente entero.
    int levels = 7;
    int ring = 40;             // semiancho de la malla de referencia [celdas]
    double cell_base = 24.0;   // arista de la celda mas fina de referencia [m]

    // Ajustes del panel. `texture`, `shading` y `color_levels` los aplican
    // ahora los shaders copiados; se conservan por compatibilidad con los
    // ajustes guardados y con el panel.
    bool texture = true;
    bool shading = true;
    bool haze = true;
    bool ambient_occlusion = true;
    int color_levels = 32;
    bool forest = true;        // props (arboles, cesped, rocas)
    double overcast = 0.0;

    int ring_even() const { return ring & ~1; }
    double cell_of(int level) const {
        return cell_base * static_cast<double>(1 << level);
    }
    // Radio de carga. El quadtree no necesita "anillos": se le da una
    // distancia y reparte el detalle. Cada nivel la duplica, hasta cubrir el
    // mundo entero (240 km).
    double view_distance() const {
        const double d = 15000.0 * static_cast<double>(1 << (levels - 4));
        return std::min(d, 240000.0);
    }
    double cell() const { return cell_base; }
    int triangle_count() const;

    // Construye el arbol y genera los nodos del entorno, sin limite de
    // tiempo. Es una tarea de carga: si no se llama, el primer fotograma de
    // vuelo los va generando poco a poco.
    void prepare(const Vec3& ac_pos, const TimeOfDay& tod);
    // Descarta el quadtree actual tras regenerar el mundo con otra semilla.
    void reset() { quad_.reset(); last_distance_ = -1.0; }

    // Terreno y props opacos. Llamar dentro de BeginMode3D.
    void draw(const Vec3& ac_pos, const TimeOfDay& tod, const Camera3D* cam = nullptr);
    // Mar, lagos y rios. Translucido: va despues de todo lo opaco.
    void draw_water(const Vec3& ac_pos, const TimeOfDay& tod);

private:
    // Color de la luz del momento, ya en [0,1]. De noche no es negro: el
    // cielo ilumina lo suficiente para distinguir el relieve.
    static Vector3 light_color(const TimeOfDay& tod);

    Terrain& terrain_;
    // Todo lo que toca la GPU se crea bajo demanda: el modo por lotes
    // construye el simulador sin ventana y no debe pedir shaders ni texturas.
    void ensure_gpu();

    pw::World world_;
    std::unique_ptr<pw::PropLibrary> props_;
    std::unique_ptr<pw::Terrain> quad_;

    // Ultimo estado aplicado, para no reescribir uniforms ni reconstruir el
    // arbol cuando nada ha cambiado.
    double last_distance_ = -1.0;
    bool last_forest_ = true;
};

}  // namespace su57
