#include "sound/sound.hpp"

#include <raylib.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "sound/dsp.hpp"
#include "sound/engine.hpp"
#include "sound/rita.hpp"

#ifndef RESOURCES_PATH
#define RESOURCES_PATH "resources/"
#endif

namespace su57 {
namespace {

constexpr int kSampleRate = 48000;
constexpr int kBlockFrames = 512;   // 10,7 ms a 48 kHz
constexpr int kRingSize = 64;
constexpr double kClipGap = 0.06;   // separacion entre piezas de una amenaza

// raylib no ofrece datos de usuario en el callback de audio. Con un solo
// SoundManager vivo, un puntero de archivo resuelve el enganche sin trucos.
SoundManager* g_active = nullptr;

// Decodifica un WAV a mono a 48 kHz. Los clips del catalogo ya vienen asi;
// la remuestreo existe para que un archivo de usuario no rompa la mezcla.
std::vector<float> load_mono_48k(const char* path, double& seconds) {
    std::vector<float> out;
    Wave w = LoadWave(path);
    if (w.frameCount == 0 || w.data == nullptr) return out;

    float* samples = LoadWaveSamples(w);
    if (samples == nullptr) {
        UnloadWave(w);
        return out;
    }

    const unsigned channels = w.channels ? w.channels : 1;
    const unsigned frames = w.frameCount;
    std::vector<float> mono(frames);
    for (unsigned i = 0; i < frames; ++i) {
        float acc = 0.0f;
        for (unsigned c = 0; c < channels; ++c) acc += samples[i * channels + c];
        mono[i] = acc / static_cast<float>(channels);
    }
    UnloadWaveSamples(samples);

    const double src = w.sampleRate ? static_cast<double>(w.sampleRate) : 48000.0;
    UnloadWave(w);

    if (std::fabs(src - 48000.0) < 1.0) {
        out = std::move(mono);
    } else {
        const double step = src / 48000.0;
        const std::size_t n = static_cast<std::size_t>(frames / step);
        out.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            const double pos = static_cast<double>(i) * step;
            const std::size_t i0 = static_cast<std::size_t>(pos);
            const std::size_t i1 = std::min(i0 + 1, static_cast<std::size_t>(frames) - 1);
            const double f = pos - static_cast<double>(i0);
            out[i] = static_cast<float>((1.0 - f) * mono[i0] + f * mono[i1]);
        }
    }

    seconds = static_cast<double>(out.size()) / 48000.0;
    return out;
}

}  // namespace

// --------------------------------------------------------------------------
struct SoundManager::Impl {
    struct VoiceClip {
        std::vector<float> pcm;
    };

    AudioStream stream{};
    bool stream_ready = false;

    // Lo que escribe el hilo principal. Atomics sueltos: no hay cerrojos y
    // el callback nunca espera.
    std::atomic<float> a_spool{0.0f};
    std::atomic<float> a_ab{0.0f};
    std::atomic<float> a_qbar{0.0f};
    std::atomic<float> a_nz{1.0f};
    std::atomic<float> a_alpha{0.0f};
    std::atomic<float> a_dir{0.5f};
    std::atomic<float> a_rear{0.25f};
    std::atomic<float> a_dist{30.0f};
    std::atomic<float> a_doppler{1.0f};
    // Arranca en silencio: el callback ya corre en el menu de inicio, y un
    // motor al ralenti ahi seria un zumbido sin avion.
    std::atomic<float> a_master{0.0f};
    std::atomic<float> a_engine{0.85f};
    std::atomic<float> a_voice{0.90f};
    std::atomic<bool> a_cockpit{false};
    std::atomic<bool> a_muted{false};

    // Eventos puntuales: el hilo principal los incrementa, el callback los
    // consume de golpe. Un contador y no un booleano para no perder dos
    // disparos del canon en el mismo bloque.
    std::atomic<int> ev_gun{0};
    std::atomic<int> ev_launch{0};
    std::atomic<int> ev_gear{0};
    std::atomic<int> ev_crash{0};
    std::atomic<int> ev_flare{0};
    std::atomic<int> ev_boom{0};
    std::atomic<int> ev_kill{0};
    std::atomic<int> ev_radio{0};
    std::atomic<float> ev_blast{0.0f};
    std::atomic<float> ev_blast_far{0.0f};
    std::atomic<int> ev_hitc{0};
    std::atomic<int> ev_clang{0};
    std::atomic<int> ev_pass{0};
    std::atomic<int> ev_lighthit{0};
    // Explosiones en transito: el sonido viaja a 340 m/s, y una explosion a
    // 3 km llega 9 s despues del destello. Solo el hilo principal las toca.
    struct PendingBlast { double delay, strength, far; };
    std::vector<PendingBlast> pending_blasts;
    std::atomic<float> ev_touch{0.0f};
    std::atomic<float> a_sam_prox{0.0f};
    std::atomic<bool> a_locked{false};
    std::atomic<bool> a_rwr_track{false};
    std::atomic<bool> a_rwr_launch{false};

    // Estado del hilo de audio.
    EngineSynth synth;
    Rita rita;
    std::vector<std::unique_ptr<VoiceClip>> clips;

    // Dos bancos completos, ruso e ingles, cargados a la vez. Cambiar de
    // idioma es elegir cual se consulta, no leer del disco en el callback.
    struct VoiceBank {
        std::unordered_map<std::string, int> ids;
        std::unordered_map<std::string, double> seconds;
        bool loaded = false;
    };
    VoiceBank banks[2];
    std::atomic<int> active_bank{0};
    std::atomic<unsigned> voice_gen{0};
    bool bank_loaded = false;

    // Cola sin bloqueo de clips hacia el callback. Un productor (hilo
    // principal) y un consumidor (hilo de audio).
    struct Cmd {
        int clip = -1;
        bool flush = false;
        unsigned gen = 0;
    };
    Cmd ring[kRingSize];
    std::atomic<unsigned> head{0};   // consumidor
    std::atomic<unsigned> tail{0};   // productor
    std::atomic<bool> voice_busy{false};

    // Solo hilo de audio.
    int cur_clip = -1;
    std::size_t cur_pos = 0;
    int gap_left = 0;
    unsigned gen_ = 0;

    bool push(const Cmd& c) {
        const unsigned t = tail.load(std::memory_order_relaxed);
        const unsigned h = head.load(std::memory_order_acquire);
        if (t - h >= static_cast<unsigned>(kRingSize)) return false;
        ring[t % kRingSize] = c;
        tail.store(t + 1, std::memory_order_release);
        return true;
    }

    bool pop(Cmd& c) {
        const unsigned h = head.load(std::memory_order_relaxed);
        const unsigned t = tail.load(std::memory_order_acquire);
        if (h == t) return false;
        c = ring[h % kRingSize];
        head.store(h + 1, std::memory_order_release);
        return true;
    }

    bool peek(Cmd& c) const {
        const unsigned h = head.load(std::memory_order_acquire);
        const unsigned t = tail.load(std::memory_order_acquire);
        if (h == t) return false;
        c = ring[h % kRingSize];
        return true;
    }

    int find(const std::string& id) const {
        const VoiceBank& b = banks[active_bank.load(std::memory_order_relaxed)];
        const auto it = b.ids.find(id);
        return it == b.ids.end() ? -1 : it->second;
    }

    // Descarta los comandos que pertenecen a una generacion anterior (un
    // cambio de idioma). El consumidor es el unico que toca la cabeza.
    bool peek_current(unsigned gen, Cmd& c) {
        while (peek(c)) {
            if (c.gen == gen) return true;
            pop(c);
        }
        return false;
    }

    bool pop_current(unsigned gen, Cmd& c) {
        while (pop(c))
            if (c.gen == gen) return true;
        return false;
    }

    void load_language(int lang, const char* dir);
    void load_bank();
    void select_language(int lang);
    void enqueue(const RitaUtterance& u);
    void render(void* buffer, unsigned frames);
};

void SoundManager::Impl::load_language(int lang, const char* dir) {
    if (lang < 0 || lang > 1 || !DirectoryExists(dir)) return;

    FilePathList list = LoadDirectoryFiles(dir);
    for (unsigned i = 0; i < list.count; ++i) {
        const char* path = list.paths[i];
        if (!IsFileExtension(path, ".wav")) continue;

        const std::string name = GetFileNameWithoutExt(path);
        if (banks[lang].ids.count(name) != 0) continue;

        double seconds = 0.0;
        std::vector<float> pcm = load_mono_48k(path, seconds);
        if (pcm.empty()) continue;

        auto clip = std::make_unique<VoiceClip>();
        clip->pcm = std::move(pcm);
        banks[lang].ids[name] = static_cast<int>(clips.size());
        banks[lang].seconds[name] = seconds;
        clips.push_back(std::move(clip));
    }
    UnloadDirectoryFiles(list);
    banks[lang].loaded = !banks[lang].ids.empty();
}

void SoundManager::Impl::load_bank() {
    load_language(0, RESOURCES_PATH "audio/rita/ru");
    load_language(1, RESOURCES_PATH "audio/rita/en");

    // Compatibilidad con un banco plano, sin subcarpetas.
    if (!banks[0].loaded)
        load_language(0, RESOURCES_PATH "audio/rita");

    bank_loaded = banks[0].loaded || banks[1].loaded;
    TraceLog(LOG_INFO, "AUDIO: voz ruso %d clips, ingles %d clips",
             static_cast<int>(banks[0].ids.size()),
             static_cast<int>(banks[1].ids.size()));
}

void SoundManager::Impl::select_language(int lang) {
    const int idx = (lang == 1 && banks[1].loaded) ? 1 : 0;
    active_bank.store(idx, std::memory_order_relaxed);
    TraceLog(LOG_INFO, "AUDIO: voz de avisos en %s",
             idx == 1 ? "ingles" : "ruso");
    // Nueva generacion: el callback tira lo que quede encolado del idioma
    // anterior en vez de mezclar frases en dos idiomas.
    const unsigned gen = voice_gen.fetch_add(1, std::memory_order_relaxed) + 1;

    rita.reset();
    for (const auto& kv : banks[idx].seconds)
        rita.set_duration(kv.first, kv.second);

    Cmd stop;
    stop.clip = -1;
    stop.flush = true;
    stop.gen = gen;
    push(stop);
}

void SoundManager::Impl::enqueue(const RitaUtterance& u) {
    bool first = true;
    const unsigned gen = voice_gen.load(std::memory_order_relaxed);
    for (const RitaClip& rc : u.clips) {
        const int idx = find(rc.id);
        if (idx < 0) continue;   // clip no instalado: se salta, no se rompe
        Cmd c;
        c.clip = idx;
        c.flush = u.flush && first;
        c.gen = gen;
        if (!push(c)) break;
        first = false;
    }
}

void SoundManager::Impl::render(void* buffer, unsigned frames) {
    float* out = static_cast<float*>(buffer);

    // Si cambia el idioma, el callback corta lo que estuviera sonando y
    // descarta lo encolado: nada de mezclar ruso e ingles en la misma frase.
    const unsigned gen = voice_gen.load(std::memory_order_relaxed);
    if (gen != gen_) {
        gen_ = gen;
        cur_clip = -1;
        cur_pos = 0;
        gap_left = 0;
    }

    // Una critica que llega mientras suena una informativa se abre paso en
    // el siguiente bloque, no al terminar la frase.
    Cmd c;
    if (peek_current(gen, c) && c.flush) {
        pop(c);
        cur_clip = -1;
        cur_pos = 0;
        gap_left = 0;
        if (c.clip >= 0) cur_clip = c.clip;
    }

    // Sin voz activa, empieza la siguiente pieza. El hueco entre piezas de
    // una amenaza modular lo marca `gap_left`.
    if (cur_clip < 0 && gap_left <= 0) {
        if (pop_current(gen, c) && c.clip >= 0) {
            cur_clip = c.clip;
            cur_pos = 0;
        }
    }

    const bool muted = a_muted.load(std::memory_order_relaxed);
    const double master = muted ? 0.0
                                : static_cast<double>(a_master.load(std::memory_order_relaxed));
    const bool voice_on = a_voice.load(std::memory_order_relaxed) > 0.001;

    EngineSynth::Params p;
    p.spool = a_spool.load(std::memory_order_relaxed);
    p.ab = a_ab.load(std::memory_order_relaxed);
    p.qbar = a_qbar.load(std::memory_order_relaxed);
    p.nz = a_nz.load(std::memory_order_relaxed);
    p.alpha = a_alpha.load(std::memory_order_relaxed);
    p.directivity = a_dir.load(std::memory_order_relaxed);
    p.rear = a_rear.load(std::memory_order_relaxed);
    p.distance = a_dist.load(std::memory_order_relaxed);
    p.doppler = a_doppler.load(std::memory_order_relaxed);
    p.master = muted ? 0.0 : a_master.load(std::memory_order_relaxed);
    p.volume = a_engine.load(std::memory_order_relaxed);
    p.cockpit = a_cockpit.load(std::memory_order_relaxed);
    p.duck = voice_busy.load(std::memory_order_relaxed) ? 0.28 : 1.0;
    p.gun = ev_gun.exchange(0, std::memory_order_relaxed) > 0 ? 1.0 : 0.0;
    p.launch = ev_launch.exchange(0, std::memory_order_relaxed) > 0 ? 1.0 : 0.0;
    p.gear = ev_gear.exchange(0, std::memory_order_relaxed) > 0 ? 1.0 : 0.0;
    p.crash = ev_crash.exchange(0, std::memory_order_relaxed) > 0 ? 1.0 : 0.0;
    p.flare = ev_flare.exchange(0, std::memory_order_relaxed) > 0 ? 1.0 : 0.0;
    p.explosion = ev_blast.exchange(0.0f, std::memory_order_relaxed);
    p.blast_far = ev_blast_far.exchange(0.0f, std::memory_order_relaxed);
    p.hit_confirm = ev_hitc.exchange(0, std::memory_order_relaxed) > 0 ? 1.0 : 0.0;
    p.airframe_hit = ev_clang.exchange(0, std::memory_order_relaxed) > 0 ? 1.0 : 0.0;
    p.whoosh = ev_pass.exchange(0, std::memory_order_relaxed) > 0 ? 1.0 : 0.0;
    p.light_hit = ev_lighthit.exchange(0, std::memory_order_relaxed) > 0 ? 1.0 : 0.0;
    p.sonic_boom = ev_boom.exchange(0, std::memory_order_relaxed) > 0 ? 1.0 : 0.0;
    p.kill_chime = ev_kill.exchange(0, std::memory_order_relaxed) > 0 ? 1.0 : 0.0;
    p.radio_beep = ev_radio.exchange(0, std::memory_order_relaxed) > 0 ? 1.0 : 0.0;
    p.sam_prox = a_sam_prox.load(std::memory_order_relaxed);
    p.touch = ev_touch.exchange(0.0f, std::memory_order_relaxed);
    p.locked = a_locked.load(std::memory_order_relaxed);
    p.rwr_track = a_rwr_track.load(std::memory_order_relaxed);
    p.rwr_launch = a_rwr_launch.load(std::memory_order_relaxed);

    synth.render(out, frames, kSampleRate, p);

    // La voz va despues del motor con ganancia alta para dominar siempre
    const double vg = voice_on ? master * a_voice.load(std::memory_order_relaxed) * 1.55 : 0.0;

    for (unsigned i = 0; i < frames; ++i) {
        double v = 0.0;
        if (cur_clip >= 0) {
            const auto& pcm = clips[static_cast<std::size_t>(cur_clip)]->pcm;
            v = static_cast<double>(pcm[cur_pos]) * vg;
            ++cur_pos;
            if (cur_pos >= pcm.size()) {
                cur_clip = -1;
                cur_pos = 0;
                gap_left = static_cast<int>(kClipGap * kSampleRate);
            }
        } else if (gap_left > 0) {
            --gap_left;
        }

        const double l = dsp::soft_clip(static_cast<double>(out[2 * i]) + v);
        out[2 * i] = static_cast<float>(l);
        out[2 * i + 1] = static_cast<float>(l);
    }

    Cmd next;
    const bool busy =
        cur_clip >= 0 || gap_left > 0 || peek_current(gen, next);
    voice_busy.store(busy, std::memory_order_relaxed);
}

void SoundManager::audio_callback(void* buffer, unsigned int frames) {
    if (g_active && g_active->impl_) g_active->impl_->render(buffer, frames);
}

// --------------------------------------------------------------------------
SoundManager::SoundManager() = default;

SoundManager::~SoundManager() { shutdown(); }

void SoundManager::init() {
    if (device_) return;
    if (!impl_) impl_ = std::make_unique<Impl>();

    InitAudioDevice();
    if (!IsAudioDeviceReady()) {
        enabled = false;
        return;
    }

    SetAudioStreamBufferSizeDefault(kBlockFrames);
    impl_->stream = LoadAudioStream(kSampleRate, 32, 2);
    if (!IsAudioStreamReady(impl_->stream)) {
        CloseAudioDevice();
        enabled = false;
        return;
    }

    impl_->synth.reset();
    impl_->rita.reset();
    impl_->load_bank();
    impl_->select_language(0);
    applied_lang_ = 0;
    impl_->stream_ready = true;
    g_active = this;
    SetAudioStreamCallback(impl_->stream, &SoundManager::audio_callback);
    PlayAudioStream(impl_->stream);

    device_ = true;
    enabled = true;
}

void SoundManager::shutdown() {
    if (impl_ && impl_->stream_ready) {
        StopAudioStream(impl_->stream);
        SetAudioStreamCallback(impl_->stream, nullptr);
        UnloadAudioStream(impl_->stream);
        impl_->stream_ready = false;
    }
    if (g_active == this) g_active = nullptr;
    if (device_) {
        CloseAudioDevice();
        device_ = false;
    }
    enabled = false;
    impl_.reset();
}

void SoundManager::update(const Telemetry& t, double dt, double throttle,
                          double afterburner, const SoundListener& ear) {
    (void)throttle;   // el nucleo sigue a `spool`, que ya lleva el retardo
    if (!impl_ || !enabled) return;

    // Explosiones lejanas: se liberan cuando llega el sonido.
    for (auto& pb : impl_->pending_blasts) pb.delay -= dt;
    for (const auto& pb : impl_->pending_blasts) {
        if (pb.delay > 0.0) continue;
        const float s = static_cast<float>(pb.strength);
        if (s > impl_->ev_blast.load(std::memory_order_relaxed)) {
            impl_->ev_blast.store(s, std::memory_order_relaxed);
            impl_->ev_blast_far.store(static_cast<float>(pb.far), std::memory_order_relaxed);
        }
    }
    impl_->pending_blasts.erase(
        std::remove_if(impl_->pending_blasts.begin(), impl_->pending_blasts.end(),
                       [](const SoundManager::Impl::PendingBlast& pb) { return pb.delay <= 0.0; }),
        impl_->pending_blasts.end());

    // Cambio de idioma en caliente. Se aplica aqui, en el hilo principal,
    // para no tocar el banco desde el callback.
    if (lang_ != applied_lang_) {
        const int l = (lang_ < 0) ? 0 : (lang_ > 2 ? 2 : lang_);
        applied_lang_ = l;
        impl_->select_language(l);
    }
    const bool voice_off = (applied_lang_ == 2);

    impl_->a_spool.store(static_cast<float>(dsp::clampd(t.spool, 0.0, 1.0)),
                         std::memory_order_relaxed);
    impl_->a_ab.store(static_cast<float>(dsp::clampd(afterburner, 0.0, 1.0)),
                      std::memory_order_relaxed);
    impl_->a_qbar.store(static_cast<float>(dsp::clampd(t.qbar, 0.0, 200000.0)),
                        std::memory_order_relaxed);
    impl_->a_nz.store(static_cast<float>(dsp::clampd(t.nz, -12.0, 12.0)),
                      std::memory_order_relaxed);
    impl_->a_alpha.store(static_cast<float>(dsp::clampd(t.alpha, -1.4, 1.4)),
                         std::memory_order_relaxed);
    impl_->a_dir.store(static_cast<float>(dsp::clampd(ear.directivity, 0.0, 1.0)),
                       std::memory_order_relaxed);
    impl_->a_rear.store(static_cast<float>(dsp::clampd(ear.rear, 0.0, 1.0)),
                        std::memory_order_relaxed);
    impl_->a_dist.store(static_cast<float>(dsp::clampd(ear.distance, 2.0, 5000.0)),
                        std::memory_order_relaxed);
    impl_->a_doppler.store(static_cast<float>(dsp::clampd(ear.doppler, 0.80, 1.25)),
                           std::memory_order_relaxed);
    impl_->a_master.store(static_cast<float>(dsp::clampd(master, 0.0, 1.0)),
                          std::memory_order_relaxed);
    impl_->a_engine.store(
        static_cast<float>(dsp::clampd(engine_volume, 0.0, 1.0)),
        std::memory_order_relaxed);
    impl_->a_voice.store(
        voice_off ? 0.0f
                  : static_cast<float>(dsp::clampd(voice_volume, 0.0, 1.0)),
        std::memory_order_relaxed);
    impl_->a_cockpit.store(ear.cockpit, std::memory_order_relaxed);
    impl_->a_muted.store(muted, std::memory_order_relaxed);

    // --- Avisos automaticos ---------------------------------------------
    // Rita pone los cooldowns y la prioridad; aqui solo se describe la
    // condicion. Un aviso que sigue presente no se repite hasta que expira.
    if (!voice_off) {
        if (t.stalled) impl_->rita.say("over_aoa", Prio::Critical);
        if (t.over_g) impl_->rita.say("over_g", Prio::Warning);
        if (t.over_q) impl_->rita.say("overspeed", Prio::Warning);
        if (t.over_temp) impl_->rita.say("overheat", Prio::Warning);

        if (ear.speedbrake && !prev_speedbrake_)
            impl_->rita.say("speedbrake", Prio::Info);
        prev_speedbrake_ = ear.speedbrake;

        if (!t.on_ground && !t.crashed) {
            if (t.agl < 200.0 && t.vs < -8.0)
                impl_->rita.say("pull_up", Prio::Critical);
            else if (t.agl < 320.0 && t.vs < -14.0)
                impl_->rita.say("terrain", Prio::Warning);
            else if (t.agl < 80.0)
                impl_->rita.say("altitude", Prio::Warning);
            if (std::fabs(t.roll) > 1.30)
                impl_->rita.say(t.roll > 0.0 ? "bank_right" : "bank_left",
                                Prio::Info);
            if (!ear.gear_down && t.agl < 180.0 && t.vs < -3.0 && t.tas < 120.0)
                impl_->rita.say("gear_warning", Prio::Critical);
            else if (!ear.gear_down && t.agl < 300.0 && t.tas < 130.0)
                impl_->rita.say("gear_check", Prio::Warning);
            if (ear.gear_down && t.vs < -2.0 && t.agl < 60.0 &&
                !decision_announced_) {
                impl_->rita.say("decision_height", Prio::Caution);
                decision_announced_ = true;
            }
        }
        if (t.agl > 150.0) decision_announced_ = false;
        // Re-armar avisos de combustible tras reabastecer en base o portaaviones.
        if (t.fuel > 2000.0)
            fuel_1500_ = fuel_1000_ = fuel_500_ = fuel_emergency_ = false;

        // Anuncios de combustible por umbral, una sola vez cada uno. No son
        // avisos de alarma: son el recuento que Rita da al piloto.
        if (t.fuel < 1500.0 && !fuel_1500_) {
            impl_->rita.say("fuel_1500", Prio::Caution);
            fuel_1500_ = true;
        }
        if (t.fuel < 1000.0 && !fuel_1000_) {
            impl_->rita.say("fuel_1000", Prio::Caution);
            fuel_1000_ = true;
        }
        if (t.fuel < 500.0 && !fuel_500_) {
            impl_->rita.say("fuel_500", Prio::Warning);
            fuel_500_ = true;
        }
        if (t.fuel < 300.0 && !fuel_emergency_) {
            impl_->rita.say("fuel_emergency", Prio::Critical);
            fuel_emergency_ = true;
        }
        if (t.fuel < CFG.fuel_capacity * 0.12)
            impl_->rita.say("bingo", Prio::Caution);
    }

    const bool busy = impl_->voice_busy.load(std::memory_order_relaxed);
    for (const RitaUtterance& u : impl_->rita.update(dt, busy))
        impl_->enqueue(u);
}

void SoundManager::set_voice_language(int lang) {
    lang_ = (lang < 0) ? 0 : (lang > 2 ? 2 : lang);
}

void SoundManager::set_active(bool on) {
    if (!impl_) return;
    if (on) {
        // Nuevo vuelo: Rita vuelve a cero y los umbrales de combustible se
        // rearman. Sin esto, el segundo vuelo no anunciaria nada.
        if (!active_prev_) {
            impl_->rita.reset();
            prev_speedbrake_ = false;
            decision_announced_ = false;
            fuel_1500_ = fuel_1000_ = fuel_500_ = fuel_emergency_ = false;
        }
        active_prev_ = true;
        impl_->a_master.store(static_cast<float>(dsp::clampd(master, 0.0, 1.0)),
                              std::memory_order_relaxed);
        return;
    }
    active_prev_ = false;
    // Al salir del vuelo se corta tambien la voz en curso. El fundido lo
    // hace la rampa de ganancia, no un corte seco.
    if (impl_->a_master.exchange(0.0f) > 0.0f) {
        Impl::Cmd stop;
        stop.clip = -1;
        stop.flush = true;
        stop.gen = impl_->voice_gen.load(std::memory_order_relaxed);
        impl_->push(stop);
    }
}

void SoundManager::gun() {
    if (impl_) impl_->ev_gun.fetch_add(1, std::memory_order_relaxed);
}

void SoundManager::missile_launch() {
    if (impl_) impl_->ev_launch.fetch_add(1, std::memory_order_relaxed);
}

void SoundManager::flare() {
    if (impl_) impl_->ev_flare.fetch_add(1, std::memory_order_relaxed);
}

void SoundManager::explosion(double strength, double distance) {
    if (!impl_) return;
    const double s = dsp::clampd(strength, 0.15, 1.0);
    const double far = dsp::clampd((distance - 400.0) / 4500.0, 0.0, 1.0);
    // Retardo del sonido con tope: pasados 5 s ya no se asocia al destello.
    const double delay = dsp::clampd(distance / 340.0, 0.0, 5.0);
    if (impl_->pending_blasts.size() < 24)
        impl_->pending_blasts.push_back({delay, s, far});
}

void SoundManager::hit_confirm() {
    if (impl_) impl_->ev_hitc.fetch_add(1, std::memory_order_relaxed);
}
void SoundManager::airframe_hit() {
    if (impl_) impl_->ev_clang.fetch_add(1, std::memory_order_relaxed);
}
void SoundManager::missile_pass() {
    if (impl_) impl_->ev_pass.fetch_add(1, std::memory_order_relaxed);
}
void SoundManager::crash_light() {
    if (impl_) impl_->ev_lighthit.fetch_add(1, std::memory_order_relaxed);
}

void SoundManager::sonic_boom() {
    if (impl_) impl_->ev_boom.fetch_add(1, std::memory_order_relaxed);
}

void SoundManager::kill_chime() {
    if (impl_) impl_->ev_kill.fetch_add(1, std::memory_order_relaxed);
}
void SoundManager::radio_beep() {
    if (impl_) impl_->ev_radio.fetch_add(1, std::memory_order_relaxed);
}

void SoundManager::set_combat_tones(bool locked, bool rwr_track, bool rwr_launch,
                                    double sam_prox) {
    if (!impl_) return;
    impl_->a_locked.store(locked, std::memory_order_relaxed);
    impl_->a_rwr_track.store(rwr_track, std::memory_order_relaxed);
    impl_->a_rwr_launch.store(rwr_launch, std::memory_order_relaxed);
    impl_->a_sam_prox.store(static_cast<float>(dsp::clampd(sam_prox, 0.0, 1.0)),
                            std::memory_order_relaxed);
}

void SoundManager::gear(bool down) {
    if (!impl_) return;
    impl_->ev_gear.fetch_add(1, std::memory_order_relaxed);
    // Rita canta el estado del tren. Es informativo y tiene cooldown, asi que
    // subirlo y bajarlo deprisa no encadena locuciones.
    impl_->rita.say(down ? "gear_down" : "gear_up", Prio::Info);
}

void SoundManager::touchdown(double vs) {
    if (!impl_) return;
    const float strength =
        static_cast<float>(dsp::clampd(std::fabs(vs) / 6.0, 0.15, 1.0));
    impl_->ev_touch.store(strength, std::memory_order_relaxed);
}

void SoundManager::crash() {
    if (impl_) impl_->ev_crash.fetch_add(1, std::memory_order_relaxed);
}

void SoundManager::warning(const std::string& id) {
    if (!impl_ || lang_ == 2) return;
    impl_->rita.say(id, Prio::Warning);
}

void SoundManager::voice_info(const std::string& id) {
    if (!impl_ || lang_ == 2) return;
    impl_->rita.say(id, Prio::Info);
}

void SoundManager::voice_caution(const std::string& id) {
    if (!impl_ || lang_ == 2) return;
    impl_->rita.say(id, Prio::Caution);
}

void SoundManager::voice_critical(const std::string& id) {
    if (!impl_ || lang_ == 2) return;
    impl_->rita.say(id, Prio::Critical);
}

void SoundManager::threat_warning(const std::string& id, int dir, int elev,
                                  bool critical) {
    if (!impl_ || lang_ == 2) return;
    impl_->rita.threat(id, critical ? Prio::Critical : Prio::Warning, dir, elev);
}

}  // namespace su57
