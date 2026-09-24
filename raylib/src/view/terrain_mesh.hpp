#pragma once
// Terreno como anillos concentricos de detalle, subidos a la GPU.
//
// Traduccion de notocar/pygame/src/view/terrain_mesh.py, con una diferencia de
// estrategia: alli cada cara se rasterizaba en la CPU con pygame.draw.polygon
// y habia que ordenarlas de lejos a cerca (algoritmo del pintor) porque no
// habia z-buffer. Aqui la malla se sube como VBO y el z-buffer por hardware
// resuelve la visibilidad.
//
// LO QUE SE CONSERVA EXACTAMENTE es la funcion de textura: el color de cada
// vertice sale de altura, pendiente, ruido y orientacion, con los mismos
// biomas y los mismos umbrales. Ver la cabecera del modulo Python.
//
// --------------------------------------------------------------------------
// POR QUE ANILLOS Y NO UNA REJILLA UNICA
// --------------------------------------------------------------------------
// La primera version usaba una sola rejilla cuyo tamano de celda crecia con
// la altura (95 m abajo, 380 m a 2 500 m). Tenia tres defectos, y los tres
// eran el mismo defecto:
//
//   1. BORROSO. A 380 m por celda, el color se interpola a lo largo de
//      triangulos de 380 m. El relieve se ve como una pintura al oleo: no
//      hay ningun detalle del tamano de lo que el ojo usa para juzgar
//      distancia.
//   2. SIN SENSACION DE VELOCIDAD. La velocidad se percibe por PARALAJE, y
//      el paralaje lo dan los detalles cercanos. Sin nada mas pequeno que
//      380 m, volar a 300 m/s se ve igual que flotar.
//   3. LAS FORMAS CAMBIABAN SOLAS. Este era el bug de verdad. La rejilla se
//      anclaba a la posicion del avion, asi que al avanzar los puntos de
//      muestreo se DESPLAZABAN sobre el terreno. Muestrear un relieve de
//      alta frecuencia en puntos que se mueven da una montana distinta cada
//      vez: los picos crecian y se encogian solos. Y al cambiar de altura,
//      el tamano de celda saltaba de golpe y el paisaje entero se
//      recomponia.
//
// La solucion a los tres es la misma: varios anillos concentricos, cada uno
// con su tamano de celda, y cada uno ANCLADO A SU PROPIA REJILLA ABSOLUTA.
// Al anclar a multiplos del tamano de celda, los vertices caen siempre en
// los mismos puntos del mundo: el anillo se desplaza de celda en celda, pero
// el terreno que dibuja no se deforma nunca. El detalle fino queda cerca,
// donde se ve, y el grueso lejos, donde no se distingue.

#include <raylib.h>

#include <array>
#include <vector>

#include "core/vecmath.hpp"
#include "core/world.hpp"
#include "view/daynight.hpp"

namespace su57 {

class TerrainMesh {
public:
    explicit TerrainMesh(Terrain& terrain) : terrain_(terrain) {}
    ~TerrainMesh();

    static constexpr int LEVELS_MAX = 7;
    static constexpr int LEVELS_MIN = 3;

    // Numero de anillos = distancia de renderizado. Cada uno duplica el
    // tamano de celda y por tanto DUPLICA el alcance, a coste constante en
    // triangulos: por eso se puede llegar a 100 km sin despeinarse.
    int levels = 7;
    int ring = 40;             // semiancho de cada anillo, en celdas
    // Arista de la celda mas fina [m]. Con 24 m, un triangulo cercano mide
    // menos que la envergadura del avion: es la escala a la que el ojo puede
    // juzgar velocidad y altura. Bajarlo no cuesta triangulos (el anillo
    // interior tiene los mismos), cuesta ALCANCE, porque cada anillo cubre
    // menos terreno.
    double cell_base = 24.0;
    bool texture = true;       // color por bioma/pendiente/ruido
    bool shading = true;       // luz difusa del sol
    // Perspectiva aerea: el terreno se disuelve en el color del horizonte
    // antes de llegar al borde. Sin esto el ultimo anillo termina en una
    // linea recta contra el cielo y se ve el truco.
    bool haze = true;
    // Cobertura de nubes [0,1]. Bajo un manto de nubes la luz DIRECTA del sol
    // casi desaparece y domina la difusa: por eso un dia cubierto no tiene
    // sombras y el relieve se aplana. Lo escribe el simulador desde el
    // entorno; el terreno solo lo obedece.
    double overcast = 0.0;
    // Oclusion ambiental: un fondo de valle ve menos cielo que una cima, asi
    // que recibe menos luz difusa. Es lo que impide que el relieve se vea
    // plano cuando el sol esta alto y no hay sombras que lo modelen.
    bool ambient_occlusion = true;
    // Cuantizacion del color, en niveles por canal. Menos niveles dan el
    // aspecto duro y bandeado de una paleta corta; 256 es color continuo.
    int color_levels = 32;

    double cell_of(int level) const {
        return cell_base * static_cast<double>(1 << level);
    }
    // El semiancho tiene que ser PAR para que los anillos encajen exactos.
    // Con R impar, el borde de un anillo cae a mitad de celda del siguiente y
    // ya no hay forma de que las dos mallas compartan vertices.
    int ring_even() const { return ring & ~1; }
    double view_distance() const { return ring_even() * cell_of(levels - 1); }
    double cell() const { return cell_base; }
    int triangle_count() const;

    void draw(const Vec3& ac_pos, const TimeOfDay& tod);

private:
    // Un anillo. El nivel 0 es un cuadrado macizo; los demas tienen el
    // centro hueco, porque ese trozo ya lo dibuja el anillo de dentro con
    // el doble de resolucion.
    struct Level {
        Model model{};
        bool has = false;
        long ki = 1L << 40, kj = 1L << 40;
        // Ancla del anillo interior cuando se construyo este. El hueco se
        // recorta donde termina aquel, asi que si aquel se mueve, este hay
        // que rehacerlo aunque el no se haya movido.
        long ki_in = 1L << 40, kj_in = 1L << 40;
        int tris = 0;
    };

    Terrain& terrain_;
    std::array<Level, LEVELS_MAX> lv_;
    double key_hour_ = -1.0;
    double key_over_ = -1.0;
    bool key_ao_ = true;
    int key_lev_ = -1;
    int key_ring_ = -1;
    double key_cell_ = -1.0;
    bool key_tex_ = true, key_shade_ = true, key_haze_ = true;

    // `ki_in`/`kj_in` son el ancla del anillo INTERIOR: hacen falta para
    // recortar el hueco exactamente donde aquel termina.
    void rebuild(int level, long ki, long kj, long ki_in, long kj_in,
                 const TimeOfDay& tod, const SkyColor& haze_col);
    void unload(int level);
    void unload_all();
};

}  // namespace su57
