#pragma once
// Rita: la voz del RI-65, como cola de prioridad.
//
// No reproduce nada. Decide QUE debe sonar, CUANDO y con que prioridad. El
// mezclador solo obedece. Esa separacion permite probar las reglas (una voz
// a la vez, la critica corta a la informativa, cooldown por aviso) sin abrir
// una tarjeta de sonido.
//
// Ver docs/vol-17-sonido.md § 17.5.

#include <cstddef>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace su57 {

enum class Prio { Info = 0, Caution = 1, Warning = 2, Critical = 3 };

struct RitaClip {
    std::string id;
    double seconds = 0.6;
};

struct RitaUtterance {
    std::vector<RitaClip> clips;
    Prio prio = Prio::Info;
    bool flush = false;   // corta lo que este sonando
};

class Rita {
public:
    // Duracion real de cada clip, que pone el banco de voz al cargar.
    void set_duration(const std::string& id, double seconds);

    // Vuelve a cero: cooldowns, cola y locucion en curso. Al empezar un vuelo.
    void reset();

    // Encola un aviso suelto.
    void say(const std::string& id, Prio p);

    // Amenaza modular: [amenaza] + [direccion] + [elevacion].
    // dir: -1 izquierda, 0 ninguna, +1 derecha.
    // elev: -1 abajo, 0 ninguna, +1 arriba.
    void threat(const std::string& id, Prio p, int dir, int elev);

    // Avanza el reloj y devuelve lo que hay que reproducir ahora (0 o 1).
    std::vector<RitaUtterance> update(double dt, bool voice_busy);

    std::size_t queued() const { return queue_.size(); }
    bool speaking() const { return busy_left_ > 0.0; }

private:
    struct Entry {
        std::vector<RitaClip> clips;
        Prio prio = Prio::Info;
        double total = 0.0;
    };

    std::deque<Entry> queue_;
    std::unordered_map<std::string, double> durations_;
    std::unordered_map<std::string, double> next_allowed_;

    double now_ = 0.0;
    double busy_left_ = 0.0;
    Prio current_prio_ = Prio::Info;

    double duration_of(const std::string& id) const;
    bool ready(const std::string& id) const;
    void arm(const Entry& e);
    bool push(Entry e);
    RitaUtterance take(bool flush);
};

}  // namespace su57
