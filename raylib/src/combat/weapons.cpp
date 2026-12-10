#include "combat/weapons.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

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
    // Los blancos moviles (cazas, barcos, convoyes) NO estan aqui: los
    // genera la mision y viven en `WeaponSystem`. Esta lista es el escenario
    // fijo.
    return out;
}


namespace {

std::uint32_t g_rng = 0xA5F1C3u;
double rnd() {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return static_cast<double>(g_rng) / 4294967295.0;
}

Vec3 norm_or(const Vec3& v, const Vec3& fallback) {
    const double l = glm::length(v);
    return l > 1e-9 ? v / l : fallback;
}

// Distancia del punto `p` al SEGMENTO a-b. Una bala a 900 m/s recorre 3.7 m
// por paso: comparar solo la posicion final dejaba pasar balas a traves de
// blancos de 8 m de ancho.
double seg_dist(const Vec3& a, const Vec3& b, const Vec3& p) {
    const Vec3 ab = b - a;
    const double l2 = glm::dot(ab, ab);
    if (l2 < 1e-12) return glm::length(p - a);
    const double t = clampd(glm::dot(p - a, ab) / l2, 0.0, 1.0);
    return glm::length(p - (a + ab * t));
}

Vec3 player_vel_ned(const FlightDynamics& p) {
    return dcm_mul_T(quat_to_dcm(p.quat), p.vel);
}

double wrap_pi(double a) {
    while (a > M_PI) a -= 2.0 * M_PI;
    while (a < -M_PI) a += 2.0 * M_PI;
    return a;
}

const Vec3 UP_NED{0.0, 0.0, -1.0};

}  // namespace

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
    if (t > LIFE) {
        alive = false;
    } else if (-pos.z < terrain.deck_height(pos.x, pos.y)) {
        alive = false;
        end_surface = terrain.is_sea(pos.x, pos.y) ? 2 : 1;
    }
}

// --------------------------------------------------------------------------
void Missile::update(double dt, const Terrain& terrain,
                     const std::vector<Vec3>& enemy_flares) {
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

    // --- Engano por bengalas ----------------------------------------------
    // El buscador infrarrojo ve la bengala mas caliente dentro de su campo
    // de vision. Se decide cada 0.25 s y no cada paso: a 240 Hz, cualquier
    // probabilidad por paso se convierte en certeza.
    decoy_check -= dt;
    if (!decoyed && decoy_check <= 0.0 && has_target && !enemy_flares.empty()) {
        decoy_check = 0.25;
        for (const Vec3& fp : enemy_flares) {
            const Vec3 r = fp - pos;
            const double d = glm::length(r);
            if (d < 380.0 && d > 1.0 && glm::dot(r / d, vel / std::max(v, 1.0)) > 0.8
                && rnd() < (arcade ? 0.25 : 0.55)) {
                decoyed = true;
                decoy_pos = fp;
                break;
            }
        }
    }
    if (decoyed) {
        // La bengala se mueve: se sigue la mas cercana a la ultima conocida.
        double best = 1e9;
        for (const Vec3& fp : enemy_flares) {
            const double d = glm::length(fp - decoy_pos);
            if (d < best && d < 60.0) { best = d; decoy_pos = fp; }
        }
        target = decoy_pos;
    }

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
// Vuelo del caza enemigo. Gira la velocidad hacia la direccion deseada con un
// limite de G, de forma que la IA PIDE rumbos y la fisica decide cuanto
// puede conseguir: justo lo que se pretende para el `Fighter` completo.
void Bandit::fly(double dt, const Vec3& want_in, double want_speed) {
    const Vec3 cur = norm_or(vel, Vec3{1.0, 0.0, 0.0});
    const Vec3 want = norm_or(want_in, cur);
    const double v = std::max(speed, 90.0);
    const double max_rate = g_limit * G0 / v;
    const double ang = std::acos(clampd(glm::dot(cur, want), -1.0, 1.0));
    const double step = std::min(ang, max_rate * dt);

    Vec3 nd = cur;
    if (ang > 1e-6 && step > 0.0) {
        Vec3 axis = glm::cross(cur, want);
        const double al = glm::length(axis);
        axis = (al > 1e-8) ? axis / al : glm::cross(cur, UP_NED);
        axis = norm_or(axis, Vec3{0.0, 1.0, 0.0});
        nd = glm::normalize(cur * std::cos(step) + glm::cross(axis, cur) * std::sin(step));
    }

    // Aceleracion que tiene que dar el ala: la lateral mas la que sostiene
    // el peso. De ella salen las G y el angulo de alabeo.
    const Vec3 a_lat = (nd - cur) * (v / std::max(dt, 1e-6));
    const Vec3 lift = a_lat + Vec3{0.0, 0.0, -G0};
    g_now = glm::length(lift) / G0;

    Vec3 right = glm::cross(nd, UP_NED);
    const double rn = glm::length(right);
    right = (rn > 1e-3) ? right / rn : Vec3{0.0, 1.0, 0.0};
    const Vec3 upr = glm::cross(right, nd);
    const Vec3 lp = lift - nd * glm::dot(lift, nd);
    bank_target = std::atan2(glm::dot(lp, right), glm::dot(lp, upr));
    const double roll_rate = 2.6 + 2.0 * skill;     // rad/s
    const double d = wrap_pi(bank_target - bank);
    bank = wrap_pi(bank + clampd(d, -roll_rate * dt, roll_rate * dt));

    // Energia: el viraje apretado y la subida cuestan velocidad; la bajada la
    // devuelve. Sin esto, un caza enemigo giraria a 9 G sin pagar nada.
    const double g_excess = std::max(0.0, g_now - 1.0);
    speed += (want_speed - speed) * 0.14 * dt;
    speed -= 0.10 * g_excess * g_excess * (speed / 250.0) * dt;
    speed -= (-nd.z) * G0 * 0.55 * dt;
    speed = clampd(speed, 105.0, 430.0);

    vel = nd * speed;
    pos += vel * dt;
    heading = std::atan2(nd.y, nd.x);
    pitch = std::asin(clampd(-nd.z, -1.0, 1.0));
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
                        const std::vector<Vec3>& flare_positions, double decoy_p) {
    t += dt;
    const double v = glm::length(vel);
    const double rho = atmosphere(std::max(-pos.z, 0.0)).rho;
    Vec3 acc{0.0, 0.0, G0 * 0.25};

    if (t < burn && v > 1.0) {
        acc += (vel / v) * (THRUST / mass);
        mass = std::max(mass - 3.2 * dt, 65.0);
    }
    acc -= vel * ((0.5 * rho * CD_A / mass) * v);

    // Las bengalas cercanas enganan al buscador, con probabilidad: una
    // bengala sola no garantiza nada, tirar varias seguidas si.
    decoy_check -= dt;
    if (!decoyed && decoy_check <= 0.0 && !flare_positions.empty()) {
        decoy_check = 0.25;
        for (const Vec3& fp : flare_positions) {
            if (glm::length(fp - pos) < 340.0 && rnd() < decoy_p) {
                decoyed = true;
                decoy_pos = fp;
                break;
            }
        }
    }
    if (decoyed) {
        double best = 1e9;
        for (const Vec3& fp : flare_positions) {
            const double d = glm::length(fp - decoy_pos);
            if (d < best && d < 60.0) { best = d; decoy_pos = fp; }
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
void WeaponSystem::add_blast(const Vec3& p, double life, double power) {
    blasts.push_back(Blast{p, 0.0, life, power, true});
    new_blasts.push_back(blasts.back());
    // Los impactos de canon (power ~0.13) llevan su propia particula de
    // impacto; solo lo grande hace bola de fuego.
    if (power > 0.3) fx.explosion(p, power);
}

void WeaponSystem::fire_gun_ai(Bandit& b, const Vec3& aim, double spread, int owner) {
    const Vec3 fwd = norm_or(aim, norm_or(b.vel, Vec3{1.0, 0.0, 0.0}));
    Vec3 dir = fwd + Vec3{rnd() - 0.5, rnd() - 0.5, rnd() - 0.5} * (2.0 * spread);
    dir = glm::normalize(dir);
    Bullet bl;
    bl.owner = owner;
    bl.pos = b.pos + fwd * 9.0;
    bl.prev = bl.pos;
    bl.vel = b.vel + dir * Bullet::MUZZLE;
    bullets.push_back(bl);
    fx.muzzle_flash(bl.pos, fwd);
}

void WeaponSystem::hurt_player(double amount, const char* cause, const Vec3& from,
                               const FlightDynamics& player) {
    pending_damage += amount;
    damage_cause = cause;
    hit_flash = 1.0;
    ++hits_taken;
    const Vec3 local = dcm_mul(quat_to_dcm(player.quat), from - player.pos);
    const double l = std::max(std::hypot(local.y, local.z), 1e-6);
    hit_dir_x = local.y / l;
    hit_dir_y = -local.z / l;
}

void WeaponSystem::apply_remote_hit(double amount, const Vec3& from,
                                    const FlightDynamics& p) {
    hurt_player(amount, "Fuego del rival", from, p);
}

void WeaponSystem::kill_bandit(Bandit& b, bool by_player) {
    if (!b.alive) return;
    b.alive = false;
    Wreck w;
    w.pos = b.pos;
    w.vel = b.vel * 0.8;
    w.spin = (rnd() - 0.5) * 3.0;
    wrecks.push_back(w);
    (void)by_player;
}

// --------------------------------------------------------------------------
void WeaponSystem::spawn_wave(int wave_num, const Vec3& center_ned) {
    // Se conserva el nombre de la API original: ahora genera el combate aereo
    // de la mision, no una oleada suelta. El aliado no se toca.
    bandits.erase(std::remove_if(bandits.begin(), bandits.end(),
                                 [](const Bandit& b) { return !b.ally; }),
                  bandits.end());
    wave = wave_num;
    const int count = std::min(6, 2 + (wave_num + 1) / 2);
    for (int i = 0; i < count; ++i) {
        Bandit b;
        const double ang = static_cast<double>(i) * (2.0 * M_PI / count) + wave_num * 0.7;
        b.orbit_cx = std::max(center_ned.x + 15000.0, 9500.0) + (i % 2) * 3800.0;
        b.orbit_cy = center_ned.y + (static_cast<double>(i) - 0.5 * (count - 1)) * 3200.0;
        b.orbit_alt = 2400.0 + (i % 3) * 950.0;
        b.orbit_r = 2400.0 + (i % 2) * 900.0;
        // Variedad de arquetipos enemigos: As de dogfight, Interceptor veloz,
        // Caza polivalente y Cazabombardero pesado.
        const int arch = (i + wave_num) % 4;
        if (arch == 0) {
            // As de Dogfight (Su-35 / F-16 agil)
            b.cruise = 240.0 + wave_num * 5.0;
            b.skill = clampd(0.55 + 0.08 * wave_num, 0.5, 0.96);
            b.g_limit = 9.4;
            b.missiles = 2;
            b.label = "AS-SU35-" + std::to_string(i + 1);
        } else if (arch == 1) {
            // Interceptor supersonico BVR (MiG-31)
            b.cruise = 295.0 + wave_num * 6.0;
            b.skill = clampd(0.45 + 0.07 * wave_num, 0.4, 0.92);
            b.g_limit = 6.8;
            b.missiles = 3 + (wave_num >= 3 ? 1 : 0);
            b.label = "MIG31-" + std::to_string(i + 1);
        } else if (arch == 2) {
            // Caza furtivo polivalente (J-20)
            b.cruise = 255.0 + wave_num * 5.0;
            b.skill = clampd(0.50 + 0.07 * wave_num, 0.45, 0.94);
            b.g_limit = 8.6;
            b.missiles = 2 + (wave_num >= 2 ? 1 : 0);
            b.label = "J20-" + std::to_string(i + 1);
        } else {
            // Cazabombardero pesado (Su-34)
            b.cruise = 205.0 + wave_num * 4.0;
            b.skill = clampd(0.38 + 0.06 * wave_num, 0.35, 0.85);
            b.g_limit = 7.2;
            b.hp = 135.0;
            b.missiles = 2;
            b.label = "SU34-" + std::to_string(i + 1);
        }
        b.speed = b.cruise;
        b.phase = ang;
        b.pos = Vec3{b.orbit_cx + b.orbit_r * std::cos(ang),
                     b.orbit_cy + b.orbit_r * std::sin(ang),
                     -b.orbit_alt};
        b.vel = Vec3{-b.speed * std::sin(ang), b.speed * std::cos(ang), 0.0};
        b.heading = std::atan2(b.vel.y, b.vel.x);
        b.msl_cd = 9.0 + 5.5 * i;
        bandits.push_back(b);
    }
}

void WeaponSystem::spawn_ground(int count, GroundTarget::Kind kind,
                                const Terrain& terrain, const Vec3& around) {
    (void)around;
    if (kind == GroundTarget::SHIP) {
        // Buscar mar abierto al sur y a los lados de la costa.
        for (int i = 0; i < count; ++i) {
            for (int tries = 0; tries < 80; ++tries) {
                const double n = -2500.0 - 7500.0 * rnd();
                const double e = (rnd() - 0.5) * 14000.0;
                if (!terrain.is_sea(n, e) || !terrain.is_sea(n, e + 900.0)
                    || !terrain.is_sea(n, e - 900.0)) continue;
                GroundTarget g;
                g.kind = GroundTarget::SHIP;
                g.pos = Vec3{n, e, -SEA_LEVEL};
                g.heading = (rnd() < 0.5) ? M_PI * 0.5 : -M_PI * 0.5;
                g.vel = Vec3{std::cos(g.heading) * 9.0, std::sin(g.heading) * 9.0, 0.0};
                g.hp = g.hp_max = 260.0;
                g.label = "BUQUE-" + std::to_string(i + 1);
                ground.push_back(g);
                break;
            }
        }
    } else if (kind == GroundTarget::TRUCK) {
        // Un convoy es una fila de camiones sobre tierra firme.
        for (int tries = 0; tries < 120; ++tries) {
            const double n0 = 6500.0 + 9000.0 * rnd();
            const double e0 = (rnd() - 0.5) * 8000.0;
            bool ok = true;
            for (int i = 0; i < count; ++i)
                if (terrain.is_sea(n0, e0 + i * 45.0)) { ok = false; break; }
            if (!ok) continue;
            for (int i = 0; i < count; ++i) {
                GroundTarget g;
                g.kind = GroundTarget::TRUCK;
                const double e = e0 + i * 45.0;
                g.pos = Vec3{n0, e, -terrain.deck_height(n0, e)};
                g.heading = 0.0;     // a lo largo del eje este-oeste
                g.vel = Vec3{0.0, 11.0, 0.0};
                g.hp = g.hp_max = 60.0;
                g.label = "CONVOY-" + std::to_string(i + 1);
                ground.push_back(g);
            }
            return;
        }
    }
}

void WeaponSystem::start_mission(int number, const Vec3& player_pos,
                                 const Terrain& terrain) {
    // Limpiar lo anterior: restos, misiles en vuelo y blancos viejos.
    bullets.clear(); missiles.clear(); sam_missiles.clear();
    flares.clear(); enemy_flares.clear(); blasts.clear(); wrecks.clear();
    ground.clear(); fx.clear();
    bandits.clear();

    Mission m;
    m.number = number;
    m.phase = MissionPhase::ACTIVE;
    m.score_start = score;
    m.kills_start = kills_air;
    m.sams_start = sams_destroyed;
    m.ground_start = ground_destroyed;
    m.brief_t = 9.0;
    const int cycle = (number - 1) % 4;
    const int tier = (number - 1) / 4;
    m.kind = static_cast<MissionKind>(cycle);
    for (SamBattery& sb : sams) { sb.alive = true; sb.lock_t = 0.0; sb.cooldown = 6.0; }

    wave = number;
    // Combate aereo: la cantidad depende del tipo de mision.
    spawn_wave(number, player_pos);
    const int n_air = static_cast<int>(bandits.size());
    switch (m.kind) {
    case MissionKind::INTERCEPT:
        m.name = "INTERCEPCION";
        m.goal = n_air;
        m.brief = "Cazas hostiles sobre el continente. Derribalos a todos.";
        break;
    case MissionKind::SEAD:
        m.name = "SUPRESION DE DEFENSAS";
        m.goal = 3 + std::min(tier, 2);
        // El resto de cazas se reduce: el peligro aqui es el SAM.
        while (bandits.size() > 2) bandits.pop_back();
        m.brief = "Destruye las baterias SAM. Vigila el RWR y usa bengalas.";
        break;
    case MissionKind::ANTI_SHIP:
        m.name = "ATAQUE NAVAL";
        m.goal = 3 + tier;
        spawn_ground(m.goal, GroundTarget::SHIP, terrain, player_pos);
        m.goal = static_cast<int>(ground.size());
        while (bandits.size() > 2) bandits.pop_back();
        m.brief = "Hunde la flotilla al sur de la costa. Misiles contra buques.";
        break;
    case MissionKind::CONVOY:
        m.name = "CONVOY";
        m.goal = 5 + tier;
        spawn_ground(m.goal, GroundTarget::TRUCK, terrain, player_pos);
        m.goal = static_cast<int>(ground.size());
        m.brief = "Destruye el convoy en tierra antes de que alcance el puerto.";
        break;
    }
    if (m.goal <= 0) m.goal = 1;     // nunca una mision ya cumplida
    mission = m;

    // Punto de ala del jugador: se recrea en cada mision.
    Bandit w;
    w.ally = true;
    w.label = "ALA";
    w.skill = 0.75;
    w.g_limit = 9.0;
    w.cruise = 240.0;
    w.speed = 240.0;
    w.missiles = 4;
    w.flares = 20;
    const Vec3 side{0.0, 220.0, -40.0};
    w.pos = player_pos + side;
    w.vel = Vec3{240.0, 0.0, 0.0};
    bandits.push_back(w);
    wing_cmd = WingCmd::COVER;
}

void WeaponSystem::command_wingman(WingCmd c) {
    wing_cmd = c;
    const char* txt[] = {"ALA: EN FORMACION", "ALA: ATACANDO MI BLANCO",
                         "ALA: CUBRIENDOTE", "ALA: REGRESANDO A BASE"};
    note(txt[static_cast<int>(c)]);
}

void WeaponSystem::init_sams(const Terrain& terrain) {
    sams.clear();
    sam_missiles.clear();
    flares.clear();
    sams_destroyed = 0;
    kills_air = 0;
    ground_destroyed = 0;
    score = 0;
    wave = 1;
    wave_respawn_t = 0.0;
    const struct { double n, e; const char* name; } sites[5] = {
        {12200.0,  -1800.0, "SAM-1 COSTA"},
        {16400.0,   2800.0, "SAM-2 VALLE"},
        {21200.0,  -3600.0, "SAM-3 MESETA"},
        {26800.0,   1900.0, "SAM-4 NORTE"},
        {14200.0,   5400.0, "SAM-5 BAHIA"},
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
    start_mission(1, Vec3{0.0, 0.0, -2600.0}, terrain);
}

void WeaponSystem::reset_combat(const Terrain& terrain) {
    hull = 100.0;
    pending_damage = 0.0;
    hit_flash = 0.0;
    hits_taken = shots_fired = shots_hit = flares_used = 0;
    damage_cause.clear();
    score = 0;
    kills_air = sams_destroyed = ground_destroyed = 0;
    start_mission(1, Vec3{0.0, 0.0, -2600.0}, terrain);
}

void WeaponSystem::deploy_flares(const FlightDynamics& dyn) {
    if (flares_left <= 0) { note("SIN BENGALAS"); return; }
    flares_left = std::max(0, flares_left - 2);
    ++flares_used;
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
    ++shots_fired;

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
    fx.muzzle_flash(b.pos, norm_or(b.vel, Vec3{1.0, 0.0, 0.0}));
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
    m.target_ground = lock_ground;
    m.target = lock_pos;
    missiles.push_back(m);
    note(locked ? "MISIL R-77 ENGANCHADO" : "MISIL R-77 SIN BLANCO");
}

void WeaponSystem::track(const FlightDynamics& dyn,
                         const std::vector<Contact>& contacts) {
    locked = false;
    lock_bandit = -1;
    lock_ground = -1;
    lock_vel = Vec3{0.0};
    lock_label.clear();
    has_nearest_hostile = false;
    nearest_hostile_dist = 1e12;
    nearest_hostile_label.clear();

    const Mat3 C = quat_to_dcm(dyn.quat);
    const Vec3 nose = dcm_mul_T(C, Vec3{1.0, 0.0, 0.0});
    double best_cos = std::cos((arcade_mode ? 60.0 : 30.0) * D2R);
    const double max_range = arcade_mode ? 45000.0 : 30000.0;

    // 1) Bandidos aereos en movimiento (prioridad tactica). El aliado no se
    // engancha: seria un fuego amigo por un descuido de la mira.
    for (int i = 0; i < static_cast<int>(bandits.size()); ++i) {
        const Bandit& b = bandits[static_cast<std::size_t>(i)];
        if (!b.alive || b.ally) continue;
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
            lock_ground = -1;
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
            lock_ground = -1;
            lock_pos = sb.pos;
            lock_vel = Vec3{0.0};
            lock_label = sb.label;
            lock_range = d;
        }
    }

    // 3) Blancos de superficie
    for (int i = 0; i < static_cast<int>(ground.size()); ++i) {
        const GroundTarget& g = ground[static_cast<std::size_t>(i)];
        if (!g.alive) continue;
        const Vec3 rel = g.pos - dyn.pos;
        const double d = glm::length(rel);
        if (d < nearest_hostile_dist) {
            has_nearest_hostile = true;
            nearest_hostile_dist = d;
            nearest_hostile_pos = g.pos;
            nearest_hostile_label = g.label;
        }
        if (d < 80.0 || d > max_range) continue;
        const double cosang = glm::dot(rel, nose) / d;
        if (cosang > best_cos) {
            best_cos = cosang;
            locked = true;
            lock_bandit = -1;
            lock_ground = i;
            lock_pos = g.pos;
            lock_vel = g.vel;
            lock_label = g.label;
            lock_range = d;
        }
    }

    // 4) Contactos fijos heredados
    for (const Contact& c : contacts) {
        if (c.kind != Contact::HOSTILE && c.kind != Contact::NEUTRAL) continue;
        if (c.kind == Contact::HOSTILE && c.label.rfind("SAM", 0) == 0) continue;  // ya cubiertos
        const Vec3 rel = c.pos_ned() - dyn.pos;
        const double d = glm::length(rel);
        if (d < 60.0 || d > max_range) continue;
        const double cosang = glm::dot(rel, nose) / d;
        if (cosang > best_cos) {
            best_cos = cosang;
            locked = true;
            lock_bandit = -1;
            lock_ground = -1;
            lock_pos = c.pos_ned();
            lock_vel = Vec3{0.0};
            lock_label = c.label;
            lock_range = d;
        }
    }
}

// --------------------------------------------------------------------------
// Pensamiento de un caza enemigo. Un paso de decision por cuadro de fisica.
void WeaponSystem::think_bandit(int idx, double dt, const Terrain& terrain,
                                const FlightDynamics& pl) {
    Bandit& b = bandits[static_cast<std::size_t>(idx)];
    const Vec3 pv = player_vel_ned(pl);
    const Vec3 rel = pl.pos - b.pos;
    const double range = std::max(glm::length(rel), 1.0);
    const Vec3 los = rel / range;
    const Vec3 fwd = norm_or(b.vel, Vec3{1.0, 0.0, 0.0});
    const double aspect = std::acos(clampd(glm::dot(fwd, los), -1.0, 1.0));
    const Vec3 pfwd = dcm_mul_T(quat_to_dcm(pl.quat), Vec3{1.0, 0.0, 0.0});
    // Cuanto me esta apuntando el jugador a mi: 0 = de frente a mi cola/morro.
    const double deviation = std::acos(clampd(glm::dot(pfwd, -los), -1.0, 1.0));

    b.t_state += dt;
    b.gun_cd -= dt;
    b.msl_cd -= dt;
    b.flare_cd -= dt;

    // --- Amenazas: misiles del jugador cuyo blanco soy yo -----------------
    double threat = 1e9;
    Vec3 tlos{0.0, 1.0, 0.0};
    for (const Missile& m : missiles) {
        if (!m.alive || m.owner != 0 || m.decoyed) continue;
        const bool mine = (m.target_bandit == idx)
                          || (m.has_target && glm::length(m.target - b.pos) < 500.0);
        if (!mine) continue;
        const double d = glm::length(m.pos - b.pos);
        if (d < threat) { threat = d; tlos = (m.pos - b.pos) / std::max(d, 1.0); }
    }
    b.threat_dist = threat;
    const double react = 3200.0 + 3800.0 * b.skill;   // distancia a la que lo ve venir

    auto enter = [&](BanditState s) {
        b.state = s;
        b.t_state = 0.0;
    };

    const bool tail_danger = pl.crashed ? false
        : (deviation < 0.14 && range < 1500.0 && aspect > 1.2);

    if (pl.crashed) {
        if (b.state != BanditState::PATROL) enter(BanditState::PATROL);
    } else if (threat < react) {
        if (b.state != BanditState::EVADE) {
            enter(BanditState::EVADE);
            b.flare_pulses = 0;
            b.evade_side = (rnd() < 0.5) ? 1.0 : -1.0;
            if (threat > 1800.0) b.evade_kind = EvadeKind::NOTCH;
            else if (-b.pos.z > 1800.0 && b.skill > 0.5) b.evade_kind = EvadeKind::SPLIT_S;
            else b.evade_kind = EvadeKind::JINK;
        }
        b.clear_t = 0.0;
    } else if (tail_danger && b.state != BanditState::EVADE && b.state != BanditState::EXTEND) {
        enter(BanditState::EVADE);
        b.evade_kind = EvadeKind::JINK;
        b.evade_side = (rnd() < 0.5) ? 1.0 : -1.0;
        b.clear_t = 0.0;
    } else if (b.state == BanditState::EVADE) {
        b.clear_t += dt;
        if (b.clear_t > 1.8 && b.t_state > 3.0) enter(BanditState::EXTEND);
    }

    const double detect = 9000.0 + 16000.0 * b.skill;
    if (!pl.crashed) {
        if (b.state == BanditState::PATROL && range < detect) enter(BanditState::INTERCEPT);
        else if (b.state == BanditState::INTERCEPT && range < 6500.0) enter(BanditState::ATTACK);
        else if (b.state == BanditState::ATTACK) {
            if (range > 9500.0) enter(BanditState::INTERCEPT);
            // Paso de largo: ya esta detras mio y muy cerca.
            else if (range < 300.0 || (aspect > 2.0 && range < 1800.0)) enter(BanditState::EXTEND);
        } else if (b.state == BanditState::EXTEND) {
            if (b.t_state > 7.0 || range > 7000.0) enter(BanditState::INTERCEPT);
        }
    }

    Vec3 want = fwd;
    double want_speed = b.cruise;
    switch (b.state) {
    case BanditState::PATROL: {
        const double ph = std::atan2(b.pos.y - b.orbit_cy, b.pos.x - b.orbit_cx);
        const Vec3 wp{b.orbit_cx + b.orbit_r * std::cos(ph + 0.5),
                      b.orbit_cy + b.orbit_r * std::sin(ph + 0.5), -b.orbit_alt};
        want = wp - b.pos;
        want_speed = b.cruise;
        break;
    }
    case BanditState::INTERCEPT:
    case BanditState::ATTACK: {
        const double t_go = clampd(range / std::max(b.speed + 120.0, 200.0), 0.0, 9.0);
        const Vec3 aim = pl.pos + pv * (t_go * (0.5 + 0.5 * b.skill));
        want = aim - b.pos;
        want_speed = (b.state == BanditState::ATTACK) ? 310.0 : 340.0;
        break;
    }
    case BanditState::EVADE: {
        Vec3 h = tlos;
        if (threat > 1e8) h = los;                // tirador en la cola: huir del jugador
        h.z = 0.0;
        h = norm_or(h, Vec3{1.0, 0.0, 0.0});
        const Vec3 perp = glm::cross(h, UP_NED) * b.evade_side;
        switch (b.evade_kind) {
        case EvadeKind::NOTCH:
            // Poner el misil a 90 grados: el doppler se anula y el radar lo
            // pierde. Ligero descenso para ganar energia.
            want = perp + Vec3{0.0, 0.0, 0.18};
            want_speed = 300.0;
            break;
        case EvadeKind::SPLIT_S: {
            const Vec3 hf = norm_or(Vec3{fwd.x, fwd.y, 0.0}, Vec3{1.0, 0.0, 0.0});
            if (b.pitch > -1.0 || b.t_state < 1.2) want = hf * 0.25 + Vec3{0.0, 0.0, 1.0};
            else want = hf;                       // arriba de la media vuelta
            want_speed = 330.0;
            break;
        }
        case EvadeKind::JINK: {
            const double a = b.heading + b.evade_side * 1.2 * std::sin(b.t_state * 2.6);
            want = Vec3{std::cos(a), std::sin(a), 0.22 * std::sin(b.t_state * 1.9 + 1.0)};
            want_speed = 320.0;
            break;
        }
        }
        // Contramedidas: salvas de bengalas al estrecharse el misil.
        b.wants_flare = (threat < 2800.0 && b.flares > 0 && b.flare_cd <= 0.0);
        if (b.wants_flare) {
            b.flare_cd = (b.flare_pulses % 3 == 2) ? 1.6 : 0.35;
            ++b.flare_pulses;
            --b.flares;
            Flare f;
            f.pos = b.pos - fwd * 9.0;
            f.vel = b.vel * 0.55 + Vec3{rnd() * 20.0 - 10.0, rnd() * 20.0 - 10.0, 6.0};
            enemy_flares.push_back(f);
        }
        break;
    }
    case BanditState::EXTEND: {
        Vec3 away = -los;
        away.z = -0.12 * range / std::max(range, 1.0);
        want = away;
        want_speed = 345.0;
        break;
    }
    case BanditState::RTB:
        break;
    }

    // Suelo: nunca volar hacia el relieve. Se mira 5 s por delante.
    {
        const Vec3 ahead = b.pos + fwd * std::max(b.speed, 150.0) * 5.0;
        const double g_here = terrain.deck_height(b.pos.x, b.pos.y);
        const double g_ahead = terrain.deck_height(ahead.x, ahead.y);
        const double agl_here = -b.pos.z - g_here;
        const double agl_ahead = -ahead.z - g_ahead;
        if (agl_here < 350.0 || agl_ahead < 250.0) {
            const Vec3 hf = norm_or(Vec3{fwd.x, fwd.y, 0.0}, Vec3{1.0, 0.0, 0.0});
            const double urgency = clampd((350.0 - std::min(agl_here, agl_ahead)) / 250.0, 0.0, 1.0);
            want = norm_or(want, fwd) * (1.0 - urgency) + (hf * 0.35 + UP_NED * 1.2) * urgency;
        }
    }

    b.fly(dt, want, want_speed);

    // --- Armas ------------------------------------------------------------
    if (pl.crashed || b.state == BanditState::EVADE || b.state == BanditState::EXTEND) {
        b.burst_t = 0.0;
        return;
    }
    // Canon: solo si la mira esta sobre el blanco con adelanto.
    const double t_bullet = range / (Bullet::MUZZLE + b.speed * 0.6);
    const Vec3 gun_aim = (pl.pos + (pv - b.vel) * t_bullet) - b.pos;
    const Vec3 gun_dir = norm_or(gun_aim, fwd);
    const double gun_err = std::acos(clampd(glm::dot(fwd, gun_dir), -1.0, 1.0));
    if (b.state == BanditState::ATTACK && range < 1250.0 && gun_err < 0.075) {
        if (b.burst_t <= 0.0 && b.burst_pause <= 0.0) b.burst_t = 0.7 + 0.8 * rnd();
    }
    b.burst_pause -= dt;
    if (b.burst_t > 0.0) {
        b.burst_t -= dt;
        if (b.burst_t <= 0.0) b.burst_pause = 2.2 + 2.0 * rnd();
        if (b.gun_cd <= 0.0 && gun_err < 0.12) {
            b.gun_cd = 60.0 / 1000.0;
            fire_gun_ai(b, gun_dir, 0.006 + 0.012 * (1.0 - b.skill), 1);
        }
    }
    // Misil: dentro de su envolvente y con la nariz cerca del blanco.
    const double rmax = 7000.0 + 4500.0 * b.skill;
    if ((b.state == BanditState::ATTACK || b.state == BanditState::INTERCEPT)
        && b.missiles > 0 && b.msl_cd <= 0.0 && range > 1800.0 && range < rmax
        && aspect < 0.55 && !pl.tel.on_ground) {
        std::size_t live = 0;
        for (const SamMissile& s : sam_missiles) if (s.from_air && s.alive) ++live;
        if (live < 3) {
            SamMissile sm;
            sm.from_air = true;
            sm.burn = 5.0;
            sm.pos = b.pos + fwd * 7.0 + Vec3{0.0, 0.0, 1.2};
            sm.vel = b.vel + fwd * 55.0;
            sm_launch_label_ = b.label;
            sam_missiles.push_back(sm);
            --b.missiles;
            b.msl_cd = 24.0 + 12.0 * rnd();
            note("MISIL ENEMIGO: " + b.label + " LANZO");
        }
    }
}

// --------------------------------------------------------------------------
void WeaponSystem::think_wingman(int idx, double dt, const Terrain& terrain,
                                 const FlightDynamics& pl) {
    Bandit& w = bandits[static_cast<std::size_t>(idx)];
    w.gun_cd -= dt;
    w.msl_cd -= dt;
    w.t_state += dt;

    const Vec3 pv = player_vel_ned(pl);
    const Vec3 pfwd = dcm_mul_T(quat_to_dcm(pl.quat), Vec3{1.0, 0.0, 0.0});
    const Vec3 phf = norm_or(Vec3{pfwd.x, pfwd.y, 0.0}, Vec3{1.0, 0.0, 0.0});
    const Vec3 pright = glm::cross(phf, UP_NED);
    const Vec3 slot = pl.pos - phf * 170.0 + pright * 190.0 + Vec3{0.0, 0.0, -25.0};

    // Blanco: el del jugador si hay, si no el hostil mas cercano.
    int tgt = -1;
    if (lock_bandit >= 0 && lock_bandit < static_cast<int>(bandits.size())
        && bandits[static_cast<std::size_t>(lock_bandit)].alive) tgt = lock_bandit;
    double best = 1e12;
    if (tgt < 0 || wing_cmd == WingCmd::COVER) {
        for (int i = 0; i < static_cast<int>(bandits.size()); ++i) {
            const Bandit& e = bandits[static_cast<std::size_t>(i)];
            if (!e.alive || e.ally) continue;
            const double d = glm::length(e.pos - (wing_cmd == WingCmd::COVER ? pl.pos : w.pos));
            if (d < best) { best = d; tgt = i; }
        }
        if (wing_cmd == WingCmd::COVER && best > 5500.0) tgt = -1;
        if (wing_cmd == WingCmd::FORMATION || wing_cmd == WingCmd::RTB) tgt = -1;
    }
    if (wing_cmd == WingCmd::ATTACK && lock_bandit >= 0) tgt = lock_bandit;

    Vec3 want = slot - w.pos;
    double want_speed = glm::length(pv) + glm::length(slot - w.pos) * 0.35;
    const Vec3 fwd = norm_or(w.vel, Vec3{1.0, 0.0, 0.0});

    if (wing_cmd == WingCmd::RTB) {
        const Vec3 home{0.0, 0.0, -650.0};
        const double dh = std::hypot(w.pos.x - home.x, w.pos.y - home.y);
        want = (dh > 2500.0) ? (home - w.pos)
                             : glm::cross(UP_NED, norm_or(Vec3{w.pos.x, w.pos.y, 0.0}, Vec3{1, 0, 0})) * 1.0
                                   + Vec3{0.0, 0.0, 0.0};
        want_speed = 230.0;
        tgt = -1;
    } else if (tgt >= 0) {
        Bandit& e = bandits[static_cast<std::size_t>(tgt)];
        const Vec3 rel = e.pos - w.pos;
        const double range = std::max(glm::length(rel), 1.0);
        const double t_go = clampd(range / 600.0, 0.0, 6.0);
        want = (e.pos + e.vel * t_go) - w.pos;
        want_speed = 320.0;
        const double asp = std::acos(clampd(glm::dot(fwd, rel / range), -1.0, 1.0));
        const Vec3 aim = norm_or(want, fwd);
        const double err = std::acos(clampd(glm::dot(fwd, aim), -1.0, 1.0));
        if (range < 1100.0 && err < 0.08 && w.gun_cd <= 0.0) {
            w.gun_cd = 0.06;
            fire_gun_ai(w, aim, 0.010, 2);
        }
        if (w.missiles > 0 && w.msl_cd <= 0.0 && range > 2500.0 && range < 9000.0
            && asp < 0.5) {
            Missile m;
            m.owner = 2;
            m.pos = w.pos + fwd * 7.0;
            m.vel = w.vel + fwd * 50.0;
            m.has_target = true;
            m.target_bandit = tgt;
            m.target = e.pos;
            missiles.push_back(m);
            --w.missiles;
            w.msl_cd = 14.0;
            note("ALA: FOX 3");
        }
    }

    // Suelo
    {
        const Vec3 ahead = w.pos + fwd * std::max(w.speed, 150.0) * 5.0;
        const double agl = std::min(-w.pos.z - terrain.deck_height(w.pos.x, w.pos.y),
                                    -ahead.z - terrain.deck_height(ahead.x, ahead.y));
        if (agl < 300.0) {
            const double u = clampd((300.0 - agl) / 220.0, 0.0, 1.0);
            want = norm_or(want, fwd) * (1.0 - u) + (norm_or(Vec3{fwd.x, fwd.y, 0.0}, fwd) * 0.35 + UP_NED * 1.2) * u;
        }
    }
    w.cruise = clampd(want_speed, 160.0, 380.0);
    w.fly(dt, want, w.cruise);
}

// --------------------------------------------------------------------------
void WeaponSystem::update_mission(double dt, const FlightDynamics* player) {
    mission_event = false;
    mission.brief_t = std::max(0.0, mission.brief_t - dt);
    if (mission.phase == MissionPhase::DEBRIEF) return;
    mission.t += dt;
    if (mission.phase == MissionPhase::ACTIVE) {
        int done = 0;
        switch (mission.kind) {
        case MissionKind::INTERCEPT: done = kills_air - mission.kills_start; break;
        case MissionKind::SEAD: done = sams_destroyed - mission.sams_start; break;
        case MissionKind::ANTI_SHIP:
        case MissionKind::CONVOY: done = ground_destroyed - mission.ground_start; break;
        }
        mission.done = std::min(done, mission.goal);
        if (mission.done >= mission.goal && !(player && player->crashed)) {
            mission.phase = MissionPhase::RTB;
            // Bonus por rapidez: mas cuanto antes se cumple.
            mission.bonus = 600 + static_cast<int>(std::max(0.0, 400.0 - mission.t * 2.0));
            score += mission.bonus;
            mission_event = true;
            note("OBJETIVO CUMPLIDO - REGRESA A BASE");
        }
    }
}

// --------------------------------------------------------------------------
void WeaponSystem::update(double dt, const Terrain& terrain, const FlightDynamics* player) {
    player_hit_by_sam = false;
    kill_event = false;
    new_blasts.clear();
    bullet_hit_player = false;
    missile_near_miss = 0;
    // `remote_hits` NO se limpia aqui: `update` corre una vez por subpaso de
    // fisica (hasta cinco por fotograma), y un impacto del primero se
    // perderia antes de que el bucle de red lo mande. Lo consume la capa de
    // red, que es quien lo vacia.
    hit_flash = std::max(0.0, hit_flash - dt * 1.4);
    const bool pl_ok = player && !player->crashed;

    // --- Bandidos y aliado ------------------------------------------------
    wing_alive = false;
    wing_index = -1;
    for (int i = 0; i < static_cast<int>(bandits.size()); ++i) {
        Bandit& b = bandits[static_cast<std::size_t>(i)];
        if (!b.alive) continue;
        if (b.ally) {
            wing_alive = true;
            wing_index = i;
            if (player) think_wingman(i, dt, terrain, *player);
        } else if (player && !b.remote) {
            think_bandit(i, dt, terrain, *player);
        }
        // Dano visible: humo cuando esta herido, fuego cuando esta a punto de caer.
        if (b.hp < 60.0) {
            b.smoke_acc += dt;
            if (b.smoke_acc > 0.04) {
                b.smoke_acc = 0.0;
                fx.smoke_puff(b.pos - norm_or(b.vel, Vec3{1, 0, 0}) * 6.0, b.vel, 3.0, false);
                if (b.hp < 30.0)
                    fx.smoke_puff(b.pos - norm_or(b.vel, Vec3{1, 0, 0}) * 5.0, b.vel, 2.5, true);
            }
        }
    }

    // --- Objetivos de misiles: seguir al blanco movil ---------------------
    for (Missile& m : missiles) {
        if (!m.alive || m.decoyed) continue;
        if (m.target_bandit >= 0 && m.target_bandit < static_cast<int>(bandits.size())) {
            const Bandit& b = bandits[static_cast<std::size_t>(m.target_bandit)];
            if (b.alive) m.target = b.pos;
            else m.has_target = false;
        } else if (m.target_ground >= 0 && m.target_ground < static_cast<int>(ground.size())) {
            const GroundTarget& g = ground[static_cast<std::size_t>(m.target_ground)];
            if (g.alive) m.target = g.pos;
            else m.has_target = false;
        }
    }

    std::vector<Vec3> efl;
    efl.reserve(enemy_flares.size());
    for (const Flare& f : enemy_flares) if (f.alive) efl.push_back(f.pos);

    for (Bullet& b : bullets) b.update(dt, terrain);
    for (Missile& m : missiles) m.update(dt, terrain, efl);
    for (Flare& f : flares) f.update(dt);
    for (Flare& f : enemy_flares) f.update(dt);
    // Humo fino tras cada bengala: es lo que la hace visible de dia.
    for (Flare& f : flares) {
        f.smoke_acc += dt;
        if (f.smoke_acc > 0.05) { f.smoke_acc = 0.0; fx.flare_burn(f.pos, f.vel); }
    }
    for (Flare& f : enemy_flares) {
        f.smoke_acc += dt;
        if (f.smoke_acc > 0.05) { f.smoke_acc = 0.0; fx.flare_burn(f.pos, f.vel); }
    }

    // --- Restos de aviones derribados ------------------------------------
    for (Wreck& w : wrecks) {
        w.t += dt;
        w.vel += Vec3{0.0, 0.0, G0} * dt;
        w.vel -= w.vel * (0.05 * dt);
        w.pos += w.vel * dt;
        w.smoke_acc += dt;
        if (w.smoke_acc > 0.035) {
            w.smoke_acc = 0.0;
            fx.smoke_puff(w.pos, w.vel * 0.3, 3.5, false);
            fx.smoke_puff(w.pos, w.vel * 0.3, 3.0, true);
        }
        if (-w.pos.z < terrain.deck_height(w.pos.x, w.pos.y) || w.t > 25.0) {
            add_blast(w.pos, 2.6, 1.15);
            w.alive = false;
        }
    }

    // --- Impactos de balas -------------------------------------------------
    const double bandit_dmg = arcade_mode ? 55.0 : 28.0;
    for (Bandit& bd : bandits) {
        if (!bd.alive) continue;
        if (bd.ally) {
            // El ala no recibe dano de fuego amigo, pero el caza si.
            continue;
        }
        for (Bullet& b : bullets) {
            if (!b.alive || b.owner == 1 || b.visual) continue;
            if (seg_dist(b.prev, b.pos, bd.pos) < 22.0) {
                b.alive = false;
                if (b.owner == 0) ++shots_hit;
                fx.impact(b.pos, norm_or(b.vel, Vec3{1, 0, 0}), FxSystem::METAL);
                if (bd.remote) {
                    // El casco del rival lo lleva su cliente: aqui solo se
                    // confirma el impacto y se manda.
                    if (b.owner == 0)
                        remote_hits.push_back(RemoteHit{bd.remote_id, bandit_dmg, b.pos});
                    continue;
                }
                bd.hp -= bandit_dmg;
                if (bd.hp <= 0.0) {
                    kill_bandit(bd, true);
                    ++kills_air;
                    score += (b.owner == 0) ? 500 : 250;
                    if (b.owner == 0) kill_event = true;
                    add_blast(bd.pos, 3.0, 1.2);
                    note("+500 " + bd.label + " DERRIBADO");
                    break;
                }
            }
        }
        if (!bd.alive) continue;
        for (Missile& m : missiles) {
            if (!m.alive || m.visual) continue;
            if (glm::length(m.pos - bd.pos) < 46.0) {
                m.alive = false;
                if (m.owner == 0) ++shots_hit;
                if (bd.remote) {
                    if (m.owner == 0)
                        remote_hits.push_back(RemoteHit{bd.remote_id, 120.0, bd.pos});
                    add_blast(bd.pos, 3.2, 1.65);
                    break;
                }
                kill_bandit(bd, true);
                ++kills_air;
                score += (m.owner == 0) ? 500 : 250;
                if (m.owner == 0) kill_event = true;
                add_blast(bd.pos, 3.2, 1.65);
                note("+500 " + bd.label + " DERRIBADO");
                break;
            }
        }
    }
    bandits.erase(std::remove_if(bandits.begin(), bandits.end(),
                                 [](const Bandit& b) {
                                     // El rival de red se queda aunque caiga:
                                     // su cliente lo resucita y hay que tener
                                     // donde ponerlo.
                                     return !b.alive && !b.remote;
                                 }),
                  bandits.end());

    // --- Balas enemigas contra el jugador ---------------------------------
    if (pl_ok) {
        for (Bullet& b : bullets) {
            if (!b.alive || b.owner != 1 || b.visual) continue;
            if (seg_dist(b.prev, b.pos, player->pos) < 7.5) {
                b.alive = false;
                bullet_hit_player = true;
                fx.impact(b.pos, norm_or(b.vel, Vec3{1, 0, 0}), FxSystem::METAL);
                hurt_player(arcade_mode ? 1.8 : 6.5, "Fuego de canon enemigo", b.prev, *player);
            }
        }
    }

    // --- Blancos de superficie ---------------------------------------------
    for (int gi = 0; gi < static_cast<int>(ground.size()); ++gi) {
        GroundTarget& g = ground[static_cast<std::size_t>(gi)];
        if (!g.alive) continue;
        // Movimiento: los buques viran al llegar a tierra; los camiones, al agua.
        const Vec3 next = g.pos + g.vel * dt;
        const bool sea = terrain.is_sea(next.x, next.y);
        if ((g.kind == GroundTarget::SHIP && !sea) || (g.kind == GroundTarget::TRUCK && sea)) {
            g.vel = -g.vel;
        } else {
            g.pos.x = next.x; g.pos.y = next.y;
        }
        if (g.kind == GroundTarget::TRUCK) {
            g.pos.z = -terrain.deck_height(g.pos.x, g.pos.y);
            g.heading = std::atan2(g.vel.y, g.vel.x);
        } else {
            g.heading = std::atan2(g.vel.y, g.vel.x);
        }
        const double r = (g.kind == GroundTarget::SHIP) ? 34.0 : 9.0;
        const Vec3 center = g.pos + Vec3{0.0, 0.0, g.kind == GroundTarget::SHIP ? -6.0 : -1.5};
        for (Bullet& b : bullets) {
            if (!b.alive || b.owner == 1 || b.visual) continue;
            if (seg_dist(b.prev, b.pos, center) < r) {
                b.alive = false;
                if (b.owner == 0) ++shots_hit;
                g.hp -= (g.kind == GroundTarget::SHIP) ? 4.0 : 14.0;
                fx.impact(b.pos, norm_or(b.vel, Vec3{1, 0, 0}), FxSystem::METAL);
            }
        }
        for (Missile& m : missiles) {
            if (!m.alive || m.visual) continue;
            if (glm::length(m.pos - center) < r + 18.0) {
                m.alive = false;
                if (m.owner == 0) ++shots_hit;
                g.hp -= 190.0;
                add_blast(center, 2.6, g.kind == GroundTarget::SHIP ? 1.5 : 1.0);
            }
        }
        if (g.hp < g.hp_max * 0.5 && g.hp > 0.0) {
            g.smoke_acc += dt;
            if (g.smoke_acc > 0.09) {
                g.smoke_acc = 0.0;
                fx.smoke_puff(center + Vec3{0.0, 0.0, -4.0}, Vec3{0.0}, 4.0, false);
                if (g.hp < g.hp_max * 0.3) fx.smoke_puff(center, Vec3{0.0}, 3.0, true);
            }
        }
        if (g.hp <= 0.0) {
            g.alive = false;
            if (g.in_mission) ++ground_destroyed;
            const int pts = (g.kind == GroundTarget::SHIP) ? 400 : 150;
            score += pts;
            kill_event = true;
            add_blast(center, 3.2, g.kind == GroundTarget::SHIP ? 2.0 : 1.3);
            note("+" + std::to_string(pts) + " " + g.label + " DESTRUIDO");
        }
    }

    // --- Impacto de balas/misiles del jugador contra baterias SAM ---------
    for (SamBattery& sb : sams) {
        if (!sb.alive) continue;
        for (Bullet& b : bullets) {
            if (b.alive && !b.visual && b.owner != 1 && seg_dist(b.prev, b.pos, sb.pos) < 28.0) {
                b.alive = false;
                if (b.owner == 0) ++shots_hit;
                sb.hp -= 10.0;
                fx.impact(b.pos, norm_or(b.vel, Vec3{1, 0, 0}), FxSystem::METAL);
                if (sb.hp <= 0.0) {
                    sb.alive = false;
                    ++sams_destroyed;
                    score += 300;
                    kill_event = true;
                    add_blast(sb.pos, 3.0, 1.35);
                    note("+300 " + sb.label + " DESTRUIDO");
                    break;
                }
            }
        }
        if (!sb.alive) continue;
        for (Missile& m : missiles) {
            if (m.alive && !m.visual && glm::length(m.pos - sb.pos) < 52.0) {
                m.alive = false;
                if (m.owner == 0) ++shots_hit;
                sb.alive = false;
                ++sams_destroyed;
                score += 300;
                kill_event = true;
                add_blast(sb.pos, 3.2, 1.6);
                note("+300 " + sb.label + " DESTRUIDO");
                break;
            }
        }
    }

    // --- Radar y disparo de baterias SAM activas --------------------------
    rwr_tracking = false;
    threats.clear();
    auto bearing_of = [&](const Vec3& from) {
        const Vec3 local = dcm_mul(quat_to_dcm(player->quat), from - player->pos);
        return std::atan2(local.y, local.x);   // + a la derecha del morro
    };
    if (pl_ok && !player->tel.on_ground) {
        std::vector<Vec3> fpos;
        fpos.reserve(flares.size());
        for (const Flare& f : flares) if (f.alive) fpos.push_back(f.pos);
        const double decoy_p = arcade_mode ? 0.85 : 0.6;

        for (SamBattery& sb : sams) {
            if (!sb.alive) continue;
            sb.radar_angle += dt * 1.9;
            sb.cooldown = std::max(0.0, sb.cooldown - dt);
            const Vec3 rel = player->pos - sb.pos;
            const double dist = glm::length(rel);
            const bool in_range = (dist > 350.0 && dist < 11500.0 && player->tel.agl > 60.0);
            sb.tracking = in_range;
            if (in_range) {
                rwr_tracking = true;
                threats.push_back(Threat{bearing_of(sb.pos), dist, false});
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
        // Cazas que te estan apuntando con su radar.
        for (const Bandit& b : bandits) {
            if (!b.alive || b.ally) continue;
            if (b.state == BanditState::ATTACK || b.state == BanditState::INTERCEPT) {
                const double d = glm::length(b.pos - player->pos);
                if (d < 22000.0) {
                    rwr_tracking = true;
                    threats.push_back(Threat{bearing_of(b.pos), d, false});
                }
            }
        }

        for (SamMissile& sm : sam_missiles) {
            sm.update(dt, terrain, player->pos, fpos, decoy_p);
            const double dpl = glm::length(sm.pos - player->pos);
            if (!sm.decoyed) {
                // Pasada cercana: el silbido del misil se oye justo al cruzar.
                if (sm.last_d < 260.0 && dpl > sm.last_d && !sm.passed) {
                    sm.passed = true;
                    ++missile_near_miss;
                }
                threats.push_back(Threat{bearing_of(sm.pos), dpl, true});
            }
            sm.last_d = dpl;
            if (!sm.decoyed && dpl < 22.0) {
                sm.alive = false;
                if (sm.from_air)
                    hurt_player(arcade_mode ? 30.0 : 85.0, "Derribado por misil aire-aire enemigo", sm.pos, *player);
                else
                    hurt_player(arcade_mode ? 35.0 : 100.0, "Impacto de misil antiaereo SAM", sm.pos, *player);
                player_hit_by_sam = true;
                add_blast(sm.pos, 2.4, 1.1);
            }
        }
    } else {
        for (SamBattery& sb : sams) { sb.tracking = false; sb.radar_angle += dt * 1.5; }
        for (SamMissile& sm : sam_missiles) sm.alive = false;
    }

    // Misiles que se apagan sin acertar: explosion donde murieron, salvo que
    // lo hayan hecho por tiempo agotado (se pierden en el aire sin ruido).
    for (const SamMissile& sm : sam_missiles)
        if (!sm.alive && sm.t < SamMissile::LIFE && !(pl_ok && glm::length(sm.pos - player->pos) < 22.0))
            add_blast(sm.pos, 2.0, 0.85);
    for (const Missile& m : missiles)
        if (!m.alive && m.t < Missile::LIFE) {
            // El misil que ya exploto contra un blanco lo registro arriba.
            bool near_target = false;
            for (const Bandit& b : bandits) if (b.alive && glm::length(b.pos - m.pos) < 60.0) near_target = true;
            if (!near_target) add_blast(m.pos, 2.4, 1.0);
        }
    for (const Bullet& b : bullets) {
        if (!b.alive && b.t < Bullet::LIFE && b.end_surface != 0) {
            fx.impact(b.pos, norm_or(b.vel, Vec3{1, 0, 0}),
                      b.end_surface == 2 ? FxSystem::WATER : FxSystem::GROUND);
        }
    }

    for (Blast& x : blasts) x.update(dt);
    fx.update(dt);
    auto dead = [](auto& v) {
        using T = typename std::decay<decltype(v)>::type::value_type;
        v.erase(std::remove_if(v.begin(), v.end(), [](const T& e) { return !e.alive; }), v.end());
    };
    dead(bullets);
    dead(missiles);
    dead(sam_missiles);
    dead(flares);
    dead(enemy_flares);
    dead(blasts);
    dead(wrecks);
    rwr_launch = false;
    for (const SamMissile& sm : sam_missiles)
        if (!sm.decoyed) { rwr_launch = true; break; }

    // Proximidad del misil entrante mas cercano para el chillido de Doppler.
    missile_prox = 0.0;
    if (pl_ok)
        for (const SamMissile& sm : sam_missiles)
            if (!sm.decoyed)
                missile_prox = std::max(missile_prox,
                                        clampd(1.0 - glm::length(sm.pos - player->pos) / 3500.0, 0.0, 1.0));

    update_mission(dt, player);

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
    enemy_flares.clear();
    blasts.clear();
    hull = 100.0;
    note(arcade_mode ? "ARMAMENTO ARCADE REPUESTO" : "ARMAMENTO REPUESTO");
}

}  // namespace su57
