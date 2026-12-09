#pragma once
// Cuerpos celestes: sol, luna y estrellas.
//
// Se dibujan en 2D, proyectando su DIRECCION (que es lo unico que tienen:
// estan a distancia infinita a efectos practicos) sobre la pantalla con la
// misma camara que el mundo. Y se dibujan ANTES que la escena 3D, no despues.
//
// Ese orden no es un detalle de eficiencia, es lo que hace que una montana
// tape al sol al ponerse por detras de ella: el terreno se pinta encima y la
// oclusion sale gratis, sin comparar profundidades ni recortar nada.

#include <raylib.h>

#include "view/daynight.hpp"
#include "view/renderer.hpp"

namespace su57 {

// Cupula celeste 3D (Rayleigh + Mie + cirros) que rota con la camara.
void draw_sky_dome(const TimeOfDay& tod, const FlightCamera& cam,
                   double altitude, double overcast, double time);
void unload_sky_dome();

// Estrellas, luna y sol, en ese orden (de mas lejano a mas brillante).
void draw_celestial(const TimeOfDay& tod, const Camera3D& cam,
                    double altitude, Rectangle view);

}  // namespace su57
