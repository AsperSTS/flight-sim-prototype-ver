// Sonda de mar abierto: busca un punto de arranque en vuelo que este lejos
// de la costa, de las islas y de los SAM. Herramienta de desarrollo, no forma
// parte del juego.
//
// Imprime, para una rejilla de puntos, la distancia a la tierra mas cercana y
// la distancia al centro del escenario. Lo que se busca: agua durante varios
// kilometros alrededor y bastante lejos del portaaviones.

#include <cmath>
#include <cstdio>
#include <vector>

#include "core/world.hpp"

int main() {
    su57::Terrain terrain;
    terrain.prepare(8);

    auto clear_radius = [&](double n, double e) {
        // Distancia a la tierra mas cercana, en anillos de 500 m hasta 8 km.
        for (double r = 500.0; r <= 8000.0; r += 500.0) {
            for (int i = 0; i < 24; ++i) {
                const double a = 2.0 * M_PI * i / 24.0;
                if (!terrain.is_sea(n + r * std::cos(a), e + r * std::sin(a)))
                    return r - 500.0;
            }
        }
        return 8000.0;
    };

    std::printf("%8s %8s %8s %8s %8s\n", "norte", "este", "desdeBarco",
                "agua", "costaCerca");
    for (double n = -30000.0; n <= -12000.0; n += 3000.0) {
        for (double e = -12000.0; e <= 12000.0; e += 3000.0) {
            if (!terrain.is_sea(n, e)) continue;
            const double sea = clear_radius(n, e);
            if (sea < 3000.0) continue;
            // Distancia a la costa: primer punto de tierra en 12 rumbos.
            double coast = 1e9;
            for (int i = 0; i < 12; ++i) {
                const double a = 2.0 * M_PI * i / 12.0;
                for (double r = 500.0; r <= 40000.0; r += 500.0) {
                    if (!terrain.is_sea(n + r * std::cos(a), e + r * std::sin(a))) {
                        coast = std::min(coast, r);
                        break;
                    }
                }
            }
            std::printf("%8.0f %8.0f %8.0f %8.0f %8.0f\n", n, e,
                        std::hypot(n, e), sea, coast);
        }
    }
    return 0;
}
