#pragma once
// Meteorologia visible.
//
// El entorno YA simula nubes, lluvia y tormenta: cada preset de
// `Environment::WEATHER` trae cobertura, base, intensidad de lluvia y
// actividad electrica, y todos ellos afectan al viento, la turbulencia y la
// densidad del aire. Lo que faltaba era poder VERLO. Un dia de tormenta que
// zarandea el avion pero se ve igual que uno despejado ensena la mitad.
//
// Nada de esto entra en la fisica: son consumidores de estado, no productores.
// Se puede apagar entero sin que el avion vuele distinto.

#include <raylib.h>

#include <vector>

#include "core/environment.hpp"
#include "core/vecmath.hpp"
#include "view/daynight.hpp"

namespace su57 {

// --------------------------------------------------------------------------
// Cumulos a la altura de la base de nubes. Se generan alrededor del avion y
// se reciclan al quedar atras, de modo que la capa es infinita sin guardar
// mas de un centenar de ellos.
class CloudLayer {
public:
    bool enabled = false;        // apagadas por defecto, como se pidio
    int count = 90;
    double spread = 9000.0;      // radio del parche alrededor del avion [m]

    void update(double dt, const Vec3& wind_ned, const Vec3& ac_pos,
                double base_alt);
    void draw(const Vec3& ac_pos, double cover, const TimeOfDay& tod) const;

private:
    struct Puff { Vec3 pos; double radius; double squash; };
    std::vector<Puff> puffs_;
    bool init_ = false;

    void seed(const Vec3& ac_pos, double base_alt);
};

// --------------------------------------------------------------------------
// Lluvia. Las gotas viven en una caja que acompana a la camara: fuera de ella
// no se verian de todas formas, y seguir gotas a un kilometro seria gastar
// memoria en algo invisible.
class RainField {
public:
    int count = 260;
    double box = 70.0;           // semilado de la caja [m]

    void update(double dt, const Vec3& eye, const Vec3& vel_ned,
                const Vec3& wind_ned, double intensity);
    void draw(double intensity, const Vec3& vel_ned,
              const Vec3& wind_ned) const;

private:
    std::vector<Vec3> drops_;
    bool init_ = false;
    Vec3 eye_{0.0, 0.0, 0.0};
};

// --------------------------------------------------------------------------
// Relampagos: destello de pantalla completa. No se dibuja el rayo, se dibuja
// SU EFECTO, que es lo que de verdad se percibe desde dentro de una cabina.
class Lightning {
public:
    void update(double dt, double storm);
    void draw(Rectangle view) const;

private:
    double flash_ = 0.0;         // brillo actual [0,1]
    double next_ = 3.0;          // segundos hasta el proximo
};

// --------------------------------------------------------------------------
class WeatherFX {
public:
    CloudLayer clouds;
    RainField rain;
    Lightning lightning;

    void update(double dt, const Environment& env, const Vec3& ac_pos,
                const Vec3& eye, const Vec3& vel_ned);
    // Dentro de Mode3D: nubes y lluvia viven en el mundo.
    void draw_world(const Environment& env, const Vec3& ac_pos,
                    const Vec3& vel_ned, const TimeOfDay& tod) const;
    // Fuera de Mode3D: el destello es de pantalla.
    void draw_screen(const Environment& env, Rectangle view) const;

private:
    double weather_time_ = 0.0;
};

}  // namespace su57
