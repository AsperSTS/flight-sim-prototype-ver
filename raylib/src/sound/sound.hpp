#pragma once
// Sonido. ESQUELETO: la interfaz esta completa y el motor no.
//
// POR QUE EXISTE VACIO. El sonido de un simulador no es un adorno que se
// pega al final: es telemetria por otro canal. El silbido del compresor dice
// el regimen del motor antes que el indicador, el bufido del flujo separado
// avisa de la entrada en perdida antes que el HUD, y el golpeteo del tren
// sobre las juntas de la pista da la velocidad de rodaje sin mirar nada.
// Definir ahora QUE se va a sonorizar obliga a que el resto del programa
// exponga esos datos, y eso ya vale aunque no suene nada.
//
// Estado: sin archivos de audio. Todas las llamadas son inocuas. Cuando haya
// muestras, se implementa `SoundManager` y se descomentan las llamadas en
// app/sim_loop.cpp, marcadas con "SONIDO:".

#include <string>

#include "core/dynamics.hpp"

namespace su57 {

class SoundManager {
public:
    bool enabled = false;      // sin muestras cargadas, nada que reproducir
    double master = 0.8;       // volumen general [0,1]

    // Reservan y liberan el dispositivo de audio.
    void init();
    void shutdown();

    // --- Continuos ---------------------------------------------------------
    // Se llaman cada cuadro con el estado actual; el gestor ajusta tono y
    // volumen en vez de disparar muestras sueltas.
    //
    //   MOTOR      tono ~ regimen del compresor, volumen ~ empuje
    //   VIENTO     volumen ~ presion dinamica; es la senal mas honesta de
    //              velocidad que tiene el piloto con los ojos fuera
    //   PERDIDA    bufido del flujo separado, entra con alfa alta
    //   ESTRUCTURA crujido bajo factor de carga alto
    void update(const Telemetry& t, double throttle, double afterburner);

    // --- Puntuales ---------------------------------------------------------
    void gun();                        // disparo del canon
    void missile_launch();             // salida del misil del carril
    void gear(bool down);              // tren
    void touchdown(double vs);         // volumen ~ velocidad vertical
    void crash();
    void warning(const std::string& id);   // avisos del HUD, uno por tipo

private:
    bool device_ = false;
};

}  // namespace su57
