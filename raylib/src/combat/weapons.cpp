#include "combat/weapons.hpp"

#include <algorithm>
#include <cmath>

#include "core/atmosphere.hpp"
#include "core/dynamics.hpp"

namespace su57 {

// --------------------------------------------------------------------------
std::vector<Contact> world_contacts(const Terrain& terrain) {
    std::vector<Contact> out;
    out.push_back({0.0, 0.0, Terrain::CARRIER_DECK, Contact::WAYPOINT,
                   "PORTAAVIONES"});
    // Torres de referencia en tierra: dan escala y sirven de puntos de paso.
    const double towers[6][2] = {{1500.0, 900.0}, {-900.0, -1200.0},
                                 {2600.0, -1800.0}, {-2400.0, 1600.0},
                                 {4200.0, 2400.0}, {-5200.0, -3400.0}};
    for (const auto& t : towers)
        out.push_back({t[0], t[1], terrain.height(t[0], t[1]),
                       Contact::GROUND, "TORRE"});
    // Blancos aereos. Hoy estan quietos; cuando exista el modulo de IA se
    // moveran solos y ni las armas ni el HUD tendran que enterarse.
    out.push_back({21000.0, 2400.0, 4600.0, Contact::HOSTILE, "BLANCO-1"});
    out.push_back({15500.0, -3800.0, 2100.0, Contact::HOSTILE, "BLANCO-2"});
    out.push_back({33000.0, 5200.0, 5400.0, Contact::HOSTILE, "BLANCO-3"});
    out.push_back({9500.0, 4200.0, 900.0, Contact::NEUTRAL, "TRAFICO"});
    return out;
}

// --------------------------------------------------------------------------
void Bullet::update(double dt, const Terrain& terrain) {
    prev = pos;
    const double v = glm::length(vel);
    const double rho = atmosphere(std::max(-pos.z, 0.0)).rho;
    // a = g - (rho Cd A / 2m) |v| v
    const double drag = (0.5 * rho * CD_A / MASS) * v;
    vel += (Vec3{0.0, 0.0, G0} - vel * drag) * dt;
    pos += vel * dt;
    t += dt;
    if (t > LIFE) alive = false;
    else if (-pos.z < terrain.height(pos.x, pos.y)) alive = false;
}

// --------------------------------------------------------------------------
void Missile::update(double dt, const Terrain& terrain) {
    t += dt;
    const double v = glm::length(vel);
    const double rho = atmosphere(std::max(-pos.z, 0.0)).rho;

    Vec3 acc{0.0, 0.0, G0};                     // gravedad

    // --- Impulso ----------------------------------------------------------
    if (t > 0.25 && t < 0.25 + BURN && v > 1.0) {
        acc += (vel / v) * (THRUST / mass);
        mass = std::max(mass - BURN_RATE * dt, 60.0);
    }

    // --- Resistencia ------------------------------------------------------
    acc -= vel * ((0.5 * rho * CD_A / mass) * v);

    // --- Guiado -----------------------------------------------------------
    if (has_target && t > 0.25 && v > 20.0) {
        const Vec3 rel = target - pos;
        const double dist = glm::length(rel);
        if (dist > 12.0) {
            const Vec3 l = rel / dist;
            if (has_los) {
                // Velocidad de giro de la linea de vision
                const Vec3 omega = glm::cross(los, l) / dt;
                Vec3 a_cmd = glm::cross(omega, vel / v) * (N_GAIN * v);
                // Saturar al limite estructural
                const double a_mag = glm::length(a_cmd);
                if (a_mag > MAX_G * G0) a_cmd *= (MAX_G * G0) / a_mag;
                acc += a_cmd;
            }
            los = l;
            has_los = true;
        } else {
            alive = false;                       // impacto
        }
    }

    vel += acc * dt;
    pos += vel * dt;

    if (trail.size() < 220
        && (trail.empty() || glm::length(pos - trail.back()) > 18.0))
        trail.push_back(pos);
    if (t > LIFE) alive = false;
    else if (-pos.z < terrain.height(pos.x, pos.y)) alive = false;
}

// --------------------------------------------------------------------------
void WeaponSystem::trigger(bool held, const FlightDynamics& dyn, double dt) {
    firing = held && rounds > 0;
    cooldown_ -= dt;
    if (!firing || cooldown_ > 0.0) return;
    cooldown_ = 60.0 / GUN_RPM;
    --rounds;

    const Mat3 C = quat_to_dcm(dyn.quat);
    const Vec3 muzzle_off{6.2, -0.9, 0.15};      // boca, en ejes cuerpo
    Bullet b;
    b.pos = dyn.pos + dcm_mul_T(C, muzzle_off);
    b.prev = b.pos;
    // La bala sale del canon SUMADA a la velocidad del avion: por eso
    // disparar hacia delante a Mach 1 da una bala mucho mas rapida, y por eso
    // en un viraje las trazadoras salen curvadas respecto al morro.
    b.vel = dcm_mul_T(C, Vec3{Bullet::MUZZLE, 0.0, 0.0} + dyn.vel);
    bullets.push_back(b);
    if (rounds == 0) note("CANON SIN MUNICION");
}

void WeaponSystem::launch_missile(const FlightDynamics& dyn) {
    if (missiles_left <= 0) { note("SIN MISILES"); return; }
    --missiles_left;
    const Mat3 C = quat_to_dcm(dyn.quat);
    Missile m;
    m.pos = dyn.pos + dcm_mul_T(C, Vec3{0.5, 0.0, 1.1});   // bahia ventral
    m.vel = dcm_mul_T(C, dyn.vel);
    m.trail.push_back(m.pos);
    m.has_target = locked;
    m.target = lock_pos;
    missiles.push_back(m);
    note(locked ? "MISIL R-77 · ENGANCHADO" : "MISIL R-77 · SIN BLANCO");
}

void WeaponSystem::track(const FlightDynamics& dyn,
                         const std::vector<Contact>& contacts) {
    locked = false;
    lock_label.clear();
    const Mat3 C = quat_to_dcm(dyn.quat);
    const Vec3 nose = dcm_mul_T(C, Vec3{1.0, 0.0, 0.0});
    double best_cos = std::cos(30.0 * D2R);
    for (const Contact& c : contacts) {
        if (c.kind != Contact::HOSTILE && c.kind != Contact::NEUTRAL) continue;
        const Vec3 rel = c.pos_ned() - dyn.pos;
        const double d = glm::length(rel);
        if (d < 60.0 || d > 30000.0) continue;
        const double cosang = glm::dot(rel, nose) / d;
        if (cosang > best_cos) {
            best_cos = cosang;
            locked = true;
            lock_pos = c.pos_ned();
            lock_label = c.label;
            lock_range = d;
        }
    }
}

void WeaponSystem::update(double dt, const Terrain& terrain) {
    for (Bullet& b : bullets) b.update(dt, terrain);
    for (Missile& m : missiles) m.update(dt, terrain);

    // Un misil que muere por impacto o por chocar contra el suelo deja una
    // explosion; uno que agota su vida sin llegar a nada, no. La diferencia
    // es el tiempo: si se apaga antes del limite, es que ha chocado.
    for (const Missile& m : missiles)
        if (!m.alive && m.t < Missile::LIFE)
            blasts.push_back(Blast{m.pos, 0.0, 2.4, 1.0, true});
    // Las balas tambien levantan algo al dar, mucho mas pequeno.
    for (const Bullet& b : bullets)
        if (!b.alive && b.t < Bullet::LIFE)
            blasts.push_back(Blast{b.pos, 0.0, 0.85, 0.13, true});

    for (Blast& x : blasts) x.update(dt);
    bullets.erase(std::remove_if(bullets.begin(), bullets.end(),
                                 [](const Bullet& b) { return !b.alive; }),
                  bullets.end());
    missiles.erase(std::remove_if(missiles.begin(), missiles.end(),
                                  [](const Missile& m) { return !m.alive; }),
                   missiles.end());
    blasts.erase(std::remove_if(blasts.begin(), blasts.end(),
                                [](const Blast& x) { return !x.alive; }),
                 blasts.end());
    event_t = std::max(0.0, event_t - dt);
}

void WeaponSystem::reload() {
    rounds = GUN_ROUNDS;
    missiles_left = MISSILE_COUNT;
    bullets.clear();
    missiles.clear();
    blasts.clear();
    note("ARMAMENTO REPUESTO");
}

}  // namespace su57
