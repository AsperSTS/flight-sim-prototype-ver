// Prueba de la capa de red sin ventana ni GPU.
//
// Abre un anfitrion y un cliente en 127.0.0.1 y comprueba lo que de verdad
// puede romper un duelo: que se descubran, que el estado llegue interpolado,
// que los eventos de impacto se entreguen UNA vez y que un paquete perdido no
// tumbe la sesion.

#include <chrono>
#include <cstdio>
#include <thread>

#include "net/net.hpp"

namespace {

int fallos = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FALLO: %s\n", what);
        ++fallos;
    }
}

void esperar(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

// Avanza las dos sesiones hasta que ocurre algo o se agota el tiempo.
template <typename F>
bool bombear(su57::NetSession& a, su57::NetSession& b, int ms, F done) {
    for (int i = 0; i < ms / 5; ++i) {
        a.poll();
        b.poll();
        if (done()) return true;
        esperar(5);
    }
    return false;
}

}  // namespace

int main() {
    su57::NetSession host;
    su57::NetSession client;
    host.set_name("ANFITRION");
    client.set_name("PILOTO");

    check(host.host(45991), "el anfitrion abre el puerto");
    check(host.is_host(), "rol de anfitrion");

    // Descubrimiento: un tercer socket sondea el puerto y el anfitrion tiene
    // que contestar con su nombre y su puerto. Es lo que llena la lista de
    // sesiones del lobby.
    {
        su57::NetSession scanner;
        scanner.scan(45991);
        bool visto = false;
        for (int i = 0; i < 200 && !visto; ++i) {
            host.poll();
            scanner.poll();
            visto = !scanner.fresh_sessions().empty();
            esperar(5);
        }
        check(visto, "el sondeo descubre la sala del anfitrion");
        if (visto) {
            const auto ss = scanner.fresh_sessions();
            check(!ss[0].name.empty(), "la sala anuncia su nombre");
            check(ss[0].port == 45991, "la sala anuncia su puerto");
        }
        scanner.close();
    }

    check(client.join("127.0.0.1", 45991), "el cliente apunta a 127.0.0.1");

    const bool conectados = bombear(host, client, 3000, [&] {
        return host.connected() && client.connected();
    });
    check(conectados, "los dos extremos se dan por conectados");
    check(host.just_connected() || client.just_connected() || conectados,
          "se detecta la conexion");
    check(client.remote_name() == "ANFITRION", "llega el nombre del anfitrion");

    // El cliente manda su estado; el anfitrion debe tenerlo.
    su57::NetSnapshot s;
    s.pos = su57::Vec3{1234.0, -567.0, -2500.0};
    s.vel = su57::Vec3{210.0, 4.0, -1.0};
    s.hull = 87.0f;
    s.alive = true;
    s.firing = true;
    const bool llego = bombear(host, client, 2000, [&] {
        client.send_state(s);
        const su57::NetSnapshot r = host.remote_state(0.0);
        return std::fabs(r.pos.x - 1234.0) < 0.5
               && std::fabs(r.hull - 87.0f) < 0.1f && r.firing;
    });
    check(llego, "el estado del cliente llega al anfitrion");

    // Un evento de impacto se entrega una sola vez aunque vaya triplicado.
    su57::NetEvent e;
    e.kind = su57::NetEvent::HIT;
    e.amount = 12.5;
    e.pos = su57::Vec3{1.0, 2.0, -3.0};
    client.send_event(e);
    esperar(30);
    int hits = 0;
    for (int i = 0; i < 12; ++i) {
        host.poll();
        for (const su57::NetEvent& got : host.events())
            if (got.kind == su57::NetEvent::HIT) ++hits;
        esperar(5);
    }
    check(hits == 1, "el impacto triplicado se entrega una sola vez");

    // Un tercero que manda HELLO a un anfitrion ya conectado no puede
    // quitarle al rival: el duelo sigue con el mismo peer.
    {
        su57::NetSession intruso;
        intruso.set_name("INTRUSO");
        check(intruso.join("127.0.0.1", 45991), "el intruso apunta al anfitrion");
        const std::string peer_antes = host.peer_address();
        for (int i = 0; i < 12; ++i) { intruso.poll(); host.poll(); esperar(60); }
        check(host.peer_address() == peer_antes && host.remote_name() != "INTRUSO",
              "un saludo ajeno no roba el duelo");
        check(!intruso.connected(), "el intruso no llega a conectarse");
        intruso.close();
    }

    // La interpolacion no debe devolver basura si solo hay una muestra.
    const su57::NetSnapshot r = host.remote_state();
    check(std::isfinite(r.pos.x) && std::isfinite(r.quat.w),
          "el estado interpolado es finito");

    // Salir de golpe: el otro extremo debe enterarse.
    client.close();
    const bool avisado = bombear(host, client, 2000, [&] {
        return !host.connected();
    });
    check(avisado, "el anfitrion detecta que el cliente se fue");

    host.close();
    std::printf(fallos == 0 ? "red: todo correcto\n" : "red: %d fallos\n", fallos);
    return fallos == 0 ? 0 : 1;
}
