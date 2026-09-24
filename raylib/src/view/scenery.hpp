#pragma once
// Vegetacion del escenario.
//
// Traduccion de notocar/pygame/src/view/scenery.py.
//
// Los pinos no se colocan a mano ni se guardan en una lista: se GENERAN a
// partir de su posicion, con una funcion de hash determinista. El bosque es
// infinito, ocupa cero memoria y siempre es el mismo arbol en el mismo sitio,
// sin sembrar el mundo entero al arrancar.
//
// DIFERENCIA CON EL PYTHON. Alli cada pino eran cuatro segmentos rasterizados
// en la CPU, y el presupuesto obligaba a 420 arboles a 2.4 km: mas alla, 47 ms
// por cuadro. Aqui el bosque entero se cose en una malla y se sube a la GPU
// una vez por bloque, asi que caben decenas de miles a varios kilometros por
// el mismo precio.
//
// Y hacen mas falta de lo que parece: la sensacion de VELOCIDAD es paralaje,
// y el paralaje lo dan los objetos cercanos. Un relieve liso a 300 m/s se ve
// igual que uno quieto; con arboles pasando por debajo, no.

#include <raylib.h>

#include "core/vecmath.hpp"
#include "core/world.hpp"
#include "view/daynight.hpp"

namespace su57 {

class PineForest {
public:
    explicit PineForest(Terrain& terrain) : terrain_(terrain) {}
    ~PineForest();

    static constexpr double MIN_ALT = 30.0;     // no crecen en la playa
    static constexpr double MAX_ALT = 1500.0;   // ni sobre el limite arboreo

    bool enabled = true;
    double spacing = 78.0;      // separacion media entre arboles [m]
    double range = 5200.0;      // alcance del bosque [m]
    double fade_alt = 4200.0;   // por encima, un pino no llega a un pixel
    double overcast = 0.0;      // igual que el terreno: sin sol, sin sombras

    void draw(const Vec3& ac_pos, const TimeOfDay& tod);
    int count() const { return trees_; }

private:
    struct Tree { double n, e, h, size, tint; };

    Terrain& terrain_;
    Model model_{};
    bool has_ = false;
    long ki_ = 1L << 40, kj_ = 1L << 40;
    double key_hour_ = -1.0;
    int trees_ = 0;

    // --- Construccion repartida en varios fotogramas ----------------------
    // Sembrar el bosque cuesta ~17 000 consultas al ruido del terreno, unos
    // 14 ms. Hecho de una vez, es un tiron visible cada vez que se cruza un
    // bloque. Se hace por franjas: mientras tanto se sigue dibujando el
    // bosque anterior, que cubre 5.2 km y por tanto sigue siendo valido
    // mientras el avion recorre los 2.4 km del bloque.
    bool building_ = false;
    long bi_ = 0, bj_ = 0;      // bloque en construccion
    int scan_ = 0;              // proxima fila por sembrar
    std::vector<Tree> pending_;

    void begin_build(long ki, long kj);
    void step_build(const TimeOfDay& tod);
    void upload(const TimeOfDay& tod);
    void unload();
};

}  // namespace su57
