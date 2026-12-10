#pragma once
// Sonido del Su-57.
//
// El sonido de un simulador no es un adorno: es telemetria por otro canal. El
// silbido del compresor dice el regimen del motor antes que el indicador, y el
// golpeteo del tren sobre las juntas de la pista da la velocidad de rodaje sin
// mirar nada.
//
// ARQUITECTURA. Un solo `AudioStream` con callback propio, no una coleccion
// de `Sound` sueltos. raylib no tiene filtro por fuente ni mezcla multinivel,
// y aqui hacen falta las dos: el motor son diez capas con parametros
// independientes y la cabina exige un paso bajo que no debe afectar a la voz.
// Ver docs/vol-17-sonido.md.
//
// REGLAS DEL HILO. `update` corre en el hilo principal y solo escribe atomics.
// El callback no reserva memoria, no abre archivos y no toca `Telemetry`.
//
// Estado: P4. Motor sintetizado, voz de Rita muestreada en ruso e ingles,
// eventos puntuales y Doppler. El banco vive en `resources/audio/rita/<idioma>`.

#include <memory>

#include "core/dynamics.hpp"

namespace su57 {

// Donde esta el oido respecto al avion. La directividad es lo que hace que
// orbitar cambie el timbre del aullido y del chorro, no solo el volumen.
struct SoundListener {
    bool cockpit = false;
    double directivity = 0.5;  // 1 mirando al morro, 0 en la cola
    double rear = 0.25;        // 1 detras de las toberas
    double distance = 30.0;    // camara al avion [m]
    double doppler = 1.0;      // factor de frecuencia en camara externa
    bool gear_down = true;     // tren abajo, para los avisos de tren
    bool speedbrake = false;   // freno aereo extendido
};

class SoundManager {
public:
    bool enabled = false;        // dispositivo abierto y stream sonando
    double master = 0.80;        // volumen general [0,1]
    double engine_volume = 0.85; // capa de motor [0,1]
    double voice_volume = 0.90;  // avisos de Rita [0,1]
    bool muted = false;

    SoundManager();
    ~SoundManager();

    // Reservan y liberan el dispositivo de audio. `init` es inocuo si no hay
    // tarjeta de sonido: el simulador vuela igual, en silencio.
    void init();
    void shutdown();

    // --- Continuos ---------------------------------------------------------
    // Se llaman cada cuadro con el estado actual; el gestor ajusta tono y
    // volumen en vez de disparar muestras sueltas.
    //
    //   MOTOR      tono ~ regimen del compresor, volumen ~ empuje
    //   CABINA     `ear.cockpit` cierra el paso bajo: la cupula y el casco se
    //              comen todo lo que hay por encima de 800 Hz
    //   ANGULO     `ear.directivity` y `ear.rear` colocan el oido alrededor
    //              del avion: aullido delante, chorro detras
    void update(const Telemetry& t, double dt, double throttle,
                double afterburner, const SoundListener& ear);

    // Silencia sin cerrar el dispositivo. Se llama con `false` al salir del
    // vuelo: el mezclador no debe quedarse con el ultimo regimen y seguir
    // rugiendo en el menu. La rampa de ganancia del sintetizador hace el
    // fundido, no un corte seco.
    void set_active(bool on);

    // Idioma de las locuciones: 0 ruso, 1 ingles, 2 sin voz. Cambia en
    // caliente; el banco ya esta cargado y solo se elige cual suena.
    void set_voice_language(int lang);

    // --- Puntuales ---------------------------------------------------------
    void gun();                        // disparo del canon
    void missile_launch();             // salida del misil del carril
    void flare();                      // contramedidas / bengalas
    // Explosion (fuerza 0..1) a `distance` metros: llega con retardo, mas
    // grave y apagada cuanto mas lejos.
    void explosion(double strength, double distance = 0.0);
    void hit_confirm();                // tictac al acertar al enemigo
    void airframe_hit();               // bala enemiga en el fuselaje
    void missile_pass();               // misil pasando muy cerca
    void crash_light();                // golpe de dano que no destruye
    void sonic_boom();                 // estampido sonico al cruzar Mach 1.0
    void kill_chime();                 // confirmacion tactica de baja
    void radio_beep();                 // pitido corto de radio tactica / AWACS
    void set_combat_tones(bool locked, bool rwr_track, bool rwr_launch,
                          double sam_prox = 0.0);
    void gear(bool down);              // tren
    void touchdown(double vs);         // volumen ~ velocidad vertical
    void crash();
    void warning(const std::string& id);   // avisos del HUD, uno por tipo
    void voice_info(const std::string& id);
    void voice_caution(const std::string& id);
    void voice_critical(const std::string& id);
    // Amenaza direccional concatenada (ej. "missile" + "dir_left" + "dir_high").
    // dir: -1 izq, +1 der, +2 frente, -2 cola, 0 sin rumbo; elev: +1 alto, -1 bajo.
    void threat_warning(const std::string& id, int dir = 0, int elev = 0,
                        bool critical = true);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    bool device_ = false;
    int lang_ = 0;
    int applied_lang_ = -1;
    bool prev_speedbrake_ = false;
    bool decision_announced_ = false;
    bool fuel_1500_ = false;
    bool fuel_1000_ = false;
    bool fuel_500_ = false;
    bool fuel_emergency_ = false;
    bool active_prev_ = false;

    // raylib no pasa datos de usuario al callback, asi que el mezclador se
    // engancha por un puntero de archivo. Solo hay un SoundManager vivo.
    static void audio_callback(void* buffer, unsigned int frames);
};

}  // namespace su57
