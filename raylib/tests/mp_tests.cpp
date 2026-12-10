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

// Cooperativo: el anfitrion simula bots y SAM contra los DOS pilotos, y el
// invitado los ve, les dispara y recibe dano de ellos por la red.
void prueba_cooperativo() {
    constexpr std::uint16_t PORT = 45994;
    su57::Simulator host;
    su57::Simulator client;
    host.weapons.init_sams(host.env.terrain);
    client.weapons.init_sams(client.env.terrain);
    host.net.set_mode(su57::NetMode::COOP);
    check(host.net.host(PORT), "coop: el anfitrion abre el puerto");
    check(client.net.join("127.0.0.1", PORT), "coop: el cliente se une");
    bool ok = false;
    for (int i = 0; i < 200 && !ok; ++i) {
        host.net.poll();
        client.net.poll();
        ok = host.net.connected() && client.net.connected();
        esperar(5);
    }
    check(ok, "coop: conectan");
    check(client.net.mode() == su57::NetMode::COOP, "coop: el invitado aprende el modo");

    host.start_net();
    client.start_net();
    int bots_host = 0;
    for (const su57::Bandit& b : host.weapons.bandits)
        if (!b.remote && !b.ally) ++bots_host;
    check(bots_host > 0, "coop: el anfitrion tiene bots");
    check(!host.weapons.sams.empty(), "coop: hay defensas antiaereas");
    check(client.weapons.passive, "coop: el invitado no simula la IA");

    correr(host, client, 90);
    int bots_cli = 0;
    for (const su57::Bandit& b : client.weapons.bandits)
        if (b.remote && b.net_id >= 100 && b.alive) ++bots_cli;
    check(bots_cli == bots_host, "coop: el invitado ve los mismos bots");
    bool companero_aliado = false;
    for (const su57::Bandit& b : client.weapons.bandits)
        if (b.remote && b.net_id == 0 && b.friendly) companero_aliado = true;
    check(companero_aliado, "coop: el companero se ve como aliado");

    // El invitado derriba un bot: el impacto viaja como BOT_HIT y el
    // anfitrion lo cuenta.
    const int kills_antes = host.weapons.kills_air;
    for (const su57::Bandit& b : client.weapons.bandits) {
        if (!(b.remote && b.net_id >= 100 && b.alive)) continue;
        su57::Missile m;
        m.pos = b.pos;
        m.vel = su57::Vec3{300.0, 0.0, 0.0};
        m.owner = 0;
        client.weapons.missiles.push_back(m);
        break;
    }
    correr(host, client, 60);
    check(host.weapons.kills_air > kills_antes,
          "coop: el derribo del invitado suma en el anfitrion");

    // Un bot dispara al invitado: el anfitrion lo confirma y el invitado
    // resta casco.
    const float hull = client.weapons.hull;
    {
        // Donde el anfitrion VE al invitado (llega con retraso de red), no
        // donde esta de verdad: el impacto se decide con lo que ve el anfitrion.
        su57::Bullet b;
        b.pos = host.peer_dyn_.pos;
        b.prev = host.peer_dyn_.pos;
        b.vel = su57::Vec3{0.0, 0.0, 0.0};
        b.owner = 1;
        host.weapons.bullets.push_back(b);
    }
    correr(host, client, 60);
    check(client.weapons.hull < hull - 1.0, "coop: el fuego de un bot hiere al invitado");

    client.net.close();
    host.net.close();
}

}  // namespace

int main() {
    prueba_cooperativo();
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

    // Trazadoras: el estado con el gatillo apretado se manda por la sesion
    // real y el cliente tiene que generar balas visuales, sin dano local.
    // No se llama a host.update() a proposito: el gatillo se acciona desde
    // el teclado y aqui no hay ventana, asi que el estado se inyecta.
    su57::NetSnapshot disparando;
    disparando.pos = host.dyn.pos;
    disparando.quat = host.dyn.quat;
    disparando.vel = su57::Vec3{220.0, 0.0, 0.0};
    disparando.alive = true;
    disparando.firing = true;
    for (int i = 0; i < 40; ++i) {
        host.net.send_state(disparando);
        client.update(FRAME);
        esperar(20);
    }
    bool tracers = false;
    for (const su57::Bullet& b : client.weapons.bullets)
        if (b.visual && b.owner == 3) tracers = true;
    check(tracers, "las trazadoras del rival se dibujan en el otro equipo");

    // Derribo y reaparicion: si el cliente cae, a los 5 s vuelve al aire.
    client.weapons.hull = 1.0;
    client.weapons.apply_remote_hit(50.0, client.dyn.pos, client.dyn);
    correr(host, client, 10);
    check(client.dyn.crashed, "el cliente cae al recibir dano letal");
    correr(host, client, 380);       // ~6.3 s: debe haber reaparecido
    check(!client.dyn.crashed, "el cliente reaparece solo");
    check(client.weapons.hull > 90.0, "reaparece con el casco entero");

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
