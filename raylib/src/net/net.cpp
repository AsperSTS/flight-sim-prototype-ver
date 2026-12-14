#include "net/net.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace su57 {
namespace {

// Winsock pide `int` como longitud de direccion y no define `socklen_t`;
// glibc y BSD si. Un alias evita #ifdefs en cada llamada.
#if defined(_WIN32)
using SockLen = int;
#else
using SockLen = socklen_t;
#endif

constexpr std::uint32_t MAGIC = 0x5335374E;   // "S57N"
constexpr std::uint16_t VERSION = 5;
constexpr double TIMEOUT = 6.0;               // sin paquetes: conexion perdida
constexpr double STATE_PERIOD = 1.0 / 30.0;

enum PktType : std::uint8_t { PKT_HELLO = 1, PKT_WELCOME = 2, PKT_STATE = 3, PKT_EVENT = 4, PKT_PING = 5, PKT_DISCOVER = 6, PKT_ANNOUNCE = 7, PKT_BOTS = 8 };

#pragma pack(push, 1)
struct PktHead {
    std::uint32_t magic;
    std::uint16_t version;
    std::uint8_t type;
    std::uint8_t flags;
    std::uint32_t seq;
    std::uint32_t id;
};
struct PktHello {
    PktHead h;
    char name[20];
};
struct PktState {
    PktHead h;
    float pos[3];
    float quat[4];
    float vel[3];
    float throttle;
    float hull;
    std::uint32_t flags;
};
struct PktEvent {
    PktHead h;
    std::uint8_t kind;
    std::uint8_t pad;
    std::uint16_t target;
    float amount;
    float pos[3];
    float vel[3];
};
// Latido con marca de tiempo. El eco devuelve la misma marca y de ahi sale
// el ping real; sin esto, "ping" seria solo "hace cuanto llego el ultimo
// paquete", que siempre marca ~33 ms porque los estados van a 30 Hz.
struct PktPing {
    PktHead h;
    std::uint32_t stamp;
};
// Respuesta a un sondeo de red. No la manda el cliente: la manda cada
// anfitrion que oye el sondeo, para que el lobby ensene las salas abiertas
// sin tener que escribir la IP a mano.
struct PktAnnounce {
    PktHead h;
    std::uint16_t port;      // puerto de juego del anfitrion
    std::uint8_t in_game;    // 1 = ya esta jugando
    std::uint8_t mode;       // NetMode de la sala
    std::uint8_t players;    // pilotos dentro, anfitrion incluido
    std::uint8_t max_players;
    char name[20];
};
// Bots y defensas del anfitrion. Tamano fijo por entrada: se manda solo la
// parte usada, asi un duelo no paga nada y un combate con 10 bots cabe en
// un datagrama (<1200 B) sin fragmentar.
struct PktBotsHead {
    PktHead h;
    std::uint8_t sam_alive;
    std::uint8_t sam_track;
    std::uint8_t n_bots;
    std::uint8_t n_msl;
    std::int32_t score;
    std::int16_t kills;
    std::int16_t wave;
};
struct PktBot {
    std::uint16_t id;
    std::uint8_t flags;      // 1 vivo, 2 disparando, 4 equipo 1
    std::uint8_t hp;
    float pos[3];
    float vel[3];
    float bank;
};
struct PktMsl {
    float pos[3];
    float vel[3];
    std::uint8_t flags;      // 1 persigue al invitado, 2 aire-aire, 4 enganado
    std::uint8_t pad[3];
};
#pragma pack(pop)

constexpr int RECV_BUF = 1500;
constexpr std::uint32_t FLAG_ALIVE = 1u << 0;
constexpr std::uint32_t FLAG_AB = 1u << 1;
constexpr std::uint32_t FLAG_FIRING = 1u << 2;
constexpr std::uint32_t FLAG_GEAR = 1u << 3;

double clock_now() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

#if defined(_WIN32)
bool winsock_ready() {
    static bool ok = [] {
        WSADATA d;
        return WSAStartup(MAKEWORD(2, 2), &d) == 0;
    }();
    return ok;
}
#endif

void sleep_ms(int ms) {
#if defined(_WIN32)
    Sleep(ms);
#else
    usleep(static_cast<useconds_t>(ms) * 1000);
#endif
}

// Direcciones de broadcast dirigido de cada interfaz IPv4 activa (orden de
// red). 255.255.255.255 sale por UNA sola interfaz: con VPN, Wi-Fi mas
// Ethernet o adaptadores virtuales, el sondeo no llegaba a la red del rival.
std::vector<std::uint32_t> broadcast_targets() {
    std::vector<std::uint32_t> out;
#if defined(_WIN32)
    if (winsock_ready()) {
        SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s != INVALID_SOCKET) {
            INTERFACE_INFO list[32];
            DWORD bytes = 0;
            if (WSAIoctl(s, SIO_GET_INTERFACE_LIST, nullptr, 0, list, sizeof(list),
                         &bytes, nullptr, nullptr) == 0) {
                const int n = static_cast<int>(bytes / sizeof(INTERFACE_INFO));
                for (int i = 0; i < n; ++i) {
                    const INTERFACE_INFO& f = list[i];
                    if (!(f.iiFlags & IFF_UP) || (f.iiFlags & IFF_LOOPBACK)) continue;
                    if (!(f.iiFlags & IFF_BROADCAST)) continue;
                    const std::uint32_t ip = f.iiAddress.AddressIn.sin_addr.s_addr;
                    const std::uint32_t mask = f.iiNetmask.AddressIn.sin_addr.s_addr;
                    out.push_back(ip | ~mask);
                }
            }
            closesocket(s);
        }
    }
#else
    ifaddrs* ifa = nullptr;
    if (getifaddrs(&ifa) == 0) {
        for (ifaddrs* p = ifa; p != nullptr; p = p->ifa_next) {
            if (p->ifa_addr == nullptr || p->ifa_netmask == nullptr) continue;
            if (p->ifa_addr->sa_family != AF_INET) continue;
            if (!(p->ifa_flags & IFF_UP) || (p->ifa_flags & IFF_LOOPBACK)) continue;
            if (!(p->ifa_flags & IFF_BROADCAST)) continue;
            const auto* a = reinterpret_cast<const sockaddr_in*>(p->ifa_addr);
            const auto* m = reinterpret_cast<const sockaddr_in*>(p->ifa_netmask);
            out.push_back(a->sin_addr.s_addr | ~m->sin_addr.s_addr);
        }
        freeifaddrs(ifa);
    }
#endif
    // El global queda como ultimo recurso (redes sin mascara fiable).
    out.push_back(htonl(INADDR_BROADCAST));
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

Quat slerp(const Quat& a, const Quat& b, double t) {
    double d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    Quat bb = b;
    if (d < 0.0) { d = -d; bb = Quat{-b.w, -b.x, -b.y, -b.z}; }
    if (d > 0.9995) {
        return quat_normalize(Quat{a.w + (bb.w - a.w) * t,
                                   a.x + (bb.x - a.x) * t,
                                   a.y + (bb.y - a.y) * t,
                                   a.z + (bb.z - a.z) * t});
    }
    const double th = std::acos(clampd(d, -1.0, 1.0));
    const double s = std::sin(th);
    const double wa = std::sin((1.0 - t) * th) / s;
    const double wb = std::sin(t * th) / s;
    return quat_normalize(Quat{a.w * wa + bb.w * wb, a.x * wa + bb.x * wb,
                               a.y * wa + bb.y * wb, a.z * wa + bb.z * wb});
}

}  // namespace

NetSession::NetSession() {
#if defined(_WIN32)
    winsock_ready();
#endif
}

NetSession::~NetSession() { close(); }

int NetSession::protocol_version() { return VERSION; }

int NetSession::foreign_version() const {
    return (foreign_version_ != 0 && clock_now() - foreign_at_ < 8.0) ? foreign_version_ : 0;
}

bool NetSession::active() const { return sock_ != ~static_cast<std::uintptr_t>(0); }

bool NetSession::open_socket() {
    if (active()) return true;
#if defined(_WIN32)
    if (!winsock_ready()) { status_ = "WINSOCK FALLO"; return false; }
    SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) { status_ = "NO SE PUDO ABRIR UDP"; return false; }
    u_long mode = 1;
    ioctlsocket(s, FIONBIO, &mode);
    // Sin esto, un ICMP "puerto inalcanzable" (el sondeo a loopback sin host
    // lo provoca) hace que el siguiente recvfrom falle con WSAECONNRESET y
    // el bucle de lectura se corte perdiendo paquetes validos.
    DWORD no_reset = FALSE;
    DWORD ret = 0;
    WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &no_reset, sizeof(no_reset), nullptr, 0,
             &ret, nullptr, nullptr);
    sock_ = static_cast<std::uintptr_t>(s);
#else
    int s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) { status_ = "NO SE PUDO ABRIR UDP"; return false; }
    const int flags = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, flags | O_NONBLOCK);
    sock_ = static_cast<std::uintptr_t>(s);
#endif
    int rcv = 256 * 1024;
    setsockopt(static_cast<decltype(s)>(sock_), SOL_SOCKET, SO_RCVBUF,
               reinterpret_cast<const char*>(&rcv), sizeof(rcv));
    // El sondeo de sesiones va por broadcast; sin esta opcion el sistema
    // rechaza el envio con EACCES.
    int bcast = 1;
    setsockopt(static_cast<decltype(s)>(sock_), SOL_SOCKET, SO_BROADCAST,
               reinterpret_cast<const char*>(&bcast), sizeof(bcast));
    return true;
}

bool NetSession::host(std::uint16_t port) {
    close();
    local_addr_.clear();     // la red pudo cambiar desde la ultima vez
    if (!open_socket()) return false;
    auto s = static_cast<decltype(socket(AF_INET, SOCK_DGRAM, 0))>(sock_);

    int one = 1;
#if defined(_WIN32)
    // En Windows SO_REUSEADDR deja que OTRO proceso se enlace al mismo puerto
    // UDP y robe paquetes; el exclusivo lo impide.
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
               reinterpret_cast<const char*>(&one), sizeof(one));
#else
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one),
               sizeof(one));
#endif
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);
    if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        status_ = "PUERTO OCUPADO";
        close();
        return false;
    }
    role_ = NetRole::HOST;
    port_ = port;
    player_id_ = 0;
    opened_at_ = clock_now();
    status_ = "ESPERANDO RIVAL";
    return true;
}

bool NetSession::join(const std::string& ip, std::uint16_t port) {
    close();
    if (!open_socket()) return false;
    auto s = static_cast<decltype(socket(AF_INET, SOCK_DGRAM, 0))>(sock_);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) != 1) {
        status_ = "IP INVALIDA";
        close();
        return false;
    }
    peer_addr_ = addr.sin_addr.s_addr;
    peer_port_ = addr.sin_port;
    has_peer_ = true;
    role_ = NetRole::CLIENT;
    port_ = port;
    player_id_ = 1;
    opened_at_ = clock_now();
    status_ = "CONECTANDO";
    last_hello_ = 0.0;
    return true;
}

// Sondeo de salas. Se manda un paquete minimo a la direccion de broadcast y
// a loopback (para probar dos instancias en el mismo equipo). Cada anfitrion
// que lo recibe contesta con su nombre y su puerto, y la respuesta se apunta
// en `sessions_`. El socket se queda abierto para seguir escuchando mientras
// el lobby este visible: es el mismo que luego usa `join()`, o se cierra al
// volver al menu.
void NetSession::scan(std::uint16_t port, bool include_local) {
    if (role_ == NetRole::HOST || role_ == NetRole::CLIENT) return;
    const bool fresh = !active();
    if (fresh) local_addr_.clear();
    if (!open_socket()) return;
    // El socket del sondeo se ata al puerto de juego (compartido) para oir los
    // anuncios que el anfitrion difunde solo: si el cortafuegos del anfitrion
    // frena los sondeos entrantes pero deja salir, la sala aparece igual. Solo
    // se puede atar antes del primer envio; si el puerto esta ocupado (dos
    // instancias en un mismo equipo) se sigue con puerto efimero.
    if (fresh) {
        auto s = static_cast<decltype(socket(AF_INET, SOCK_DGRAM, 0))>(sock_);
        int one = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one), sizeof(one));
        sockaddr_in any{};
        any.sin_family = AF_INET;
        any.sin_addr.s_addr = htonl(INADDR_ANY);
        any.sin_port = htons(port);
        (void)bind(s, reinterpret_cast<sockaddr*>(&any), sizeof(any));
    }
    scanning_ = true;
    scan_port_ = port;

    PktHead p{};
    p.magic = MAGIC;
    p.version = VERSION;
    p.type = PKT_DISCOVER;
    p.seq = ++seq_;
    // La lista de interfaces se recalcula cada pocos segundos, no en cada
    // sondeo: cambiar de red a mitad del lobby sigue funcionando.
    const double now = clock_now();
    if (bcast_.empty() || now - bcast_at_ > 5.0) {
        bcast_ = broadcast_targets();
        bcast_at_ = now;
    }
    for (std::uint32_t a : bcast_)
        send_to(a, htons(port), &p, static_cast<int>(sizeof(p)));
    if (include_local)
        send_to(htonl(INADDR_LOOPBACK), htons(port), &p, static_cast<int>(sizeof(p)));
    last_scan_ = clock_now();
}

std::vector<DiscoveredSession> NetSession::fresh_sessions(double max_age) const {
    const double now = clock_now();
    std::vector<DiscoveredSession> out;
    for (const DiscoveredSession& s : sessions_)
        if (now - s.seen <= max_age) out.push_back(s);
    std::stable_sort(out.begin(), out.end(),
                     [](const DiscoveredSession& a, const DiscoveredSession& b) {
                         if (a.in_game != b.in_game) return !a.in_game;
                         return a.name < b.name;
                     });
    return out;
}

void NetSession::close() {
    if (active()) {
        if (connected_ && has_peer_) {
            NetEvent bye;
            bye.kind = NetEvent::BYE;
            send_event(bye);
            sleep_ms(10);       // que salga antes de cerrar el descriptor
        }
#if defined(_WIN32)
        closesocket(static_cast<SOCKET>(sock_));
#else
        ::close(static_cast<int>(sock_));
#endif
    }
    sock_ = ~static_cast<std::uintptr_t>(0);
    role_ = NetRole::OFFLINE;
    connected_ = false;
    just_connected_ = false;
    just_disconnected_ = false;
    has_peer_ = false;
    peer_addr_ = 0;
    peer_port_ = 0;
    player_id_ = -1;
    remote_.clear();
    events_.clear();
    seen_events_.clear();
    sessions_.clear();
    bots_in_ = NetBotsFrame{};
    bots_new_ = false;
    bots_seq_ = 0;
    scanning_ = false;
    in_game_ = false;
    scan_port_ = 0;
    status_ = "SIN CONEXION";
}

void NetSession::send_raw(const void* data, int len) {
    if (!active() || !has_peer_) return;
    send_to(peer_addr_, peer_port_, data, len);
}

void NetSession::send_to(std::uint32_t addr_be, std::uint16_t port_be,
                         const void* data, int len) {
    if (!active()) return;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = addr_be;
    to.sin_port = port_be;
    sendto(static_cast<decltype(socket(AF_INET, SOCK_DGRAM, 0))>(sock_),
           static_cast<const char*>(data), len, 0,
           reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

void NetSession::send_hello() {
    PktHello p{};
    p.h.magic = MAGIC;
    p.h.version = VERSION;
    p.h.type = PKT_HELLO;
    p.h.seq = ++seq_;
    std::snprintf(p.name, sizeof(p.name), "%s", name_.c_str());
    send_raw(&p, static_cast<int>(sizeof(p)));
}

void NetSession::send_welcome() {
    // Lleva el nombre igual que el saludo: si no, el cliente se queda sin
    // saber contra quien juega.
    PktHello p{};
    p.h.magic = MAGIC;
    p.h.version = VERSION;
    p.h.type = PKT_WELCOME;
    p.h.seq = world_seed_;
    p.h.flags = static_cast<std::uint8_t>(world_preset_ & 0x03);
    p.h.id = static_cast<std::uint32_t>(mode_);
    std::snprintf(p.name, sizeof(p.name), "%s", name_.c_str());
    send_raw(&p, static_cast<int>(sizeof(p)));
}

bool NetSession::is_peer(std::uint32_t addr, std::uint16_t port) const {
    return has_peer_ && peer_addr_ == addr && peer_port_ == port;
}

void NetSession::push_remote(const NetSnapshot& s) {
    remote_.push_back(Timed{s, clock_now()});
    while (remote_.size() > 32) remote_.pop_front();
}

bool NetSession::poll() {
    events_.clear();
    just_connected_ = false;
    just_disconnected_ = false;
    if (!active()) return false;

    const double now = clock_now();
    // El cliente insiste hasta que el host conteste. Si se cae la conexion,
    // vuelve a insistir: reconectar sin reiniciar el juego.
    if (role_ == NetRole::CLIENT && !connected_ && now - last_hello_ >= 0.5) {
        send_hello();
        last_hello_ = now;
    }
    // En el lobby no se manda estado (no hay avion), asi que sin este latido
    // la sesion se daria por perdida a los seis segundos de conectar.
    if (connected_ && now - last_ping_ >= 1.0) {
        PktPing p{};
        p.h.magic = MAGIC;
        p.h.version = VERSION;
        p.h.type = PKT_PING;
        p.h.seq = ++seq_;
        p.stamp = static_cast<std::uint32_t>(now * 1000.0);
        send_raw(&p, static_cast<int>(sizeof(p)));
        last_ping_ = now;
    }

    // Anuncio periodico del anfitrion: difunde su sala una vez por segundo a
    // cada red local, asi los clientes la ven aunque ellos no logren sondear.
    if (role_ == NetRole::HOST && now - last_announce_ >= 1.0) {
        last_announce_ = now;
        if (bcast_.empty() || now - bcast_at_ > 5.0) {
            bcast_ = broadcast_targets();
            bcast_at_ = now;
        }
        PktAnnounce a{};
        a.h.magic = MAGIC;
        a.h.version = VERSION;
        a.h.type = PKT_ANNOUNCE;
        a.h.seq = ++seq_;
        a.port = htons(port_);
        a.in_game = (connected_ || in_game_) ? 1u : 0u;
        a.mode = static_cast<std::uint8_t>(mode_);
        a.players = connected_ ? 2u : 1u;
        a.max_players = 2u;
        std::snprintf(a.name, sizeof(a.name), "%s", name_.c_str());
        for (std::uint32_t t : bcast_)
            send_to(t, htons(port_), &a, static_cast<int>(sizeof(a)));
    }

    bool fresh = false;
    for (int k = 0; k < 48; ++k) {
        char buf[RECV_BUF];
        sockaddr_in from{};
        auto flen = static_cast<SockLen>(sizeof(from));
        const int n = static_cast<int>(recvfrom(
            static_cast<decltype(socket(AF_INET, SOCK_DGRAM, 0))>(sock_), buf,
            sizeof(buf), 0, reinterpret_cast<sockaddr*>(&from), &flen));
        if (n <= 0) break;
        if (n < static_cast<int>(sizeof(PktHead))) continue;
        PktHead h{};
        std::memcpy(&h, buf, sizeof(h));
        if (h.magic != MAGIC) continue;
        if (h.version != VERSION) {
            foreign_version_ = h.version;
            foreign_at_ = now;
            continue;
        }

        // Sondeo de salas: lo contesta cualquier anfitrion, incluso uno
        // conectado (para que los demas sepan que la sala existe y esta
        // ocupada). No crea peer ni toca el latido de la partida.
        if (h.type == PKT_DISCOVER) {
            if (role_ == NetRole::HOST) {
                PktAnnounce a{};
                a.h.magic = MAGIC;
                a.h.version = VERSION;
                a.h.type = PKT_ANNOUNCE;
                a.h.seq = ++seq_;
                a.port = htons(port_);
                a.in_game = (connected_ || in_game_) ? 1u : 0u;
                a.mode = static_cast<std::uint8_t>(mode_);
                a.players = connected_ ? 2u : 1u;
                a.max_players = 2u;
                std::snprintf(a.name, sizeof(a.name), "%s", name_.c_str());
                send_to(from.sin_addr.s_addr, from.sin_port, &a,
                        static_cast<int>(sizeof(a)));
            }
            continue;
        }
        if (h.type == PKT_ANNOUNCE) {
            if (role_ == NetRole::HOST) continue;   // no nos anunciamos a nosotros
            if (n < static_cast<int>(sizeof(PktAnnounce))) continue;
            PktAnnounce a{};
            std::memcpy(&a, buf, sizeof(a));
            a.name[sizeof(a.name) - 1] = '\0';
            char ip[INET_ADDRSTRLEN] = {0};
            inet_ntop(AF_INET, &from.sin_addr, ip, sizeof(ip));
            const std::string addr(ip);
            std::uint16_t game_port = ntohs(a.port);
            if (game_port == 0) game_port = ntohs(from.sin_port);
            bool found = false;
            for (DiscoveredSession& s : sessions_) {
                if (s.address != addr || s.port != game_port) continue;
                s.name = (a.name[0] != '\0') ? a.name : s.name;
                s.in_game = a.in_game != 0;
                s.mode = static_cast<NetMode>(std::min<int>(a.mode, 2));
                s.players = std::max<int>(1, a.players);
                s.max_players = std::max<int>(2, a.max_players);
                s.seen = now;
                found = true;
                break;
            }
            if (!found) {
                DiscoveredSession s;
                s.name = (a.name[0] != '\0') ? a.name : "SALA";
                s.address = addr;
                s.port = game_port;
                s.in_game = a.in_game != 0;
                s.mode = static_cast<NetMode>(std::min<int>(a.mode, 2));
                s.players = std::max<int>(1, a.players);
                s.max_players = std::max<int>(2, a.max_players);
                s.seen = now;
                sessions_.push_back(s);
            }
            scanning_ = true;
            continue;
        }

        // El anfitrion puede tener varias interfaces (Wi-Fi, Ethernet, VPN) y
        // contestar desde una IP distinta a la que se marco: el sistema elige
        // la de origen por ruta. El invitado lo tiraba como "paquete ajeno" y
        // la conexion no terminaba nunca. Si la bienvenida llega al puerto
        // esperado, se adopta la IP desde la que contesta.
        if (role_ == NetRole::CLIENT && !connected_ && has_peer_ && h.type == PKT_WELCOME
            && from.sin_port == peer_port_ && from.sin_addr.s_addr != peer_addr_) {
            peer_addr_ = from.sin_addr.s_addr;
        }
        if (!is_peer(from.sin_addr.s_addr, from.sin_port)) {
            // Solo se acepta al rival ya conocido, salvo el saludo inicial
            // del host, que es justamente el que lo da a conocer.
            // Con un rival conectado, un saludo ajeno se ignora: si no, un
            // tercero en la red le robaria el duelo al anfitrion.
            if (!(role_ == NetRole::HOST && h.type == PKT_HELLO && !connected_)) continue;
            peer_addr_ = from.sin_addr.s_addr;
            peer_port_ = from.sin_port;
            has_peer_ = true;
        }
        last_packet_ = now;

        switch (h.type) {
        case PKT_HELLO: {
            if (role_ != NetRole::HOST) break;
            if (n >= static_cast<int>(sizeof(PktHello))) {
                PktHello hp{};
                std::memcpy(&hp, buf, sizeof(hp));
                hp.name[sizeof(hp.name) - 1] = '\0';
                if (hp.name[0] != '\0') remote_name_ = hp.name;
            }
            if (!connected_) {
                connected_ = true;
                just_connected_ = true;
                status_ = "CONECTADO";
            }
            send_welcome();
            break;
        }
        case PKT_WELCOME: {
            if (role_ != NetRole::CLIENT) break;
            mode_ = static_cast<NetMode>(std::min<std::uint32_t>(h.id, 2u));
            if (h.seq != 0u) {
                world_seed_ = h.seq;
                world_preset_ = static_cast<int>(h.flags & 0x03);
            }
            if (n >= static_cast<int>(sizeof(PktHello))) {
                PktHello hp{};
                std::memcpy(&hp, buf, sizeof(hp));
                hp.name[sizeof(hp.name) - 1] = '\0';
                if (hp.name[0] != '\0') remote_name_ = hp.name;
            }
            if (!connected_) {
                connected_ = true;
                just_connected_ = true;
                status_ = "CONECTADO";
            }
            break;
        }
        case PKT_STATE: {
            if (n < static_cast<int>(sizeof(PktState))) break;
            PktState sp{};
            std::memcpy(&sp, buf, sizeof(sp));
            if (!connected_) {
                connected_ = true;
                just_connected_ = true;
                status_ = "CONECTADO";
            }
            NetSnapshot s;
            s.pos = Vec3{sp.pos[0], sp.pos[1], sp.pos[2]};
            s.quat = quat_normalize(Quat{sp.quat[0], sp.quat[1], sp.quat[2], sp.quat[3]});
            s.vel = Vec3{sp.vel[0], sp.vel[1], sp.vel[2]};
            s.throttle = sp.throttle;
            s.hull = sp.hull;
            s.alive = (sp.flags & FLAG_ALIVE) != 0;
            s.afterburner = (sp.flags & FLAG_AB) != 0;
            s.firing = (sp.flags & FLAG_FIRING) != 0;
            s.gear = (sp.flags & FLAG_GEAR) != 0;
            push_remote(s);
            fresh = true;
            break;
        }
        case PKT_EVENT: {
            if (n < static_cast<int>(sizeof(PktEvent))) break;
            PktEvent ep{};
            std::memcpy(&ep, buf, sizeof(ep));
            bool seen = false;
            for (std::uint32_t id : seen_events_) if (id == ep.h.id) seen = true;
            if (seen) break;
            seen_events_.push_back(ep.h.id);
            while (seen_events_.size() > 32) seen_events_.pop_front();
            NetEvent e;
            e.kind = static_cast<NetEvent::Kind>(ep.kind);
            e.target = ep.target;
            e.id = ep.h.id;
            e.amount = ep.amount;
            e.pos = Vec3{ep.pos[0], ep.pos[1], ep.pos[2]};
            e.vel = Vec3{ep.vel[0], ep.vel[1], ep.vel[2]};
            if (e.kind == NetEvent::BYE) {
                connected_ = false;
                just_disconnected_ = true;
                status_ = "EL RIVAL SALIO";
            } else {
                events_.push_back(e);
            }
            break;
        }
        case PKT_BOTS: {
            if (role_ != NetRole::CLIENT) break;
            if (n < static_cast<int>(sizeof(PktBotsHead))) break;
            PktBotsHead bh{};
            std::memcpy(&bh, buf, sizeof(bh));
            const int nb = std::min<int>(bh.n_bots, NetBotsFrame::MAX_BOTS);
            const int nm = std::min<int>(bh.n_msl, NetBotsFrame::MAX_MISSILES);
            const std::size_t need = sizeof(PktBotsHead) + nb * sizeof(PktBot)
                                     + nm * sizeof(PktMsl);
            if (n < static_cast<int>(need)) break;      // truncado: se descarta entero
            // Los paquetes llegan desordenados en UDP: uno viejo no debe
            // pisar a uno nuevo.
            if (static_cast<std::int32_t>(bh.h.seq - bots_seq_) <= 0 && bots_seq_ != 0) break;
            bots_seq_ = bh.h.seq;
            NetBotsFrame f;
            f.sam_alive = bh.sam_alive;
            f.sam_track = bh.sam_track;
            f.score = bh.score;
            f.kills = bh.kills;
            f.wave = bh.wave;
            const char* q = buf + sizeof(PktBotsHead);
            for (int i = 0; i < nb; ++i, q += sizeof(PktBot)) {
                PktBot pb{};
                std::memcpy(&pb, q, sizeof(pb));
                NetBot b;
                b.id = pb.id;
                b.hp = pb.hp;
                b.alive = (pb.flags & 1u) != 0;
                b.firing = (pb.flags & 2u) != 0;
                b.team = (pb.flags & 4u) ? 1 : 0;
                b.arch = static_cast<std::uint8_t>((pb.flags >> 3) & 3u);
                b.pos = Vec3{pb.pos[0], pb.pos[1], pb.pos[2]};
                b.vel = Vec3{pb.vel[0], pb.vel[1], pb.vel[2]};
                b.bank = pb.bank;
                f.bots.push_back(b);
            }
            for (int i = 0; i < nm; ++i, q += sizeof(PktMsl)) {
                PktMsl pm{};
                std::memcpy(&pm, q, sizeof(pm));
                NetMissile m;
                m.pos = Vec3{pm.pos[0], pm.pos[1], pm.pos[2]};
                m.vel = Vec3{pm.vel[0], pm.vel[1], pm.vel[2]};
                m.at_peer = (pm.flags & 1u) != 0;
                m.from_air = (pm.flags & 2u) != 0;
                m.decoyed = (pm.flags & 4u) != 0;
                f.missiles.push_back(m);
            }
            bots_in_ = std::move(f);
            bots_new_ = true;
            break;
        }
        case PKT_PING: {
            if (n < static_cast<int>(sizeof(PktPing))) break;
            PktPing pp{};
            std::memcpy(&pp, buf, sizeof(pp));
            if ((h.flags & 1u) == 0u) {
                // Latido del otro: se devuelve tal cual, marcado como eco.
                pp.h.flags |= 1u;
                send_raw(&pp, static_cast<int>(sizeof(pp)));
            } else {
                const std::uint32_t ahora = static_cast<std::uint32_t>(now * 1000.0);
                ping_ms_ = static_cast<double>(ahora - pp.stamp);
            }
            break;
        }
        default: break;
        }
    }

    if (connected_ && last_packet_ > 0.0 && now - last_packet_ > TIMEOUT) {
        connected_ = false;
        just_disconnected_ = true;
        remote_.clear();
        status_ = "CONEXION PERDIDA";
    }
    return fresh;
}

void NetSession::send_state(const NetSnapshot& s) {
    if (!connected_) return;
    const double now = clock_now();
    if (now - last_state_ < STATE_PERIOD) return;
    last_state_ = now;

    PktState p{};
    p.h.magic = MAGIC;
    p.h.version = VERSION;
    p.h.type = PKT_STATE;
    p.h.seq = ++seq_;
    p.pos[0] = static_cast<float>(s.pos.x);
    p.pos[1] = static_cast<float>(s.pos.y);
    p.pos[2] = static_cast<float>(s.pos.z);
    p.quat[0] = static_cast<float>(s.quat.w);
    p.quat[1] = static_cast<float>(s.quat.x);
    p.quat[2] = static_cast<float>(s.quat.y);
    p.quat[3] = static_cast<float>(s.quat.z);
    p.vel[0] = static_cast<float>(s.vel.x);
    p.vel[1] = static_cast<float>(s.vel.y);
    p.vel[2] = static_cast<float>(s.vel.z);
    p.throttle = s.throttle;
    p.hull = s.hull;
    p.flags = (s.alive ? FLAG_ALIVE : 0u) | (s.afterburner ? FLAG_AB : 0u)
              | (s.firing ? FLAG_FIRING : 0u) | (s.gear ? FLAG_GEAR : 0u);
    send_raw(&p, static_cast<int>(sizeof(p)));
}

void NetSession::send_bots(const NetBotsFrame& f) {
    if (!connected_ || role_ != NetRole::HOST) return;
    const double now = clock_now();
    if (now - last_bots_ < 1.0 / 15.0) return;
    last_bots_ = now;
    char buf[RECV_BUF];
    const int nb = std::min<int>(static_cast<int>(f.bots.size()), NetBotsFrame::MAX_BOTS);
    const int nm = std::min<int>(static_cast<int>(f.missiles.size()), NetBotsFrame::MAX_MISSILES);
    PktBotsHead bh{};
    bh.h.magic = MAGIC;
    bh.h.version = VERSION;
    bh.h.type = PKT_BOTS;
    bh.h.seq = ++seq_;
    bh.sam_alive = f.sam_alive;
    bh.sam_track = f.sam_track;
    bh.n_bots = static_cast<std::uint8_t>(nb);
    bh.n_msl = static_cast<std::uint8_t>(nm);
    bh.score = f.score;
    bh.kills = f.kills;
    bh.wave = f.wave;
    std::memcpy(buf, &bh, sizeof(bh));
    char* q = buf + sizeof(bh);
    for (int i = 0; i < nb; ++i, q += sizeof(PktBot)) {
        const NetBot& b = f.bots[static_cast<std::size_t>(i)];
        PktBot pb{};
        pb.id = b.id;
        pb.hp = b.hp;
        pb.flags = (b.alive ? 1u : 0u) | (b.firing ? 2u : 0u) | (b.team ? 4u : 0u)
                   | static_cast<std::uint8_t>((b.arch & 3u) << 3);
        pb.pos[0] = static_cast<float>(b.pos.x);
        pb.pos[1] = static_cast<float>(b.pos.y);
        pb.pos[2] = static_cast<float>(b.pos.z);
        pb.vel[0] = static_cast<float>(b.vel.x);
        pb.vel[1] = static_cast<float>(b.vel.y);
        pb.vel[2] = static_cast<float>(b.vel.z);
        pb.bank = b.bank;
        std::memcpy(q, &pb, sizeof(pb));
    }
    for (int i = 0; i < nm; ++i, q += sizeof(PktMsl)) {
        const NetMissile& m = f.missiles[static_cast<std::size_t>(i)];
        PktMsl pm{};
        pm.pos[0] = static_cast<float>(m.pos.x);
        pm.pos[1] = static_cast<float>(m.pos.y);
        pm.pos[2] = static_cast<float>(m.pos.z);
        pm.vel[0] = static_cast<float>(m.vel.x);
        pm.vel[1] = static_cast<float>(m.vel.y);
        pm.vel[2] = static_cast<float>(m.vel.z);
        pm.flags = (m.at_peer ? 1u : 0u) | (m.from_air ? 2u : 0u) | (m.decoyed ? 4u : 0u);
        std::memcpy(q, &pm, sizeof(pm));
    }
    send_raw(buf, static_cast<int>(q - buf));
}

bool NetSession::take_bots(NetBotsFrame& out) {
    if (!bots_new_) return false;
    out = bots_in_;
    bots_new_ = false;
    return true;
}

void NetSession::send_event(const NetEvent& e) {
    if (!has_peer_) return;
    PktEvent p{};
    p.h.magic = MAGIC;
    p.h.version = VERSION;
    p.h.type = PKT_EVENT;
    p.h.id = event_id_++;
    p.kind = static_cast<std::uint8_t>(e.kind);
    p.target = e.target;
    p.amount = static_cast<float>(e.amount);
    p.pos[0] = static_cast<float>(e.pos.x);
    p.pos[1] = static_cast<float>(e.pos.y);
    p.pos[2] = static_cast<float>(e.pos.z);
    p.vel[0] = static_cast<float>(e.vel.x);
    p.vel[1] = static_cast<float>(e.vel.y);
    p.vel[2] = static_cast<float>(e.vel.z);
    // Tres copias: un evento es un impacto, y perderlo deja al rival con
    // casco de mas. El receptor filtra por id.
    for (int i = 0; i < 3; ++i) send_raw(&p, static_cast<int>(sizeof(p)));
}

void NetSession::send_bye() {
    NetEvent e;
    e.kind = NetEvent::BYE;
    send_event(e);
}

double NetSession::seconds_since_packet() const {
    if (!connected_) return 1e9;
    return clock_now() - last_packet_;
}

NetSnapshot NetSession::remote_state(double interpolation) const {
    if (remote_.empty()) return NetSnapshot{};
    const double now = clock_now();
    const double target = now - interpolation;
    if (remote_.size() == 1) return remote_.front().s;
    if (target <= remote_.front().rx) return remote_.front().s;

    for (std::size_t i = 0; i + 1 < remote_.size(); ++i) {
        const Timed& a = remote_[i];
        const Timed& b = remote_[i + 1];
        if (target < b.rx) {
            const double span = std::max(b.rx - a.rx, 1e-6);
            const double k = clampd((target - a.rx) / span, 0.0, 1.0);
            NetSnapshot s;
            s.pos = a.s.pos + (b.s.pos - a.s.pos) * k;
            s.vel = a.s.vel + (b.s.vel - a.s.vel) * k;
            s.quat = slerp(a.s.quat, b.s.quat, k);
            s.throttle = static_cast<float>(a.s.throttle + (b.s.throttle - a.s.throttle) * k);
            s.hull = static_cast<float>(a.s.hull + (b.s.hull - a.s.hull) * k);
            s.alive = b.s.alive;
            s.afterburner = b.s.afterburner;
            s.firing = b.s.firing;
            s.gear = b.s.gear;
            return s;
        }
    }
    // Se acabo el buffer: se extrapola con la velocidad, como mucho 0.25 s.
    const Timed& last = remote_.back();
    NetSnapshot s = last.s;
    const double ahead = clampd(target - last.rx, 0.0, 0.25);
    s.pos += s.vel * ahead;
    return s;
}

std::string NetSession::local_address() const {
    if (!local_addr_.empty()) return local_addr_;
    // No se manda nada: conectar un UDP solo fija la ruta por defecto y
    // getsockname devuelve la IP de la interfaz que saldria a Internet, que
    // en una LAN es la que hay que darle al rival.
    auto probe = [](const char* ip) -> std::string {
#if defined(_WIN32)
        if (!winsock_ready()) return {};
        SOCKET s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == INVALID_SOCKET) return {};
#else
        int s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s < 0) return {};
#endif
        sockaddr_in dst{};
        dst.sin_family = AF_INET;
        dst.sin_port = htons(53);
        inet_pton(AF_INET, ip, &dst.sin_addr);
        std::string out;
        if (connect(s, reinterpret_cast<sockaddr*>(&dst), sizeof(dst)) == 0) {
            sockaddr_in own{};
            auto len = static_cast<SockLen>(sizeof(own));
            if (getsockname(s, reinterpret_cast<sockaddr*>(&own), &len) == 0) {
                char txt[INET_ADDRSTRLEN] = {0};
                if (inet_ntop(AF_INET, &own.sin_addr, txt, sizeof(txt)) != nullptr)
                    out = txt;
            }
        }
#if defined(_WIN32)
        closesocket(s);
#else
        ::close(s);
#endif
        return out;
    };
    std::string ip = probe("8.8.8.8");
    if (ip.empty()) ip = probe("192.168.1.1");
    if (ip.empty()) ip = "127.0.0.1";
    local_addr_ = ip;
    return ip;
}

std::string NetSession::peer_address() const {
    if (!has_peer_) return "-";
    sockaddr_in a{};
    a.sin_addr.s_addr = peer_addr_;
    char txt[INET_ADDRSTRLEN] = {0};
    inet_ntop(AF_INET, &a.sin_addr, txt, sizeof(txt));
    return std::string(txt) + ":" + std::to_string(ntohs(peer_port_));
}

}  // namespace su57
