#include "view/pw/pw_noise.hpp"

#include <cmath>

namespace su57 {
namespace pw {

// Implementación del ruido de valor y del fBm.
// Las funciones auxiliares van en un namespace anónimo.
// Solo se ven dentro de este archivo.

namespace noise {
namespace {

// Hash de 32 bits. Convierte (x, y, seed) en un número que parece aleatorio.
//
// Usa multiplicaciones con constantes grandes y desplazamientos de bits (xorshift).
// Un cambio pequeño en la entrada da un resultado muy distinto.
//
// Se usa unsigned porque el desbordamiento de unsigned está definido en C++.
// Con int sería comportamiento indefinido.
uint32_t hash2(int x, int y, uint32_t seed)
{
    uint32_t h = seed;
    h ^= static_cast<uint32_t>(x) * 0x27d4eb2dU;   // mezcla x
    h ^= static_cast<uint32_t>(y) * 0x165667b1U;   // mezcla y
    h ^= h >> 15;                                   // xorshift: mueve bits hacia abajo
    h *= 0x2c1b3c6dU;
    h ^= h >> 12;
    h *= 0x297a2d39U;
    h ^= h >> 15;
    return h;
}

// Valor de la celda (x, y), entre 0 y 1.
// Divide entre el máximo de uint32 (4294967295) para pasar a float.
float lattice(int x, int y, uint32_t seed)
{
    return static_cast<float>(hash2(x, y, seed)) / 4294967295.0f;
}

// Curva de suavizado: 3t^2 - 2t^3.
// Entra t entre 0 y 1, y sale entre 0 y 1.
// En los extremos la pendiente es cero. Así no se ven esquinas entre celdas.
// Sin esta curva, el ruido se ve en forma de cuadrícula.
float smooth(float t)
{
    return t * t * (3.0f - 2.0f * t);
}

}  // namespace

float valueNoise(float x, float y, uint32_t seed)
{
    // Celda entera que contiene (x, y).
    // Se usa floor, no un cast directo. Con números negativos, el cast trunca hacia cero
    // y daría la celda equivocada.
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));

    // Posición dentro de la celda, entre 0 y 1. Luego se suaviza.
    const float tx = smooth(x - static_cast<float>(x0));
    const float ty = smooth(y - static_cast<float>(y0));

    // Valores de las 4 esquinas de la celda.
    //   a --- b      (y0)
    //   |     |
    //   c --- d      (y0 + 1)
    const float a = lattice(x0, y0, seed);
    const float b = lattice(x0 + 1, y0, seed);
    const float c = lattice(x0, y0 + 1, seed);
    const float d = lattice(x0 + 1, y0 + 1, seed);

    // Primero interpola en X, dentro de cada fila. Luego interpola en Y.
    // A esto se le llama interpolación bilineal.
    const float top = a + (b - a) * tx;
    const float bottom = c + (d - c) * tx;
    return top + (bottom - top) * ty;
}

namespace {

// Módulo que siempre da un resultado positivo. El % de C++ puede dar negativos.
int wrap(int v, int period)
{
    return ((v % period) + period) % period;
}

// Igual que valueNoise, pero las esquinas de la celda se "envuelven" con wrap.
// Así la celda número "period" vuelve a ser la celda 0, y el patrón se repite.
float valueNoisePeriodic(float x, float y, int period, uint32_t seed)
{
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const float tx = smooth(x - static_cast<float>(x0));
    const float ty = smooth(y - static_cast<float>(y0));

    const int xa = wrap(x0, period), xb = wrap(x0 + 1, period);
    const int ya = wrap(y0, period), yb = wrap(y0 + 1, period);

    const float a = lattice(xa, ya, seed);
    const float b = lattice(xb, ya, seed);
    const float c = lattice(xa, yb, seed);
    const float d = lattice(xb, yb, seed);

    const float top = a + (b - a) * tx;
    const float bottom = c + (d - c) * tx;
    return top + (bottom - top) * ty;
}

}  // namespace

float ridged(float x, float y, uint32_t seed, int octaves)
{
    float sum = 0.0f;
    float amplitude = 0.5f;
    float frequency = 1.0f;
    float norm = 0.0f;

    for (int i = 0; i < octaves; ++i) {
        const float n = valueNoise(x * frequency, y * frequency, seed + static_cast<uint32_t>(i) * 131u);
        float r = 1.0f - std::fabs(2.0f * n - 1.0f);   // pico donde n = 0.5
        r *= r;                                         // afila el pico
        sum += amplitude * r;
        norm += amplitude;
        amplitude *= 0.5f;
        frequency *= 2.0f;
    }
    return sum / norm;
}

float fbmPeriodic(float x, float y, int period, uint32_t seed, int octaves)
{
    float sum = 0.0f;
    float amplitude = 0.5f;
    float norm = 0.0f;
    float frequency = 1.0f;
    int p = period;

    for (int i = 0; i < octaves; ++i) {
        sum += amplitude * valueNoisePeriodic(x * frequency, y * frequency, p,
                                              seed + static_cast<uint32_t>(i) * 101u);
        norm += amplitude;
        amplitude *= 0.5f;
        frequency *= 2.0f;
        p *= 2;   // el período también se duplica con la frecuencia
    }
    return sum / norm;
}

float fbm(float x, float y, uint32_t seed, int octaves)
{
    float sum = 0.0f;        // total acumulado
    float amplitude = 0.5f;  // peso de la capa actual. Cada capa pesa la mitad.
    float frequency = 1.0f;  // escala de la capa actual. Cada capa la duplica.
    float norm = 0.0f;       // suma de pesos. Se usa para normalizar.

    for (int i = 0; i < octaves; ++i) {
        // Cada capa usa otra semilla (seed + i * 101).
        // Así las capas no son copias escaladas de la misma forma.
        sum += amplitude * valueNoise(x * frequency, y * frequency,
                                      seed + static_cast<uint32_t>(i) * 101u);
        norm += amplitude;
        amplitude *= 0.5f;
        frequency *= 2.0f;
    }

    // Dividir entre norm deja el resultado entre 0 y 1, sin importar el número de capas.
    return sum / norm;
}

}  // namespace noise

}  // namespace pw
}  // namespace su57
