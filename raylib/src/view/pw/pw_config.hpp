#pragma once
// Parametros del renderizador procedural (copiado de `proceduralworldrust`,
// minimal3d). En el proyecto original salian de un settings.ini; aqui son
// constantes porque el simulador no edita el ini y una sola fuente de verdad
// evita que el .ini y el codigo se desincronicen.
//
// Unidades: metros y segundos.

#include <cstdint>

namespace su57 {
namespace pw {
namespace cfg {

// --- mundo ---------------------------------------------------------------
// El generador conserva su rejilla de 256 km. El quadtree cubre ademas un
// borde de oceano de 32 km por lado para que el mapa no termine junto al
// punto de aparicion ni muestre el borde del terreno.
inline constexpr float WORLD_OCEAN_APRON = 32000.0f;
inline constexpr float WORLD_SIZE = 256000.0f + 2.0f * WORLD_OCEAN_APRON;

// --- detalle del quadtree ------------------------------------------------
// 20x20 cuadrados por nodo. El nodo mas pequeno mide MIN_NODE_SIZE: con
// 320 m, el vertice mas fino cae cada 16 m, mas fino que la malla de anillos
// anterior, y un nodo cercano cuesta 800 triangulos.
inline constexpr int CHUNK_RES = 20;
inline constexpr float MIN_NODE_SIZE = 320.0f;
// Un nodo se divide en 4 si la camara esta a menos de LOD_FACTOR por su
// tamano (distancia al rectangulo, no al centro). 1.35 da detalle de sobra
// en la mitad del encuadre sin multiplicar el numero de nodos.
inline constexpr float LOD_FACTOR = 1.25f;
// Milisegundos por fotograma para generar nodos nuevos. Mas alto = aparecen
// antes, pero el fotograma se resiente.
inline constexpr float GEN_BUDGET_MS = 2.5f;
// Nodos guardados en memoria. Al pasarse, se borran los que llevan mas
// tiempo sin dibujarse.
inline constexpr int NODE_CACHE = 1200;

// --- props ---------------------------------------------------------------
// Los arboles detallados solo se cargan en nodos cercanos (320 m): evita
// parpadeos lejanos y mantiene el framerate alto sobre bosques densos.
inline constexpr float PROPS_MAX_NODE = 320.0f;
// El cesped es lo mas denso: solo en nodos muy cercanos.
inline constexpr float GRASS_MAX_NODE = 320.0f;

// --- texturas ------------------------------------------------------------
// Metros que cubre una repeticion de la textura del suelo (escala aeronautica).
inline constexpr float TERRAIN_TEXTURE_SCALE = 18.0f;

// --- luz -----------------------------------------------------------------
// Luz minima en sombra. El terreno y los props hornean la luz por vertice.
inline constexpr float AMBIENT_LIGHT = 0.38f;
// Oclusion ambiental: fuerza del efecto.
inline constexpr float AO_STRENGTH = 0.55f;

// --- distancia -----------------------------------------------------------
inline constexpr float VIEW_DISTANCE_DEFAULT = 120000.0f;
inline constexpr float VIEW_DISTANCE_MIN = 3000.0f;
inline constexpr float VIEW_DISTANCE_MAX = 240000.0f;
inline constexpr float MIN_FAR_PLANE = 15000.0f;

// --- cielo ---------------------------------------------------------------
// Color de respaldo. El simulador pasa cada fotograma el color real de su
// modelo de cielo a los shaders; esto solo se usa al construir materiales.
inline constexpr unsigned char SKY_R = 150;
inline constexpr unsigned char SKY_G = 190;
inline constexpr unsigned char SKY_B = 230;

}  // namespace cfg
}  // namespace pw
}  // namespace su57
