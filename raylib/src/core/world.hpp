#pragma once
// Escenario: continente procedural, mar, ríos y lagos.
//
// La geografía no está dibujada a mano: la genera `ProceduralWorld` con
// ruido, drenaje real y clima. El portaaviones está fondeado frente a la
// costa sur, y desde su cubierta el avión despega hacia un continente de
// 256 km con playas, llanuras, bosques, ríos que llegan al mar y cordilleras
// de hasta 3 600 m.
//
// DISPOSICIÓN (x = norte, y = este, origen = portaaviones)
//
//   +128 km |  ~~~~~~~~  mar abierto (borde del mundo)
//   +90 km  |  ########  cordilleras del interior
//   +45 km  |  ~~~~~~    ríos y lagos del drenaje
//    +3 km  |  ~~~~      costa sur del continente
//     0 km  |  [  ]      PORTAAVIONES, mar adentro
//   -20 km  |  ~~~~      arranque en vuelo
//
// El portaaviones se aparta de la costa segun CARRIER_SETBACK: el origen del
// escenario sigue siendo el barco y todo se mide desde él.
//
// El mundo se genera una vez al arrancar. La consulta de altura es pura: el
// mismo punto devuelve siempre el mismo suelo, y eso es lo que permite que la
// malla, el bosque, los proyectiles y el mapa hablen del MISMO terreno sin
// compartir estado.
//
// La generación es perezosa y por etapas: el constructor no toca el ruido, y
// `prepare()` avanza una pasada cada vez para que la pantalla de carga pueda
// dibujarse entre medias. Cualquier consulta genera lo que falte, así que el
// modo por lotes y las pruebas no necesitan saber nada de esto.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "core/procedural_world.hpp"

namespace su57 {

inline constexpr double SEA_LEVEL = 0.0;

class Terrain {
public:
    // --- Portaaviones -----------------------------------------------------
    // Un Nimitz mide 333 x 77 m; la pista angulada, unos 230 m útiles.
    static constexpr double CARRIER_LEN = 300.0;
    static constexpr double CARRIER_HALF_W = 38.0;
    static constexpr double CARRIER_DECK = 20.0;   // cubierta sobre el mar
    static constexpr double RUNWAY_LEN = CARRIER_LEN;
    static constexpr double RUNWAY_HALF_W = CARRIER_HALF_W;
    // Cuanto se mete el portaaviones mar adentro respecto al ancla de costa
    // que elige el generador. El ancla queda a ~1 km de la orilla; con esto
    // la cubierta queda a mas de 3 km de la playa y despegar es mar abierto,
    // no una pista pegada a la costa.
    // El fondeadero queda ~500 m al sur de la costa; 6.5 km extra colocan el
    // portaaviones a ~7 km de la linea de costa en mar abierto.
    static constexpr double CARRIER_SETBACK = 6500.0;

    explicit Terrain(unsigned seed = 1337);

    // --- Generación -------------------------------------------------------
    // Avanza hasta `stages` pasadas de generación. Devuelve true si el mundo
    // ya está listo. Barato si ya lo está.
    bool prepare(int stages = 1) const {
        for (int k = 0; k < stages && !ready_; ++k) advance() ;
        return ready_;
    }
    bool ready() const { return ready_; }

    // Altura del SUELO [m sobre el nivel del mar]. En el mar es el fondo.
    double height(double north, double east) const {
        ensure_ready();
        return static_cast<double>(world_.height(
            static_cast<float>(north) + origin_n_,
            static_cast<float>(east) + origin_e_));
    }

    // Suelo y agua, sin clima: camino rápido para física, radar y mapa.
    WorldSample ground(double north, double east) const {
        ensure_ready();
        return world_.ground(static_cast<float>(north) + origin_n_,
                             static_cast<float>(east) + origin_e_);
    }

    // Suelo, agua y clima en un punto del escenario.
    WorldSample sample(double north, double east) const {
        ensure_ready();
        return world_.sample(static_cast<float>(north) + origin_n_,
                             static_cast<float>(east) + origin_e_);
    }

    // Nivel del agua (mar, lago o río) o NO_WATER si no hay.
    double water_level(double north, double east) const {
        return static_cast<double>(ground(north, east).water);
    }

    // Sombra de montaña y oclusión ambiental horneadas en la rejilla gruesa.
    double shadow_at(double north, double east) const {
        ensure_ready();
        return static_cast<double>(world_.shadow_at(
            static_cast<float>(north) + origin_n_,
            static_cast<float>(east) + origin_e_));
    }
    double ao_at(double north, double east) const {
        ensure_ready();
        return static_cast<double>(world_.ao_at(
            static_cast<float>(north) + origin_n_,
            static_cast<float>(east) + origin_e_));
    }

    bool is_sea(double north, double east) const {
        return ground(north, east).sea;
    }

    // Sobre la cubierta del portaaviones.
    bool on_runway(double north, double east) const {
        return std::fabs(east) < CARRIER_HALF_W
               && north > -60.0 && north < CARRIER_LEN;
    }

    // La superficie SÓLIDA bajo un punto: la cubierta si se está sobre ella,
    // el agua (mar, lago o río) si se está sobre agua, y el terreno en tierra.
    //
    // El agua es sólida a efectos de la física: tocarla es amerizar y un caza
    // no amariza. Devolver el fondo marino en su lugar dejaba al avión
    // hundirse por debajo de la superficie antes de "chocar".
    //
    // Usa `ground` y no `sample`: la física pregunta esto cuatro veces por
    // paso a 240 Hz y el clima no cambia ni la cota ni el nivel del agua.
    double deck_height(double north, double east) const {
        if (on_runway(north, east)) return CARRIER_DECK;
        const WorldSample s = ground(north, east);
        const double surface = (s.water == NO_WATER) ? SEA_LEVEL
                                                     : static_cast<double>(s.water);
        return std::max(static_cast<double>(s.height), surface);
    }

    // Sobre agua abierta (y no sobre la cubierta). Tocarla es amerizar.
    bool over_water(double north, double east) const {
        if (on_runway(north, east)) return false;
        return ground(north, east).underwater();
    }

    // Densidad de árboles (0..1) según clima, pendiente aproximada y agua.
    double tree_density(double north, double east) const {
        const WorldSample s = sample(north, east);
        if (s.underwater() || s.riverBank > 0.05f) return 0.0;
        // Pendiente aproximada media: 0.85 equivale a unos 30 grados.
        return static_cast<double>(
            world_.surface(s, 0.85f).treeDensity);
    }

    // --- Aeródromos -------------------------------------------------------
    // Candidatos a pista: tierra firme, llana y sin agua, repartidos hasta
    // 110 km del portaaviones para que haya destinos por todo el teatro.
    struct StripSite {
        double north, east, elevation, heading;
        float temperature, moisture;
    };
    std::vector<StripSite> strip_sites(int count) const;

    const ProceduralWorld& world() const { ensure_ready(); return world_; }
    ProceduralWorld& world() { ensure_ready(); return world_; }

    uint32_t seed() const { return world_.params().seed; }
    int preset() const { return world_.params().preset; }
    void reseed(uint32_t new_seed, int new_preset) {
        if (world_.params().seed == new_seed
            && world_.params().preset == new_preset) return;
        if (!ready_) {
            // Antes de la pantalla de carga: mantiene la generacion perezosa.
            world_ = ProceduralWorld(world_params_for_preset(new_seed, new_preset), true);
            return;
        }
        world_ = ProceduralWorld(world_params_for_preset(new_seed, new_preset), false);
        ready_ = false;
        finish();
    }

    // Desplazamiento entre el origen del escenario (portaaviones) y el
    // origen del mundo procedural.
    float origin_n() const { ensure_ready(); return origin_n_; }
    float origin_e() const { ensure_ready(); return origin_e_; }

private:
    void ensure_ready() const {
        if (!ready_) world_.generate(), finish();
    }
    // Una pasada de generación; al terminarla fija el fondeadero y con él
    // el origen del escenario.
    void advance() const {
        if (ready_) return;
        if (world_.generate_stage()) finish();
    }
    void finish() const {
        if (ready_) return;
        float ax = 0.0f, az = 0.0f;
        world_.coast_anchor(ax, az);
        // El ancla marca la costa; el portaaviones se aparta de ella hacia el
        // sur. Restar al origen equivale a mover el barco mar adentro sin
        // tocar ni una coordenada del resto del escenario: todo lo que se
        // calcula sobre `north` sigue siendo relativo al barco.
        origin_n_ = ax - static_cast<float>(CARRIER_SETBACK);
        origin_e_ = az;
        ready_ = true;
    }

    mutable ProceduralWorld world_;
    mutable float origin_n_ = 0.0f;
    mutable float origin_e_ = 0.0f;
    mutable bool ready_ = false;
};

}  // namespace su57
