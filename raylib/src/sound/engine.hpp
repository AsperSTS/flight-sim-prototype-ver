#pragma once
// Sintesis de todo lo que suena alrededor del Su-57.
//
// Vive separada del dispositivo de audio a proposito. `SoundManager` se
// encarga de abrir el stream y de mover atomics; esto solo convierte numeros
// de telemetria en muestras. Asi se puede probar sin tarjeta de sonido, que
// es la unica forma de saber que el mezclador no esta mudo.
//
// CAPAS
//   1. RUMBLE   ruido marron filtrado, el cuerpo grave del motor
//   2. ROAR     ruido rosa 500-950 Hz, el rugido que rellena el medio
//   3. BASE     fundamental 42-120 Hz con su segundo armonico
//   4. WHINE    tono de compresor 520-1820 Hz con textura de banda
//   5. HISS     flujo de alta frecuencia, entra con el regimen
//   6. VIENTO   ruido de paso, manda la presion dinamica
//   7. AULLIDO  dos tonos desafinados, solo en su ventana de RPM
//   8. CHORRO   ruido grave, maximo detras de las toberas
//   9. POSTCOMB. ignicion (golpe) + rugido saturado
//  10. BUFFETING vibracion de fuselaje por G y angulo de ataque
//
// Aparte van los eventos puntuales (canon, misil, tren, toma, impacto) y el
// ducking de la voz. Todo se mezcla en una sola salida estereo.
//
// La directividad la calcula el llamador: `directivity` 1 es mirando al
// morro y `rear` 1 detras de la cola.

#include "sound/dsp.hpp"

namespace su57 {

class EngineSynth {
public:
    struct Params {
        double spool = 0.0;       // 0..1, regimen del compresor
        double ab = 0.0;          // 0..1, postcombustion
        double qbar = 0.0;        // presion dinamica [Pa]
        double alpha = 0.0;       // angulo de ataque [rad]
        double nz = 1.0;          // factor de carga vertical
        double directivity = 0.5; // 0 cola, 1 morro
        double rear = 0.25;       // 0 morro, 1 cola
        double distance = 30.0;   // camara al avion [m]
        double doppler = 1.0;     // factor de frecuencia (camara externa)
        double duck = 1.0;        // 0.5 mientras habla Rita
        double gun = 0.0;         // disparo pendiente en este bloque
        double launch = 0.0;      // misil saliendo del carril
        double gear = 0.0;        // clunk del tren
        double touch = 0.0;       // toma de contacto, 0..1 por velocidad
        double crash = 0.0;       // impacto
        double flare = 0.0;       // bengalas desplegadas
        double explosion = 0.0;   // explosion cercana (0..1 intensidad)
        double blast_far = 0.0;   // 0 cerca (seca), 1 lejos (grave y sorda)
        double hit_confirm = 0.0; // acierto sobre el enemigo
        double airframe_hit = 0.0;// bala enemiga contra el fuselaje propio
        double whoosh = 0.0;      // misil pasando cerca
        double light_hit = 0.0;   // golpe de dano
        double sonic_boom = 0.0;  // estampido sonico al cruzar Mach 1.0
        double kill_chime = 0.0;  // confirmacion tactica de derribo / baja
        double radio_beep = 0.0;  // pitido corto de radio tactica / AWACS
        double sam_prox = 0.0;    // 0..1 misil SAM acercandose (< 1.8 km)
        bool locked = false;      // tono de blanco fijado para misil
        bool rwr_track = false;   // pitido RWR de radar SAM rastreando
        bool rwr_launch = false;  // alarma RWR de misil SAM entrante
        double master = 0.8;      // volumen general
        double volume = 0.85;     // volumen de la capa de motor
        bool cockpit = false;     // filtro de cupula y casco
    };

    // Escribe muestras entrelazadas L,R en `out`. `frames` es el numero de
    // frames, no de floats.
    void render(float* out, unsigned frames, double sample_rate,
                const Params& p);

    void reset();

private:
    double spool_ = 0.0;
    double gain_ = 0.0;
    double ab_ = 0.0;
    double qbar_ = 0.0;
    double nz_ = 1.0;
    double alpha_ = 0.0;
    double dir_ = 0.5;
    double rear_ = 0.25;
    double dist_ = 30.0;

    double base_phase_ = 0.0;
    double whine_phase_ = 0.0;
    double howl_phase_ = 0.0;
    double howl_phase_b_ = 0.0;
    double thump_phase_ = 0.0;
    double sub_phase_ = 0.0;

    double ignite_ = 0.0;         // envolvente del golpe de postcombustion
    double prev_ab_ = 0.0;        // para detectar el cruce de umbral
    double gun_env_ = 0.0;
    double launch_env_ = 0.0;
    double gear_env_ = 0.0;
    double touch_env_ = 0.0;
    double crash_env_ = 0.0;
    double flare_env_ = 0.0;
    double blast_env_ = 0.0;
    double blast_str_ = 0.0;
    double blast_phase_ = 0.0;
    double blast_far_ = 0.0;
    double hitc_env_ = 0.0, hitc_phase_ = 0.0;
    double clang_env_ = 0.0, clang_phase_[3] = {0.0, 0.0, 0.0};
    double whoosh_env_ = 0.0, whoosh_t_ = 0.0, whoosh_phase_ = 0.0;
    double light_env_ = 0.0, light_phase_ = 0.0;
    dsp::OnePole blast_lp_;
    double boom_env_ = 0.0;
    double boom_phase_ = 0.0;
    double kill_env_ = 0.0;
    double kill_t_ = 0.0;
    double kill_phase_ = 0.0;
    double radio_env_ = 0.0;
    double radio_phase_ = 0.0;
    double sam_prox_ = 0.0;
    double sam_phase_ = 0.0;
    double avionics_t_ = 0.0;
    double lock_phase_ = 0.0;
    double rwr_phase_ = 0.0;
    double touch_strength_ = 0.0;
    double ev_phase_ = 0.0;
    double touch_phase_ = 0.0;
    double crash_phase_ = 0.0;
    double dc_x1_ = 0.0, dc_y1_ = 0.0;

    dsp::Rng rng_;
    dsp::Brown brown_;
    dsp::Pink pink_;
    dsp::OnePole rumble_lp_;
    dsp::OnePole hiss_lp_;
    dsp::OnePole mod_lp_;
    dsp::OnePole wind_lp_;
    dsp::OnePole wash_lp_;
    dsp::OnePole buffet_lp_;
    dsp::OnePole ab_lp_;
    dsp::OnePole thump_lp_;
    dsp::OnePole event_lp_;
    dsp::Biquad whine_bp_;
    dsp::Biquad roar_bp_;
    dsp::Biquad howl_bp_;
    dsp::Biquad event_bp_;
    dsp::Biquad cabin_;
};

}  // namespace su57
