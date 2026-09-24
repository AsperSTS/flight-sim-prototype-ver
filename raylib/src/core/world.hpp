#pragma once
// Escenario: costa, bosque de pinos, volcan y cordillera.
//
// Traduccion de notocar/pygame/src/core/world.py. La geografia esta compuesta a mano
// con primitivas, no sacada de un mapa: un escenario disenado se lee mejor
// que uno realista, y aqui lo que importa es tener referencias visuales de
// escala mientras se vuela.
//
// DISPOSICION  (x = norte en km, y = este en km, origen = portaaviones)
//
//   x=46 |  ####  CORDILLERA  picos de hasta 5 800 m
//   x=23 |    /\   VOLCAN     cono de 3 994 m, 9 km de base
//   x=14 |  ~~~~   valle del rio, serpentea hacia el mar
//    x=7 |  ====   LINEA DE COSTA
//    x=0 |  [  ]   PORTAAVIONES, en mar abierto
//
// El relieve anterior tenia 480 m de rango en 80 km: una llanura que desde
// 3 000 m parecia un mar liso. Sin variacion vertical no hay sensacion de
// altura, y volar alto y volar bajo se ven igual.

#include <algorithm>
#include <array>
#include <vector>

#include "core/vecmath.hpp"

namespace su57 {

inline constexpr double SEA_LEVEL = 0.0;

class Terrain {
public:
    // --- Portaaviones (sustituye a la pista en tierra) -------------------
    // Un Nimitz mide 333 x 77 m; la pista angulada, unos 230 m utiles.
    static constexpr double CARRIER_LEN = 300.0;
    static constexpr double CARRIER_HALF_W = 38.0;
    static constexpr double CARRIER_DECK = 20.0;   // cubierta sobre el mar
    static constexpr double RUNWAY_LEN = CARRIER_LEN;
    static constexpr double RUNWAY_HALF_W = CARRIER_HALF_W;

    // --- Geografia [m] ----------------------------------------------------
    static constexpr double COAST_X = 7000.0;
    static constexpr double BEACH_W = 900.0;
    static constexpr double VOLCANO_N = 23000.0;
    static constexpr double VOLCANO_E = 1500.0;
    static constexpr double VOLCANO_PEAK = 3700.0;   // como el Fuji
    static constexpr double VOLCANO_BASE = 9000.0;
    static constexpr double RANGE_X = 46000.0;
    static constexpr double RANGE_PEAK = 7400.0;
    static constexpr double RANGE_WIDTH = 11000.0;
    static constexpr double RIVER_W = 700.0;

    explicit Terrain(unsigned seed = 3);

    // Altura del terreno [m sobre el nivel del mar]
    double height(double north, double east) const;

    bool is_sea(double north, double east) const {
        return height(north, east) < SEA_LEVEL;
    }

    // Sobre la cubierta del portaaviones
    bool on_runway(double north, double east) const {
        return std::fabs(east) < CARRIER_HALF_W
               && north > -60.0 && north < CARRIER_LEN;
    }

    // La superficie SOLIDA bajo un punto: la cubierta si se esta sobre ella,
    // el AGUA si se esta sobre el mar, y el terreno en tierra.
    //
    // Antes devolvia la altura del terreno tambien en el mar, y en el mar el
    // terreno es el FONDO. Con eso la altura sobre el suelo se media hasta el
    // lecho marino (el panel marcaba mas AGL que altitud) y, peor, el avion
    // podia hundirse: en una prueba bajo hasta -90 m, noventa metros bajo la
    // superficie, y solo "choco" al tocar el fondo, reportado como un
    // aterrizaje de panza. La intencion original, escrita en el Python, ya
    // era "la del mar"; la implementacion no la cumplia.
    double deck_height(double north, double east) const {
        if (on_runway(north, east)) return CARRIER_DECK;
        return std::max(height(north, east), SEA_LEVEL);
    }

    // Sobre agua abierta (y no sobre la cubierta). Tocarla es amerizar, y un
    // caza no amariza: se destroza.
    bool over_water(double north, double east) const {
        return !on_runway(north, east) && height(north, east) < SEA_LEVEL;
    }

private:
    // Cada octava gira su rejilla un angulo irracional para que no se
    // alineen y no aparezcan cuadriculas visibles.
    struct Octave { double amp, freq, ca, sa, px, py; };
    std::array<Octave, 6> octaves_;

    double fbm(double n, double e) const;
};

}  // namespace su57
