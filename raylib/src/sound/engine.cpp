#include <algorithm>
#include "sound/engine.hpp"

#include <cmath>

namespace su57 {

void EngineSynth::reset() {
    spool_ = 0.0;
    gain_ = 0.0;
    ab_ = 0.0;
    qbar_ = 0.0;
    nz_ = 1.0;
    alpha_ = 0.0;
    dir_ = 0.5;
    rear_ = 0.25;
    dist_ = 30.0;
    base_phase_ = 0.0;
    whine_phase_ = 0.0;
    howl_phase_ = 0.0;
    howl_phase_b_ = 0.0;
    thump_phase_ = 0.0;
    sub_phase_ = 0.0;
    ignite_ = 0.0;
    prev_ab_ = 0.0;
    gun_env_ = launch_env_ = gear_env_ = touch_env_ = crash_env_ = 0.0;
    touch_strength_ = 0.0;
    ev_phase_ = touch_phase_ = crash_phase_ = 0.0;
    dc_x1_ = dc_y1_ = 0.0;
    rng_ = dsp::Rng{};
    brown_ = dsp::Brown{};
    pink_ = dsp::Pink{};
    rumble_lp_ = dsp::OnePole{};
    hiss_lp_ = dsp::OnePole{};
    mod_lp_ = dsp::OnePole{};
    wind_lp_ = dsp::OnePole{};
    wash_lp_ = dsp::OnePole{};
    buffet_lp_ = dsp::OnePole{};
    ab_lp_ = dsp::OnePole{};
    thump_lp_ = dsp::OnePole{};
    event_lp_ = dsp::OnePole{};
    whine_bp_ = dsp::Biquad{};
    roar_bp_ = dsp::Biquad{};
    howl_bp_ = dsp::Biquad{};
    event_bp_ = dsp::Biquad{};
    cabin_ = dsp::Biquad{};
}

// Un turbofan no es un organo de tres senos. Es ruido con dos tonos encima:
// el cuerpo grave del flujo, la fundamental de rotacion y el silbido del
// compresor. Repartir la energia asi es lo que separa "motor" de "sintetizador".
void EngineSynth::render(float* out, unsigned frames, double sample_rate,
                         const Params& p) {
    if (frames == 0) return;

    const double sp_target = dsp::clampd(p.spool, 0.0, 1.0);
    const double ab_target = dsp::clampd(p.ab, 0.0, 1.0);
    const double qbar_target = dsp::clampd(p.qbar, 0.0, 200000.0);
    const double nz_target = dsp::clampd(p.nz, -12.0, 12.0);
    const double alpha_target = dsp::clampd(p.alpha, -1.4, 1.4);
    const double dir_target = dsp::clampd(p.directivity, 0.0, 1.0);
    const double rear_target = dsp::clampd(p.rear, 0.0, 1.0);
    const double dist_target = dsp::clampd(p.distance, 2.0, 5000.0);

    const double vol = dsp::clampd(p.master, 0.0, 1.0) *
                       dsp::clampd(p.volume, 0.0, 1.0);

    const double a_spool = 1.0 - std::exp(-1.0 / (sample_rate * 0.045));
    const double a_gain = 1.0 - std::exp(-1.0 / (sample_rate * 0.080));
    const double a_ctrl = 1.0 - std::exp(-1.0 / (sample_rate * 0.080));
    const double target_gain = (0.16 + 0.84 * sp_target) * vol * 0.36 *
                               dsp::clampd(p.duck, 0.0, 1.0);
    const double sfx_gain = dsp::clampd(p.master, 0.0, 1.0);
    const double doppler = dsp::clampd(p.doppler, 0.80, 1.25);

    // Envolventes de los eventos puntuales. Se disparan por bloque y decaen
    // por muestra: un canon a 1500 rpm son 25 golpes por segundo, y con una
    // envolvente de 45 ms se solapan como en la vida real.
    const double d_gun = std::exp(-1.0 / (sample_rate * 0.045));
    const double d_launch = std::exp(-1.0 / (sample_rate * 0.35));
    const double d_gear = std::exp(-1.0 / (sample_rate * 0.12));
    const double d_touch = std::exp(-1.0 / (sample_rate * 0.25));
    const double d_crash = std::exp(-1.0 / (sample_rate * 0.90));
    const double d_flare = std::exp(-1.0 / (sample_rate * 0.16));
    const double d_blast = std::exp(-1.0 / (sample_rate * 0.72));
    const double d_boom  = std::exp(-1.0 / (sample_rate * 0.42));
    const double d_kill  = std::exp(-1.0 / (sample_rate * 0.24));
    if (p.gun > 0.0) gun_env_ = 1.0;
    if (p.launch > 0.0) launch_env_ = 1.0;
    if (p.gear > 0.0) gear_env_ = 1.0;
    if (p.touch > 0.0) {
        touch_env_ = 1.0;
        touch_strength_ = dsp::clampd(p.touch, 0.0, 1.0);
    }
    if (p.crash > 0.0) crash_env_ = 1.0;
    if (p.flare > 0.0) flare_env_ = 1.0;
    if (p.sonic_boom > 0.0) boom_env_ = 1.0;
    if (p.kill_chime > 0.0) { kill_env_ = 1.0; kill_t_ = 0.0; }
    const double d_hitc = std::exp(-1.0 / (sample_rate * 0.07));
    const double d_radio = std::exp(-1.0 / (sample_rate * 0.045));
    const double d_clang = std::exp(-1.0 / (sample_rate * 0.20));
    const double d_whoosh = std::exp(-1.0 / (sample_rate * 0.55));
    const double d_light = std::exp(-1.0 / (sample_rate * 0.30));
    if (p.hit_confirm > 0.0) hitc_env_ = 1.0;
    if (p.radio_beep > 0.0) radio_env_ = 1.0;
    if (p.airframe_hit > 0.0) clang_env_ = 1.0;
    if (p.whoosh > 0.0) { whoosh_env_ = 1.0; whoosh_t_ = 0.0; }
    if (p.light_hit > 0.0) light_env_ = 1.0;
    if (p.explosion > 0.0) {
        blast_far_ = dsp::clampd(p.blast_far, 0.0, 1.0);
        blast_env_ = 1.0;
        blast_str_ = dsp::clampd(p.explosion, 0.25, 1.0);
    }
    const double sam_target = dsp::clampd(p.sam_prox, 0.0, 1.0);

    // El cuerpo grave pierde presencia dentro de la cabina; el paso bajo de
    // cupula (12 dB/octava) se lleva ademas todo el silbido agudo.
    rumble_lp_.set_cutoff(p.cockpit ? 150.0 : 260.0, sample_rate);
    hiss_lp_.set_cutoff(1800.0, sample_rate);
    mod_lp_.set_cutoff(1.2, sample_rate);
    wind_lp_.set_cutoff(400.0, sample_rate);
    wash_lp_.set_cutoff(p.cockpit ? 700.0 : 1100.0, sample_rate);
    buffet_lp_.set_cutoff(90.0, sample_rate);
    ab_lp_.set_cutoff(320.0, sample_rate);
    thump_lp_.set_cutoff(600.0, sample_rate);
    event_lp_.set_cutoff(600.0, sample_rate);
    event_bp_.set_bandpass(900.0, 1.0, sample_rate);
    // El rugido ocupa el hueco entre el grave y el silbido: sin el, el motor
    // queda reducido a un zumbido y un pitido, que es lo que suena a juguete.
    roar_bp_.set_bandpass(500.0 + 450.0 * sp_target, 0.6, sample_rate);
    cabin_.set_lowpass(p.cockpit ? 850.0 : 14000.0, 0.707, sample_rate);

    // La camara externa atenua con la distancia; dentro no hay distancia.
    const double dist_gain =
        p.cockpit ? 1.0 : 1.0 / (1.0 + (dist_target / 150.0) * (dist_target / 150.0));

    const double two_pi = 2.0 * dsp::kPi;

    for (unsigned i = 0; i < frames; ++i) {
        spool_ += (sp_target - spool_) * a_spool;
        gain_ += (target_gain - gain_) * a_gain;
        ab_ += (ab_target - ab_) * a_ctrl;
        qbar_ += (qbar_target - qbar_) * a_ctrl;
        nz_ += (nz_target - nz_) * a_ctrl;
        alpha_ += (alpha_target - alpha_) * a_ctrl;
        dir_ += (dir_target - dir_) * a_ctrl;
        rear_ += (rear_target - rear_) * a_ctrl;
        dist_ += (dist_target - dist_) * a_ctrl;

        // Deriva lenta y aleatoria del regimen: ningun motor real mantiene
        // una frecuencia exacta, y esa imperfeccion es la que suena a hierro.
        const double m = dsp::clampd(mod_lp_.process(rng_.white()) * 14.0,
                                     -0.40, 0.40);

        // --- Capas del motor ------------------------------------------------
        const double rumble = rumble_lp_.process(brown_.process(rng_.white()));
        const double roar = roar_bp_.process(pink_.process(rng_.white()));

        const double f0 = (42.0 + 78.0 * spool_) * doppler;
        base_phase_ += two_pi * f0 / sample_rate;
        if (base_phase_ > two_pi) base_phase_ -= two_pi;
        const double base = 0.13 * std::sin(base_phase_)
                          + 0.04 * std::sin(2.0 * base_phase_ + 0.7);

        const double fw = (520.0 + 1300.0 * spool_) * doppler;
        whine_phase_ += two_pi * fw * (1.0 + 0.004 * m) / sample_rate;
        if (whine_phase_ > two_pi) whine_phase_ -= two_pi;
        if ((i & 63u) == 0u) whine_bp_.set_bandpass(fw, 6.0, sample_rate);
        const double texture = whine_bp_.process(rng_.white());
        const double whine =
            (0.045 * std::sin(whine_phase_) +
             0.012 * std::sin(2.0 * whine_phase_ + 1.0)) * (1.0 + 0.5 * m) +
            0.35 * texture * (0.35 + 0.65 * spool_);

        const double hw = rng_.white();
        const double hiss = (hw - hiss_lp_.process(hw)) * 0.045 * spool_ * spool_;

        // --- Viento: la presion dinamica es la senal mas honesta de velocidad.
        //     Ruido rosa y no blanco: la capa limite turbulenta tiene la
        //     energia en el medio, no en el agudo.
        const double q = dsp::clampd(qbar_ / 40000.0, 0.0, 1.6);
        const double qn = std::pow(q, 0.6);
        const double pw = pink_.process(rng_.white());
        const double wind = (pw - wind_lp_.process(pw)) * qn * 0.55;

        // --- Chorro: ruido grave, maximo detras de las toberas
        const double wash =
            wash_lp_.process(brown_.process(rng_.white())) *
            (0.15 + 0.85 * qn) * (0.25 + 0.75 * rear_ * rear_) * 0.55;

        // --- Aullido: solo en su ventana de RPM y segun el angulo de camara
        const double gate = dsp::smoothstep(0.45, 0.52, spool_) *
                            (1.0 - dsp::smoothstep(0.78, 0.86, spool_));
        const double f_howl =
            (900.0 + 520.0 * dsp::smoothstep(0.45, 0.80, spool_)) * doppler;
        howl_phase_ += two_pi * f_howl / sample_rate;
        if (howl_phase_ > two_pi) howl_phase_ -= two_pi;
        howl_phase_b_ += two_pi * f_howl * 1.013 / sample_rate;
        if (howl_phase_b_ > two_pi) howl_phase_b_ -= two_pi;
        if ((i & 63u) == 0u) howl_bp_.set_bandpass(f_howl, 12.0, sample_rate);
        const double howl_tone =
            0.55 * std::sin(howl_phase_) + 0.45 * std::sin(howl_phase_b_ + 0.7);
        const double howl = gate * (0.05 + 0.95 * std::pow(dir_, 1.5)) *
                            (0.12 * howl_tone + 0.25 * howl_bp_.process(rng_.white()));

        // --- Postcombustion: golpe de ignicion + rugido saturado
        if (ab_target > 0.15 && prev_ab_ <= 0.15) ignite_ = 1.0;
        prev_ab_ = ab_target;
        ignite_ *= std::exp(-1.0 / (sample_rate * 0.18));
        thump_phase_ += two_pi * 55.0 / sample_rate;
        if (thump_phase_ > two_pi) thump_phase_ -= two_pi;
        // Un golpe de 55 Hz solo no se oye en un altavoz de portatil: se le
        // suma su armonico y una rafaga de ruido grave, que es lo que da el
        // "pum" percibido.
        const double tw = rng_.white();
        const double thump = ignite_ * (0.55 * std::sin(thump_phase_) +
                                        0.30 * std::sin(2.0 * thump_phase_) +
                                        1.10 * thump_lp_.process(tw));
        const double ab_roar =
            std::tanh(2.0 * ab_lp_.process(pink_.process(rng_.white()))) *
            0.38 * std::pow(ab_, 0.8);
        sub_phase_ += two_pi * 45.0 / sample_rate;
        if (sub_phase_ > two_pi) sub_phase_ -= two_pi;
        const double sub = p.cockpit ? 0.05 * std::sin(sub_phase_) * ab_ : 0.0;

        // --- Buffeting: la estructura avisa de la G antes que el HUD
        const double g_excess = dsp::clampd((std::fabs(nz_) - 2.5) / 5.0, 0.0, 1.0);
        const double a_excess =
            dsp::clampd((std::fabs(alpha_) - 0.35) / 0.40, 0.0, 1.0);
        const double buffet =
            buffet_lp_.process(rng_.white()) * (2.5 * g_excess + 1.5 * a_excess) *
            (p.cockpit ? 1.0 : 0.25);

        // --- Eventos puntuales ---------------------------------------------
        gun_env_ *= d_gun;
        launch_env_ *= d_launch;
        gear_env_ *= d_gear;
        touch_env_ *= d_touch;
        crash_env_ *= d_crash;
        flare_env_ *= d_flare;
        blast_env_ *= d_blast;
        hitc_env_ *= d_hitc;
        radio_env_ *= d_radio;
        clang_env_ *= d_clang;
        whoosh_env_ *= d_whoosh;
        light_env_ *= d_light;
        whoosh_t_ += 1.0 / sample_rate;
        boom_env_  *= d_boom;
        kill_env_  *= d_kill;
        kill_t_    += 1.0 / sample_rate;
        sam_prox_ += (sam_target - sam_prox_) * a_ctrl;
        // Barrido de frecuencia en el canon GSh-30-1: golpe grave (160->52 Hz) +
        // chasquido metalico de recamara + estampido de boca (suena a 30mm real)
        const double gun_f = 52.0 + 115.0 * gun_env_ * gun_env_;
        ev_phase_ += two_pi * gun_f / sample_rate;
        if (ev_phase_ > two_pi) ev_phase_ -= two_pi;
        touch_phase_ += two_pi * 70.0 / sample_rate;
        if (touch_phase_ > two_pi) touch_phase_ -= two_pi;
        crash_phase_ += two_pi * 50.0 / sample_rate;
        if (crash_phase_ > two_pi) crash_phase_ -= two_pi;

        const double en = event_lp_.process(rng_.white());
        const double ebn = event_bp_.process(rng_.white());
        const double gun_punch =
            gun_env_ * (1.25 * std::tanh(2.4 * std::sin(ev_phase_)) +
                        0.95 * ebn + 0.75 * en);
        const double missile_whoosh =
            launch_env_ * (1.75 * ebn + 1.15 * en + 0.45 * std::sin(ev_phase_ * 0.6));
        const double flare_pop =
            flare_env_ * (1.45 * ebn + 0.65 * rng_.white() * flare_env_);
        // Onda expansiva de explosion (subgrave que cae 58->22 Hz + crujido)
        const double bf = 22.0 + 38.0 * blast_env_;
        blast_phase_ += two_pi * bf / sample_rate;
        if (blast_phase_ > two_pi) blast_phase_ -= two_pi;
        // Lejos, la explosion pierde el chasquido (agudos) y gana cuerpo grave.
        const double near_k = 1.0 - 0.85 * blast_far_;
        blast_lp_.set_cutoff(400.0 + 1800.0 * near_k, sample_rate);
        const double blast_noise = blast_lp_.process(rng_.white());
        const double blast_boom =
            blast_env_ * blast_str_ *
            ((1.55 + 0.6 * blast_far_) * std::sin(blast_phase_) + 1.5 * blast_noise
             + near_k * (0.8 * en + 0.9 * ebn));

        // Impacto de bala en el fuselaje: golpe metalico (modos inarmonicos
        // de una chapa) + un tump sordo del casco. Es el sonido que se oye
        // DENTRO de la cabina cuando te dan.
        const double mf[3] = {823.0, 1371.0, 2297.0};
        double clang = 0.0;
        for (int k = 0; k < 3; ++k) {
            clang_phase_[k] += two_pi * mf[k] / sample_rate;
            if (clang_phase_[k] > two_pi) clang_phase_[k] -= two_pi;
            clang += std::sin(clang_phase_[k]) / (1.0 + k);
        }
        const double airframe = clang_env_ * (0.55 * clang * clang_env_ + 1.1 * ebn * clang_env_
                                              + 0.9 * std::sin(crash_phase_ * 1.8));
        const double light_thump =
            light_env_ * (1.2 * std::sin(crash_phase_ * 1.3) + 0.8 * en);
        // Pasada de misil: ruido con tono de Doppler cayendo (1500 -> 600 Hz).
        double whoosh = 0.0;
        if (whoosh_env_ > 0.003) {
            const double wf = 600.0 + 900.0 * std::exp(-whoosh_t_ * 3.2);
            whoosh_phase_ += two_pi * wf / sample_rate;
            if (whoosh_phase_ > two_pi) whoosh_phase_ -= two_pi;
            const double swell = std::min(1.0, whoosh_t_ * 14.0);
            whoosh = whoosh_env_ * swell * (1.3 * ebn + 0.9 * en + 0.35 * std::sin(whoosh_phase_));
        }
        // Chillido Doppler de misil SAM acercandose a alta velocidad
        double sam_shriek = 0.0;
        if (sam_prox_ > 0.02) {
            const double sf = 340.0 + 780.0 * sam_prox_;
            sam_phase_ += two_pi * sf / sample_rate;
            if (sam_phase_ > two_pi) sam_phase_ -= two_pi;
            sam_shriek = sam_prox_ * sam_prox_ * (0.48 * std::sin(sam_phase_) + 0.65 * ebn);
        }

        const double mech_events =
            gear_env_ * (0.65 * std::sin(ev_phase_) + 0.65 * en) +
            touch_env_ * touch_strength_ *
                (1.05 * std::sin(touch_phase_) + 0.55 * en) +
            crash_env_ * (1.25 * en + 0.60 * std::sin(crash_phase_));

        // 1) Capa de motor (mas contenida para no tapar combates ni voces)
        double eng = 0.65 * rumble + 0.90 * roar * (0.30 + 0.70 * spool_) +
                     base + whine + hiss + wind + wash + howl +
                     0.7 * thump + ab_roar + 0.5 * buffet + sub + 0.85 * mech_events;
        eng *= dist_gain;
        eng = cabin_.process(eng);

        const double y_eng = eng - dc_x1_ + 0.9985 * dc_y1_;
        dc_x1_ = eng;
        dc_y1_ = y_eng;

        // Estampido sonico Mach 1 (onda N grave + golpe seco)
        boom_phase_ += two_pi * (30.0 + 48.0 * boom_env_) / sample_rate;
        if (boom_phase_ > two_pi) boom_phase_ -= two_pi;
        const double sonic_crack =
            boom_env_ * (1.75 * std::sin(boom_phase_) + 1.15 * en + 0.45 * ebn);

        // Esfuerzo anti-G del piloto (AGSM): en cabina desde 4.2 G, en persecucion desde 5.5 G
        const double g_thresh = p.cockpit ? 4.2 : 5.5;
        const double g_strain_k = (nz_ > g_thresh)
            ? dsp::clampd((nz_ - g_thresh) / 4.0, 0.0, 1.0) * (p.cockpit ? 1.0 : 0.45) : 0.0;
        const double cyc_agsm = std::fmod(avionics_t_, 2.4) / 2.4;
        const double breath_cyc = (cyc_agsm < 0.25)
            ? std::sin(cyc_agsm / 0.25 * 3.14159265)
            : (0.15 + 0.15 * std::sin(two_pi * 1.6 * avionics_t_));
        const double g_strain = g_strain_k * breath_cyc * 0.34 * ebn;

        // 2) Efectos ambientales y combate (misiles, canon, bengalas, explosiones, SAM, Mach 1)
        const double combat_sfx =
            (gun_punch * 0.62 + missile_whoosh * 0.72 + flare_pop * 0.52
             + blast_boom * 0.96 + sam_shriek * 0.72 + sonic_crack * 0.82 + g_strain
             + airframe * 1.08 + light_thump * 0.95 + whoosh * 0.92) * sfx_gain;

        // 3) Tonos de avionica (auricular del piloto)
        avionics_t_ += 1.0 / sample_rate;
        double avionics = 0.0;
        if (kill_env_ > 0.01) {
            const double kf = (kill_t_ < 0.09) ? 880.0 : 1320.0;
            kill_phase_ += two_pi * kf / sample_rate;
            if (kill_phase_ > two_pi) kill_phase_ -= two_pi;
            avionics += 0.28 * kill_env_ * std::sin(kill_phase_);
        }
        if (p.rwr_launch) {
            const double cyc = std::fmod(avionics_t_, 0.22);
            const double freq = (cyc < 0.09) ? 1760.0 : 1320.0;
            const double gate = (cyc < 0.09 || (cyc > 0.11 && cyc < 0.19)) ? 1.0 : 0.0;
            rwr_phase_ += two_pi * freq / sample_rate;
            if (rwr_phase_ > two_pi) rwr_phase_ -= two_pi;
            avionics += 0.30 * gate * std::sin(rwr_phase_);
        } else if (p.rwr_track) {
            const double cyc = std::fmod(avionics_t_, 0.85);
            const double gate = (cyc < 0.11) ? 1.0 : 0.0;
            rwr_phase_ += two_pi * 880.0 / sample_rate;
            if (rwr_phase_ > two_pi) rwr_phase_ -= two_pi;
            avionics += 0.22 * gate * std::sin(rwr_phase_);
        }
        if (p.locked) {
            lock_phase_ += two_pi * 1120.0 / sample_rate;
            if (lock_phase_ > two_pi) lock_phase_ -= two_pi;
            const double mod = 0.72 + 0.28 * std::sin(two_pi * 18.0 * avionics_t_);
            avionics += 0.16 * mod * std::sin(lock_phase_);
        }
        if (hitc_env_ > 0.01) {
            hitc_phase_ += two_pi * 2650.0 / sample_rate;
            if (hitc_phase_ > two_pi) hitc_phase_ -= two_pi;
            avionics += 0.30 * hitc_env_ * std::sin(hitc_phase_);
        }
        if (radio_env_ > 0.01) {
            radio_phase_ += two_pi * 1480.0 / sample_rate;
            if (radio_phase_ > two_pi) radio_phase_ -= two_pi;
            avionics += 0.18 * radio_env_ * std::sin(radio_phase_);
        }
        avionics *= sfx_gain;

        // Ligera anchura estereo para los dos motores gemelos
        const double side_diff = (whine * 0.14 + ab_roar * 0.08) * (p.cockpit ? 0.5 : 1.0);
        const double sL = dsp::soft_clip((y_eng + side_diff) * gain_ + combat_sfx + avionics);
        const double sR = dsp::soft_clip((y_eng - side_diff) * gain_ + combat_sfx + avionics);
        out[2 * i] = static_cast<float>(sL);
        out[2 * i + 1] = static_cast<float>(sR);
    }
}

}  // namespace su57
