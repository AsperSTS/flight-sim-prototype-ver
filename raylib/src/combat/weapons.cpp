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
    // Las posiciones son relativas a la costa y se comprueban contra el
    // terreno generado: una torre flotando en el mar no sirve de referencia.
    const double tower_offsets[6][2] = {{2200.0, -700.0}, {3800.0, 1600.0},
                                        {6200.0, -2400.0}, {9000.0, 3200.0},
                                        {13000.0, -1200.0}, {18000.0, 2200.0}};
    for (const auto& t : tower_offsets) {
        double n = t[0], e = t[1];
        // La costa queda al sur del continente: si el punto cae en el agua,
        // se camina hacia el interior hasta encontrar tierra.
        for (int k = 0; k < 12 && terrain.is_sea(n, e); ++k) n += 700.0;
        const double h = std::max(terrain.deck_height(n, e), SEA_LEVEL);
        out.push_back({n, e, h, Contact::GROUND, "TORRE"});
    }
    // Blancos aereos sobre el continente. Hoy estan quietos; cuando exista
    // el modulo de IA se moveran solos y ni las armas ni el HUD tendran que
    // enterarse.
    out.push_back({11000.0, -2600.0, 4200.0, Contact::HOSTILE, "BLANCO-1"});
    out.push_back({17000.0, 3800.0, 2600.0, Contact::HOSTILE, "BLANCO-2"});
    out.push_back({26000.0, -1200.0, 5600.0, Contact::HOSTILE, "BLANCO-3"});
    out.push_back({7000.0, 5200.0, 1500.0, Contact::NEUTRAL, "TRAFICO"});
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
    else if (-pos.z < terrain.deck_height(pos.x, pos.y)) alive = false;
}

// --------------------------------------------------------------------------
void Missile::update(double dt, const Terrain& terrain) {
    t += dt;
    const double v = glm::length(vel);
    const double rho = atmosphere(std::max(-pos.z, 0.0)).rho;

    // Aletas activas compensan gravedad en vuelo recto sin blanco enganchado
    Vec3 acc{0.0, 0.0, (!has_target && t > IGNITE_DELAY && v > 120.0) ? G0 * 0.12 : G0};

    // --- Impulso ----------------------------------------------------------
    const double thrust_n = arcade ? (THRUST * 1.32) : THRUST;
    if (t > IGNITE_DELAY && t < IGNITE_DELAY + BURN && v > 1.0) {
        acc += (vel / v) * (thrust_n / mass);
        mass = std::max(mass - BURN_RATE * dt, 60.0);
    }

    // --- Resistencia ------------------------------------------------------
    acc -= vel * ((0.5 * rho * CD_A / mass) * v);

    // --- Guiado -----------------------------------------------------------
    if (has_target && t > IGNITE_DELAY + 0.02 && v > 20.0) {
        const Vec3 rel = target - pos;
        const double dist = glm::length(rel);
        if (dist > (arcade ? 22.0 : 12.0)) {
            const Vec3 l = rel / dist;
            if (has_los) {
                const double gain = arcade ? 4.8 : N_GAIN;
                const double max_g = arcade ? 60.0 : MAX_G;
                // Velocidad de giro de la linea de vision
                const Vec3 omega = glm::cross(los, l) / dt;
                Vec3 a_cmd = glm::cross(omega, vel / v) * (gain * v);
                // Saturar al limite estructural
                const double a_mag = glm::length(a_cmd);
                if (a_mag > max_g * G0) a_cmd *= (max_g * G0) / a_mag;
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

    if (t > IGNITE_DELAY + 0.02 && trail.size() < 260
        && (trail.empty() || glm::length(pos - trail.back().pos) > 10.0))
        trail.push_back(TrailPt{pos, t});
    if (t > LIFE) alive = false;
    else if (-pos.z < terrain.deck_height(pos.x, pos.y)) alive = false;
}

// --------------------------------------------------------------------------
void Bandit::update(double dt, bool evading) {
    if (!alive) return;
    const double omega = speed / std::max(orbit_r, 600.0);
    phase += omega * dt * (evading ? 1.45 : 1.0);
    const double evade_alt = evading ? std::sin(phase * 3.5) * 420.0 : std::sin(phase * 1.2) * 140.0;
    const double nx = orbit_cx + orbit_r * std::cos(phase);
    const double ny = orbit_cy + orbit_r * std::sin(phase);
    const double nz = -(orbit_alt + evade_alt);
    const Vec3 next_pos{nx, ny, nz};
    const Vec3 delta = next_pos - pos;
    if (dt > 1e-6 && glm::length(delta) > 1e-4) {
        vel = delta / dt;
        const double vh = std::hypot(vel.x, vel.y);
        heading = std::atan2(vel.y, vel.x);
        pitch = std::atan2(-vel.z, std::max(vh, 1.0));
        // Alabeo fisico de viraje coordinado: atan(v^2 / (R*g))
        const double r_eff = evading ? (orbit_r * 0.65) : orbit_r;
        bank = std::atan2(speed * speed, r_eff * G0);
    }
    pos = next_pos;
    if (trail.empty() || glm::length(pos - trail.back()) > 45.0) {
        trail.push_back(pos);
        if (trail.size() > 55) trail.erase(trail.begin());
    }
}

// --------------------------------------------------------------------------
void Flare::update(double dt) {
    t += dt;
    // Alta resistencia aerodinamica: la bengala frena rapido y cae detras del caza
    vel += (Vec3{0.0, 0.0, G0 * 0.7} - vel * 1.45) * dt;
    pos += vel * dt;
    if (t >= LIFE) alive = false;
}

// --------------------------------------------------------------------------
void SamMissile::update(double dt, const Terrain& terrain, const Vec3& player_pos,
                        const std::vector<Vec3>& flare_positions) {
    t += dt;
    const double v = glm::length(vel);
    const double rho = atmosphere(std::max(-pos.z, 0.0)).rho;
    Vec3 acc{0.0, 0.0, G0 * 0.25};

    if (t < BURN && v > 1.0) {
        acc += (vel / v) * (THRUST / mass);
        mass = std::max(mass - 3.2 * dt, 65.0);
    }
    acc -= vel * ((0.5 * rho * CD_A / mass) * v);

    // Las bengalas cercanas enganan al buscador del SAM
    if (!decoyed && !flare_positions.empty()) {
        for (const Vec3& fp : flare_positions) {
            if (glm::length(fp - pos) < 320.0) {
                decoyed = true;
                decoy_pos = fp;
                break;
            }
        }
    }

    const Vec3 tgt = decoyed ? decoy_pos : player_pos;
    if (t > 0.25 && v > 30.0) {
        const Vec3 rel = tgt - pos;
        const double dist = glm::length(rel);
        if (dist > 14.0) {
            const Vec3 l = rel / dist;
            if (has_los) {
                const Vec3 omega = glm::cross(los, l) / dt;
                Vec3 a_cmd = glm::cross(omega, vel / v) * (3.2 * v);
                const double a_mag = glm::length(a_cmd);
                if (a_mag > MAX_G * G0) a_cmd *= (MAX_G * G0) / a_mag;
                acc += a_cmd;
            }
            los = l;
            has_los = true;
        } else {
            alive = false;
        }
    }

    vel += acc * dt;
    pos += vel * dt;
    if (trail.size() < 180 && (trail.empty() || glm::length(pos - trail.back().pos) > 12.0))
        trail.push_back(Missile::TrailPt{pos, t});
    if (t > LIFE) alive = false;
    else if (t > 0.4 && -pos.z < terrain.deck_height(pos.x, pos.y)) alive = false;
}

// --------------------------------------------------------------------------
void WeaponSystem::spawn_wave(int wave_num, const Vec3& center_ned) {
    bandits.clear();
    wave = wave_num;
    const int count = std::min(5, 2 + wave_num);
    for (int i = 0; i < count; ++i) {
        Bandit b;
        const double ang = static_cast<double>(i) * (2.0 * M_PI / count) + wave_num * 0.7;
        b.orbit_cx = center_ned.x + 7500.0 + (i % 2) * 3500.0;
        b.orbit_cy = center_ned.y + (static_cast<double>(i) - 0.5 * (count - 1)) * 2800.0;
        b.orbit_alt = 2400.0 + (i % 3) * 950.0;
        b.orbit_r = 2400.0 + (i % 2) * 900.0;
        b.speed = 215.0 + wave_num * 14.0 + (i % 2) * 18.0;
        b.phase = ang;
        b.pos = Vec3{b.orbit_cx + b.orbit_r * std::cos(ang),
                     b.orbit_cy + b.orbit_r * std::sin(ang),
                     -b.orbit_alt};
        b.vel = Vec3{-b.speed * std::sin(ang), b.speed * std::cos(ang), 0.0};
        b.heading = std::atan2(b.vel.y, b.vel.x);
        b.label = "BANDIDO-" + std::to_string(wave_num) + std::to_string(i + 1);
        bandits.push_back(b);
    }
}

void WeaponSystem::init_sams(const Terrain& terrain) {
    sams.clear();
    sam_missiles.clear();
    flares.clear();
    sams_destroyed = 0;
    kills_air = 0;
    score = 0;
    wave = 1;
    wave_respawn_t = 0.0;
    spawn_wave(1, Vec3{0.0, 0.0, -2600.0});
    const struct { double n, e; const char* name; } sites[5] = {
        { 5400.0,  -1400.0, "SAM-1 COSTA"},
        { 9800.0,   2400.0, "SAM-2 VALLE"},
        {14800.0,  -3200.0, "SAM-3 MESETA"},
        {20500.0,   1800.0, "SAM-4 NORTE"},
        { 7600.0,   4600.0, "SAM-5 BAHIA"},
    };
    for (const auto& s : sites) {
        double n = s.n, e = s.e;
        for (int k = 0; k < 14 && terrain.is_sea(n, e); ++k) n += 650.0;
        const double h = std::max(terrain.deck_height(n, e), SEA_LEVEL);
        SamBattery b;
        b.pos = Vec3{n, e, -h};
        b.label = s.name;
        b.cooldown = 4.0 + static_cast<double>(sams.size()) * 1.3;
        sams.push_back(b);
    }
}

void WeaponSystem::deploy_flares(const FlightDynamics& dyn) {
    if (flares_left <= 0) { note("SIN BENGALAS"); return; }
    flares_left = std::max(0, flares_left - 2);
    const Mat3 C = quat_to_dcm(dyn.quat);
    for (double side : {-1.0, 1.0}) {
        Flare f;
        f.pos = dyn.pos + dcm_mul_T(C, Vec3{-4.5, side * 1.4, 0.9});
        f.vel = dcm_mul_T(C, dyn.vel + Vec3{-18.0, side * 26.0, 16.0});
        flares.push_back(f);
    }
    note("BENGALAS DESPLEGADAS");
}

// --------------------------------------------------------------------------
void WeaponSystem::trigger(bool held, const FlightDynamics& dyn, double dt) {
    firing = held && rounds > 0;
    cooldown_ -= dt;
    if (!firing || cooldown_ > 0.0) return;
    cooldown_ = 60.0 / GUN_RPM;
    --rounds;

    const Mat3 C = quat_to_dcm(dyn.quat);
    const Vec3 muzzle_off{6.4, 1.05, 0.05};      // boca GSh-30-1 a estribor (ref4)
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
    // Expulsion limpia alternando lados (visible fuera de la silueta del fuselaje)
    const double side = (missiles_left % 2 == 0) ? 1.0 : -1.0;
    m.pos = dyn.pos + dcm_mul_T(C, Vec3{6.5, side * 2.5, 1.8});
    m.vel = dcm_mul_T(C, dyn.vel + Vec3{48.0, side * 2.4, 3.2});
    m.has_target = locked;
    m.arcade = arcade_mode;
    m.target_bandit = lock_bandit;
    m.target = lock_pos;
    missiles.push_back(m);
    note(locked ? "MISIL R-77 ENGANCHADO" : "MISIL R-77 SIN BLANCO");
}

void WeaponSystem::track(const FlightDynamics& dyn,
                         const std::vector<Contact>& contacts) {
    locked = false;
    lock_bandit = -1;
    lock_vel = Vec3{0.0};
    lock_label.clear();
    has_nearest_hostile = false;
    nearest_hostile_dist = 1e12;
    nearest_hostile_label.clear();

    const Mat3 C = quat_to_dcm(dyn.quat);
    const Vec3 nose = dcm_mul_T(C, Vec3{1.0, 0.0, 0.0});
    double best_cos = std::cos((arcade_mode ? 60.0 : 30.0) * D2R);
    const double max_range = arcade_mode ? 45000.0 : 30000.0;

    // 1) Bandidos aereos en movimiento (prioridad tactica)
    for (int i = 0; i < static_cast<int>(bandits.size()); ++i) {
        const Bandit& b = bandits[static_cast<std::size_t>(i)];
        if (!b.alive) continue;
        const Vec3 rel = b.pos - dyn.pos;
        const double d = glm::length(rel);
        if (d < nearest_hostile_dist) {
            has_nearest_hostile = true;
            nearest_hostile_dist = d;
            nearest_hostile_pos = b.pos;
            nearest_hostile_label = b.label;
        }
        if (d < 60.0 || d > max_range) continue;
        const double cosang = glm::dot(rel, nose) / d;
        if (cosang > best_cos) {
            best_cos = cosang;
            locked = true;
            lock_bandit = i;
            lock_pos = b.pos;
            lock_vel = b.vel;
            lock_label = b.label;
            lock_range = d;
        }
    }

    // 2) Baterias SAM activas
    for (const SamBattery& sb : sams) {
        if (!sb.alive) continue;
        const Vec3 rel = sb.pos - dyn.pos;
        const double d = glm::length(rel);
        if (d < nearest_hostile_dist) {
            has_nearest_hostile = true;
            nearest_hostile_dist = d;
            nearest_hostile_pos = sb.pos;
            nearest_hostile_label = sb.label;
        }
        if (d < 80.0 || d > max_range) continue;
        const double cosang = glm::dot(rel, nose) / d;
        if (cosang > best_cos) {
            best_cos = cosang;
            locked = true;
            lock_bandit = -1;
            lock_pos = sb.pos;
            lock_vel = Vec3{0.0};
            lock_label = sb.label;
            lock_range = d;
        }
    }

    // 3) Contactos fijos heredados
    for (const Contact& c : contacts) {
        if (c.kind != Contact::HOSTILE && c.kind != Contact::NEUTRAL) continue;
        const Vec3 rel = c.pos_ned() - dyn.pos;
        const double d = glm::length(rel);
        if (d < 60.0 || d > max_range) continue;
        const double cosang = glm::dot(rel, nose) / d;
        if (cosang > best_cos) {
            best_cos = cosang;
            locked = true;
            lock_bandit = -1;
            lock_pos = c.pos_ned();
            lock_vel = Vec3{0.0};
            lock_label = c.label;
            lock_range = d;
        }
    }
}

void WeaponSystem::update(double dt, const Terrain& terrain, const FlightDynamics* player) {
    player_hit_by_sam = false;
    kill_event = false;

    // Actualizar bandidos en vuelo (evaden si hay un R-77 cerca)
    int alive_bandits = 0;
    for (int i = 0; i < static_cast<int>(bandits.size()); ++i) {
        Bandit& b = bandits[static_cast<std::size_t>(i)];
        if (!b.alive) continue;
        bool evading = false;
        for (const Missile& m : missiles) {
            if (m.alive && glm::length(m.pos - b.pos) < 2800.0) { evading = true; break; }
        }
        b.update(dt, evading);
        ++alive_bandits;
    }

    // Actualizar objetivo movil de misiles R-77 guiados contra bandidos
    for (Missile& m : missiles) {
        if (m.alive && m.target_bandit >= 0
            && m.target_bandit < static_cast<int>(bandits.size())) {
            const Bandit& b = bandits[static_cast<std::size_t>(m.target_bandit)];
            if (b.alive) m.target = b.pos;
            else m.has_target = false;
        }
    }

    for (Bullet& b : bullets) b.update(dt, terrain);
    for (Missile& m : missiles) m.update(dt, terrain);
    for (Flare& f : flares) f.update(dt);

    // Impactos contra bandidos aereos
    for (Bandit& bd : bandits) {
        if (!bd.alive) continue;
        for (Bullet& b : bullets) {
            if (b.alive && glm::length(b.pos - bd.pos) < 28.0) {
                b.alive = false;
                bd.hp -= 55.0;
                blasts.push_back(Blast{b.pos, 0.0, 1.0, 0.35, true});
                if (bd.hp <= 0.0) {
                    bd.alive = false;
                    ++kills_air;
                    score += 500;
                    kill_event = true;
                    blasts.push_back(Blast{bd.pos, 0.0, 3.0, 1.45, true});
                    note("+500 " + bd.label + " DERRIBADO");
                    break;
                }
            }
        }
        if (!bd.alive) continue;
        for (Missile& m : missiles) {
            if (m.alive && glm::length(m.pos - bd.pos) < 46.0) {
                m.alive = false;
                bd.alive = false;
                ++kills_air;
                score += 500;
                kill_event = true;
                blasts.push_back(Blast{bd.pos, 0.0, 3.2, 1.65, true});
                note("+500 " + bd.label + " DERRIBADO");
                break;
            }
        }
    }

    // Siguiente oleada automatica al despejar todos los bandidos
    if (alive_bandits == 0 && player && !player->crashed) {
        wave_respawn_t += dt;
        if (wave_respawn_t >= 5.0) {
            wave_respawn_t = 0.0;
            score += 1000;
            spawn_wave(wave + 1, player->pos);
            note("OLA " + std::to_string(wave) + " ENTRANTE (+1000)");
        }
    } else {
        wave_respawn_t = 0.0;
    }

    // Impacto de balas/misiles del jugador contra baterias SAM
    for (SamBattery& sb : sams) {
        if (!sb.alive) continue;
        for (Bullet& b : bullets) {
            if (b.alive && glm::length(b.pos - sb.pos) < 32.0) {
                b.alive = false;
                sb.alive = false;
                ++sams_destroyed;
                score += 300;
                kill_event = true;
                blasts.push_back(Blast{sb.pos, 0.0, 3.0, 1.35, true});
                note("+300 " + sb.label + " DESTRUIDO");
                break;
            }
        }
        if (!sb.alive) continue;
        for (Missile& m : missiles) {
            if (m.alive && glm::length(m.pos - sb.pos) < 52.0) {
                m.alive = false;
                sb.alive = false;
                ++sams_destroyed;
                score += 300;
                kill_event = true;
                blasts.push_back(Blast{sb.pos, 0.0, 3.2, 1.6, true});
                note("+300 " + sb.label + " DESTRUIDO");
                break;
            }
        }
    }

    // Radar y disparo de baterias SAM activas
    rwr_tracking = false;
    if (player && !player->crashed && !player->tel.on_ground) {
        std::vector<Vec3> fpos;
        fpos.reserve(flares.size());
        for (const Flare& f : flares) if (f.alive) fpos.push_back(f.pos);

        for (SamBattery& sb : sams) {
            if (!sb.alive) continue;
            sb.radar_angle += dt * 1.9;
            sb.cooldown = std::max(0.0, sb.cooldown - dt);
            const Vec3 rel = player->pos - sb.pos;
            const double dist = glm::length(rel);
            const bool in_range = (dist > 350.0 && dist < 13500.0 && player->tel.agl > 60.0);
            sb.tracking = in_range;
            if (in_range) {
                rwr_tracking = true;
                sb.lock_t += dt;
                if (sb.lock_t >= 3.2 && sb.cooldown <= 0.0 && sam_missiles.size() < 4) {
                    SamMissile sm;
                    sm.pos = sb.pos + Vec3{0.0, 0.0, -5.0};
                    const Vec3 dir = rel / std::max(dist, 1.0);
                    sm.vel = glm::normalize(dir + Vec3{0.0, 0.0, -0.35}) * 95.0;
                    sam_missiles.push_back(sm);
                    sb.lock_t = 0.0;
                    sb.cooldown = arcade_mode ? 13.0 : 9.5;
                    note("ALERTA RWR: " + sb.label + " LANZO MISIL");
                }
            } else {
                sb.lock_t = std::max(0.0, sb.lock_t - dt * 1.5);
            }
        }

        for (SamMissile& sm : sam_missiles) {
            sm.update(dt, terrain, player->pos, fpos);
            if (!sm.decoyed && glm::length(sm.pos - player->pos) < 22.0) {
                sm.alive = false;
                player_hit_by_sam = true;
                blasts.push_back(Blast{sm.pos, 0.0, 2.2, 1.1, true});
            }
        }
    } else {
        for (SamBattery& sb : sams) { sb.tracking = false; sb.radar_angle += dt * 1.5; }
        for (SamMissile& sm : sam_missiles) sm.alive = false;
    }

    for (const SamMissile& sm : sam_missiles)
        if (!sm.alive && sm.t < SamMissile::LIFE)
            blasts.push_back(Blast{sm.pos, 0.0, 2.0, 0.85, true});

    for (const Missile& m : missiles)
        if (!m.alive && m.t < Missile::LIFE)
            blasts.push_back(Blast{m.pos, 0.0, 2.4, 1.0, true});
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
    sam_missiles.erase(std::remove_if(sam_missiles.begin(), sam_missiles.end(),
                                      [](const SamMissile& s) { return !s.alive; }),
                       sam_missiles.end());
    flares.erase(std::remove_if(flares.begin(), flares.end(),
                                [](const Flare& f) { return !f.alive; }),
                 flares.end());
    blasts.erase(std::remove_if(blasts.begin(), blasts.end(),
                                [](const Blast& x) { return !x.alive; }),
                 blasts.end());
    rwr_launch = false;
    for (const SamMissile& sm : sam_missiles)
        if (!sm.decoyed) { rwr_launch = true; break; }

    event_t = std::max(0.0, event_t - dt);
    if (arcade_mode) {
        arcade_reload_t_ += dt;
        if (arcade_reload_t_ >= 3.5) {
            arcade_reload_t_ = 0.0;
            if (missiles_left < MISSILE_COUNT_ARCADE) ++missiles_left;
            if (rounds < 100) rounds = GUN_ROUNDS_ARCADE;
            if (flares_left < FLARE_COUNT_ARCADE) flares_left = std::min(FLARE_COUNT_ARCADE, flares_left + 4);
        }
    }
}

void WeaponSystem::reload() {
    rounds = arcade_mode ? GUN_ROUNDS_ARCADE : GUN_ROUNDS;
    missiles_left = arcade_mode ? MISSILE_COUNT_ARCADE : MISSILE_COUNT;
    flares_left = arcade_mode ? FLARE_COUNT_ARCADE : FLARE_COUNT;
    bullets.clear();
    missiles.clear();
    sam_missiles.clear();
    flares.clear();
    blasts.clear();
    note(arcade_mode ? "ARMAMENTO ARCADE REPUESTO" : "ARMAMENTO REPUESTO");
}

}  // namespace su57
