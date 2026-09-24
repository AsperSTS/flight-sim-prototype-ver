// Pruebas de fisica del simulador en C++.
//
// Nacieron como copia de notocar/pygame/tests/smoke.py, y ahora son LA
// referencia: el Python esta congelado y no se mantiene. No verifican
// implementacion sino fisica: que en un viraje a 60 grados salga
// n = 1/cos(60), que la energia se conserve con el motor apagado, que el
// limitador de alfa aguante, que el agua sea solida.
//
// Si un cambio las rompe, el cambio altero la fisica.

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "control/fbw.hpp"
#include "core/dynamics.hpp"
#include "core/environment.hpp"

using namespace su57;

static int fails = 0;
static constexpr double DT = 1.0 / 240.0;

static void check(const std::string& name, bool ok,
                  const std::string& detail = "") {
    std::printf("  [%s] %s%s%s\n", ok ? "OK  " : "FALLA", name.c_str(),
                detail.empty() ? "" : "  ->  ", detail.c_str());
    if (!ok) ++fails;
}

static std::string fmt(const char* f, double a, double b = 0.0) {
    char buf[192];
    std::snprintf(buf, sizeof(buf), f, a, b);
    return buf;
}

// Banco de pruebas: avion + entorno + ley de control, listos para volar.
struct Rig {
    Environment env;
    FlightDynamics dyn;
    FlyByWire fbw;
    ThrustVectoring tvc;
    Controls c;

    explicit Rig(int weather = 0) : dyn(env) {
        env.set_weather(weather);     // 0 = aire en calma
        dyn.reset(true);
    }

    void prime() { dyn.prime(c, tvc); }

    void fly(double seconds) {
        const int n = static_cast<int>(seconds / DT);
        for (int i = 0; i < n; ++i) {
            fbw.update(DT, c.pitch, c.roll, c.yaw, dyn.control_state(),
                       dyn.tel.on_ground);
            dyn.step(DT, c, fbw, tvc);
            if (dyn.crashed) break;
        }
    }
};

// ==========================================================================
static void test_trim() {
    std::printf("\n1. Vuelo estabilizado (FBW manteniendo 1 g)\n");
    Rig R;
    R.c.throttle = 0.72;
    R.c.gear = 0.0;
    R.prime();
    R.fly(25.0);
    const Telemetry& t = R.dyn.tel;
    check("no se ha estrellado", !R.dyn.crashed, R.dyn.crash_reason);
    check("nz cerca de 1 g", t.nz > 0.85 && t.nz < 1.15, fmt("nz=%.3f", t.nz));
    check("cabeceo acotado", std::fabs(t.pitch * R2D) < 15.0,
          fmt("pitch=%+.1f gr", t.pitch * R2D));
    check("altitud conservada", std::fabs(t.altitude - 2600.0) < 400.0,
          fmt("h=%.0f m", t.altitude));
    check("alfa razonable", t.alpha * R2D > 0.0 && t.alpha * R2D < 12.0,
          fmt("alfa=%+.2f gr", t.alpha * R2D));
    check("sin derrape", std::fabs(t.beta * R2D) < 1.5,
          fmt("beta=%+.2f gr", t.beta * R2D));
    check("sustentacion ~ peso",
          std::fabs(t.lift - t.weight) / t.weight < 0.25,
          fmt("L=%.0f kN  W=%.0f kN", t.lift / 1000.0, t.weight / 1000.0));
}

// La identidad mas limpia de toda la mecanica del vuelo. Si sale, el reparto
// de fuerzas (sustentacion, peso, centripeta) es correcto.
static void test_turn() {
    std::printf("\n2. Viraje nivelado y relacion centripeta\n");
    Rig R;
    R.c.throttle = 0.95;
    R.c.gear = 0.0;
    R.prime();
    R.fly(8.0);

    // Alabear hasta 60 grados y ahi parar: el FBW compensa el viraje solo
    const double target = 60.0 * D2R;
    const int n = static_cast<int>(14.0 / DT);
    for (int i = 0; i < n; ++i) {
        const double err = target - R.dyn.tel.roll;
        R.c.roll = clampd(err * 3.0, -1.0, 1.0);
        R.fbw.update(DT, R.c.pitch, R.c.roll, R.c.yaw, R.dyn.control_state(),
                     R.dyn.tel.on_ground);
        R.dyn.step(DT, R.c, R.fbw, R.tvc);
    }
    R.c.roll = 0.0;
    R.fly(8.0);

    const Telemetry& t = R.dyn.tel;
    const double bank = std::fabs(t.roll * R2D);
    check("mantiene 60 gr de alabeo", bank > 48.0 && bank < 72.0,
          fmt("alabeo=%.1f gr", bank));
    check("hay fuerza centripeta", t.centripetal > 1e5,
          fmt("Fc=%.0f kN", t.centripetal / 1000.0));
    check("radio de viraje plausible",
          t.turn_radius > 500.0 && t.turn_radius < 20000.0,
          fmt("R=%.0f m", t.turn_radius));
    // n = 1/cos(phi): la identidad exacta del viraje nivelado
    const double n_theory = 1.0 / std::max(std::cos(t.roll), 0.05);
    check("n concuerda con 1/cos(alabeo) (+-20%)",
          std::fabs(t.nz - n_theory) / n_theory < 0.20,
          fmt("nz=%.2f  teorico=%.2f", t.nz, n_theory));
    // R = v^2 / (g tan phi)
    const double r_theory =
        t.tas * t.tas / (G0 * std::max(std::fabs(std::tan(t.roll)), 0.02));
    check("R concuerda con v^2/(g tan phi) (+-30%)",
          std::fabs(t.turn_radius - r_theory) / r_theory < 0.30,
          fmt("R=%.0f  teorico=%.0f", t.turn_radius, r_theory));
    check("viraje coordinado (bola centrada)", std::fabs(t.beta * R2D) < 4.0,
          fmt("beta=%+.2f gr", t.beta * R2D));
    check("altitud casi mantenida", std::fabs(t.vs) < 40.0,
          fmt("vs=%+.1f m/s", t.vs));
}

static void test_stall() {
    std::printf("\n3. Entrada en perdida\n");
    Rig R;
    R.fbw.enabled = false;      // sin limitador de alfa
    R.c.throttle = 0.0;
    R.c.gear = 0.0;
    R.c.pitch = 0.45;
    R.prime();
    bool seen = false;
    const int n = static_cast<int>(30.0 / DT);
    for (int i = 0; i < n; ++i) {
        R.fbw.update(DT, R.c.pitch, R.c.roll, R.c.yaw, R.dyn.control_state(),
                     R.dyn.tel.on_ground);
        R.dyn.step(DT, R.c, R.fbw, R.tvc);
        if (R.dyn.tel.stalled) seen = true;
        if (R.dyn.crashed) break;
    }
    check("ha entrado en perdida", seen || R.dyn.tel.stalled,
          fmt("alfa=%.1f gr", R.dyn.tel.alpha * R2D));
    check("pierde altura", R.dyn.tel.vs < 0.0 || R.dyn.crashed,
          fmt("vs=%.1f m/s", R.dyn.tel.vs));
}

static void test_alpha_limiter() {
    std::printf("\n4. Limitador de alfa del fly-by-wire\n");
    Rig R;
    R.c.throttle = 1.0;
    R.c.afterburner = true;
    R.c.gear = 0.0;
    R.c.pitch = 1.0;
    R.prime();
    double peak = 0.0;
    const int n = static_cast<int>(14.0 / DT);
    for (int i = 0; i < n; ++i) {
        R.fbw.update(DT, R.c.pitch, R.c.roll, R.c.yaw, R.dyn.control_state(),
                     R.dyn.tel.on_ground);
        R.dyn.step(DT, R.c, R.fbw, R.tvc);
        peak = std::max(peak, R.dyn.tel.alpha);
    }
    const double lim = R.fbw.alpha_limit * R2D;
    check("alfa por debajo del limite +3 gr", peak * R2D < lim + 3.0,
          fmt("alfa pico=%.1f gr", peak * R2D));
}

static void test_g_limiter() {
    std::printf("\n5. Limitador de factor de carga\n");
    Rig R;
    R.c.throttle = 1.0;
    R.c.afterburner = true;
    R.c.gear = 0.0;
    R.dyn.vel = Vec3{280.0, 0.0, 0.0};
    R.c.pitch = 1.0;
    R.prime();
    double peak = 0.0;
    const int n = static_cast<int>(12.0 / DT);
    for (int i = 0; i < n; ++i) {
        R.fbw.update(DT, R.c.pitch, R.c.roll, R.c.yaw, R.dyn.control_state(),
                     R.dyn.tel.on_ground);
        R.dyn.step(DT, R.c, R.fbw, R.tvc);
        peak = std::max(peak, R.dyn.tel.nz);
    }
    check("nz por debajo de 10.5 g", peak < 10.5, fmt("nz pico=%.2f g", peak));
}

static void test_ground() {
    std::printf("\n6. Reposo en la cubierta\n");
    Rig R;
    R.dyn.reset(false);
    R.c.throttle = 0.0;
    R.c.gear = 1.0;
    R.c.parking_brake = true;
    R.prime();
    R.fly(12.0);
    const Telemetry& t = R.dyn.tel;
    check("sigue en el suelo", t.on_ground);
    check("no se ha estrellado", !R.dyn.crashed, R.dyn.crash_reason);
    check("velocidad casi nula", t.tas < 3.0, fmt("TAS=%.2f m/s", t.tas));
    const double h_ref = R.env.terrain.deck_height(R.dyn.pos.x, R.dyn.pos.y);
    check("altitud estable sobre la cubierta",
          std::fabs(t.altitude - h_ref) < 4.0,
          fmt("h-cubierta=%+.2f m", t.altitude - h_ref));
    check("el tren aguanta el peso",
          std::fabs(t.gear_load - t.weight) / t.weight < 0.2,
          fmt("carga=%.0f kN  peso=%.0f kN", t.gear_load / 1000.0,
              t.weight / 1000.0));
}

// La prueba mas exigente del integrador: sin motor y sin aire, la energia
// especifica e = v^2/2 + g*h debe conservarse EXACTAMENTE. Cualquier deriva
// es error puro de RK4.
static void test_energy() {
    std::printf("\n7. Conservacion de energia (motor y aire apagados)\n");
    Rig R;
    R.dyn.prop.failed[0] = R.dyn.prop.failed[1] = true;
    // Se anula la aerodinamica llevando el avion muy alto y cortando el
    // empuje: a 60 km la densidad es ~1e-4 del nivel del mar.
    R.dyn.pos = Vec3{0.0, 0.0, -60000.0};
    R.dyn.vel = Vec3{300.0, 0.0, -60.0};
    R.c.throttle = 0.0;
    R.c.gear = 0.0;
    R.prime();

    double e0 = -1.0, err = 0.0;
    const int n = static_cast<int>(30.0 / DT);
    for (int i = 0; i < n; ++i) {
        R.fbw.update(DT, 0.0, 0.0, 0.0, R.dyn.control_state(), false);
        R.dyn.step(DT, R.c, R.fbw, R.tvc);
        const double v = glm::length(R.dyn.vel);
        const double e = 0.5 * v * v + G0 * (-R.dyn.pos.z);
        if (e0 < 0.0) e0 = e;
        else err = std::max(err, std::fabs(e - e0) / e0);
    }
    check("energia conservada mejor que 0.5%", err < 0.005,
          fmt("deriva max=%.4f %%", err * 100.0));
}

static void test_numerics() {
    std::printf("\n8. Robustez numerica (mandos agresivos + turbulencia)\n");
    Rig R(4);            // tormenta
    R.c.throttle = 1.0;
    R.c.afterburner = true;
    R.c.gear = 0.0;
    R.prime();
    bool bad = false;
    unsigned seed = 7;
    const int n = static_cast<int>(60.0 / DT);
    for (int i = 0; i < n; ++i) {
        if (i % 60 == 0) {
            // Generador propio: no hace falta que coincida con Python, aqui
            // solo se comprueba que nada explota.
            seed = seed * 1103515245u + 12345u;
            R.c.pitch = ((seed >> 16) & 0x7FFF) / 16383.5 - 1.0;
            seed = seed * 1103515245u + 12345u;
            R.c.roll = ((seed >> 16) & 0x7FFF) / 16383.5 - 1.0;
            seed = seed * 1103515245u + 12345u;
            R.c.yaw = ((seed >> 16) & 0x7FFF) / 16383.5 - 1.0;
        }
        R.fbw.update(DT, R.c.pitch, R.c.roll, R.c.yaw, R.dyn.control_state(),
                     R.dyn.tel.on_ground);
        R.dyn.step(DT, R.c, R.fbw, R.tvc);
        if (!std::isfinite(R.dyn.pos.x) || !std::isfinite(R.dyn.vel.x)
            || !std::isfinite(R.dyn.quat.w) || !std::isfinite(R.dyn.omega.x))
            bad = true;
    }
    const double qn = std::sqrt(R.dyn.quat.w * R.dyn.quat.w
                                + R.dyn.quat.x * R.dyn.quat.x
                                + R.dyn.quat.y * R.dyn.quat.y
                                + R.dyn.quat.z * R.dyn.quat.z);
    check("sin NaN ni infinitos", !bad);
    check("cuaternion normalizado", std::fabs(qn - 1.0) < 1e-6,
          fmt("|q|=%.9f", qn));
    check("velocidad acotada", glm::length(R.dyn.vel) < 900.0);
}

// ==========================================================================
// 9. Prestaciones: velocidad punta y autonomia con postcombustion.
//
// Existe por un bug concreto. El consumo especifico venia del catalogo en
// kg/(kgf*h) y se convertia a kg/(N*s) dividiendo solo por 3600, sin dividir
// por g: el avion gastaba 9.8 veces de mas y vaciaba los depositos en 38
// segundos. Desde fuera no parecia un fallo de combustible, parecia que el
// motor tenia un tope de 600 km/h, porque el avion llegaba seco a mitad de
// trayecto y nunca se le veia acelerar mas.
//
// Un error de unidades no se delata solo: no lanza excepciones ni produce
// NaN, produce un avion que vuela pero mal. La unica defensa es comprobar el
// numero contra la realidad, que es lo que hace esta prueba.
void test_performance() {
    std::printf("\n9. Prestaciones con postcombustion\n");
    Rig R;
    R.dyn.pos.z = -11000.0;
    R.c.throttle = 1.0;
    R.c.afterburner = true;
    R.prime();

    // Piloto automatico de altitud. Sin el, la prueba no mide nada
    // repetible: la ley de mandos solo sostiene 1 g, asi que el exceso de
    // empuje se reparte entre subir y acelerar segun la actitud con la que
    // se arranque, y el mismo avion da Mach 1.5 o Mach 2.2 segun el humor
    // del primer segundo. La velocidad punta es, por definicion, en vuelo
    // HORIZONTAL: hay que fijar la altitud para medirla.
    // 11 km, que es donde se mide la velocidad punta de catalogo de cualquier
    // caza. No es un capricho: abajo la limita la presion dinamica, no el
    // empuje. A 6 km este mismo avion se queda en Mach 1.34 con el motor al
    // tope, y esta bien que asi sea; el aire es ocho veces mas denso.
    const double ALT = 11000.0;
    double vmax = 0.0, mmax = 0.0;
    const int n = static_cast<int>(300.0 / DT);
    for (int i = 0; i < n && !R.dyn.crashed; ++i) {
        R.c.throttle = 1.0;
        R.c.afterburner = true;
        // Proporcional al error de altura, amortiguado con la velocidad
        // vertical. El termino de amortiguamiento es lo que evita que entre
        // en fugoide y oscile en vez de estabilizarse.
        R.c.pitch = clampd(0.0035 * (ALT - R.dyn.tel.altitude)
                           - 0.055 * R.dyn.tel.vs, -0.6, 0.6);
        R.fbw.update(DT, R.c.pitch, R.c.roll, R.c.yaw, R.dyn.control_state(),
                     R.dyn.tel.on_ground);
        R.dyn.step(DT, R.c, R.fbw, R.tvc);
        vmax = std::max(vmax, R.dyn.tel.tas);
        mmax = std::max(mmax, R.dyn.tel.mach);
    }
    check("mantiene la altitud de ensayo", std::fabs(R.dyn.tel.altitude - ALT) < 400.0,
          fmt("%.0f m (objetivo %.0f)", R.dyn.tel.altitude, ALT));

    // El umbral es 1.5, no 2.0, y conviene explicar por que.
    //
    // El modelo sostiene Mach 1.72 en vuelo HORIZONTAL a 11 km. La cifra de
    // catalogo del Su-57, Mach 2, es de PUNTA: se alcanza en ascenso, dejando
    // que el avion cambie altura por velocidad, y este mismo modelo llega a
    // Mach 2.18 subiendo hasta 12.5 km. Son dos numeros distintos y los dos
    // son ciertos.
    //
    // Podria haber subido el empuje o bajado la resistencia de onda hasta que
    // el vuelo horizontal diera 2.0 clavado. Seria ajustar el modelo para que
    // cuadre con el folleto en vez de con la fisica, y a cambio el avion
    // aceleraria de mas en todo lo demas. El umbral se pone donde detecta la
    // regresion (con el bug de unidades daba Mach 0.5) sin exigir un numero
    // que el modelo no tiene por que dar.
    check("supera Mach 1.5 en vuelo horizontal", mmax >= 1.5,
          fmt("Mach max=%.2f  alt=%.0f m", mmax, R.dyn.tel.altitude));
    check("no supera Mach 2.6", mmax < 2.6, fmt("Mach max=%.2f", mmax));

    // Cinco minutos de postcombustion continua sin quedarse seco. Un caza
    // real da entre cinco y diez; agotarlos en 38 s era el sintoma del bug.
    check("aguanta 300 s de postcombustion", R.dyn.fuel > 0.0,
          fmt("quedan %.0f kg de %.0f", R.dyn.fuel,
              CFG.fuel_capacity * 0.8));

    // Consumo instantaneo en un intervalo razonable. Dos AL-41F1 a tope
    // gastan del orden de 15-25 kg/s contando el efecto ram.
    const double flow = R.dyn.tel.fuel_flow;
    check("consumo entre 5 y 40 kg/s", flow > 5.0 && flow < 40.0,
          fmt("%.1f kg/s", flow));
}

// ==========================================================================
// Despegue completo desde la cubierta. Faltaba aqui aunque existia en el
// Python, y por eso no se vio una regresion: al hacer solida la superficie
// del mar, el choque contra el agua se comprobo mezclando el contacto del
// PRINCIPIO del paso con la posicion del FINAL, y en el paso en que el avion
// cruzaba la proa eso estrellaba todos los despegues. El Python lo cazo.
void test_takeoff() {
    std::printf("\n10. Despegue completo desde la cubierta\n");
    Rig R;
    R.dyn.reset(false);
    R.c.throttle = 1.0;
    R.c.afterburner = true;
    R.c.gear = 1.0;
    R.c.flaps = 1.0;
    R.prime();
    // Carrera hasta la velocidad de rotacion
    for (int i = 0; i < static_cast<int>(14.0 / DT); ++i) {
        R.fly(DT);
        if (R.dyn.tel.tas > 72.0) break;
    }
    const double v_rot = R.dyn.tel.tas;
    R.c.pitch = 0.42;
    R.fly(16.0);
    const Telemetry& t = R.dyn.tel;
    check("ha despegado", !t.on_ground && t.agl > 25.0,
          fmt("AGL=%.0f m  vs=%+.1f m/s", t.agl, t.vs));
    check("velocidad de rotacion plausible", v_rot > 55.0 && v_rot < 130.0,
          fmt("V rotacion=%.0f kt", v_rot * 1.94384));
    check("no se ha estrellado", !R.dyn.crashed, R.dyn.crash_reason);
}

// ==========================================================================
// El mar es una superficie, no el fondo. Antes el avion podia hundirse hasta
// -90 m y solo chocaba al tocar el lecho marino.
void test_water() {
    std::printf("\n11. El agua es solida\n");
    Rig R;
    R.dyn.pos.z = -60.0;             // 60 m sobre el mar
    R.c.throttle = 0.0;
    R.c.gear = 0.0;
    R.c.pitch = -0.35;
    R.prime();
    double min_alt = 1e9;
    for (int i = 0; i < static_cast<int>(30.0 / DT) && !R.dyn.crashed; ++i) {
        R.fly(DT);
        min_alt = std::min(min_alt, R.dyn.tel.altitude);
    }
    check("choca contra el agua", R.dyn.crashed
          && R.dyn.crash_reason == "Impacto contra el agua", R.dyn.crash_reason);
    check("no se hunde bajo la superficie", min_alt > -1.0,
          fmt("altitud minima=%.1f m", min_alt));
    check("AGL sobre el mar medida al agua", std::fabs(R.dyn.tel.agl
          - R.dyn.tel.altitude) < 1e-6 || R.dyn.crashed,
          fmt("agl=%.1f alt=%.1f", R.dyn.tel.agl, R.dyn.tel.altitude));
}

// ==========================================================================
int main() {
    std::printf("==============================================================\n");
    std::printf("  Su-57 C++ · comprobaciones de fisica\n");
    std::printf("==============================================================\n");
    test_trim();
    test_turn();
    test_stall();
    test_alpha_limiter();
    test_g_limiter();
    test_ground();
    test_energy();
    test_numerics();
    test_performance();
    test_takeoff();
    test_water();
    std::printf("\n==============================================================\n");
    if (fails) {
        std::printf("  %d comprobaciones fallidas\n", fails);
        return 1;
    }
    std::printf("  Todas las comprobaciones pasan.\n");
    return 0;
}
