#pragma once
// Bases aereas: pistas, balizas y torres de control.
//
// El escenario tenia un solo sitio donde aterrizar, el portaaviones, y de
// noche era invisible. Una pista sin luces no se encuentra: la razon de que
// los aerodromos reales gasten kilovatios en balizas es exactamente esa.
//
// Cada base es un dato, no codigo: anadir una es una linea en la tabla. Las
// posiciones se eligen sobre el relieve ya existente (costa, valle del rio,
// meseta de la cordillera), y la altura se consulta al terreno para que la
// pista quede apoyada en el suelo y no flotando ni enterrada.

#include <raylib.h>

#include <string>
#include <vector>

#include "core/vecmath.hpp"
#include "core/world.hpp"
#include "view/daynight.hpp"

namespace su57 {

struct Airfield {
    const char* name;
    double north, east;      // centro de la cabecera [m]
    double heading;          // rumbo de la pista [rad]
    double length, half_w;   // dimensiones [m]
    double elevation;        // cota del terreno, se rellena al construir
    bool tower;              // tiene torre con faro rotativo
};

class Airfields {
public:
    explicit Airfields(const Terrain& terrain);

    // Las luces se encienden de noche, como las de verdad: por debajo de
    // cierta luz ambiente, no antes.
    bool lights_forced = false;

    const std::vector<Airfield>& all() const { return fields_; }

    // Cota del suelo si un punto cae sobre una pista; NaN si no. Lo usa el
    // tren de aterrizaje para que la pista sea SOLIDA, no pintada.
    bool surface_at(double n, double e, double& height_out) const;

    void draw(const Vec3& ac_pos, const TimeOfDay& tod, double view_dist);

private:
    // Una luz pendiente de dibujar. Se acumulan TODAS antes de pintar
    // ninguna: cada cambio de modo de mezcla obliga a rlgl a vaciar el lote
    // de triangulos acumulado, asi que envolver cada baliza en su propio
    // BeginBlendMode costaba un vaciado por luz y hundia los fotogramas de
    // 55 a 17. Agrupadas, son dos cambios de modo por cuadro.
    struct Light { Vec3 pos; double size, glow; Color col; };

    std::vector<Airfield> fields_;
    std::vector<Light> lights_;

    void draw_one(const Airfield& f, const TimeOfDay& tod, double dist,
                  bool lights);
    void flush_lights();
};

}  // namespace su57
