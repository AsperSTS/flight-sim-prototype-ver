#pragma once

// Funciones de ruido procedural.
//
// El ruido devuelve valores "aleatorios pero suaves".
// Dos puntos cercanos tienen valores parecidos. Así el terreno no tiene saltos.
// Es determinista: misma entrada y misma semilla dan el mismo resultado.

#include <cstdint>

namespace su57 {
namespace pw {

namespace noise {

// Ruido de valor en 2D. Devuelve un valor en [0, 1].
//
// Cómo funciona:
//   1. Cada punto de una rejilla de enteros recibe un valor fijo, con un hash.
//   2. Para un punto (x, y), busca la celda que lo contiene.
//   3. Interpola los 4 valores de las esquinas de esa celda.
//
// Parámetros:
//   x, y : coordenadas. Si las multiplicas por un valor pequeño, los rasgos son grandes.
//          Por ejemplo, 0.01 da formas grandes y 1.0 da formas pequeñas.
//   seed : cambia todo el patrón. Dos semillas distintas dan dos mundos distintos.
float valueNoise(float x, float y, uint32_t seed);

// Fractal Brownian Motion (fBm), también llamado "suma de octavas".
//
// Suma varias capas de ruido. Cada capa tiene el doble de frecuencia (más detalle)
// y la mitad de peso. La primera capa da la forma general. Las siguientes añaden detalle.
//
// Parámetros:
//   octaves : número de capas. Más capas, más detalle y más coste.
//             Entre 3 y 6 suele bastar.
//
// Devuelve un valor en [0, 1].
float fbm(float x, float y, uint32_t seed, int octaves);

// Ruido "ridged" (de crestas). Devuelve un valor en [0, 1].
//
// Toma el ruido de valor y lo dobla: 1 - |2n - 1|.
// Donde el ruido pasa por 0.5 aparece un pico. Esos picos forman líneas: las crestas.
// Luego lo eleva al cuadrado para afilar las crestas. Sirve para cordilleras.
float ridged(float x, float y, uint32_t seed, int octaves);

// fBm que se repite sin costura (tileable).
//
// Igual que fbm, pero el patrón se repite cada "period" unidades en X y en Y.
// Cada octava duplica la frecuencia y también el período, así sigue repitiendo bien.
// Sirve para texturas: el borde derecho encaja con el izquierdo, y el de arriba con el de abajo.
//
// Parámetros:
//   x, y   : coordenadas entre 0 y period (la textura recorre ese rango)
//   period : celdas de la capa más grande. 4 da rasgos grandes. 16 da rasgos finos.
//
// Devuelve un valor en [0, 1].
float fbmPeriodic(float x, float y, int period, uint32_t seed, int octaves);

}  // namespace noise

}  // namespace pw
}  // namespace su57
