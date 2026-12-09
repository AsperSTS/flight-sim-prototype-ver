// Renderiza escenas de audio a WAV para escucharlas sin abrir el simulador.
//
// No es una prueba: es un banco de escucha. Cada archivo aísla una capa o un
// transitorio (ralenti, aullido, postcombustion) para poder juzgar el timbre
// con el oido, que es lo unico que no puede comprobar `sound_test`.
//
// Uso:  sound_render [carpeta_salida]
//       por defecto escribe en test-results/sounds

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "sound/engine.hpp"

using namespace su57;

namespace {

constexpr int SR = 48000;

bool write_wav(const std::string& path, const std::vector<float>& buf) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const unsigned frames = static_cast<unsigned>(buf.size() / 2);
    const unsigned data_bytes = frames * 4;   // 16 bits, 2 canales

    auto u32 = [f](unsigned v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [f](unsigned v) {
        unsigned short s = static_cast<unsigned short>(v);
        std::fwrite(&s, 2, 1, f);
    };

    std::fwrite("RIFF", 1, 4, f); u32(36 + data_bytes);
    std::fwrite("WAVEfmt ", 1, 8, f); u32(16); u16(1); u16(2);
    u32(SR); u32(SR * 4); u16(4); u16(16);
    std::fwrite("data", 1, 4, f); u32(data_bytes);
    for (float v : buf) {
        long s = std::lround(static_cast<double>(v) * 32767.0);
        s = std::clamp(s, -32768L, 32767L);
        unsigned short u = static_cast<unsigned short>(s & 0xffff);
        std::fwrite(&u, 2, 1, f);
    }
    std::fclose(f);
    return true;
}

using Script = std::function<EngineSynth::Params(double)>;

void render(const std::string& dir, const char* name, double seconds,
            const Script& script) {
    const unsigned frames = static_cast<unsigned>(seconds * SR);
    std::vector<float> buf(2u * frames);
    EngineSynth synth;
    for (unsigned i = 0; i < frames; i += 512) {
        const unsigned n = std::min(512u, frames - i);
        const double t = static_cast<double>(i) / SR;
        synth.render(&buf[2u * i], n, SR, script(t));
    }

    // Nivel pico, para que el banco sea comparable entre escenas.
    double peak = 0.0, acc = 0.0;
    for (float v : buf) {
        peak = std::max(peak, std::fabs(static_cast<double>(v)));
        acc += static_cast<double>(v) * v;
    }
    const double rms = std::sqrt(acc / buf.size());

    const std::string path = dir + "/" + name;
    std::printf("  %-26s %5.1f s   rms %5.3f   pico %5.3f\n", name, seconds,
                rms, peak);
    write_wav(path, buf);
}

EngineSynth::Params base(double spool, double qbar, double dir = 1.0,
                         double rear = 0.10) {
    EngineSynth::Params p;
    p.spool = spool;
    p.qbar = qbar;
    p.directivity = dir;
    p.rear = rear;
    p.distance = 55.0;
    p.master = 0.80;
    p.volume = 0.85;
    return p;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string dir = (argc > 1) ? argv[1] : "test-results/sounds";
    std::printf("SONIDOS DEL SU-57 -> %s\n", dir.c_str());

    render(dir, "01_ralenti.wav", 3.0, [](double) {
        return base(0.05, 0.0);
    });

    render(dir, "02_militar.wav", 3.0, [](double) {
        return base(0.60, 8000.0);
    });

    render(dir, "03_plena.wav", 3.0, [](double) {
        return base(1.00, 20000.0);
    });

    // Rampa de gas: el barrido de tono completo, que es donde se nota si el
    // motor "sube" o solo cambia de volumen.
    render(dir, "04_rampa.wav", 10.0, [](double t) {
        const double k = std::clamp(t / 10.0, 0.0, 1.0);
        return base(0.05 + 0.95 * k, 25000.0 * k);
    });

    render(dir, "05_cabina.wav", 4.0, [](double) {
        EngineSynth::Params p = base(0.70, 12000.0);
        p.cockpit = true;
        return p;
    });

    // Ventana del aullido: de 40 % a 90 % de RPM y vuelta a caer.
    render(dir, "06_aullido.wav", 8.0, [](double t) {
        const double k = t / 4.0;
        const double up = std::clamp(k, 0.0, 1.0);
        const double sp = (t < 4.0) ? (0.40 + 0.50 * up)
                                    : (0.90 - 0.50 * std::clamp((t - 4.0) / 4.0, 0.0, 1.0));
        return base(sp, 14000.0, 1.0, 0.05);
    });

    // Postcombustion: golpe de ignicion a los 1.0 s y rugido despues.
    render(dir, "07_postcombustion.wav", 5.0, [](double t) {
        EngineSynth::Params p = base(0.95, 24000.0, 0.6, 0.6);
        p.ab = std::clamp((t - 1.0) / 1.2, 0.0, 1.0);
        return p;
    });

    // Vuelo completo: ralenti, militar, postcombustion y tire con G.
    render(dir, "08_vuelo_completo.wav", 18.0, [](double t) {
        EngineSynth::Params p = base(0.10, 1000.0);
        if (t > 2.0) p.spool = 0.65;
        if (t > 4.0) p.qbar = 12000.0;
        if (t > 6.0) { p.spool = 0.98; p.ab = 1.0; p.qbar = 32000.0; }
        if (t > 11.0) { p.ab = 0.0; p.spool = 0.70; p.nz = 6.0; p.alpha = 0.55; }
        if (t > 14.0) { p.nz = 1.0; p.alpha = 0.05; }
        return p;
    });

    // Eventos puntuales: tren, rafaga de canon, misil y toma de contacto.
    render(dir, "09_eventos.wav", 9.0, [](double t) {
        EngineSynth::Params p = base(0.55, 9000.0);
        if (t > 0.6 && t < 0.75) p.gear = 1.0;
        // 25 disparos por segundo: el script se evalua por bloque de 10 ms.
        if (t > 1.5 && t < 3.0 && std::fmod(t, 0.04) < 0.011) p.gun = 1.0;
        if (t > 4.0 && t < 4.05) p.launch = 1.0;
        if (t > 6.5 && t < 6.55) p.touch = 0.8;
        return p;
    });

    return 0;
}
