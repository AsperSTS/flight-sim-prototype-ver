// Multijugador: el lado del vuelo.
//
// Aqui se decide lo que viaja por la red y lo que se hace con lo que llega.
// La fisica del avion propio no cambia ni una linea: el multijugador es una
// capa encima que manda el estado, coloca al rival y traduce los eventos
// (impactos, misiles) a los mismos efectos que usa el combate local.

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

}  // namespace

void Simulator::net_strip_ai() {
    // Un duelo es entre dos personas: ni cazas de la IA ni baterias SAM que
    // solo disparan al jugador local (eso seria una ventaja para el host).
    weapons.bandits.erase(
        std::remove_if(weapons.bandits.begin(), weapons.bandits.end(),
                       [](const Bandit& b) { return !b.remote; }),
        weapons.bandits.end());
    weapons.sams.clear();
    weapons.sam_missiles.clear();
    weapons.ground.clear();
    weapons.mission.name = "DUELO";
    weapons.mission.brief = "Derriba al rival. El primero en caer pierde.";
    weapons.mission.kind = MissionKind::INTERCEPT;
    weapons.mission.phase = MissionPhase::ACTIVE;
    weapons.mission.goal = 999;      // no hay parte de mision: se vuela
    weapons.mission.done = 0;
}

void Simulator::net_place_squad() {
    const int id = std::max(net.player_id(), 0);
    const double side = (id == 0) ? -1.0 : 1.0;
    dyn.pos.y += side * SQUAD_OFFSET;
    dyn.pos.z += side * SQUAD_ALT_OFFSET;   // negativo = mas alto
    dyn.prime(controls, tvc);
}

void Simulator::net_ensure_remote() {
    for (const Bandit& b : weapons.bandits)
        if (b.remote) return;
    Bandit b;
    b.remote = true;
    b.remote_id = net_remote_id_;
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
    // `start` respeta el modo de red y deja el mundo y el avion como siempre.
    start(false);
    net_ensure_remote();
    notify("DUELO 1 CONTRA 1 - DERRIBA AL RIVAL");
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

// --------------------------------------------------------------------------
void Simulator::net_tick(double dt) {
    if (!net.active()) return;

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
            if (b.remote) b.alive = false;
        weapons.remote_hits.clear();
        net.poll();
        return;
    }
    if (!net_was_connected_) {
        net_was_connected_ = true;
        notify("RIVAL CONECTADO");
    }

    net.poll();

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
            m.has_target = true;
            m.target = dyn.pos;
            m.arcade = arcade_mode;
            weapons.missiles.push_back(m);
            notify("ALERTA: MISIL DEL RIVAL");
            sound.missile_pass();
        }
    }

    // Misiles propios: se anuncian al rival una sola vez, al salir.
    for (Missile& m : weapons.missiles) {
        if (m.visual || m.net_sent) continue;
        NetEvent e;
        e.kind = NetEvent::MISSILE;
        e.pos = m.pos;
        e.vel = m.vel;
        net.send_event(e);
        m.net_sent = true;
    }
    // Impactos confirmados sobre el rival: el casco lo resta su cliente.
    for (const WeaponSystem::RemoteHit& h : weapons.remote_hits) {
        NetEvent e;
        e.kind = NetEvent::HIT;
        e.amount = h.damage;
        e.pos = h.pos;
        net.send_event(e);
    }
    weapons.remote_hits.clear();

    // Los misiles decorativos del rival persiguen al jugador para que se vea
    // la amenaza, pero el dano real llega como evento si aciertan.
    for (Missile& m : weapons.missiles) {
        if (!m.visual || !m.alive) continue;
        m.target = dyn.pos;
        m.has_target = true;
    }

    // Posicion del rival interpolada. Llega a 30 Hz y se dibuja a 120 ms de
    // retraso: con extrapolacion se ve temblar, con retraso se ve suave.
    if (net.remote_ready()) {
        net_ensure_remote();
        const NetSnapshot rs = net.remote_state();
        for (Bandit& b : weapons.bandits) {
            if (!b.remote) continue;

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

            if (rs.alive && !net_remote_was_alive_) {
                net_remote_was_alive_ = true;
                notify("RIVAL EN EL AIRE");
            }
            if (!rs.alive && net_remote_was_alive_) {
                net_remote_was_alive_ = false;
                weapons.kills_air++;
                weapons.score += 500;
                weapons.add_player_blast(rs.pos);
                Wreck w;
                w.pos = rs.pos;
                w.vel = rs.vel * 0.8;
                weapons.wrecks.push_back(w);
                sound.kill_chime();
                notify("RIVAL DERRIBADO");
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
                    Bullet b;
                    b.pos = rs.pos + fwd * 9.0 + right * jitter;
                    b.prev = b.pos;
                    b.vel = rs.vel + fwd * Bullet::MUZZLE;
                    b.owner = 3;
                    b.visual = true;
                    weapons.bullets.push_back(b);
                }
            } else {
                net_fire_acc_ = 0.0;
            }
        }
    } else {
        for (Bandit& b : weapons.bandits)
            if (b.remote) b.alive = false;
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
