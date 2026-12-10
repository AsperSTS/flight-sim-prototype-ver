#pragma once
// Sistema de armas del videojuego: canon de 30 mm y misiles R-77.
//
// Modelo de juguete con fines didacticos. Las cifras son estimaciones
// publicas y simplificaciones burdas: sirven para que el combate respete la
// fisica del resto del simulador, no para describir nada real.
//
// Los proyectiles son objetos fisicos de pleno derecho, no efectos visuales:
// tienen masa, sufren gravedad y resistencia, y se integran con el MISMO paso
// que el avion. Una trazadora que se dibuja donde no esta no ensena nada; una
// que sigue una parabola real deja ver por que disparar a un blanco en
// movimiento exige adelantar el punto de mira.
//
//   CANON  GSh-30-1, 30 mm, 1 500 disparos/minuto, 900 m/s en boca.
//   MISIL  R-77, acelera hasta Mach 3 y luego planea; guiado proporcional.

#include <string>
#include <vector>

#include "combat/fx.hpp"
#include "core/vecmath.hpp"
#include "core/world.hpp"

namespace su57 {

class FlightDynamics;

// Un blanco o referencia del escenario. Es el punto de enganche para la IA
// de combate que vendra despues: hoy la lista es fija, manana la generara
// otro modulo, y ni las armas ni el HUD tendran que cambiar.
struct Contact {
    double north, east, altitude;
    enum Kind { WAYPOINT, GROUND, NEUTRAL, HOSTILE, AIRFIELD, CARRIER } kind;
    std::string label;

    Vec3 pos_ned() const { return Vec3{north, east, -altitude}; }
};

std::vector<Contact> world_contacts(const Terrain& terrain);

// --------------------------------------------------------------------------
// Proyectil de 30 mm. Balistica real y barata: gravedad mas resistencia
// cuadratica. El coeficiente balistico se expresa como masa/(Cd*A), que es
// como se tabula de verdad, y evita inventar un area frontal.
struct Bullet {
    static constexpr double MUZZLE = 900.0;    // velocidad en boca [m/s]
    static constexpr double MASS = 0.39;       // proyectil de 30 mm [kg]
    static constexpr double CD_A = 0.00042;    // Cd * area frontal [m^2]
    static constexpr double LIFE = 4.0;        // segundos antes de descartar

    Vec3 pos{0.0}, vel{0.0}, prev{0.0};
    double t = 0.0;
    bool alive = true;
    // 0 jugador, 1 enemigo, 2 punto de ala aliado. Define el color de la
    // trazadora y a quien puede herir.
    int owner = 0;
    // Como murio: 0 por tiempo, 1 contra el suelo, 2 contra el mar.
    int end_surface = 0;
    // Trazadora de un rival en red: se dibuja pero no colisiona aqui. El
    // impacto lo decide el cliente que disparo y llega como evento.
    bool visual = false;

    void update(double dt, const Terrain& terrain);
};

// --------------------------------------------------------------------------
// R-77 simplificado. Tres fases, como un misil real:
//   1. EYECCION  cae libre ~0.25 s para separarse del avion.
//   2. IMPULSO   motor cohete 6 s, hasta unos 675 m/s (~Mach 2,2).
//   3. PLANEO    sin motor, decelerando, hasta agotar la energia.
//
// El guiado es NAVEGACION PROPORCIONAL, que es lo que se usa de verdad: en
// vez de apuntar al blanco, se gira a una velocidad proporcional al giro de
// la LINEA DE VISION. Perseguir el blanco directamente hace que el misil
// llegue siempre por detras y gaste el doble de energia; la navegacion
// proporcional lo lleva al punto de encuentro.
struct Missile {
    struct TrailPt {
        Vec3 pos{0.0};
        double birth_t = 0.0;
    };

    static constexpr double THRUST = 18500.0;       // empuje del cohete [N]
    static constexpr double MASS0 = 175.0;          // masa inicial [kg]
    static constexpr double IGNITE_DELAY = 0.14;    // separacion limpia antes de encender [s]
    static constexpr double BURN = 6.0;             // duracion del impulso [s]
    static constexpr double BURN_RATE = 3.5;        // gasto de propulsante [kg/s]
    static constexpr double N_GAIN = 3.6;           // constante de navegacion
    static constexpr double CD_A = 0.010;
    static constexpr double LIFE = 60.0;
    static constexpr double MAX_G = 40.0;           // limite estructural del misil

    Vec3 pos{0.0}, vel{0.0};
    double mass = MASS0;
    double t = 0.0;
    bool alive = true;
    bool has_target = false;
    bool arcade = false;
    int target_bandit = -1;     // indice de bandido movil si fue enganchado
    int target_ground = -1;     // indice de blanco de superficie
    Vec3 target{0.0};
    std::vector<TrailPt> trail;

    Vec3 los{0.0};
    bool has_los = false;
    bool decoyed = false;
    Vec3 decoy_pos{0.0};
    double decoy_check = 0.0;
    int owner = 0;      // 0 jugador, 2 punto de ala aliado
    // Misil del rival en red: vuela y se ve, pero no hace dano local. El
    // impacto real se anuncia con un evento HIT.
    bool visual = false;
    // Ya anunciado por la red. Se manda una sola vez, al lanzarlo.
    bool net_sent = false;

    void update(double dt, const Terrain& terrain,
                const std::vector<Vec3>& enemy_flares);
};

// --------------------------------------------------------------------------
// Bola de fuego. No es fisica: es la vida y muerte de una explosion, que es
// lo que hay que dibujar.
//
// Tres cosas ocurren a la vez y a ritmos distintos, y por eso una explosion
// se reconoce aunque sea de mentira:
//   1. La bola CRECE deprisa al principio y luego se frena, porque el frente
//      de presion pierde fuerza contra el aire quieto.
//   2. El color se ENFRIA de blanco a naranja a rojo y a humo, siguiendo la
//      misma escala que un metal al rojo.
//   3. El humo SUBE y se expande mientras la bola ya se apago.
struct Blast {
    Vec3 pos{0.0};
    double t = 0.0;
    double life = 2.4;
    double power = 1.0;      // 1 = misil, ~0.15 = impacto de canon
    bool alive = true;

    void update(double dt) {
        t += dt;
        if (t >= life) alive = false;
    }
    // Radio en metros. Raiz cubica del tiempo: el frente se frena solo.
    double radius() const {
        return 26.0 * power * std::pow(clampd(t / 0.42, 0.0, 1.0), 0.34);
    }
    double fade() const { return clampd(1.0 - t / life, 0.0, 1.0); }
};

// Estados del piloto enemigo. Los cuatro primeros son ofensivos; EVADE y
// SCISSORS responden a un misil o a un tirador en la cola; EXTEND es salir
// de la pelea para recuperar energia antes de volver a entrar.
enum class BanditState { PATROL, INTERCEPT, ATTACK, HIGH_YOYO, SCISSORS, EVADE, EXTEND, RTB };
enum class EvadeKind { NOTCH, SPLIT_S, JINK };

inline const char* bandit_state_tag(BanditState s) {
    switch (s) {
    case BanditState::PATROL:    return "PATRULLA";
    case BanditState::INTERCEPT: return "INTERCEPTA";
    case BanditState::ATTACK:    return "ATACA";
    case BanditState::HIGH_YOYO: return "YO-YO";
    case BanditState::SCISSORS:  return "TIJERAS";
    case BanditState::EVADE:     return "EVADE";
    case BanditState::EXTEND:    return "EXTIENDE";
    case BanditState::RTB:       return "RTB";
    }
    return "";
}

// Caza controlado por IA. Vuela con un modelo cinematico con limite de G,
// perdida de energia en viraje y alabeo derivado de la aceleracion lateral:
// no es el 6-DOF del jugador (ver `Fighter` en ai.hpp), pero no puede girar
// mas fuerte de lo que el limite de G permite ni mantener velocidad en un
// viraje apretado.
struct Bandit {
    Vec3 pos{0.0}, vel{0.0};
    double heading = 0.0, pitch = 0.0, bank = 0.0;
    double speed = 225.0;
    double cruise = 225.0;
    double g_limit = 8.5;
    double orbit_cx = 0.0, orbit_cy = 0.0, orbit_alt = 3000.0, orbit_r = 2800.0;
    double phase = 0.0;
    double hp = 100.0;
    bool alive = true;
    bool ally = false;               // punto de ala del jugador
    std::string label;
    std::vector<Vec3> trail;

    BanditState state = BanditState::PATROL;
    EvadeKind evade_kind = EvadeKind::NOTCH;
    double t_state = 0.0;
    double skill = 0.6;
    double gun_cd = 0.0, burst_t = 0.0, burst_pause = 0.0;
    double msl_cd = 6.0;
    double flare_cd = 0.0;
    int flare_pulses = 0;
    int missiles = 2;
    int flares = 14;
    double smoke_acc = 0.0;
    double evade_side = 1.0;
    double threat_dist = 1e9;        // distancia al misil mas peligroso
    double clear_t = 0.0;
    double bank_target = 0.0;
    double g_now = 1.0;
    bool wants_flare = false;        // la IA lo pide; weapons los lanza

    // Piloto humano del otro equipo. No lo pilota la IA: su posicion y su
    // actitud llegan por la red, y el dano se anuncia con eventos.
    bool remote = false;
    int remote_id = 0;

    // Multijugador cooperativo / por equipos. `net_id` (>=100) identifica al
    // bot entre las dos maquinas: lo asigna el anfitrion, que es quien lo
    // simula. `team` 0 = hostil al anfitrion, 1 = hostil al invitado.
    // `friendly` es la vista LOCAL (no se manda tal cual): un bot del equipo
    // 1 es aliado para el anfitrion y enemigo para el invitado.
    int net_id = 0;
    int team = 0;
    bool friendly = false;
    bool firing_now = false;         // cañon en rafaga: el rival dibuja trazadoras
    // Extrapolacion en el cliente entre paquetes del anfitrion.
    Vec3 net_pos{0.0};

    // Gira la velocidad hacia `want` con el limite de G y devuelve la
    // aceleracion usada [G]. Gestiona energia y alabeo.
    void fly(double dt, const Vec3& want, double want_speed);
};

// Blanco de superficie: barco o camion de convoy.
struct GroundTarget {
    enum Kind { SHIP, TRUCK, RADAR } kind = TRUCK;
    Vec3 pos{0.0}, vel{0.0};
    double heading = 0.0;
    double hp = 60.0, hp_max = 60.0;
    bool alive = true;
    bool in_mission = true;
    std::string label;
    double smoke_acc = 0.0;
    double wake_t = 0.0;
};

// Restos ardiendo de un caza derribado: caen balisticos dejando humo y
// explotan al tocar el suelo o el mar.
struct Wreck {
    Vec3 pos{0.0}, vel{0.0};
    double t = 0.0;
    double spin = 0.0;
    double smoke_acc = 0.0;
    bool alive = true;
};

// Bateria antiaerea SAM (lanzador + radar rotatorio + misiles tierra-aire).
struct SamBattery {
    Vec3 pos{0.0};           // NED [m]
    std::string label;
    bool alive = true;
    bool tracking = false;
    double radar_angle = 0.0;
    double lock_t = 0.0;
    double cooldown = 5.0;
    double hp = 30.0;
    // Quien puede ser blanco de la bateria: bit 0 el anfitrion, bit 1 el
    // invitado. Cooperativo = 3; por equipos, cada sitio defiende a un lado.
    int targets = 1;
    bool tracking_peer = false;  // el radar sigue al otro piloto, no al local
    bool friendly = false;       // defiende a MI bando (vista local, por equipos)
};

struct SamMissile {
    static constexpr double THRUST = 14500.0;
    static constexpr double MASS0 = 160.0;
    static constexpr double BURN = 7.0;
    static constexpr double CD_A = 0.011;
    static constexpr double LIFE = 24.0;
    static constexpr double MAX_G = 22.0;

    Vec3 pos{0.0}, vel{0.0};
    double mass = MASS0;
    double t = 0.0;
    bool alive = true;
    bool decoyed = false;
    Vec3 decoy_pos{0.0};
    Vec3 los{0.0};
    bool has_los = false;
    bool from_air = false;      // lanzado por un caza, no por una bateria
    bool at_peer = false;       // persigue al otro piloto humano, no al local
    bool visual = false;        // copia replicada en el cliente: solo se dibuja
    double decoy_check = 0.0;
    double burn = BURN;
    double last_d = 1e9;
    bool passed = false;
    std::vector<Missile::TrailPt> trail;

    void update(double dt, const Terrain& terrain, const Vec3& player_pos,
                const std::vector<Vec3>& flare_positions, double decoy_p);
    // Copia replicada: avanza con su velocidad y deja estela, sin guiado.
    void step_visual(double dt);
};

struct Flare {
    Vec3 pos{0.0}, vel{0.0};
    double t = 0.0;
    static constexpr double LIFE = 3.6;
    bool alive = true;
    double smoke_acc = 0.0;
    bool net_sent = false;      // ya anunciada al otro piloto
    void update(double dt);
};

// --------------------------------------------------------------------------
// Misiones. Cada una pide algo distinto del armamento: la interceptacion
// premia el combate aereo; SEAD, evadir y destruir SAM; el ataque naval y
// el convoy, el uso de misiles contra blancos de superficie. Al cumplir el
// objetivo hay que VOLVER a pista: el rearme y el parte solo ocurren alli.
enum class MissionKind { INTERCEPT, CANYON_RUN, SEAD, AIRFIELD_CAPTURE, ANTI_SHIP, CONVOY };
enum class MissionPhase { ACTIVE, RTB, DEBRIEF };
enum class WingCmd { FORMATION, ATTACK, COVER, RTB };

struct Mission {
    int number = 1;
    MissionKind kind = MissionKind::INTERCEPT;
    MissionPhase phase = MissionPhase::ACTIVE;
    std::string name, brief;
    int goal = 0, done = 0;
    double t = 0.0;                 // tiempo de mision
    double brief_t = 0.0;           // cuenta atras del cartel de inicio
    int score_start = 0;
    int bonus = 0;
    int kills_start = 0;
    int sams_start = 0;
    int ground_start = 0;
    bool has_objective = false;     // punto tactico en el mapa (canon, base a capturar)
    Vec3 objective_pos{0.0};
    std::string objective_name;
};

// --------------------------------------------------------------------------
class WeaponSystem {
public:
    static constexpr double GUN_RPM = 1500.0;   // GSh-30-1
    static constexpr int GUN_ROUNDS = 150;      // dotacion real del Su-57
    static constexpr int MISSILE_COUNT = 4;     // R-77 en bahia principal
    static constexpr int GUN_ROUNDS_ARCADE = 800;
    static constexpr int MISSILE_COUNT_ARCADE = 80;
    static constexpr int FLARE_COUNT = 30;
    static constexpr int FLARE_COUNT_ARCADE = 90;

    bool arcade_mode = false;
    int ai_difficulty = 1;               // 0 cadete, 1 piloto, 2 veterano, 3 as
    void set_ai_difficulty(int d);
    static const char* ai_difficulty_name(int d);

    // Registro tactico de radio y combate (ultimos sucesos en pantalla)
    struct FeedEntry {
        enum Kind : unsigned char { INFO, KILL, WARN, RADIO };
        Kind kind = INFO;
        std::string text;
        double age = 0.0;
    };
    std::vector<FeedEntry> feed;
    void push_feed(FeedEntry::Kind kind, const std::string& text);

    // Retroalimentacion inmediata de impacto y baja en el HUD
    double hit_marker_t = 0.0;           // 0..1 destello en X sobre la mira
    bool hit_marker_kill = false;        // true = baja o impacto de misil
    std::string kill_banner;             // cartel central breve al derribar
    double kill_banner_t = 0.0;
    int kill_streak = 0;
    double kill_streak_t = 0.0;
    double player_hit_heavy = 0.0;       // magnitud del ultimo golpe recibido
    Vec3 player_hit_from{0.0};           // origen del ultimo golpe (para impulso 6DOF)
    std::vector<Bullet> bullets;
    std::vector<Missile> missiles;
    std::vector<Blast> blasts;
    std::vector<SamBattery> sams;
    std::vector<SamMissile> sam_missiles;
    std::vector<Bandit> bandits;
    std::vector<Flare> flares;
    int rounds = GUN_ROUNDS;
    int missiles_left = MISSILE_COUNT;
    int flares_left = FLARE_COUNT;
    bool firing = false;
    bool rwr_tracking = false;
    bool rwr_launch = false;
    bool player_hit_by_sam = false;
    bool kill_event = false;
    int sams_destroyed = 0;
    int kills_air = 0;
    int score = 0;
    int wave = 1;
    double wave_respawn_t = 0.0;

    // --- Estado ampliado del combate -------------------------------------
    std::vector<Flare> enemy_flares;
    // Bengalas del otro piloto humano: engañan a los misiles que le persiguen.
    std::vector<Flare> peer_flares;
    std::vector<GroundTarget> ground;
    std::vector<Wreck> wrecks;
    std::vector<Blast> new_blasts;       // explosiones de este paso (para el sonido)
    FxSystem fx;
    Mission mission;
    WingCmd wing_cmd = WingCmd::COVER;
    bool wing_alive = false;
    int wing_index = -1;
    int ground_destroyed = 0;
    int hits_taken = 0;
    int shots_fired = 0;
    int shots_hit = 0;
    int flares_used = 0;
    double hull = 100.0;                 // integridad del avion del jugador
    double pending_damage = 0.0;         // lo consume el simulador cada paso
    std::string damage_cause;            // ultima causa de dano para la pantalla de muerte
    double hit_flash = 0.0;              // 0..1 parpadeo rojo al ser golpeado
    double hit_dir_x = 0.0, hit_dir_y = 0.0;   // direccion del impacto en el HUD
    bool mission_event = false;          // se cumplio/cambio de fase este paso
    bool radio_beep_event = false;       // nuevo aviso tactico de radio (sonido)
    bool bullet_hit_player = false;      // evento para el sonido (golpe en cabina)
    int missile_near_miss = 0;           // eventos de pasada de misil (sonido)
    double missile_prox = 0.0;           // 0..1 cercania del misil enemigo mas cercano
    struct Threat { double bearing; double range; bool missile; };
    std::vector<Threat> threats;         // para el RWR direccional

    // Impactos confirmados sobre el rival de red en este paso. El simulador
    // los convierte en eventos UDP; aqui no se resta casco porque el casco
    // que manda es el del otro cliente.
    struct RemoteHit { int remote_id; double damage; Vec3 pos; };
    std::vector<RemoteHit> remote_hits;

    // --- Modos de red con bots --------------------------------------------
    // El anfitrion simula bots y defensas contra DOS pilotos: el suyo y el
    // del invitado (`peer`, un FlightDynamics rellenado desde la red). El
    // invitado no simula nada de eso (`passive`): recibe copias.
    const FlightDynamics* peer = nullptr;
    int peer_bullet_owner = 1;       // propietario de las balas que hieren al invitado
    bool passive = false;
    // Daño de un bot confirmado por el piloto que le disparo. Devuelve true
    // si lo derribo.
    bool damage_bot(int net_id, double amount, bool by_peer);
    // Añade un escuadron sin tocar los bots que ya existen.
    void spawn_squad(int wave_num, const Vec3& center_ned, int team, bool friendly);
    int living_hostiles(int team) const;
    // Bateria destruida por el invitado (el anfitrion lleva el marcador).
    void kill_sam(int idx, bool by_peer);

    void start_mission(int number, const Vec3& player_pos, const Terrain& terrain);
    void command_wingman(WingCmd c);
    void add_player_blast(const Vec3& p) { add_blast(p, 3.2, 1.7); }
    // Los restos de un combate anterior no deben pasar al siguiente.
    void reset_combat(const Terrain& terrain);

    std::string last_event;
    double event_t = 0.0;

    // Blanco enganchado por el radar, si lo hay. Lo calcula `track`.
    bool locked = false;
    int lock_bandit = -1;
    int lock_ground = -1;
    Vec3 lock_pos{0.0};
    Vec3 lock_vel{0.0};
    std::string lock_label;
    double lock_range = 0.0;

    // Objetivo enemigo mas cercano (para flecha direccional en el HUD)
    bool has_nearest_hostile = false;
    Vec3 nearest_hostile_pos{0.0};
    std::string nearest_hostile_label;
    double nearest_hostile_dist = 0.0;

    void init_sams(const Terrain& terrain);
    void spawn_wave(int wave_num, const Vec3& center_ned);
    // Gatillo del canon. `held` = tecla de disparo mantenida.
    void trigger(bool held, const FlightDynamics& dyn, double dt);
    void launch_missile(const FlightDynamics& dyn);
    void deploy_flares(const FlightDynamics& dyn);
    // Busca el blanco mas cercano al eje de la mira, dentro de 30 grados (60 en Arcade).
    void track(const FlightDynamics& dyn, const std::vector<Contact>& contacts);
    void update(double dt, const Terrain& terrain, const FlightDynamics* player = nullptr);
    void reload();
    // Dano recibido del rival por la red. Va por el mismo camino que el de
    // las armas locales para que el HUD, la sacudida y la pantalla de muerte
    // se comporten igual.
    void apply_remote_hit(double amount, const Vec3& from, const FlightDynamics& p);

private:
    void add_blast(const Vec3& p, double life, double power);
    void think_bandit(int idx, double dt, const Terrain& terrain,
                      const FlightDynamics& player);
    void think_wingman(int idx, double dt, const Terrain& terrain,
                       const FlightDynamics& player);
    void fire_gun_ai(Bandit& b, const Vec3& aim, double spread, int owner);
    void kill_bandit(Bandit& b, bool by_player);
    void update_mission(double dt, const FlightDynamics* player);
    void spawn_ground(int count, GroundTarget::Kind kind, const Terrain& terrain,
                      const Vec3& around);
    void hurt_player(double amount, const char* cause, const Vec3& from,
                     const FlightDynamics& player);
    std::string sm_launch_label_;
    double cooldown_ = 0.0;
    double arcade_reload_t_ = 0.0;
    double radio_cd_ = 4.0;
    bool hull_warn50_ = false;
    bool hull_warn25_ = false;
    void note(const std::string& text,
              FeedEntry::Kind k = FeedEntry::INFO) {
        last_event = text;
        event_t = 1.8;
        push_feed(k, text);
    }
    void register_kill_feedback(const std::string& target_label, int pts);
};

}  // namespace su57
