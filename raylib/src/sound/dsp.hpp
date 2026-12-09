#pragma once
// Piezas de DSP para el mezclador de sonido.
//
// Todo es aritmetica de coma flotante sin asignaciones: estas funciones se
// llaman dentro del hilo de audio, donde reservar memoria puede bloquear y
// provocar un chasquido. Por eso viven en un header y no en una clase con
// estado dinamico.

#include <cmath>
#include <cstdint>

namespace su57 {
namespace dsp {

inline constexpr double kPi = 3.14159265358979323846;

inline double clampd(double v, double lo, double hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline double lerp(double a, double b, double t) { return a + (b - a) * t; }

// Curva de entrada y salida suave. Se usa para ventanas de RPM y para la
// directividad del aullido: una rampa lineal se oye como un interruptor.
inline double smoothstep(double a, double b, double x) {
    if (b <= a) return x >= b ? 1.0 : 0.0;
    const double t = clampd((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// Generador xorshift32. No hace falta calidad criptografica, solo ruido
// barato y reproducible.
struct Rng {
    std::uint32_t s = 0x9E3779B9u;

    inline double white() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return static_cast<double>(s) * (2.0 / 4294967295.0) - 1.0;
    }
};

// Filtro de un polo. Sirve de paso bajo y de paso alto (restando la salida).
struct OnePole {
    double y = 0.0;
    double a = 0.1;

    inline void set_cutoff(double hz, double sr) {
        a = 1.0 - std::exp(-2.0 * kPi * clampd(hz, 1.0, sr * 0.45) / sr);
    }
    inline double process(double x) {
        y += a * (x - y);
        return y;
    }
};

// Ruido rosa, aproximacion de Paul Kellet. Es el ruido del flujo de aire:
// cae 3 dB por octava, como el oido espera de una turbulencia real.
struct Pink {
    double b0 = 0.0, b1 = 0.0, b2 = 0.0;

    inline double process(double w) {
        b0 = 0.99765 * b0 + w * 0.0990460;
        b1 = 0.96300 * b1 + w * 0.2965164;
        b2 = 0.57000 * b2 + w * 1.0526913;
        return (b0 + b1 + b2 + w * 0.1848) * 0.25;
    }
};

// Ruido marron: integral con fuga. Es el chorro de las toberas, mas grave
// que el rosa y sin el silbido de alta frecuencia.
struct Brown {
    double y = 0.0;

    inline double process(double w) {
        y = y * 0.995 + w * 0.02;
        return y;
    }
};

// Filtro biquad (RBJ). Dos polos: 12 dB por octava, que es lo que hace falta
// para que la cabina suene a cabina y no a un filtro de juguete. Se recalculan
// los coeficientes por bloque, nunca por muestra.
struct Biquad {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double z1 = 0.0, z2 = 0.0;

    inline void set_lowpass(double hz, double q, double sr) {
        const double w = 2.0 * kPi * clampd(hz, 10.0, sr * 0.45) / sr;
        const double cw = std::cos(w), sw = std::sin(w);
        const double alpha = sw / (2.0 * clampd(q, 0.1, 20.0));
        const double a0 = 1.0 + alpha;
        b0 = (1.0 - cw) * 0.5 / a0;
        b1 = (1.0 - cw) / a0;
        b2 = b0;
        a1 = -2.0 * cw / a0;
        a2 = (1.0 - alpha) / a0;
    }

    inline void set_bandpass(double hz, double q, double sr) {
        const double w = 2.0 * kPi * clampd(hz, 10.0, sr * 0.45) / sr;
        const double cw = std::cos(w), sw = std::sin(w);
        const double alpha = sw / (2.0 * clampd(q, 0.1, 20.0));
        const double a0 = 1.0 + alpha;
        b0 = alpha / a0;
        b1 = 0.0;
        b2 = -alpha / a0;
        a1 = -2.0 * cw / a0;
        a2 = (1.0 - alpha) / a0;
    }

    inline double process(double x) {
        // Forma directa II transpuesta: dos estados, sin cancelaciones.
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    void reset() { z1 = z2 = 0.0; }
};

// Saturacion suave. El limitador final del mezclador: en vez de recortar en
// seco cuando coinciden motor, viento y voz, comprime el pico.
inline double soft_clip(double x) { return std::tanh(x); }

}  // namespace dsp
}  // namespace su57
