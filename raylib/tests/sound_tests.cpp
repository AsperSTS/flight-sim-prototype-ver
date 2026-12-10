// Pruebas del motor de sintesis, sin tarjeta de sonido.
//
// No comprueban "que suene bien": eso es oido. Comprueban lo que un oido no
// puede distinguir de un fallo del mezclador: que la salida no este muda,
// que suba con el regimen, que el mute calle de verdad y que el filtro de
// cabina quite agudos. Si esto pasa, cualquier rareza que se oiga es de
// mezcla, no de codigo.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "sound/dsp.hpp"
#include "sound/engine.hpp"
#include "sound/rita.hpp"

using namespace su57;

static int fails = 0;

static void check(const std::string& name, bool ok,
                  const std::string& detail = "") {
    std::printf("  [%s] %s%s%s\n", ok ? "OK  " : "FALLA", name.c_str(),
                detail.empty() ? "" : "  ->  ", detail.c_str());
    if (!ok) ++fails;
}

namespace {

constexpr double SR = 48000.0;
constexpr int FRAMES = 24000;   // medio segundo: sobra para el suavizado

struct Block {
    // En el monton y no como miembro fijo: medio segundo es 192 KB, y con
    // cinco bloques vivos a la vez el marco de pila pasaba de 1 MB, que es
    // justo el limite por defecto de un hilo en Windows. El sintoma era un
    // SIGSEGV antes de imprimir la primera linea.
    std::vector<float> data = std::vector<float>(2 * FRAMES, 0.0f);

    double rms() const {
        double acc = 0.0;
        for (float v : data) acc += static_cast<double>(v) * v;
        return std::sqrt(acc / (2.0 * FRAMES));
    }
    double peak() const {
        double p = 0.0;
        for (float v : data) p = std::max(p, std::fabs(static_cast<double>(v)));
        return p;
    }
    // Energia de la primera diferencia: sube con el contenido agudo.
    double edge_energy() const {
        double acc = 0.0;
        for (int i = 1; i < 2 * FRAMES; ++i) {
            const double d = static_cast<double>(data[i]) - data[i - 1];
            acc += d * d;
        }
        return acc;
    }
    bool finite_and_bounded() const {
        for (float v : data)
            if (!std::isfinite(v) || std::fabs(v) > 1.0f) return false;
        return true;
    }
};

Block render(const EngineSynth::Params& p) {
    Block b;
    EngineSynth synth;
    synth.render(b.data.data(), FRAMES, SR, p);
    return b;
}

Block render(double spool, double master, bool cockpit) {
    EngineSynth::Params p;
    p.spool = spool;
    p.master = master;
    p.volume = 1.0;
    p.cockpit = cockpit;
    return render(p);
}

}  // namespace

int main() {
    std::printf("PRUEBAS DE SONIDO\n");

    const Block idle = render(0.0, 1.0, false);
    const Block full = render(1.0, 1.0, false);
    const Block muted = render(1.0, 0.0, false);
    const Block cabin = render(1.0, 1.0, true);
    const Block outside = render(1.0, 1.0, false);

    check("el motor no esta mudo en ralenti", idle.rms() > 1e-4,
          std::to_string(idle.rms()));
    check("el motor sube con el regimen", full.rms() > idle.rms() * 3.0,
          std::to_string(full.rms()) + " vs " + std::to_string(idle.rms()));
    check("el mute deja silencio exacto", muted.rms() == 0.0,
          std::to_string(muted.rms()));
    check("la cabina quita agudos", cabin.edge_energy() < outside.edge_energy(),
          std::to_string(cabin.edge_energy()) + " vs " +
              std::to_string(outside.edge_energy()));
    check("la salida es finita y cabe en [-1,1]", full.finite_and_bounded());

    // Postcombustion: el rugido y el golpe tienen que sumar energia.
    EngineSynth::Params abp;
    abp.spool = 0.95;
    abp.master = 1.0;
    abp.volume = 1.0;
    abp.ab = 1.0;
    const Block ab = render(abp);
    const Block dry = render(0.95, 1.0, false);
    check("la postcombustion suma energia", ab.rms() > dry.rms() * 1.05,
          std::to_string(ab.rms()) + " vs " + std::to_string(dry.rms()));
    check("la postcombustion no satura", ab.finite_and_bounded());

    // Aullido: delante del avion tiene que oirse mas que detras.
    EngineSynth::Params howl_front;
    howl_front.spool = 0.65;
    howl_front.master = 1.0;
    howl_front.volume = 1.0;
    howl_front.directivity = 1.0;
    howl_front.rear = 0.0;
    EngineSynth::Params howl_back = howl_front;
    howl_back.directivity = 0.0;
    const Block front = render(howl_front);
    const Block back = render(howl_back);
    check("el aullido depende del angulo", front.rms() > back.rms() * 1.03,
          std::to_string(front.rms()) + " vs " + std::to_string(back.rms()));

    // Eventos puntuales: cada uno debe aportar energia sobre la misma base.
    // La primera pasada calienta la ganancia (su rampa de 80 ms tambien
    // atenua un evento que llegue en el primer bloque); se mide la segunda.
    EngineSynth::Params ev;
    ev.spool = 0.20;
    ev.master = 1.0;
    ev.volume = 1.0;
    auto second_block = [&ev](bool gun, bool launch, bool touch, double duck) {
        EngineSynth synth;
        Block warm;
        synth.render(warm.data.data(), FRAMES, SR, ev);
        EngineSynth::Params q = ev;
        q.gun = gun ? 1.0 : 0.0;
        q.launch = launch ? 1.0 : 0.0;
        q.touch = touch ? 1.0 : 0.0;
        q.duck = duck;
        Block b;
        synth.render(b.data.data(), FRAMES, SR, q);
        return b;
    };
    const Block quiet = second_block(false, false, false, 1.0);
    const Block gun = second_block(true, false, false, 1.0);
    check("el canon aporta energia", gun.peak() > quiet.peak() * 1.05,
          std::to_string(gun.peak()) + " vs " + std::to_string(quiet.peak()));
    const Block launch = second_block(false, true, false, 1.0);
    check("el misil aporta energia", launch.peak() > quiet.peak() * 1.02);
    const Block touch = second_block(false, false, true, 1.0);
    check("la toma de contacto aporta energia", touch.peak() > quiet.peak() * 1.05);

    // Ducking: mientras habla Rita, el motor baja a la mitad.
    const Block ducked = second_block(false, false, false, 0.5);
    check("el ducking baja el motor", ducked.rms() < quiet.rms() * 0.75,
          std::to_string(ducked.rms()) + " vs " + std::to_string(quiet.rms()));

    // --- Rita: cola de prioridad -----------------------------------------
    {
        Rita r;
        r.set_duration("rwr_launch", 0.4);
        r.set_duration("dir_left", 0.35);
        r.set_duration("dir_low", 0.3);
        r.threat("rwr_launch", Prio::Critical, -1, -1);
        const auto out = r.update(0.0, false);
        check("la amenaza concatena tres piezas",
              out.size() == 1 && out[0].clips.size() == 3);
    }
    {
        Rita r;
        r.set_duration("info", 0.5);
        r.set_duration("crit", 0.5);
        r.say("info", Prio::Info);
        const auto first = r.update(0.0, false);
        r.say("crit", Prio::Critical);
        const auto second = r.update(0.0, true);
        check("una critica corta a una informativa",
              first.size() == 1 && second.size() == 1 && second[0].flush);
    }
    {
        Rita r;
        r.set_duration("warn", 0.5);
        r.set_duration("info", 0.5);
        r.say("warn", Prio::Warning);
        r.update(0.0, false);
        r.say("info", Prio::Info);
        const auto out = r.update(0.0, true);
        check("una informativa no corta a una advertencia", out.empty());
    }
    {
        Rita r;
        r.set_duration("x", 0.5);
        r.say("x", Prio::Warning);
        r.update(0.0, false);
        r.update(0.0, true);      // sigue sonando
        r.say("x", Prio::Warning);
        check("el cooldown evita repetir el mismo aviso", r.queued() == 0);
        r.update(3.1, false);
        r.say("x", Prio::Warning);
        check("pasado el cooldown vuelve a entrar", r.queued() == 1);
    }

    // Primitivas del DSP. La entrada tiene que ser ruido blanco: el rosa y
    // el marron son integradores, y con una constante su salida crece.
    dsp::Rng rng;
    dsp::Pink pink;
    dsp::Brown brown;
    bool primitivas_ok = true;
    for (int i = 0; i < 100000; ++i) {
        const double w = rng.white();
        const double p = pink.process(w);
        const double b = brown.process(w);
        if (!std::isfinite(p) || !std::isfinite(b) || std::fabs(p) > 4.0 ||
            std::fabs(b) > 4.0) {
            primitivas_ok = false;
            break;
        }
    }
    check("el ruido no diverge", primitivas_ok);
    check("smoothstep sujeta los extremos",
          dsp::smoothstep(1.0, 2.0, 0.5) == 0.0 &&
              dsp::smoothstep(1.0, 2.0, 2.5) == 1.0);
    check("el limitador no pasa de 1", std::fabs(dsp::soft_clip(50.0)) <= 1.0);

    std::printf("%s\n", fails == 0 ? "TODO CORRECTO" : "HAY FALLOS");
    return fails == 0 ? 0 : 1;
}
