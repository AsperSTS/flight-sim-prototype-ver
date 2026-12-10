#include "view/pw/pw_textures.hpp"

#include "view/pw/pw_noise.hpp"

#include "rlgl.h"

#include <cmath>
#include <random>
#include <string>

#ifndef RESOURCES_PATH
#define RESOURCES_PATH "raylib/resources/"
#endif

namespace su57 {
namespace pw {

// Generación de texturas de suelo.
// Ver surface_textures.hpp para la idea general.

namespace {

// 256 px con filtrado trilineal + anisotropico x8: nitido de cerca y sin
// parpadeos ni bloques pixelados desde altura o en pasadas rasantes.
constexpr int SIZE = 256;

// Interpolación lineal entre los colores de una rampa.
//   colors : lista de colores, del más oscuro al más claro
//   n      : cantidad de colores
//   t      : valor entre 0 y 1. 0 da el primer color y 1 el último.
Color ramp(const Color* colors, int n, float t)
{
    // Se clampa t para no salir de la rampa.
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);

    // Posición dentro de la lista, con decimales. Por ejemplo, 2.3 está entre el color 2 y el 3.
    const float pos = t * static_cast<float>(n - 1);
    const int i = static_cast<int>(pos);
    const int j = (i + 1 < n) ? i + 1 : i;
    const float f = pos - static_cast<float>(i);

    const auto mix = [f](unsigned char a, unsigned char b) {
        return static_cast<unsigned char>(a + (b - a) * f);
    };
    return {mix(colors[i].r, colors[j].r), mix(colors[i].g, colors[j].g),
            mix(colors[i].b, colors[j].b), 255};
}

// Pinta un píxel con wrap: si se sale por un borde, aparece por el otro.
// Así los detalles (hojas, piedritas) no se cortan en el borde de la textura.
void put(Image& img, int x, int y, Color c)
{
    const int wx = ((x % SIZE) + SIZE) % SIZE;
    const int wy = ((y % SIZE) + SIZE) % SIZE;
    ImageDrawPixel(&img, wx, wy, c);
}

// Pasa la imagen a textura de GPU con mipmaps, filtrado trilineal y
// anisotropico x8 (hardware dedicado en GPU, coste practicamente cero).
Texture2D finish(Image& img)
{
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);

    GenTextureMipmaps(&t);
    SetTextureWrap(t, TEXTURE_WRAP_REPEAT);
    // Trilineal, no anisotropico: en el OpenGL sobre Metal de Apple el filtro
    // anisotropico x8 hunde la mediana de 10 a 15 ms. Se queda trilineal.
    SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    return t;
}

// Carga textura fotografica CC0 (Poly Haven) si existe; devuelve id==0 si no.
Texture2D tryLoadTerrainPhoto(const char* fname)
{
    const std::string p = std::string(RESOURCES_PATH) + "textures/terrain/" + fname;
    if (!FileExists(p.c_str())) return Texture2D{};
    Image img = LoadImage(p.c_str());
    if (!img.data) return Texture2D{};
    return finish(img);
}

// Coordenada de ruido para el píxel (px, py).
// Va de 0 a "period", así el ruido tileable cubre exactamente una vuelta.
float coord(int p, int period)
{
    return static_cast<float>(p) / static_cast<float>(SIZE) * static_cast<float>(period);
}

}  // namespace

Texture2D makeGrassTexture(uint32_t seed)
{
    if (Texture2D photo = tryLoadTerrainPhoto("grass.png"); photo.id != 0) return photo;
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> pos(0, SIZE - 1);

    // Rampa de verdes, de oscuro a claro. Los tonos más claros tienen un toque amarillo.
    const Color greens[5] = {
        {44, 78, 34, 255}, {60, 100, 42, 255}, {78, 124, 50, 255},
        {100, 146, 60, 255}, {132, 166, 76, 255}
    };

    // Tono base: manchas grandes (período 4) con algo de detalle fino (4 octavas).
    Image img = GenImageColor(SIZE, SIZE, BLACK);
    for (int y = 0; y < SIZE; ++y)
        for (int x = 0; x < SIZE; ++x) {
            const float n = noise::fbmPeriodic(coord(x, 4), coord(y, 4), 4, seed, 4);
            // El ruido se concentra cerca de 0.5. Se estira para usar toda la rampa.
            const float t = (n - 0.3f) / 0.4f;
            put(img, x, y, ramp(greens, 5, t));
        }

    // Hojas: trazos verticales cortos, más claros o más oscuros que el fondo.
    const Color bladeDark = {36, 66, 30, 255};
    const Color bladeLight = {150, 182, 84, 255};
    for (int n = 0; n < 260; ++n) {
        const int x = pos(rng), y = pos(rng);
        const int len = 2 + static_cast<int>(rng() % 3u);   // 2 a 4 píxeles
        const Color c = (rng() & 1u) ? bladeLight : bladeDark;
        for (int k = 0; k < len; ++k) put(img, x, y - k, c);
    }

    // Motas secas: pocos píxeles amarillentos.
    const Color dryBit = {172, 160, 84, 255};
    for (int n = 0; n < 40; ++n) put(img, pos(rng), pos(rng), dryBit);

    return finish(img);
}

Texture2D makeDirtTexture(uint32_t seed)
{
    if (Texture2D photo = tryLoadTerrainPhoto("dirt.png"); photo.id != 0) return photo;
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> pos(0, SIZE - 1);

    // Rampa de marrones de tierra seca.
    const Color browns[4] = {
        {84, 68, 46, 255}, {104, 86, 58, 255}, {124, 104, 70, 255}, {142, 120, 84, 255}
    };

    Image img = GenImageColor(SIZE, SIZE, BLACK);
    for (int y = 0; y < SIZE; ++y)
        for (int x = 0; x < SIZE; ++x) {
            const float n = noise::fbmPeriodic(coord(x, 6), coord(y, 6), 6, seed, 4);
            put(img, x, y, ramp(browns, 4, (n - 0.3f) / 0.4f));
        }

    // Piedritas: grupos de 2x2 píxeles grises.
    const Color pebble = {146, 140, 130, 255};
    const Color pebbleShade = {104, 98, 92, 255};
    for (int n = 0; n < 60; ++n) {
        const int x = pos(rng), y = pos(rng);
        put(img, x, y, pebble);
        put(img, x + 1, y, pebble);
        put(img, x, y + 1, pebbleShade);
        put(img, x + 1, y + 1, pebbleShade);
    }

    // Huecos oscuros de un píxel.
    const Color pit = {62, 50, 34, 255};
    for (int n = 0; n < 120; ++n) put(img, pos(rng), pos(rng), pit);

    return finish(img);
}

Texture2D makeRockTexture(uint32_t seed)
{
    if (Texture2D photo = tryLoadTerrainPhoto("rock.png"); photo.id != 0) return photo;
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> pos(0, SIZE - 1);

    // Rampa de grises de roca, con un toque cálido en los tonos claros.
    const Color greys[4] = {
        {86, 82, 80, 255}, {108, 104, 100, 255}, {128, 123, 118, 255}, {150, 144, 138, 255}
    };
    const Color crack = {58, 54, 52, 255};

    Image img = GenImageColor(SIZE, SIZE, BLACK);
    for (int y = 0; y < SIZE; ++y)
        for (int x = 0; x < SIZE; ++x) {
            const float n = noise::fbmPeriodic(coord(x, 8), coord(y, 8), 8, seed, 4);
            put(img, x, y, ramp(greys, 4, (n - 0.3f) / 0.4f));

            // Grietas: donde otro ruido pasa cerca de 0.5. Esa franja fina forma líneas orgánicas.
            const float c = noise::fbmPeriodic(coord(x, 5), coord(y, 5), 5, seed + 77u, 3);
            if (std::fabs(c - 0.5f) < 0.012f) put(img, x, y, crack);
        }

    // Motas claras: piedritas minerales.
    const Color fleck = {170, 166, 158, 255};
    for (int n = 0; n < 80; ++n) put(img, pos(rng), pos(rng), fleck);

    return finish(img);
}

Texture2D makeMudTexture(uint32_t seed)
{
    if (Texture2D photo = tryLoadTerrainPhoto("mud.png"); photo.id != 0) return photo;
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> pos(0, SIZE - 1);

    // Rampa de marrones oscuros y húmedos.
    const Color muds[4] = {
        {38, 30, 22, 255}, {52, 40, 28, 255}, {68, 52, 36, 255}, {86, 66, 46, 255}
    };
    const Color crack = {26, 20, 15, 255};

    Image img = GenImageColor(SIZE, SIZE, BLACK);
    for (int y = 0; y < SIZE; ++y)
        for (int x = 0; x < SIZE; ++x) {
            const float n = noise::fbmPeriodic(coord(x, 5), coord(y, 5), 5, seed, 4);
            put(img, x, y, ramp(muds, 4, (n - 0.3f) / 0.4f));

            // Grietas de secado, más finas que las de la roca.
            const float c = noise::fbmPeriodic(coord(x, 7), coord(y, 7), 7, seed + 91u, 3);
            if (std::fabs(c - 0.5f) < 0.008f) put(img, x, y, crack);
        }

    // Brillos húmedos: píxeles más claros, dispersos.
    const Color wet = {118, 96, 68, 255};
    for (int n = 0; n < 70; ++n) put(img, pos(rng), pos(rng), wet);

    return finish(img);
}

Texture2D makeSandTexture(uint32_t seed)
{
    if (Texture2D photo = tryLoadTerrainPhoto("sand.png"); photo.id != 0) return photo;
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> pos(0, SIZE - 1);

    // Rampa de arena, de beige oscuro a claro.
    const Color sands[4] = {
        {168, 148, 106, 255}, {188, 168, 122, 255}, {206, 186, 138, 255}, {222, 204, 156, 255}
    };

    Image img = GenImageColor(SIZE, SIZE, BLACK);
    for (int y = 0; y < SIZE; ++y)
        for (int x = 0; x < SIZE; ++x) {
            const float n = noise::fbmPeriodic(coord(x, 6), coord(y, 6), 6, seed, 3);
            // Ondas de viento: un seno a lo largo de Y, deformado por el ruido.
            // 12 ondas exactas por textura, así el seno también se repite sin costura.
            const float wave = std::sin(2.0f * PI * (static_cast<float>(y) / SIZE * 12.0f + n * 1.5f));
            put(img, x, y, ramp(sands, 4, (n - 0.3f) / 0.4f + wave * 0.12f));
        }

    // Granos oscuros.
    const Color grain = {140, 120, 86, 255};
    for (int n = 0; n < 90; ++n) put(img, pos(rng), pos(rng), grain);

    return finish(img);
}

}  // namespace pw
}  // namespace su57
