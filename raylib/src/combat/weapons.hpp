#pragma once
// Sistema de armas: canon de 30 mm y misiles R-77.
//
// Traduccion de notocar/pygame/src/combat/weapons.py.
//
// Los proyectiles son objetos fisicos de pleno derecho, no efectos visuales:
// tienen masa, sufren gravedad y resistencia, y se integran con el MISMO paso
// que el avion. Una trazadora que se dibuja donde no esta no ensena nada; una
// que sigue una parabola real deja ver por que disparar a un blanco en
// movimiento exige adelantar el punto de mira.
//
//   CANON  GSh-30-1, 30 mm, 1 500 disparos/minuto, 900 m/s en boca.
//   MISIL  R-77, acelera hasta Mach 3 y luego planea; guiado proporcional.

#include <string>
#include <vector>

#include "core/vecmath.hpp"
#include "core/world.hpp"

namespace su57 {

class FlightDynamics;

// Un blanco o referencia del escenario. Es el punto de enganche para la IA
// de combate que vendra despues: hoy la lista es fija, manana la generara
// otro modulo, y ni las armas ni el HUD tendran que cambiar.
struct Contact {
    double north, east, altitude;
    enum Kind { WAYPOINT, GROUND, NEUTRAL, HOSTILE, AIRFIELD, CARRIER } kind;
    std::string label;

    Vec3 pos_ned() const { return Vec3{north, east, -altitude}; }
};

std::vector<Contact> world_contacts(const Terrain& terrain);

// --------------------------------------------------------------------------
// Proyectil de 30 mm. Balistica real y barata: gravedad mas resistencia
// cuadratica. El coeficiente balistico se expresa como masa/(Cd*A), que es
// como se tabula de verdad, y evita inventar un area frontal.
struct Bullet {
    static constexpr double MUZZLE = 900.0;    // velocidad en boca [m/s]
    static constexpr double MASS = 0.39;       // proyectil de 30 mm [kg]
    static constexpr double CD_A = 0.00042;    // Cd * area frontal [m^2]
    static constexpr double LIFE = 4.0;        // segundos antes de descartar

    Vec3 pos{0.0}, vel{0.0}, prev{0.0};
    double t = 0.0;
    bool alive = true;

    void update(double dt, const Terrain& terrain);
};

// --------------------------------------------------------------------------
// R-77 simplificado. Tres fases, como un misil real:
//   1. EYECCION  cae libre ~0.25 s para separarse del avion.
//   2. IMPULSO   motor cohete 6 s, hasta unos 675 m/s (~Mach 2,2).
//   3. PLANEO    sin motor, decelerando, hasta agotar la energia.
//
// El guiado es NAVEGACION PROPORCIONAL, que es lo que se usa de verdad: en
// vez de apuntar al blanco, se gira a una velocidad proporcional al giro de
// la LINEA DE VISION. Perseguir el blanco directamente hace que el misil
// llegue siempre por detras y gaste el doble de energia; la navegacion
// proporcional lo lleva al punto de encuentro.
struct Missile {
    static constexpr double THRUST = 12000.0;  // empuje del cohete [N]
    static constexpr double MASS0 = 175.0;     // masa inicial [kg]
    static constexpr double BURN = 6.0;        // duracion del impulso [s]
    static constexpr double BURN_RATE = 3.5;   // gasto de propulsante [kg/s]
    static constexpr double N_GAIN = 3.6;      // constante de navegacion
    static constexpr double CD_A = 0.010;
    static constexpr double LIFE = 60.0;
    static constexpr double MAX_G = 40.0;      // limite estructural del misil

    Vec3 pos{0.0}, vel{0.0};
    double mass = MASS0;
    double t = 0.0;
    bool alive = true;
    bool has_target = false;
    Vec3 target{0.0};
    std::vector<Vec3> trail;

    Vec3 los{0.0};
    bool has_los = false;

    void update(double dt, const Terrain& terrain);
};

// --------------------------------------------------------------------------
// Bola de fuego. No es fisica: es la vida y muerte de una explosion, que es
// lo que hay que dibujar.
//
// Tres cosas ocurren a la vez y a ritmos distintos, y por eso una explosion
// se reconoce aunque sea de mentira:
//   1. La bola CRECE deprisa al principio y luego se frena, porque el frente
//      de presion pierde fuerza contra el aire quieto.
//   2. El color se ENFRIA de blanco a naranja a rojo y a humo, siguiendo la
//      misma escala que un metal al rojo.
//   3. El humo SUBE y se expande mientras la bola ya se apago.
struct Blast {
    Vec3 pos{0.0};
    double t = 0.0;
    double life = 2.4;
    double power = 1.0;      // 1 = misil, ~0.15 = impacto de canon
    bool alive = true;

    void update(double dt) {
        t += dt;
        if (t >= life) alive = false;
    }
    // Radio en metros. Raiz cubica del tiempo: el frente se frena solo.
    double radius() const {
        return 26.0 * power * std::pow(clampd(t / 0.42, 0.0, 1.0), 0.34);
    }
    double fade() const { return clampd(1.0 - t / life, 0.0, 1.0); }
};

// --------------------------------------------------------------------------
class WeaponSystem {
public:
    static constexpr double GUN_RPM = 1500.0;   // GSh-30-1
    static constexpr int GUN_ROUNDS = 150;      // dotacion real del Su-57
    static constexpr int MISSILE_COUNT = 4;     // R-77 en bahia principal

    std::vector<Bullet> bullets;
    std::vector<Missile> missiles;
    std::vector<Blast> blasts;
    int rounds = GUN_ROUNDS;
    int missiles_left = MISSILE_COUNT;
    bool firing = false;

    std::string last_event;
    double event_t = 0.0;

    // Blanco enganchado por el radar, si lo hay. Lo calcula `track`.
    bool locked = false;
    Vec3 lock_pos{0.0};
    std::string lock_label;
    double lock_range = 0.0;

    // Gatillo del canon. `held` = tecla de disparo mantenida.
    void trigger(bool held, const FlightDynamics& dyn, double dt);
    void launch_missile(const FlightDynamics& dyn);
    // Busca el blanco mas cercano al eje de la mira, dentro de 30 grados.
    void track(const FlightDynamics& dyn, const std::vector<Contact>& contacts);
    void update(double dt, const Terrain& terrain);
    void reload();

private:
    double cooldown_ = 0.0;
    void note(const std::string& text) { last_event = text; event_t = 1.6; }
};

}  // namespace su57
