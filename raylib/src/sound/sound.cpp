#include "sound/sound.hpp"

namespace su57 {

// Todas las funciones son inocuas mientras no haya muestras. Se dejan
// definidas y no solo declaradas para que el programa ENLACE: asi el modulo
// se puede conectar de verdad en sim_loop y comprobar que las llamadas caen
// donde deben, antes de que exista un solo archivo de audio.
//
// Cuando se implemente, el orden razonable es:
//   1. InitAudioDevice() de raylib en `init`.
//   2. Motor y viento en `update`, que son continuos y los que mas informan.
//   3. Los puntuales, que son los faciles.

void SoundManager::init() { device_ = false; }
void SoundManager::shutdown() { device_ = false; }

void SoundManager::update(const Telemetry& t, double throttle,
                          double afterburner) {
    (void)t; (void)throttle; (void)afterburner;
    if (!enabled) return;
}

void SoundManager::gun() {}
void SoundManager::missile_launch() {}
void SoundManager::gear(bool down) { (void)down; }
void SoundManager::touchdown(double vs) { (void)vs; }
void SoundManager::crash() {}
void SoundManager::warning(const std::string& id) { (void)id; }

}  // namespace su57
