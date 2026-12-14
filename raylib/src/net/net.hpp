#pragma once
// Red del multijugador 1 contra 1 por UDP.
//
// No hay servidor dedicado ni autoridad central. Cada piloto simula SU avion
// con la fisica de siempre y manda su estado 30 veces por segundo; el otro lo
// dibuja interpolado. El dano lo decide quien dispara (su bala o su misil
// tocaron de verdad) y viaja como evento; el que lo recibe solo resta casco.
// Es el modelo mas simple que sigue siendo coherente: nadie ve una posicion
// que el otro no tenga, y no hay que reescribir la fisica para que sea
// determinista entre dos maquinas.
//
// El protocolo es binario y de tamano fijo. Todo va en little-endian: las dos
// plataformas que importan (x86_64 y arm64) lo son.
//
// Puertos: el host abre uno (45871 por defecto) y el cliente se conecta a su
// IP. En una red local no hace falta tocar el router.

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "core/vecmath.hpp"

namespace su57 {

enum class NetRole { OFFLINE, HOST, CLIENT };

// Modos de la sala. El anfitrion lo elige y el invitado lo recibe al conectar.
//   DUEL    1 contra 1, sin IA.
//   COOP    los dos pilotos son aliados contra bots y defensas aereas.
//   VERSUS  los dos pilotos son enemigos; cada bando trae sus bots y SAM.
enum class NetMode : std::uint8_t { DUEL = 0, COOP = 1, VERSUS = 2 };
inline const char* net_mode_name(NetMode m) {
    switch (m) {
    case NetMode::COOP: return "COOPERATIVO";
    case NetMode::VERSUS: return "ENEMIGOS";
    default: return "DUELO";
    }
}
inline const char* net_mode_desc(NetMode m) {
    switch (m) {
    case NetMode::COOP: return "Aliados contra bots y defensas aereas.";
    case NetMode::VERSUS: return "Pilotos enemigos; cada bando con sus bots y SAM.";
    default: return "1 contra 1, sin IA.";
    }
}

// Estado de un avion en un instante. Es lo unico que cruza la red: posicion,
// actitud, velocidad, gas, casco y cuatro banderas.
struct NetSnapshot {
    Vec3 pos{0.0};        // NED [m]
    Quat quat{};          // actitud
    Vec3 vel{0.0};        // NED [m/s]
    float throttle = 0.0f;
    float hull = 100.0f;
    bool alive = true;
    bool afterburner = false;
    bool firing = false;
    bool gear = false;
};

// Suceso puntual. Se manda tres veces porque UDP pierde, y el receptor
// descarta los repetidos por `id`.
struct NetEvent {
    // HIT: daño al piloto que lo recibe. BOT_HIT: daño a un bot del anfitrion
    // (`target` = net_id). FLARE: bengala del invitado, para que el anfitrion
    // desvie los misiles que le persiguen. START: el anfitrion despega.
    enum Kind : std::uint8_t { MISSILE = 1, HIT = 2, BYE = 3, FLARE = 4,
                               BOT_HIT = 5, START = 6 };
    Kind kind = HIT;
    std::uint16_t target = 0;
    std::uint32_t id = 0;
    Vec3 pos{0.0};
    Vec3 vel{0.0};
    double amount = 0.0;
};

// Sesion anunciada en la red local. El cliente la descubre sin escribir la
// IP: se manda un sondeo por broadcast al puerto de juego y cada anfitrion
// contesta con su nombre y su estado.
struct DiscoveredSession {
    NetMode mode = NetMode::DUEL;
    std::string name;
    std::string address;          // IP de quien contesta
    std::uint16_t port = 0;
    bool in_game = false;
    int players = 1;              // pilotos dentro (el anfitrion cuenta)
    int max_players = 2;
    double seen = 0.0;            // reloj local del ultimo anuncio
};

// Bots y defensas del anfitrion, tal como los ve el invitado. Se manda a
// ~15 Hz; el invitado extrapola con la velocidad entre paquetes.
struct NetBot {
    std::uint16_t id = 0;
    std::uint8_t hp = 100;
    bool alive = true;
    bool firing = false;
    std::uint8_t team = 0;        // 0 hostil al anfitrion, 1 hostil al invitado
    std::uint8_t arch = 0;        // arquetipo (0..3): solo para el nombre
    Vec3 pos{0.0}, vel{0.0};
    float bank = 0.0f;
};
struct NetMissile {
    Vec3 pos{0.0}, vel{0.0};
    bool at_peer = false;         // persigue al invitado
    bool from_air = false;
    bool decoyed = false;
};
struct NetBotsFrame {
    static constexpr int MAX_BOTS = 16;
    static constexpr int MAX_MISSILES = 8;
    std::uint8_t sam_alive = 0;   // un bit por bateria
    std::uint8_t sam_track = 0;
    std::int32_t score = 0;
    std::int16_t kills = 0;
    std::int16_t wave = 1;
    std::vector<NetBot> bots;
    std::vector<NetMissile> missiles;
};

class NetSession {
public:
    NetSession();
    ~NetSession();

    // El socket no se copia: dos objetos con el mismo descriptor se pelean
    // por los paquetes y uno de los dos cierra el del otro.
    NetSession(const NetSession&) = delete;
    NetSession& operator=(const NetSession&) = delete;

    // Host: abre el puerto y espera. Cliente: apunta a la IP del host.
    bool host(std::uint16_t port);
    bool join(const std::string& ip, std::uint16_t port);
    void close();

    // Sondea la red local en `port` (broadcast + loopback). No cambia el rol
    // ni conecta a nadie: solo llena la lista de sesiones descubiertas. El
    // socket queda abierto para seguir recibiendo anuncios mientras el lobby
    // este en pantalla, y se cierra con close().
    void scan(std::uint16_t port, bool include_local = true);
    const std::vector<DiscoveredSession>& sessions() const { return sessions_; }
    // Sesiones vistas en los ultimos `max_age` segundos.
    std::vector<DiscoveredSession> fresh_sessions(double max_age = 4.0) const;

    void set_name(const std::string& n) { name_ = n; }
    // Modo de la sala. Lo fija el anfitrion; el invitado lo aprende del
    // saludo de bienvenida y de los anuncios.
    void set_mode(NetMode m) { mode_ = m; }
    NetMode mode() const { return mode_; }
    // Semilla y preajuste de mundo: el anfitrion los manda en el saludo para
    // que ambos pilotos vuelen exactamente sobre el mismo continente.
    void set_world(std::uint32_t seed, int preset) {
        world_seed_ = seed;
        world_preset_ = preset;
    }
    std::uint32_t world_seed() const { return world_seed_; }
    int world_preset() const { return world_preset_; }
    // Bots del anfitrion: se manda a ~15 Hz (la propia sesion limita la
    // frecuencia) y el invitado lo recoge con `take_bots`.
    void send_bots(const NetBotsFrame& f);
    bool take_bots(NetBotsFrame& out);
    // Marca la sesion como "ya en vuelo" para que los demas la vean ocupada
    // al escanear. La red no sabe si hay partida; lo dice el simulador.
    void set_in_game(bool v) { in_game_ = v; }
    bool in_game() const { return in_game_; }


    // Version del protocolo del ultimo paquete ajeno (mismo juego, otra
    // compilacion) visto en los ultimos segundos; 0 si no hay. Sin esto, un
    // Mac y un Windows con builds distintas simplemente "no se encuentran" y
    // nadie sabe por que.
    int foreign_version() const;
    static int protocol_version();

    NetRole role() const { return role_; }
    bool is_host() const { return role_ == NetRole::HOST; }
    bool active() const;
    bool connected() const { return connected_; }
    bool just_connected() const { return just_connected_; }
    bool just_disconnected() const { return just_disconnected_; }
    int player_id() const { return player_id_; }
    std::uint16_t port() const { return port_; }

    std::string local_address() const;
    std::string peer_address() const;
    const std::string& status() const { return status_; }
    std::string remote_name() const { return remote_name_; }
    double seconds_since_packet() const;
    // Ida y vuelta medido con los paquetes de latido. -1 hasta el primero.
    double ping_ms() const { return ping_ms_; }

    // Atiende lo que haya llegado. Devuelve true si hay estado nuevo del
    // rival (para no interpolar dos veces lo mismo).
    bool poll();
    void send_state(const NetSnapshot& s);
    void send_event(const NetEvent& e);
    void send_bye();

    bool remote_ready() const { return !remote_.empty(); }
    // Estado del rival interpolado `interpolation` segundos en el pasado.
    // 120 ms tapa el hueco entre paquetes de 30 Hz sin que se note el retraso.
    NetSnapshot remote_state(double interpolation = 0.12) const;

    // Eventos recibidos en el ultimo `poll`.
    const std::vector<NetEvent>& events() const { return events_; }

private:
    struct Timed {
        NetSnapshot s;
        double rx = 0.0;    // reloj local al recibirlo
    };

    bool open_socket();
    void send_raw(const void* data, int len);
    void send_to(std::uint32_t addr_be, std::uint16_t port_be,
                 const void* data, int len);
    void send_hello();
    void send_welcome();
    void push_remote(const NetSnapshot& s);
    bool is_peer(std::uint32_t addr_be, std::uint16_t port_be) const;

    std::uintptr_t sock_ = ~static_cast<std::uintptr_t>(0);
    NetRole role_ = NetRole::OFFLINE;
    std::uint16_t port_ = 0;
    std::uint32_t peer_addr_ = 0;      // ya en orden de red
    std::uint16_t peer_port_ = 0;
    bool has_peer_ = false;
    bool connected_ = false;
    bool just_connected_ = false;
    bool just_disconnected_ = false;
    int player_id_ = -1;

    std::string name_ = "PILOTO";
    std::string remote_name_ = "RIVAL";
    std::string status_ = "SIN CONEXION";
    // La IP local se calcula una vez: el lobby la pide en cada fotograma y
    // sondearla abriendo un socket por frame es un desperdicio.
    mutable std::string local_addr_;

    double last_hello_ = 0.0;
    double last_state_ = 0.0;
    double last_packet_ = 0.0;
    double last_ping_ = 0.0;
    double ping_ms_ = -1.0;
    double opened_at_ = 0.0;

    std::uint32_t seq_ = 0;
    std::uint32_t event_id_ = 1;

    std::deque<Timed> remote_;
    std::vector<NetEvent> events_;
    std::deque<std::uint32_t> seen_events_;
    std::vector<DiscoveredSession> sessions_;
    NetMode mode_ = NetMode::DUEL;
    std::uint32_t world_seed_ = 1337u;
    int world_preset_ = 0;
    NetBotsFrame bots_in_;
    bool bots_new_ = false;
    double last_bots_ = 0.0;
    std::uint32_t bots_seq_ = 0;
    bool scanning_ = false;
    bool in_game_ = false;
    std::uint16_t scan_port_ = 0;
    double last_scan_ = 0.0;
    std::vector<std::uint32_t> bcast_;   // broadcast dirigido por interfaz
    double bcast_at_ = 0.0;
    double last_announce_ = 0.0;
    int foreign_version_ = 0;
    double foreign_at_ = 0.0;         // ultimo anuncio periodico del anfitrion
};

}  // namespace su57
