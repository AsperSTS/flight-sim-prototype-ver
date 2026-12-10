#pragma once
// Particulas de combate: chispas, humo, fuego, escombros y salpicaduras.
//
// No tienen efecto sobre la fisica del juego: son la parte que se VE de lo
// que `WeaponSystem` ya decidio. Se separan para que el simulador siga
// funcionando igual (y las pruebas sin ventana tambien) aunque el dibujo
// cambie.
//
// Cada particula lleva su propia gravedad y arrastre. Asi una chispa cae en
// parabola, el humo sube y se frena, y los escombros tienen una trayectoria
// que se reconoce como la de un objeto pesado.

#include <vector>

#include "core/vecmath.hpp"

namespace su57 {

struct Particle {
    enum Kind : unsigned char { SPARK, SMOKE, FIRE, DEBRIS, SPRAY, DUST, GLOW };
    Kind kind = SPARK;
    Vec3 pos{0.0}, vel{0.0};
    double t = 0.0, life = 1.0;
    float size0 = 1.0f, size1 = 1.0f;   // radio inicial y final [m]
    float gravity = 0.0f;               // + cae, - sube [m/s^2]
    float drag = 0.0f;                  // 1/s
    unsigned char r = 255, g = 200, b = 120, a = 255;
    bool alive = true;
};

class FxSystem {
public:
    std::vector<Particle> parts;
    // Luz de la ultima explosion cercana para el posproceso: posicion y fuerza
    // [0,1] con caida propia.
    Vec3 flash_pos{0.0};
    double flash = 0.0;

    void update(double dt);
    void clear() { parts.clear(); flash = 0.0; }

    // Explosion de misil / caza. `power` ~1 es un misil.
    void explosion(const Vec3& p, double power);
    // Impacto de bala: terreno (polvo), agua (salpicadura) o metal (chispas).
    enum Surface { GROUND, WATER, METAL };
    void impact(const Vec3& p, const Vec3& dir, Surface s);
    // Bengala: chispa blanca y humo fino por el que se la ve caer.
    void flare_burn(const Vec3& p, const Vec3& vel);
    // Humo y fuego de una aeronave danada o de un misil.
    void smoke_puff(const Vec3& p, const Vec3& vel, double size, bool fire);
    // Boca del canon / chorro de salida del misil.
    void muzzle_flash(const Vec3& p, const Vec3& dir);

    static constexpr std::size_t MAX_PARTS = 2600;

private:
    void add(const Particle& p) {
        if (parts.size() < MAX_PARTS) parts.push_back(p);
    }
};

}  // namespace su57
