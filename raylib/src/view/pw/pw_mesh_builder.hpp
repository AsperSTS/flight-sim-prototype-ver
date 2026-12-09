#pragma once

// MeshBuilder: arma geometría low-poly en la CPU y la sube a la GPU como una sola malla.
//
// Uso:
//   1. setTransform(): dónde va la pieza (posición, giro, escala).
//   2. setLight(): sombra y oclusión del lugar.
//   3. Llamar a las primitivas: prism, cone, blob, disc, triangle...
//      Las coordenadas son LOCALES (la base de la pieza está en el origen).
//   4. upload(): crea la Mesh de raylib con todo lo acumulado.
//
// La luz se "hornea" en el color de cada triángulo (flat shading, estilo retro).
// Así el shader de props solo necesita color y niebla.
//
// Normales hacia fuera: cada primitiva marca su centro. Si la normal de un triángulo
// apunta hacia el centro, se invierte. Así el orden de los vértices no importa.

#include "raylib.h"

#include <cstdint>
#include <vector>

namespace su57 {
namespace pw {

// Posición, giro (radianes, eje Y) y escala de una pieza.
struct Xform {
    Vector3 pos{0.0f, 0.0f, 0.0f};
    float yaw = 0.0f;
    float scale = 1.0f;
};

class MeshBuilder {
public:
    void setTransform(const Xform& xf) { xf_ = xf; }

    // sun: 1 al sol, 0 en sombra. ao: 1 abierto, menos de 1 en valles.
    void setLight(float sun, float ao) { sun_ = sun; ao_ = ao; }

    // Direccion del sol (raylib: x norte, y arriba, z este). La luz de los
    // props se hornea con esta direccion, asi que hay que fijarla antes de
    // construir cada nodo.
    void setSun(Vector3 dir) { sunDir_ = dir; }

    // true = la luz usa una normal hacia arriba. Para piezas planas o finas (césped, hojas).
    void setFlat(bool flat) { flat_ = flat; }

    // Triángulo con un color por vértice.
    void triangle(Vector3 a, Vector3 b, Vector3 c, Color ca, Color cb, Color cc);

    // Prisma vertical (tronco, cactus). base: centro de la cara de abajo.
    void prism(Vector3 base, float radius, float height, int sides, Color bottom, Color top, bool cap);

    // Tramo cilíndrico con grosor variable entre dos puntos (troncos cónicos, ramas, palmeras).
    void limb(Vector3 a, Vector3 b, float radiusA, float radiusB, int sides, Color colA, Color colB, bool cap = false);

    // Cono vertical (copa de árbol). Incluye la tapa de abajo, para que se vea sólido desde abajo.
    void cone(Vector3 base, float radius, float height, int sides, Color baseColor, Color tipColor);

    // Bola irregular (roca, arbusto). Octaedro con radio deformado por ruido.
    //   squashY : 1 = redonda, menos de 1 = aplastada
    //   rough   : cuánto se deforma el radio (0 = esfera)
    //   smooth  : true = subdividido (32 triángulos), false = octaedro simple (8 triángulos)
    void blob(Vector3 center, float radius, float squashY, float rough, uint32_t seed, Color color,
              bool smooth = true);

    // Disco plano horizontal (nenúfar). notch: ángulo en radianes del corte en "V".
    void disc(Vector3 center, float radius, int segments, float notch, Color color);

    // Quad vertical de dos caras (hoja de césped). a y b abajo, c y d arriba.
    void quad(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color low, Color high);

    bool empty() const { return pos_.empty(); }
    size_t vertexCount() const { return pos_.size() / 3; }

    // Sube todo a la GPU y devuelve la malla. Llamar solo si !empty().
    Mesh upload() const;

private:
    Vector3 toWorld(Vector3 local) const;
    void beginShape(Vector3 localCenter) { center_ = toWorld(localCenter); }
    void emit(Vector3 a, Vector3 b, Vector3 c, Color ca, Color cb, Color cc);

    std::vector<float> pos_;            // 3 floats por vértice
    std::vector<unsigned char> col_;    // 4 bytes por vértice (el alfa guarda la flexibilidad al viento)
    Xform xf_;
    float sun_ = 1.0f;
    float ao_ = 1.0f;
    Vector3 sunDir_{0.6f, 0.7f, 0.4f};
    bool flat_ = false;
    Vector3 center_{0.0f, 0.0f, 0.0f};
};

}  // namespace pw
}  // namespace su57
