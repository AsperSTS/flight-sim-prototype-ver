// Multijugador: el lado del vuelo.
//
// Aqui se decide lo que viaja por la red y lo que se hace con lo que llega.
// La fisica del avion propio no cambia ni una linea: el multijugador es una
// capa encima que manda el estado, coloca al rival y traduce los eventos
// (impactos, misiles) a los mismos efectos que usa el combate local.
//
// Tres modos (`NetMode`):
//   DUEL    dos pilotos, sin IA. Cada cliente decide SUS impactos.
//   COOP    aliados contra bots y SAM. El anfitrion simula la IA contra los
//           dos pilotos y manda copias al invitado a ~15 Hz.
//   VERSUS  enemigos; cada bando trae sus bots y SAM (los del equipo 1 los
//           pilota la IA para el anfitrion, los del 0 para el invitado).
//
// Regla de oro: quien dispara decide el impacto y lo anuncia; quien lo
// recibe solo resta casco. Los bots y los SAM los simula SIEMPRE el anfitrion
// (el invitado va `passive`): asi no hay dos copias de la IA divergiendo.

#include <algorithm>
#include <cmath>

#include "app/sim_loop.hpp"
#include "net/net.hpp"

namespace su57 {
namespace {

// Separacion lateral de los dos aviones al empezar. Uno a cada lado del eje
// del portaaviones: se ven al arrancar y no se tocan.
constexpr double SQUAD_OFFSET = 1800.0;
constexpr double SQUAD_ALT_OFFSET = 180.0;

// Los nombres de los arquetipos de bot salen de `spawn_wave`; el invitado
// solo recibe el indice y reconstruye el nombre.
const char* const ARCH_NAME[4] = {"AS-SU35", "MIG31", "J20", "SU34"};

int arch_of(const std::string& label) {
    for (int i = 0; i < 4; ++i)
        if (label.rfind(ARCH_NAME[i], 0) == 0) return i;
    return 0;
}

}  // namespace

void Simulator::net_leave() {
    const bool was_net = net_mode;
    net.close();
    net_mode = false;
    weapons.peer = nullptr;
    weapons.passive = false;
    weapons.peer_bullet_owner = 1;
    // Un duelo borra las baterias SAM; sin esto, el vuelo en solitario que
    // sigue se quedaria sin defensas hasta reiniciar el programa.
    if (was_net) weapons.init_sams(env.terrain);
}

void Simulator::net_strip_ai() {
    const NetMode mode = net.mode();
    weapons.bandits.erase(
        std::remove_if(weapons.bandits.begin(), weapons.bandits.end(),
                       [](const Bandit& b) { return !b.remote; }),
        weapons.bandits.end());
    weapons.ground.clear();
    weapons.sam_missiles.clear();
    weapons.enemy_flares.clear();
    weapons.peer_flares.clear();
    weapons.remote_hits.clear();
    weapons.peer = nullptr;
    weapons.passive = false;
    weapons.peer_bullet_owner = 1;
    weapons.mission.kind = MissionKind::INTERCEPT;
    weapons.mission.phase = MissionPhase::ACTIVE;
    weapons.mission.goal = 999;      // no hay parte de mision: se vuela
    weapons.mission.done = 0;
    net_bots_t_[0] = net_bots_t_[1] = 0.0;

    if (mode == NetMode::DUEL) {
        // Un duelo es entre dos personas: ni cazas de la IA ni baterias SAM
        // que solo disparan al jugador local (seria una ventaja del host).
        weapons.sams.clear();
        weapons.mission.name = "DUELO";
        weapons.mission.brief = "Derriba al rival. El primero en caer pierde.";
        return;
    }

    const bool versus = (mode == NetMode::VERSUS);
    const bool host = net.is_host();
    for (std::size_t i = 0; i < weapons.sams.size(); ++i) {
        SamBattery& sb = weapons.sams[i];
        sb.alive = true;
        sb.hp = 30.0;
        sb.lock_t = 0.0;
        sb.cooldown = 6.0;
        sb.tracking = sb.tracking_peer = false;
        // Cooperativo: defienden contra los dos. Por equipos: los sitios
        // pares defienden al invitado y los impares al anfitrion.
        sb.targets = versus ? ((i % 2 == 0) ? 2 : 1) : 3;
        sb.friendly = versus && (host ? (i % 2 == 0) : (i % 2 == 1));
    }
    weapons.passive = !host;
    weapons.peer_bullet_owner = versus ? 4 : 1;
    weapons.wave = 1;
    if (versus) {
        weapons.mission.name = "ENEMIGOS";
        weapons.mission.brief = "Derriba al piloto rival. Cada bando trae sus bots y SAM.";
    } else {
        weapons.mission.name = "COOPERATIVO";
        weapons.mission.brief = "Aliados contra bots y defensas aereas. Cuida a tu companero.";
    }

    if (!host) return;      // el invitado recibe los bots, no los crea
    if (versus) {
        // Cada bando orbita sobre su lado: el equipo 0 defiende al invitado
        // (este) y el 1 al anfitrion (oeste).
        Vec3 east = dyn.pos;  east.y += 7000.0;
        Vec3 west = dyn.pos;  west.y -= 7000.0;
        weapons.spawn_squad(1, east, 0, false);
        weapons.spawn_squad(1, west, 1, true);
    } else {
        weapons.spawn_squad(1, dyn.pos, 0, false);
    }
}

void Simulator::net_place_squad() {
    const int id = std::max(net.player_id(), 0);
    const double side = (id == 0) ? -1.0 : 1.0;
    dyn.pos.y += side * SQUAD_OFFSET;
    dyn.pos.z += side * SQUAD_ALT_OFFSET;   // negativo = mas alto
    dyn.prime(controls, tvc);
}

void Simulator::net_ensure_remote() {
    for (Bandit& b : weapons.bandits)
        if (b.remote && b.net_id == 0) {
            b.friendly = (net.mode() == NetMode::COOP);
            return;
        }
    Bandit b;
    b.remote = true;
    b.remote_id = net_remote_id_;
    b.friendly = (net.mode() == NetMode::COOP);
    b.label = net.remote_name();
    b.alive = false;                 // invisible hasta el primer estado
    b.pos = dyn.pos + Vec3{3000.0, 0.0, -800.0};
    b.vel = Vec3{200.0, 0.0, 0.0};
    b.hp = 100.0;
    b.skill = 1.0;
    weapons.bandits.push_back(b);
}

void Simulator::start_net() {
    net_mode = true;
    net.set_in_game(true);
    net_remote_was_alive_ = false;
    net_was_connected_ = false;
    net_fire_acc_ = 0.0;
    net_respawn_t_ = 0.0;
    net_kills = net_deaths = 0;
    net_dead_ = false;
    net_bot_fire_acc_ = 0.0;
    net_bots_seen_ = false;
    net_next_bot_ = 100;
    // Sincroniza el mundo generado del anfitrion en el invitado antes de despegar.
    if (net.role() == NetRole::CLIENT && net.world_seed() != 0u) {
        rebuild_world(net.world_seed(), net.world_preset());
    } else if (net.is_host()) {
        net.set_world(env.terrain.seed(), env.terrain.preset());
    }
    // `start` respeta el modo de red y deja el mundo y el avion como siempre.
    start(false);
    net_ensure_remote();
    switch (net.mode()) {
    case NetMode::COOP: notify("COOPERATIVO - CUIDA A TU COMPANERO"); break;
    case NetMode::VERSUS: notify("ENEMIGOS - DERRIBA AL RIVAL Y A SUS BOTS"); break;
    default: notify("DUELO 1 CONTRA 1 - DERRIBA AL RIVAL"); break;
    }
}

void Simulator::net_respawn() {
    dyn.reset(true);
    net_place_squad();
    fbw.reset();
    tvc.reset();
    weapons.hull = 100.0;
    weapons.pending_damage = 0.0;
    weapons.damage_cause.clear();
    weapons.hit_flash = 0.0;
    crash_sounded_ = false;
    death_t_ = 0.0;
    net_respawn_t_ = 0.0;
    notify("REAPARECIDO");
}

// Reflejo del otro piloto en un FlightDynamics, que es lo que la IA y los SAM
// saben leer. Solo se usan posicion, actitud, velocidad y dos banderas.
void Simulator::net_sync_peer_dyn() {
    if (!net.is_host() || net.mode() == NetMode::DUEL || !net.remote_ready()) {
        weapons.peer = nullptr;
        return;
    }
    const NetSnapshot rs = net.remote_state(0.0);
    peer_dyn_.pos = rs.pos;
    peer_dyn_.quat = rs.quat;
    peer_dyn_.vel = dcm_mul(quat_to_dcm(rs.quat), rs.vel);   // NED -> ejes cuerpo
    peer_dyn_.crashed = !rs.alive;
    const double agl = -rs.pos.z - env.terrain.deck_height(rs.pos.x, rs.pos.y);
    peer_dyn_.tel.agl = agl;
    peer_dyn_.tel.on_ground = (agl < 4.0 && glm::length(rs.vel) < 30.0);
    weapons.peer = &peer_dyn_;
}

// --------------------------------------------------------------------------
// ANFITRION: ids, oleadas y paquete de bots.
void Simulator::net_host_bots(double dt) {
    const NetMode mode = net.mode();
    for (Bandit& b : weapons.bandits)
        if (!b.remote && !b.ally && b.net_id == 0 && net_next_bot_ < 59000)
            b.net_id = net_next_bot_++;

    // Oleadas sin fin: al caer el ultimo bot de un bando, pausa y siguiente.
    // Se reponen tambien las baterias para que el combate no se quede sin
    // defensas a mitad de partida.
    auto next_wave = [&](int team, const Vec3& at, bool friendly) {
        double& t = net_bots_t_[team];
        if (weapons.living_hostiles(team) > 0) { t = 0.0; return; }
        t += dt;
        if (t < 6.0) return;
        t = 0.0;
        ++weapons.wave;
        weapons.spawn_squad(weapons.wave, at, team, friendly);
        for (SamBattery& sb : weapons.sams) {
            if (sb.alive) continue;
            sb.alive = true;
            sb.hp = 30.0;
        }
        notify(TextFormat("OLEADA %d", weapons.wave));
    };
    if (mode == NetMode::COOP) {
        next_wave(0, dyn.pos, false);
    } else if (mode == NetMode::VERSUS) {
        Vec3 east = peer_dyn_.pos;  east.y += 5000.0;
        Vec3 west = dyn.pos;        west.y -= 5000.0;
        next_wave(0, weapons.peer != nullptr ? east : Vec3{dyn.pos.x, dyn.pos.y + 7000.0, dyn.pos.z}, false);
        next_wave(1, west, true);
    }

    NetBotsFrame f;
    f.score = weapons.score;
    f.kills = static_cast<std::int16_t>(std::min(weapons.kills_air, 32000));
    f.wave = static_cast<std::int16_t>(weapons.wave);
    for (std::size_t i = 0; i < weapons.sams.size() && i < 8; ++i) {
        if (weapons.sams[i].alive) f.sam_alive |= static_cast<std::uint8_t>(1u << i);
        // El invitado solo debe alarmarse con las que le siguen A EL.
        if (weapons.sams[i].alive && weapons.sams[i].tracking_peer)
            f.sam_track |= static_cast<std::uint8_t>(1u << i);
    }
    for (const Bandit& b : weapons.bandits) {
        if (b.remote || b.ally || !b.alive || b.net_id == 0) continue;
        if (static_cast<int>(f.bots.size()) >= NetBotsFrame::MAX_BOTS) break;
        NetBot nb;
        nb.id = static_cast<std::uint16_t>(b.net_id);
        nb.hp = static_cast<std::uint8_t>(clampd(b.hp, 0.0, 255.0));
        nb.alive = true;
        nb.firing = b.firing_now;
        nb.team = static_cast<std::uint8_t>(b.team);
        nb.arch = static_cast<std::uint8_t>(arch_of(b.label));
        nb.pos = b.pos;
        nb.vel = b.vel;
        nb.bank = static_cast<float>(b.bank);
        f.bots.push_back(nb);
    }
    // Primero los misiles que persiguen al invitado: son los que le importan
    // si hay mas de los que caben.
    for (int pass = 0; pass < 2; ++pass)
        for (const SamMissile& sm : weapons.sam_missiles) {
            if (!sm.alive || sm.at_peer != (pass == 0)) continue;
            if (static_cast<int>(f.missiles.size()) >= NetBotsFrame::MAX_MISSILES) break;
            NetMissile m;
            m.pos = sm.pos;
            m.vel = sm.vel;
            m.at_peer = sm.at_peer;
            m.from_air = sm.from_air;
            m.decoyed = sm.decoyed;
            f.missiles.push_back(m);
        }
    net.send_bots(f);
}

// --------------------------------------------------------------------------
// INVITADO: aplica el ultimo paquete de bots y extrapola entre paquetes.
void Simulator::net_client_bots(double dt) {
    const NetMode mode = net.mode();
    NetBotsFrame f;
    if (net.take_bots(f)) {
        net_bots_seen_ = true;
        weapons.score = f.score;
        weapons.kills_air = f.kills;
        weapons.wave = f.wave;

        for (std::size_t i = 0; i < weapons.sams.size() && i < 8; ++i) {
            SamBattery& sb = weapons.sams[i];
            sb.alive = (f.sam_alive >> i) & 1u;
            sb.tracking = sb.tracking_peer = ((f.sam_track >> i) & 1u) != 0u;
        }

        // Bots: se casan por id. Los que no vienen en el paquete han caido.
        for (Bandit& b : weapons.bandits)
            if (b.remote && b.net_id >= 100) b.firing_now = false;   // reutilizado como "visto"
        std::vector<int> seen;
        for (const NetBot& nb : f.bots) {
            seen.push_back(nb.id);
            Bandit* bp = nullptr;
            for (Bandit& b : weapons.bandits)
                if (b.remote && b.net_id == nb.id) { bp = &b; break; }
            if (bp == nullptr) {
                Bandit nbnd;
                nbnd.remote = true;
                nbnd.net_id = nb.id;
                nbnd.remote_id = nb.id;       // >=100: el impacto va como BOT_HIT
                nbnd.pos = nb.pos;
                nbnd.label = std::string(ARCH_NAME[nb.arch & 3]) + "-" + std::to_string(nb.id % 100);
                weapons.bandits.push_back(nbnd);
                bp = &weapons.bandits.back();
            }
            Bandit& b = *bp;
            const Vec3 err = nb.pos - b.pos;
            if (!b.alive || glm::length(err) > 300.0) b.pos = nb.pos;
            else b.pos += err * 0.5;          // amortigua el salto entre paquetes
            b.vel = nb.vel;
            b.alive = nb.alive;
            b.hp = nb.hp;
            b.team = nb.team;
            b.friendly = (mode == NetMode::VERSUS && nb.team == 0);
            b.speed = glm::length(nb.vel);
            b.heading = std::atan2(nb.vel.y, nb.vel.x);
            b.pitch = std::atan2(-nb.vel.z, std::hypot(nb.vel.x, nb.vel.y));
            b.bank = nb.bank;
            b.firing_now = nb.firing;
        }
        // Ausentes: derribados. Se marca la explosion una sola vez.
        for (Bandit& b : weapons.bandits) {
            if (!b.remote || b.net_id < 100 || !b.alive) continue;
            if (std::find(seen.begin(), seen.end(), b.net_id) != seen.end()) continue;
            b.alive = false;
            weapons.add_player_blast(b.pos);
            Wreck w;
            w.pos = b.pos;
            w.vel = b.vel * 0.8;
            weapons.wrecks.push_back(w);
            sound.kill_chime();
        }

        // Misiles replicados: se casan por indice; si el salto es grande es
        // otro misil y se descarta la estela.
        std::vector<SamMissile> nm;
        for (std::size_t i = 0; i < f.missiles.size(); ++i) {
            const NetMissile& m = f.missiles[i];
            SamMissile sm;
            if (i < weapons.sam_missiles.size()
                && glm::length(weapons.sam_missiles[i].pos - m.pos) < 400.0) {
                sm = weapons.sam_missiles[i];
                sm.pos = sm.pos + (m.pos - sm.pos) * 0.5;
            } else {
                sm.pos = m.pos;
            }
            sm.vel = m.vel;
            sm.at_peer = m.at_peer;         // en el cliente: "me persigue a mi"
            sm.from_air = m.from_air;
            sm.decoyed = m.decoyed;
            sm.visual = true;
            sm.alive = true;
            nm.push_back(std::move(sm));
        }
        weapons.sam_missiles = std::move(nm);
    }

    // Extrapolacion entre paquetes (15 Hz) con la velocidad recibida.
    for (Bandit& b : weapons.bandits)
        if (b.remote && b.net_id >= 100 && b.alive) b.pos += b.vel * dt;

    // Trazadoras de los bots que estan disparando: solo se dibujan.
    bool any_firing = false;
    for (const Bandit& b : weapons.bandits)
        if (b.remote && b.net_id >= 100 && b.alive && b.firing_now) any_firing = true;
    if (any_firing) {
        net_bot_fire_acc_ += dt;
        const double period = 1.0 / 16.0;
        int guard = 0;
        while (net_bot_fire_acc_ >= period && guard++ < 3) {
            net_bot_fire_acc_ -= period;
            for (const Bandit& b : weapons.bandits) {
                if (!b.remote || b.net_id < 100 || !b.alive || !b.firing_now) continue;
                if (weapons.bullets.size() > 400) break;
                const double vl = glm::length(b.vel);
                const Vec3 fwd = vl > 1e-3 ? b.vel / vl : Vec3{1.0, 0.0, 0.0};
                Bullet bl;
                bl.pos = b.pos + fwd * 9.0;
                bl.prev = bl.pos;
                bl.vel = b.vel + fwd * Bullet::MUZZLE;
                bl.owner = b.friendly ? 2 : 1;
                bl.visual = true;
                weapons.bullets.push_back(bl);
            }
        }
    } else {
        net_bot_fire_acc_ = 0.0;
    }

    // Los derribados salen de la lista cuando ningun misil propio los
    // sigue: borrarlos antes cambiaria los indices que usan los misiles.
    bool tracked = false;
    for (const Missile& m : weapons.missiles)
        if (m.alive && m.target_bandit >= 0) tracked = true;
    if (!tracked)
        weapons.bandits.erase(
            std::remove_if(weapons.bandits.begin(), weapons.bandits.end(),
                           [](const Bandit& b) {
                               return b.remote && b.net_id >= 100 && !b.alive;
                           }),
            weapons.bandits.end());
}

// --------------------------------------------------------------------------
void Simulator::net_tick(double dt) {
    if (!net.active()) return;
    const NetMode mode = net.mode();

    // Estado propio. La velocidad va en NED porque es la que necesita el otro
    // para interpolar; en ejes cuerpo dependeria de la actitud de cada uno.
    if (net.connected()) {
        NetSnapshot me;
        me.pos = dyn.pos;
        me.quat = dyn.quat;
        me.vel = dcm_mul_T(quat_to_dcm(dyn.quat), dyn.vel);
        me.throttle = static_cast<float>(controls.throttle);
        me.hull = static_cast<float>(weapons.hull);
        me.alive = !dyn.crashed;
        me.afterburner = controls.afterburner;
        me.firing = weapons.firing;
        me.gear = controls.gear > 0.5;
        net.send_state(me);
    }

    if (!net.connected()) {
        if (net_was_connected_) {
            net_was_connected_ = false;
            notify("CONEXION CON EL RIVAL PERDIDA");
        }
        // Sin rival no hay a quien dibujar, pero el avion sigue volando.
        for (Bandit& b : weapons.bandits)
            if (b.remote && b.net_id == 0) b.alive = false;
        weapons.remote_hits.clear();
        weapons.peer = nullptr;
        net.poll();
        return;
    }
    if (!net_was_connected_) {
        net_was_connected_ = true;
        notify("RIVAL CONECTADO");
    }

    net.poll();

    // Marcador: una muerte propia se cuenta una sola vez, en el flanco.
    if (dyn.crashed && !net_dead_) { net_dead_ = true; ++net_deaths; }
    else if (!dyn.crashed) net_dead_ = false;

    // Eventos: impactos que confirma el rival y misiles que ha lanzado.
    for (const NetEvent& e : net.events()) {
        if (e.kind == NetEvent::HIT) {
            weapons.apply_remote_hit(e.amount, e.pos, dyn);
            sound.crash_light();
        } else if (e.kind == NetEvent::MISSILE) {
            Missile m;
            m.pos = e.pos;
            m.vel = e.vel;
            m.owner = 3;              // ni jugador ni ala: solo se dibuja
            m.visual = true;
            m.net_sent = true;
            // El misil de un companero no debe perseguirme: en cooperativo
            // vuela recto y solo se ve.
            m.has_target = (mode != NetMode::COOP);
            m.target = dyn.pos;
            m.arcade = arcade_mode;
            weapons.missiles.push_back(m);
            if (mode != NetMode::COOP) {
                notify("ALERTA: MISIL DEL RIVAL");
                sound.missile_pass();
            }
        } else if (e.kind == NetEvent::FLARE) {
            Flare f;
            f.pos = e.pos;
            f.vel = e.vel;
            f.net_sent = true;
            // Las del rival desvian MIS misiles; las del companero no.
            if (mode != NetMode::COOP) weapons.enemy_flares.push_back(f);
            // Y desvian los misiles del anfitrion que persiguen al invitado.
            if (net.is_host() && mode != NetMode::DUEL) weapons.peer_flares.push_back(f);
        } else if (e.kind == NetEvent::BOT_HIT && net.is_host()) {
            if (e.target >= 60000) {
                weapons.kill_sam(static_cast<int>(e.target) - 60000, true);
            } else {
                const bool killed = weapons.damage_bot(e.target, e.amount, true);
                if (killed) sound.kill_chime();
            }
        }
    }

    // Misiles y bengalas propios: se anuncian al rival una sola vez.
    for (Missile& m : weapons.missiles) {
        if (m.visual || m.net_sent) continue;
        NetEvent e;
        e.kind = NetEvent::MISSILE;
        e.pos = m.pos;
        e.vel = m.vel;
        net.send_event(e);
        m.net_sent = true;
    }
    for (Flare& f : weapons.flares) {
        if (f.net_sent) continue;
        NetEvent e;
        e.kind = NetEvent::FLARE;
        e.pos = f.pos;
        e.vel = f.vel;
        net.send_event(e);
        f.net_sent = true;
    }
    // Impactos confirmados sobre el rival o sus bots: el casco lo resta
    // quien los recibe.
    for (const WeaponSystem::RemoteHit& h : weapons.remote_hits) {
        NetEvent e;
        e.amount = h.damage;
        e.pos = h.pos;
        if (h.remote_id >= 100) {
            e.kind = NetEvent::BOT_HIT;
            e.target = static_cast<std::uint16_t>(h.remote_id);
        } else {
            e.kind = NetEvent::HIT;
        }
        net.send_event(e);
    }
    weapons.remote_hits.clear();

    // IA en red: el anfitrion la simula y la manda; el invitado la recibe.
    if (mode != NetMode::DUEL) {
        if (net.is_host()) {
            net_sync_peer_dyn();
            net_host_bots(dt);
        } else {
            weapons.passive = true;
            net_client_bots(dt);
        }
    }

    // Los misiles decorativos del rival persiguen al jugador para que se vea
    // la amenaza, pero el dano real llega como evento si aciertan.
    for (Missile& m : weapons.missiles) {
        if (!m.visual || !m.alive) continue;
        if (mode == NetMode::COOP) continue;
        m.target = dyn.pos;
        m.has_target = true;
    }

    // Posicion del rival interpolada. Llega a 30 Hz y se dibuja a 120 ms de
    // retraso: con extrapolacion se ve temblar, con retraso se ve suave.
    if (net.remote_ready()) {
        net_ensure_remote();
        const NetSnapshot rs = net.remote_state();
        for (Bandit& b : weapons.bandits) {
            if (!b.remote || b.net_id != 0) continue;

            const Mat3 C = quat_to_dcm(rs.quat);
            const Vec3 fwd = dcm_mul_T(C, Vec3{1.0, 0.0, 0.0});
            const Vec3 right = dcm_mul_T(C, Vec3{0.0, 1.0, 0.0});
            // Marco horizontal de referencia, el mismo que usa draw_fighter.
            Vec3 hor = glm::cross(fwd, Vec3{0.0, 0.0, -1.0});
            const double hn = glm::length(hor);
            hor = (hn > 1e-5) ? hor / hn : Vec3{0.0, 1.0, 0.0};
            const Vec3 up0 = glm::cross(hor, fwd);
            const double bank = std::atan2(-glm::dot(right, up0),
                                           glm::dot(right, hor));

            b.pos = rs.pos;
            b.vel = rs.vel;
            b.speed = glm::length(rs.vel);
            b.heading = std::atan2(rs.vel.y, rs.vel.x);
            b.bank = bank;
            b.hp = rs.hull;
            b.alive = rs.alive;
            b.friendly = (mode == NetMode::COOP);
            b.label = net.remote_name();

            if (rs.alive && !net_remote_was_alive_) {
                net_remote_was_alive_ = true;
                notify(mode == NetMode::COOP ? "COMPANERO EN EL AIRE" : "RIVAL EN EL AIRE");
            }
            if (!rs.alive && net_remote_was_alive_) {
                net_remote_was_alive_ = false;
                weapons.add_player_blast(rs.pos);
                Wreck w;
                w.pos = rs.pos;
                w.vel = rs.vel * 0.8;
                weapons.wrecks.push_back(w);
                if (mode == NetMode::COOP) {
                    notify("COMPANERO DERRIBADO");
                } else {
                    ++net_kills;
                    weapons.kills_air++;
                    weapons.score += 500;
                    sound.kill_chime();
                    notify("RIVAL DERRIBADO");
                }
            }

            // Trazadoras del rival: se dibujan pero no colisionan aqui. El
            // disparo real lo simula su cliente y el impacto llega como HIT.
            if (rs.alive && rs.firing) {
                net_fire_acc_ += dt;
                const double period = 1.0 / 25.0;
                int guard = 0;
                while (net_fire_acc_ >= period && guard++ < 4) {
                    net_fire_acc_ -= period;
                    if (weapons.bullets.size() > 400) break;
                    const double jitter = std::sin(GetTime() * 61.0) * 0.35;
                    Bullet bl;
                    bl.pos = rs.pos + fwd * 9.0 + right * jitter;
                    bl.prev = bl.pos;
                    bl.vel = rs.vel + fwd * Bullet::MUZZLE;
                    bl.owner = (mode == NetMode::COOP) ? 2 : 3;
                    bl.visual = true;
                    weapons.bullets.push_back(bl);
                }
            } else {
                net_fire_acc_ = 0.0;
            }
        }
    } else {
        for (Bandit& b : weapons.bandits)
            if (b.remote && b.net_id == 0) b.alive = false;
    }

    // Reaparicion automatica tras cinco segundos: en un duelo, morir no debe
    // terminar la partida ni obligar a reiniciar el vuelo a mano.
    if (dyn.crashed) {
        net_respawn_t_ += dt;
        if (net_respawn_t_ > 5.0) net_respawn();
    } else {
        net_respawn_t_ = 0.0;
    }
}

}  // namespace su57
