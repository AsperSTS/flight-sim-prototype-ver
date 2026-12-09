// Funciones de ruido en GLSL. Las usan los shaders del terreno, el agua y las nubes.
// Se incluyen con:  #include "common/noise.glsl"
//
// Es la misma idea que src/noise.cpp (ruido de valor + fBm), pero corre en la GPU.
// Por eso no da exactamente los mismos números que la versión de C++.

// Número pseudoaleatorio entre 0 y 1 para una celda entera.
float hash(vec2 p)
{
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

// Ruido de valor: interpola los 4 hashes de las esquinas de la celda.
float vnoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);   // curva de suavizado, igual que smooth() en noise.cpp

    float a = hash(i);
    float b = hash(i + vec2(1.0, 0.0));
    float c = hash(i + vec2(0.0, 1.0));
    float d = hash(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

// Suma de octavas. Cada capa tiene el doble de frecuencia y la mitad de peso.
// Devuelve un valor entre 0 y 1.
float fbm(vec2 p, int octaves)
{
    float sum = 0.0;
    float amp = 0.5;
    float norm = 0.0;
    for (int k = 0; k < octaves; ++k) {
        sum += amp * vnoise(p);
        norm += amp;
        p *= 2.0;
        amp *= 0.5;
    }
    return sum / norm;
}
