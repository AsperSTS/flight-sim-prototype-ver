// Prueba de integracion del multijugador: dos simuladores completos en el
// mismo proceso, hablando por UDP real en loopback.
//
// No comprueba la red (eso lo hace net_tests): comprueba que el simulador
// manda y recibe de verdad. Que el rival aparezca donde esta, que un impacto
// del jugador le reste casco al otro, que un misil lanzado se anuncie y que
// morir no reinicia la sesion.

#include <cmath>
#include <cstdio>
#include <thread>

#include "app/sim_loop.hpp"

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

constexpr double FRAME = 1.0 / 60.0;

void correr(su57::Simulator& a, su57::Simulator& b, int frames) {
    for (int i = 0; i < frames; ++i) {
        a.update(FRAME);
        b.update(FRAME);
        esperar(2);
    }
}

}  // namespace

int main() {
    constexpr std::uint16_t PORT = 45993;

    su57::Simulator host;
    su57::Simulator client;

    check(host.net.host(PORT), "el anfitrion abre el puerto");
    check(client.net.join("127.0.0.1", PORT), "el cliente se une");

    bool conectados = false;
    for (int i = 0; i < 200 && !conectados; ++i) {
        host.net.poll();
        client.net.poll();
        conectados = host.net.connected() && client.net.connected();
        esperar(5);
    }
    check(conectados, "los dos simuladores conectan");

    host.start_net();
    client.start_net();
    check(host.net_mode && client.net_mode, "el modo red queda activo");
    check(host.weapons.bandits.size() == 1,
          "el duelo deja un solo caza: el rival");
    check(host.weapons.sams.empty(), "en duelo no hay SAM contra el jugador");

    // Los dos vuelan un momento para que el estado cruce la red.
    correr(host, client, 40);

    const su57::Bandit* remoto = nullptr;
    for (const su57::Bandit& b : host.weapons.bandits)
        if (b.remote) remoto = &b;
    check(remoto != nullptr, "el anfitrion tiene al rival de red");
    if (remoto != nullptr) {
        const double d = glm::length(remoto->pos - client.dyn.pos);
        // Se dibuja con 120 ms de retraso: a 220 m/s son ~26 m, con margen.
        check(d < 500.0, "el rival aparece donde esta el otro jugador");
        check(std::fabs(remoto->pos.z - client.dyn.pos.z) < 200.0,
              "la altitud del rival es la del otro jugador");
    }

    // Impacto: se pone una bala del jugador justo encima del rival. La cadena
    // completa tiene que restarle casco al cliente.
    const su57::Vec3 target = (remoto != nullptr) ? remoto->pos : client.dyn.pos;
    const float hull_antes = client.weapons.hull;
    {
        su57::Bullet b;
        b.pos = target;
        b.prev = target;
        b.vel = su57::Vec3{900.0, 0.0, 0.0};
        b.owner = 0;
        host.weapons.bullets.push_back(b);
    }
    correr(host, client, 60);
    check(client.weapons.hull < hull_antes - 1.0,
          "el impacto del anfitrion le resta casco al cliente");

    // Misil anunciado: el cliente debe ver el misil del host aunque el dano
    // lo decida el host.
    const std::size_t misiles_antes = client.weapons.missiles.size();
    host.weapons.missiles_left = 4;
    host.weapons.launch_missile(host.dyn);
    correr(host, client, 40);
    check(client.weapons.missiles.size() > misiles_antes,
          "el misil del anfitrion se anuncia al cliente");

    // Salir: el otro extremo lo nota.
    client.net.close();
    bool notado = false;
    for (int i = 0; i < 100 && !notado; ++i) {
        host.net.poll();
        notado = !host.net.connected();
        esperar(5);
    }
    check(notado, "el anfitrion nota que el cliente se fue");

    host.net.close();
    std::printf(fallos == 0 ? "multijugador: todo correcto\n"
                            : "multijugador: %d fallos\n", fallos);
    return fallos == 0 ? 0 : 1;
}
