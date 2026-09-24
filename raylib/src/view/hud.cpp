#include "view/hud.hpp"

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "app/sim_loop.hpp"
#include "view/theme.hpp"

namespace su57 {
namespace {

// Ancho del panel y desplazamiento de tamano de letra, fijados al empezar
// cada cuadro desde el Hud. Son de archivo y no parametros porque los usan
// las tres docenas de primitivas de dibujo de abajo, y pasarlos a mano por
// todas seria ruido sin informacion.
int W = Hud::PANEL_W;
int g_fs = 0;

int mt(const char* s, int size) { return MeasureText(s, size + g_fs); }
void txt(int x, int y, const char* s, int size, Color c) {
    DrawText(s, x, y, size + g_fs, c);
}
void txt_right(int right, int y, const char* s, int size, Color c) {
    DrawText(s, right - mt(s, size), y, size + g_fs, c);
}
// Formateo con comprobacion del compilador.
//
// Antes eran f1(fmt, double) y f2(fmt, double, double): todo argumento se
// convertia a double por el camino. Con un formato "%d" eso es un
// comportamiento indefinido que el compilador no puede ver, porque el
// formato no llega literal a snprintf. En ARM64 el double viaja en un
// registro de coma flotante y "%d" lee uno entero, asi que el panel de
// armamento marcaba "0 tiros" y "0 misiles" con el arma llena.
//
// Variadicas y con el atributo `format`, el tipo real de cada argumento se
// conserva y clang comprueba cada llamada contra su formato.
__attribute__((format(printf, 1, 2)))
std::string f1(const char* fmt, ...) {
    char b[128];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    return b;
}
__attribute__((format(printf, 1, 2)))
std::string f2(const char* fmt, ...) {
    char b[128];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    return b;
}
// raylib 5.0 no trae ColorIsEqual (llego en la 5.5) y aqui hace falta para
// distinguir los avisos rojos, que parpadean, de los ambar, que no.
bool same(Color a, Color b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

}  // namespace

// --------------------------------------------------------------------------
int Hud::row(int y, const char* label, const char* value, const char* unit,
             Color col) {
    txt(16, y, label, 11, theme::STEEL);
    txt_right(W - 58, y - 1, value, 13, col);
    if (unit && unit[0]) txt(W - 52, y + 2, unit, 9, theme::STEEL_DIM);
    // El paso de linea CRECE con la letra. Era fijo en 15 px y el valor se
    // escribe a 13 + aumento: con el aumento por defecto (+3) cada fila
    // dibujaba 16 px de texto en 15 de sitio y pisaba a la siguiente.
    return y + 15 + g_fs;
}

int Hud::vec_row(int y, Color c, const char* label, const char* value,
                 const char* unit) {
    // La muestra de color permite cruzar el numero del panel con la flecha
    // dibujada en 3D de un vistazo.
    DrawRectangle(16, y + 3, 12, 6, c);
    txt(34, y, label, 11, theme::STEEL);
    txt_right(W - 58, y - 1, value, 13, c);
    if (unit && unit[0]) txt(W - 52, y + 2, unit, 9, theme::STEEL_DIM);
    return y + 15 + g_fs;
}

int Hud::section(int y, const char* num, const char* title) {
    // Bloque invertido: la marca visual mas fuerte del panel, y por eso solo
    // la llevan los encabezados de seccion.
    const int tw = mt(num, 12) + 8;
    const int bh = 15 + g_fs;      // el bloque tiene que contener la letra
    DrawRectangle(16, y, tw, bh, theme::PHOS);
    txt(20, y + 1, num, 12, theme::VOID_);
    txt(16 + tw + 6, y + 1, title, 12, theme::PHOS);
    const int lx = 16 + tw + 6 + mt(title, 12) + 6;
    DrawRectangle(lx, y + bh / 2, W - 20 - lx, 1, theme::PHOS_LOW);
    return y + 20 + g_fs;
}

int Hud::note(int y, const char* line) {
    txt(16, y, line, 9, theme::PHOS_DIM);
    return y + 11 + g_fs;
}

void Hud::seg_bar(int x, int y, int w, double frac, Color col, double warn,
                  int segments, int h) {
    // Barra de segmentos discretos, tipo vumetro de diodos: se lee de un
    // golpe y no finge una precision que el dato no tiene.
    // El hueco entre segmentos es lo que hace que la barra se LEA como
    // diodos y no como una linea de color continua.
    constexpr int GAP = 2;
    const double sw = (w - GAP * (segments - 1)) / static_cast<double>(segments);
    const int lit = static_cast<int>(std::round(clampd(frac, 0.0, 1.0) * segments));
    const int warn_seg = static_cast<int>(warn * segments);
    for (int i = 0; i < segments; ++i) {
        const int px = x + static_cast<int>(i * (sw + GAP));
        Color c;
        if (i < lit)
            c = (i >= warn_seg) ? theme::RED_
              : ((i >= warn_seg * 0.8) ? theme::AMBER : col);
        else
            c = (i < warn_seg) ? theme::PHOS_LOW : theme::RED_DIM;
        DrawRectangle(px, y, std::max(1, static_cast<int>(sw)), h, c);
    }
}

void Hud::center_bar(int x, int y, int w, double frac, Color col) {
    const int mid = x + w / 2;
    DrawRectangle(x, y, w, 4, theme::PHOS_LOW);
    DrawRectangle(mid, y - 2, 1, 8, theme::STEEL);
    const int px = static_cast<int>(clampd(frac, -1.0, 1.0) * (w / 2));
    if (px >= 0) DrawRectangle(mid, y, std::max(1, px), 4, col);
    else DrawRectangle(mid + px, y, std::max(1, -px), 4, col);
}

// --------------------------------------------------------------------------
void Hud::basics(const Telemetry& t, const UnitSystem& u, int& y) {
    y = section(y, "01", "ESTADO");
    y = row(y, "VEL. INDICADA  CAS", f1("%6.0f", u.spd(t.cas)).c_str(),
            u.speed_l, theme::CYAN_);
    y = row(y, "VEL. VERDADERA TAS", f1("%6.0f", u.spd(t.tas)).c_str(),
            u.speed_l, theme::CYAN_);
    const Color mc = t.mach > 2.0 ? theme::RED_
                   : (t.mach > 1.0 ? theme::AMBER : theme::PHOS);
    y = row(y, "NUMERO DE MACH", f1("%6.3f", t.mach).c_str(), "", mc);
    y = row(y, "ALTITUD MSL", f1("%6.0f", u.alt(t.altitude)).c_str(),
            u.alt_l, theme::PHOS);
    const Color ac = (t.agl < 150 && t.vs < -5) ? theme::RED_ : theme::PHOS;
    y = row(y, "ALTURA SOBRE SUELO", f1("%6.0f", u.alt(t.agl)).c_str(),
            u.alt_l, ac);
    y = row(y, "VEL. VERTICAL", f1("%+6.0f", u.vs(t.vs)).c_str(), u.vs_l,
            t.vs > -1 ? theme::PHOS : theme::AMBER);
    double hdg = std::fmod(t.yaw * R2D + 360.0, 360.0);
    y = row(y, "RUMBO", f1("%6.1f", hdg).c_str(), "gr", theme::PHOS);
    y = row(y, "ALABEO / CABECEO",
            f2("%+4.0f %+4.0f", t.roll * R2D, t.pitch * R2D).c_str(), "gr",
            theme::PHOS);
    y += 7;
}

void Hud::page_forces(const Telemetry& t, int& y) {
    y = section(y, "02", "FUERZAS SOBRE EL AVION");
    y = vec_row(y, theme::C_LIFT,   "SUSTENTACION  L", f1("%8.1f", t.lift / 1000).c_str(), "kN");
    y = vec_row(y, theme::C_DRAG,   "RESISTENCIA   D", f1("%8.1f", t.drag / 1000).c_str(), "kN");
    y = vec_row(y, theme::C_THRUST, "EMPUJE        T", f1("%8.1f", t.thrust / 1000).c_str(), "kN");
    y = vec_row(y, theme::C_WEIGHT, "PESO          W", f1("%8.1f", t.weight / 1000).c_str(), "kN");
    y = vec_row(y, theme::C_CENTRI, "CENTRIPETA    Fc", f1("%8.1f", t.centripetal / 1000).c_str(), "kN");
    y = vec_row(y, theme::C_NET,    "RESULTANTE    F", f1("%8.1f", t.net_force / 1000).c_str(), "kN");
    y += 3;
    // "L>W sube" es falso en cuanto hay alabeo: a 60 grados L = 2W y el
    // avion no sube, solo vira. Cuenta la parte VERTICAL de la sustentacion,
    // y a lo largo de la trayectoria la gravedad tambien tira hacia atras.
    y = note(y, "VERTICAL: L COS(ALABEO) CONTRA W");
    y = note(y, "TRAYECTORIA: T CONTRA D + W SEN(GAMMA)");
    y = note(y, "Fc CURVA LA TRAYECTORIA");
    y += 5;

    y = section(y, "03", "FACTOR DE CARGA   n = F/W");
    const Color nc = (t.nz > CFG.n_limit_pos || t.nz < CFG.n_limit_neg)
                     ? theme::RED_
                     : ((t.nz > 7.0 || t.nz < -2.0) ? theme::AMBER : theme::PHOS);
    y = row(y, "VERTICAL nz · LO QUE SIENTES", f1("%+6.2f", t.nz).c_str(), "g", nc);
    seg_bar(16, y, W - 74, std::fabs(t.nz) / 9.5, theme::PHOS,
            CFG.n_limit_pos / 9.5);
    y += 12;
    y = row(y, "LONGITUDINAL nx", f1("%+6.2f", t.nx).c_str(), "g", theme::PHOS);
    y = row(y, "LATERAL ny · DERRAPE", f1("%+6.2f", t.ny).c_str(), "g",
            std::fabs(t.ny) > 0.25 ? theme::AMBER : theme::PHOS);
    y += 2;
    // "Pesa como": la masa sigue siendo 80 kg, lo que cambia es el peso
    // aparente. Confundir las dos cosas es justo lo que la nota explica.
    y = note(y, f2("A %+.1f G UN PILOTO DE 80 KG PESA COMO %.0f KG",
                   t.nz, std::fabs(t.nz) * 80).c_str());
    y = note(y, "EL CUERPO NO DISTINGUE G DE GRAVEDAD");
    y += 5;

    y = section(y, "04", "TIERRA EN ROTACION");
    y = row(y, "FUERZA DE CORIOLIS", f1("%8.1f", t.coriolis).c_str(), "N",
            theme::CYAN_);
    const double g_local = G0 * (1.0 - 2.0 * t.altitude / 6.371e6);
    y = row(y, "GRAVEDAD LOCAL", f1("%8.5f", g_local).c_str(), "m/s2",
            theme::CYAN_);
    y = note(y, "CORIOLIS DESVIA A LA DERECHA EN EL HEMISFERIO N");
    {
        // Sin corregir, la trayectoria es un arco de radio v / (2 Omega sen
        // lat): a 900 km/h y 45 grados, unos 2 400 km. Lo que se aparta a lo
        // largo de 1 000 km es r (1 - cos(L/r)). La nota antigua decia
        // "varios km"; son cerca de doscientos, y dependen de la velocidad.
        const double v = std::max(t.tas, 60.0);
        const double r = v / (2.0 * 7.2921e-5 * std::sin(45.0 * D2R));
        const double L = 1.0e6;
        const double d = (L / r < M_PI) ? r * (1.0 - std::cos(L / r)) : 2.0 * r;
        y = note(y, f1("SIN CORREGIR SE DESVIA %.0f KM CADA 1000 KM", d / 1000.0)
                        .c_str());
    }
}

void Hud::page_aero(const Telemetry& t, int& y) {
    y = section(y, "02", "ANGULOS AERODINAMICOS");
    const double a = t.alpha * R2D;
    const Color ac = t.stalled ? theme::RED_
                   : (a > 22 ? theme::AMBER : theme::PHOS);
    y = row(y, "ANGULO DE ATAQUE  ALFA", f1("%+6.2f", a).c_str(), "gr", ac);
    seg_bar(16, y, W - 74, clampd(std::fabs(a) / 42.0, 0, 1), theme::PHOS, 0.67);
    y += 12;
    y = row(y, "DERRAPE  BETA", f1("%+6.2f", t.beta * R2D).c_str(), "gr",
            std::fabs(t.beta * R2D) > 8 ? theme::AMBER : theme::PHOS);
    y = row(y, "TRAYECTORIA  GAMMA", f1("%+6.2f", t.gamma * R2D).c_str(), "gr",
            theme::CYAN_);
    y = note(y, "ALFA = ANGULO ENTRE EL MORRO Y EL VIENTO RELATIVO");
    y += 5;

    y = section(y, "03", "COEFICIENTES");
    y = row(y, "SUSTENTACION  CL", f1("%7.3f", t.CL).c_str(), "", theme::C_LIFT);
    y = row(y, "RESISTENCIA   CD", f1("%7.4f", t.CD).c_str(), "", theme::C_DRAG);
    y = row(y, "  PARASITA  FRICCION+FORMA", f1("%7.4f", t.CD_para).c_str(), "", theme::STEEL);
    y = row(y, "  INDUCIDA  PRECIO DE SUSTENTAR", f1("%7.4f", t.CD_ind).c_str(), "", theme::STEEL);
    y = row(y, "  DE ONDA   CHOQUE SUPERSONICO", f1("%7.4f", t.CD_wave).c_str(), "",
            t.CD_wave > 0.01 ? theme::AMBER : theme::STEEL);
    y = row(y, "EFICIENCIA  L/D", f1("%7.2f", t.ld_ratio).c_str(), "",
            t.ld_ratio > 8 ? theme::PHOS : theme::AMBER);
    y += 5;

    y = section(y, "04", "EL AIRE");
    y = row(y, "PRESION DINAMICA  q", f1("%7.2f", t.qbar / 1000).c_str(), "kPa",
            t.over_q ? theme::RED_ : theme::CYAN_);
    seg_bar(16, y, W - 74, t.qbar / (CFG.q_limit * 1.25), theme::CYAN_, 0.80);
    y += 12;
    y = row(y, "DENSIDAD  RHO", f1("%7.4f", t.rho).c_str(), "kg/m3", theme::CYAN_);
    y = row(y, "TEMPERATURA", f1("%+7.1f", t.temp - 273.15).c_str(), "C", theme::CYAN_);
    y = row(y, "VEL. DEL SONIDO", f1("%7.1f", t.sound).c_str(), "m/s", theme::CYAN_);
    y = row(y, "EFECTO SUELO 1=SIN EFECTO", f1("%7.3f", t.ground_effect).c_str(), "",
            t.ground_effect < 0.98 ? theme::PHOS : theme::STEEL);
    y = vec_row(y, theme::C_WIND, "VIENTO N/E",
                f2("%+.0f %+.0f", t.wind_ned.x, t.wind_ned.y).c_str(), "m/s");
    y = note(y, "q = 1/2 RHO V^2 . TODA FUERZA AERODINAMICA");
    y = note(y, "ES PROPORCIONAL A q. ES LA MONEDA DEL VUELO.");
}

void Hud::page_energy(const Telemetry& t, const UnitSystem& u, int& y) {
    y = section(y, "02", "ENERGIA");
    y = row(y, "ALTURA DE ENERGIA  He", f1("%8.0f", u.alt(t.energy_height)).c_str(),
            u.alt_l, theme::CYAN_);
    y = row(y, "POT. ESPECIFICA  Ps", f1("%+8.0f", u.vs(t.ps)).c_str(), u.vs_l,
            t.ps > 0 ? theme::PHOS : theme::RED_);
    const double ke = 0.5 * t.mass * t.tas * t.tas, pe = t.mass * G0 * t.altitude;
    y = row(y, "ENERGIA CINETICA", f1("%8.2f", ke / 1e6).c_str(), "MJ", theme::AMBER);
    y = row(y, "ENERGIA POTENCIAL", f1("%8.2f", pe / 1e6).c_str(), "MJ", theme::AMBER);
    y = row(y, "TOTAL", f1("%8.2f", (ke + pe) / 1e6).c_str(), "MJ", theme::BONE);
    y = note(y, "He = ALTURA + VELOCIDAD CONVERTIDA EN ALTURA");
    y = note(y, "Ps>0: PUEDES SUBIR O ACELERAR, NO AMBAS GRATIS");
    y += 5;

    y = section(y, "03", "VIRAJE: CENTRIPETA vs CENTRIFUGA");
    const bool inf = !(t.turn_radius < 1e5);
    y = row(y, "RADIO DE VIRAJE  R",
            inf ? "INFINITO" : f1("%8.0f", t.turn_radius).c_str(),
            inf ? "" : "m", theme::C_CENTRI);
    y = row(y, "VELOCIDAD DE GIRO", f1("%8.2f", t.turn_rate * R2D).c_str(),
            "gr/s", theme::C_CENTRI);
    y = row(y, "ALABEO PARA ESTE GIRO", f1("%8.1f", t.bank_required * R2D).c_str(),
            "gr", theme::C_CENTRI);
    y = row(y, "ACELERACION CENTRIPETA",
            f1("%8.2f", t.centripetal / std::max(t.mass, 1.0) / G0).c_str(), "g",
            theme::C_CENTRI);
    y = note(y, "R = v^2 / a_c   ·   n = 1 / cos(ALABEO)");
    y = note(y, "LA CENTRIFUGA NO ES UNA FUERZA REAL:");
    y = note(y, "ES TU INERCIA RESISTIENDOSE A SER CURVADA");
    y += 5;

    y = section(y, "04", "FISIOLOGIA DEL PILOTO");
    const Color gc = t.gloc > 0.6 ? theme::RED_
                   : (t.gloc > 0.25 ? theme::AMBER : theme::PHOS);
    y = row(y, "TOLERANCIA A G RESTANTE", f1("%8.0f", (1 - t.gloc) * 100).c_str(),
            "%", gc);
    seg_bar(16, y, W - 74, 1.0 - t.gloc, gc);
    y += 12;
    const char* st = t.gloc > 0.85 ? "G-LOC · INCONSCIENTE"
                   : (t.gloc > 0.55 ? "VISION EN TUNEL"
                   : (t.gloc > 0.28 ? "VELO GRIS" : "NORMAL"));
    y = row(y, "ESTADO VISUAL", st, "", gc);
}

void Hud::page_systems(const Simulator& sim, int& y) {
    const Telemetry& t = sim.dyn.tel;
    y = section(y, "02", "PROPULSION  AL-41F1  x2");
    y = row(y, "EMPUJE TOTAL", f1("%8.1f", t.thrust / 1000).c_str(), "kN",
            theme::C_THRUST);
    y = row(y, "GAS  N1", f1("%8.0f", t.spool * 100).c_str(), "%", theme::PHOS);
    seg_bar(16, y, W - 74, t.spool, theme::PHOS);
    y += 12;
    y = row(y, "POSTCOMBUSTION", f1("%8.0f", t.ab * 100).c_str(), "%",
            t.ab > 0.05 ? theme::RED_ : theme::STEEL);
    seg_bar(16, y, W - 74, t.ab, theme::RED_);
    y += 12;
    y = row(y, "TEMP. DE GASES  EGT", f1("%8.0f", t.egt - 273.15).c_str(), "C",
            t.egt > 1573 ? theme::RED_ : theme::AMBER);
    y = row(y, "CONSUMO", f1("%8.0f", t.fuel_flow * 3600).c_str(), "kg/h",
            theme::AMBER);
    y += 5;

    y = section(y, "03", "MASA Y COMBUSTIBLE");
    y = row(y, "MASA TOTAL", f1("%8.0f", t.mass).c_str(), "kg", theme::BONE);
    const double fr = t.fuel / CFG.fuel_capacity;
    y = row(y, "COMBUSTIBLE", f1("%8.0f", t.fuel).c_str(), "kg",
            fr < 0.08 ? theme::RED_ : (fr < 0.2 ? theme::AMBER : theme::PHOS));
    seg_bar(16, y, W - 74, fr, theme::PHOS);
    y += 12;
    y += 5;

    y = section(y, "04", "TERMICA CINETICA");
    y = row(y, "TEMP. REMANSO DEL AIRE", f1("%8.0f", t.stag_temp - 273.15).c_str(),
            "C", theme::AMBER);
    y = row(y, "TEMP. REVESTIMIENTO", f1("%8.0f", t.skin_temp - 273.15).c_str(),
            "C", t.over_temp ? theme::RED_ : theme::AMBER);
    seg_bar(16, y, W - 74, t.skin_temp / CFG.skin_temp_limit, theme::AMBER, 1.0);
    y += 12;
    // No es friccion. En el punto de remanso el aire se frena contra el
    // morro y se COMPRIME, y la compresion adiabatica lo calienta:
    // T0 = T (1 + 0.2 M^2). La friccion calienta la capa limite a lo largo del
    // fuselaje, pero el morro se calienta por compresion, y confundirlas es
    // el error mas extendido sobre el calentamiento aerodinamico.
    y = note(y, "EL AIRE FRENADO CONTRA EL MORRO SE COMPRIME:");
    y = note(y, "A MACH 2 PASA DE 100 C. LIMITA LA VELOCIDAD.");
    y += 5;

    y = section(y, "05", "MANDOS  ·  POSICION REAL");
    struct CtrlRow { const char* n; double v, r; Color c; };
    const CtrlRow rows[5] = {
        {"ESTABILIZADOR", sim.fbw.elevator, 1.0, theme::CYAN_},
        {"ALERONES", sim.fbw.aileron, 1.0, theme::CYAN_},
        {"TIMONES", sim.fbw.rudder, 1.0, theme::CYAN_},
        {"TOBERA CABECEO", sim.tvc.pitch * R2D, 16.0, theme::C_THRUST},
        {"TOBERA GUINADA", sim.tvc.yaw * R2D, 16.0, theme::C_THRUST}};
    for (const CtrlRow& r : rows) {
        txt(16, y, r.n, 11, theme::STEEL);
        center_bar(W - 128, y + 4, 112, r.v / r.r, r.c);
        y += 16 + g_fs;
    }
    y += 3;
    y = row(y, "LEY DE MANDO",
            sim.fbw.enabled ? sim.fbw.mode_name() : "DIRECTO · SIN LEY",
            "", sim.fbw.enabled ? theme::PHOS : theme::RED_);
    y = row(y, "MEZCLA DE TOBERA", f1("%8.0f", sim.tvc.blend * 100).c_str(), "%",
            sim.tvc.enabled ? theme::C_THRUST : theme::STEEL);
    y += 5;

    y = section(y, "06", "ARMAMENTO");
    const WeaponSystem& w = sim.weapons;
    y = row(y, "CANON 30 mm  GSh-30-1", f1("%8d", w.rounds).c_str(), "tiros",
            w.rounds == 0 ? theme::RED_
                          : (w.rounds < 30 ? theme::AMBER : theme::PHOS));
    seg_bar(16, y, W - 74, w.rounds / static_cast<double>(WeaponSystem::GUN_ROUNDS),
            theme::PHOS);
    y += 12;
    y = row(y, "MISILES R-77", f1("%8d", w.missiles_left).c_str(), "",
            w.missiles_left == 0 ? theme::RED_ : theme::PHOS);
    y = row(y, "EN VUELO  BALAS / MISILES",
            f2("%4zu %4zu", w.bullets.size(), w.missiles.size()).c_str(), "",
            theme::STEEL);
    y = row(y, "BLANCO ENGANCHADO",
            w.locked ? w.lock_label.c_str() : "SIN ENGANCHE", "",
            w.locked ? theme::RED_ : theme::STEEL);
    if (w.locked)
        y = row(y, "DISTANCIA AL BLANCO", f1("%8.1f", w.lock_range / 1000).c_str(),
                "km", theme::RED_);
    y = note(y, "LA BALA HEREDA LA VELOCIDAD DEL AVION.");
    y = note(y, "POR ESO EN VIRAJE SALE CURVADA RESPECTO AL MORRO.");
}

void Hud::alerts(const Telemetry& t, int h) {
    struct Msg { const char* s; Color c; };
    std::vector<Msg> msgs;
    if (t.crashed) msgs.push_back({t.crash_reason.c_str(), theme::RED_});
    if (t.stalled) msgs.push_back({"PERDIDA · BAJA EL MORRO", theme::RED_});
    if (t.over_g) msgs.push_back({"SOBRECARGA ESTRUCTURAL", theme::RED_});
    if (t.over_q) msgs.push_back({"PRESION DINAMICA EXCESIVA", theme::RED_});
    if (t.gloc > 0.55) msgs.push_back({"PERDIDA DE VISION POR G", theme::RED_});
    if (t.agl < 300 && t.vs < -25 && !t.on_ground)
        msgs.push_back({"AVISO DE TERRENO · TIRA", theme::RED_});
    if (t.over_temp) msgs.push_back({"REVESTIMIENTO SOBRECALENTADO", theme::AMBER});
    if (t.fuel < CFG.fuel_capacity * 0.08)
        msgs.push_back({"COMBUSTIBLE BAJO", theme::AMBER});
    if (t.mach > 1.0 && t.mach < 1.05)
        msgs.push_back({"BARRERA DEL SONIDO", theme::CYAN_});
    if (msgs.empty()) return;
    const bool blink = (static_cast<int>(GetTime() * 3.0) % 2) == 0;
    const int bh = 18 + g_fs, step = 19 + g_fs;
    int y = h - 12 - step * static_cast<int>(msgs.size());
    for (const Msg& m : msgs) {
        const bool on = blink || !same(m.c, theme::RED_);
        const Color c = on ? m.c : theme::RED_DIM;
        DrawRectangle(10, y - 2, W - 20, bh,
                      same(m.c, theme::RED_) ? theme::rgb(26, 4, 3)
                                             : theme::VOID_);
        DrawRectangle(10, y - 2, 3, bh, c);
        txt(20, y, m.s, 12, c);
        y += step;
    }
}

void Hud::panel(const Simulator& sim, int h) {
    const Telemetry& t = sim.dyn.tel;
    // Superpuesto, el panel deja ver el mundo detras; partiendo la vista es
    // opaco, porque ahi no hay nada detras que ver.
    const unsigned char a = sim.panel_overlay
        ? static_cast<unsigned char>(clampd(sim.panel_alpha * 255.0, 0, 255))
        : 255;
    DrawRectangle(0, 0, W, h, theme::with_alpha(theme::INK, a));
    DrawRectangle(W - 1, 0, 2, h, theme::PHOS_DIM);

    // Cabecera
    // Cabecera. Todas las cotas crecen con la letra, o el titulo se sale
    // de su franja y las pestanas pisan el subtitulo.
    const int hb = 26 + g_fs;
    DrawRectangle(0, 0, W, hb, theme::PHOS);
    txt(14, 4, "SUKHOI 57", 18, theme::VOID_);
    txt(14 + mt("SUKHOI 57", 18) + 8, 9 + g_fs / 2, "FELON", 11, theme::VOID_);
    const char* st = t.crashed ? "AVERIA" : (t.on_ground ? "TIERRA" : "EN VUELO");
    txt_right(W - 14, 7, st, 13, theme::VOID_);
    txt(14, hb + 4, "SISTEMA DE ANALISIS DE DINAMICA DE VUELO", 9, theme::PHOS_MID);
    const int rule_y = hb + 17 + g_fs;
    DrawRectangle(14, rule_y, W - 28, 1, theme::PHOS_LOW);

    // Pestanas
    static const char* PAGES[4] = {"1 FUERZAS", "2 AERO", "3 ENERGIA",
                                   "4 SISTEMAS"};
    int x = 14, y = rule_y + 7;
    const int th = 15 + g_fs;
    for (int i = 0; i < 4; ++i) {
        const bool act = (i == page);
        const int tw = mt(PAGES[i], 10) + 10;
        DrawRectangle(x, y, tw, th, act ? theme::PHOS : theme::INK_HI);
        if (!act) DrawRectangleLines(x, y, tw, th, theme::PHOS_LOW);
        txt(x + 5, y + 2, PAGES[i], 10, act ? theme::VOID_ : theme::STEEL);
        x += tw + 3;
    }
    y += th + 8;

    basics(t, *sim.units, y);
    if (page == 0) page_forces(t, y);
    else if (page == 1) page_aero(t, y);
    else if (page == 2) page_energy(t, *sim.units, y);
    else page_systems(sim, y);
    alerts(t, h);
}

// ==========================================================================
// SIMBOLOGIA SOBRE EL MUNDO
// ==========================================================================
namespace {

// Proyeccion mundo -> pantalla.
//
// raylib trae GetWorldToScreen, pero devuelve coordenadas TAMBIEN para los
// puntos que estan detras de la camara: al dividir por w, que ahi es
// negativo, el punto reaparece reflejado al otro lado de la pantalla. Un HUD
// que se fie de eso dibuja el horizonte invertido en cuanto miras al cenit.
// El producto escalar con la direccion de vista es la comprobacion que falta.
struct Proj { float x, y; bool vis; };

Proj project(const Vec3& p_ned, const Camera3D& c) {
    const Vector3 p = to_rl(p_ned);
    const Vector3 f{c.target.x - c.position.x, c.target.y - c.position.y,
                    c.target.z - c.position.z};
    const Vector3 d{p.x - c.position.x, p.y - c.position.y,
                    p.z - c.position.z};
    if (f.x * d.x + f.y * d.y + f.z * d.z <= 0.0f) return Proj{0.0f, 0.0f, false};
    const Vector2 s = GetWorldToScreen(p, c);
    return Proj{s.x, s.y, true};
}

std::string upper(const char* s) {
    std::string r(s);
    for (char& c : r) c = static_cast<char>(std::toupper(
        static_cast<unsigned char>(c)));
    return r;
}

// Paso de regla "redondo" (1, 2 o 5 por decada) en la unidad MOSTRADA.
// Si se fijara en unidades del SI, al pasar a km/h la cinta quedaria con
// marcas cada 37 km/h y seria ilegible: una regla se lee porque sus numeros
// son redondos, no porque sean exactos.
double nice_step(double raw) {
    if (!(raw > 0.0)) return 1.0;
    const double e = std::pow(10.0, std::floor(std::log10(raw)));
    const double m = raw / e;
    return (m < 1.5 ? 1.0 : (m < 3.5 ? 2.0 : (m < 7.5 ? 5.0 : 10.0))) * e;
}

// Cinta vertical deslizante, como la de un PFD real: los numeros se mueven y
// el indice se queda quieto.
void tape(float x, float cy, double value, double step, const char* unit,
          bool left) {
    constexpr float H = 155.0f;
    constexpr int COUNT = 5;
    DrawLineEx(Vector2{x, cy - H}, Vector2{x, cy + H}, 1.0f, theme::PHOS_DIM);

    const double base = std::round(value / step) * step;
    for (int k = -COUNT; k <= COUNT; ++k) {
        const double v = base + k * step;
        const float py = cy - static_cast<float>((v - value) / step)
                              * (H / COUNT);
        if (std::fabs(py - cy) > H) continue;
        const bool major = (std::llround(v / step) % 2) == 0;
        const float L = major ? 10.0f : 5.0f;
        DrawLineEx(Vector2{left ? x : x - L, py}, Vector2{left ? x + L : x, py},
                   1.0f, theme::PHOS_DIM);
        if (major) {
            const std::string s = f1("%.0f", v);
            const float lx = left ? x + 14.0f
                                  : x - 14.0f - mt(s.c_str(), 10);
            txt(static_cast<int>(lx), static_cast<int>(py) - 5, s.c_str(), 10,
                theme::PHOS_MID);
        }
    }
    // Ventana del valor actual: bloque invertido, la lectura primaria
    const std::string val = f1("%5.0f", value);
    const float bw = mt(val.c_str(), 14) + 12.0f, bh = 19.0f;
    const float bx = left ? x - bw - 5.0f : x + 5.0f;
    DrawRectangle(static_cast<int>(bx), static_cast<int>(cy - bh * 0.5f),
                  static_cast<int>(bw), static_cast<int>(bh), theme::PHOS);
    txt(static_cast<int>(bx) + 6, static_cast<int>(cy - bh * 0.5f) + 3,
        val.c_str(), 14, theme::VOID_);
    txt(static_cast<int>(bx + bw * 0.5f - mt(unit, 10) * 0.5f),
        static_cast<int>(cy + bh), unit, 10, theme::PHOS_MID);
}

void heading_tape(double yaw, Rectangle view) {
    const double hdg = std::fmod(yaw * R2D + 360.0, 360.0);
    const float cx = view.x + view.width * 0.5f;
    const float y0 = view.y + 30.0f;
    constexpr float TW = 280.0f;
    DrawLineEx(Vector2{cx - TW * 0.5f, y0 + 13.0f},
               Vector2{cx + TW * 0.5f, y0 + 13.0f}, 1.0f, theme::PHOS_DIM);
    for (int d = -45; d <= 45; d += 5) {
        const double hh = std::round((hdg + d) / 5.0) * 5.0;
        const float px = cx + static_cast<float>(hh - hdg) * (TW / 90.0f);
        if (std::fabs(px - cx) > TW * 0.5f) continue;
        const bool big = (std::llround(hh) % 10) == 0;
        DrawLineEx(Vector2{px, y0 + 13.0f},
                   Vector2{px, y0 + (big ? 5.0f : 9.0f)}, 1.0f, theme::PHOS_DIM);
        if (big) {
            const int deg = ((static_cast<int>(hh) % 360) + 360) % 360;
            const std::string s = f1("%03.0f", static_cast<double>(deg));
            txt(static_cast<int>(px - mt(s.c_str(), 10) * 0.5f),
                static_cast<int>(y0) - 8, s.c_str(), 10, theme::PHOS_MID);
        }
    }
    // Indice fijo: el rumbo se lee siempre en el mismo punto de la pantalla
    DrawTriangle(Vector2{cx, y0 + 13.0f}, Vector2{cx - 6.0f, y0 + 22.0f},
                 Vector2{cx + 6.0f, y0 + 22.0f}, theme::PHOS);
    const std::string box = f1("%03.0f", hdg);
    const float bw = mt(box.c_str(), 14);
    DrawRectangle(static_cast<int>(cx - bw * 0.5f) - 5,
                  static_cast<int>(y0) + 23, static_cast<int>(bw) + 10, 17,
                  theme::PHOS);
    txt(static_cast<int>(cx - bw * 0.5f), static_cast<int>(y0) + 25,
        box.c_str(), 14, theme::VOID_);
}

}  // namespace

// --------------------------------------------------------------------------
// Ayuda (F1). Es la unica pantalla del programa donde se admite un muro de
// texto: aparece solo cuando se pide y desaparece al soltarla.
void Hud::help_overlay(Rectangle view) {
    static const char* LINES[] = {
        "MANDOS DE VUELO",
        "  W / S        cabeceo   (W pica, S encabrita)",
        "  A / D        alabeo",
        "  Q / E        guinada  ·  en tierra, rueda de morro",
        "  ARRIBA/ABAJO gas          SHIFT  postcombustion",
        "  B            aerofreno    ESPACIO  frenos de rueda",
        "               doble ESPACIO = freno de estacionamiento",
        "  G  tren      V  flaps",
        "",
        "ARMAMENTO",
        "  ENTER        canon de 30 mm (mantener)",
        "  SHIFT+ENTER  lanzar misil R-77 al blanco enganchado",
        "  L            reponer municion",
        "",
        "SISTEMAS",
        "  F  ley de mandos on/off      X  limitador de alfa (3 pos)",
        "  T  empuje vectorial          K  parada del motor izquierdo",
        "  N  clima                     R / SHIFT+R  reinicio aire/cubierta",
        "",
        "VISTA",
        "  C  camara     Z  centrar mirilla     H  vectores de fuerza",
        "  J  traza      F7 campo de viento     1-4  paginas del panel",
        "  F5 / F6  distancia de vision    F8  bruma de distancia",
        "  Y  radar        TAB  alcance del radar (SHIFT+TAB atras)",
        "  M  mapa         I  panel de datos      U  nubes",
        "  O  ajustes en marcha",
        "  RUEDA  campo de vision      CTRL+RUEDA  acercar",
        "  RATON  mirilla / orbita",
        "",
        "TIEMPO",
        "  P  pausa      [ / ]  camara lenta / normal",
        "  F1 esta ayuda            ESC  menu",
    };
    constexpr int N = sizeof(LINES) / sizeof(LINES[0]);
    // La caja crece con la letra: con el aumento por defecto las lineas
    // largas rozaban el borde, y con uno mayor se salian.
    int longest = 0;
    for (const char* l : LINES) longest = std::max(longest, mt(l, 11));
    const int step = 15 + g_fs;
    const int bw = std::max(520, longest + 40), bh = 26 + step * N;
    const int x = static_cast<int>(view.x + view.width * 0.5f) - bw / 2;
    const int y = static_cast<int>(view.y + view.height * 0.5f) - bh / 2;
    DrawRectangle(x, y, bw, bh, theme::rgb(3, 5, 4, 238));
    DrawRectangleLines(x, y, bw, bh, theme::PHOS);
    int ly = y + 14;
    for (int i = 0; i < N; ++i) {
        const bool head = LINES[i][0] != ' ' && LINES[i][0] != '\0';
        txt(x + 16, ly, LINES[i], head ? 12 : 11,
            head ? theme::PHOS : theme::STEEL);
        ly += step;
    }
}

// --------------------------------------------------------------------------
void Hud::symbology(const Simulator& sim, Rectangle view) {
    const Telemetry& t = sim.dyn.tel;
    const Camera3D& c = sim.cam.cam;
    const Vec3 O = from_rl(c.position);      // el ojo, en NED

    // --- Escalera de cabeceo ---------------------------------------------
    // Cada barra se construye proyectando dos puntos a 12 km en la direccion
    // (rumbo actual, angulo de la barra). Al pasarlos por la misma camara que
    // el mundo, el alabeo y el cabeceo salen solos: no hay que rotar nada a
    // mano y la escalera queda exactamente donde la fisica dice que esta.
    for (int ang = -45; ang <= 45; ang += 5) {
        const double th = ang * D2R;
        const double half = (ang == 0 ? 26.0 : 8.0) * D2R;
        Proj a{}, b{};
        bool ok = true;
        for (int s = 0; s < 2; ++s) {
            const double psi = t.yaw + (s == 0 ? -half : half);
            const Vec3 d{std::cos(th) * std::cos(psi),
                         std::cos(th) * std::sin(psi), -std::sin(th)};
            const Proj p = project(O + d * 12000.0, c);
            if (!p.vis) { ok = false; break; }
            (s == 0 ? a : b) = p;
        }
        if (!ok) continue;
        if (std::max(a.y, b.y) < view.y - 150.0f
            || std::min(a.y, b.y) > view.y + view.height + 150.0f) continue;
        const float dx = b.x - a.x, dy = b.y - a.y;

        if (ang == 0) {
            // Horizonte: linea gruesa con un hueco central limpio, para no
            // tapar justo lo que el piloto mira.
            DrawLineEx(Vector2{a.x, a.y},
                       Vector2{a.x + dx * 0.40f, a.y + dy * 0.40f}, 2.0f,
                       theme::PHOS);
            DrawLineEx(Vector2{a.x + dx * 0.60f, a.y + dy * 0.60f},
                       Vector2{b.x, b.y}, 2.0f, theme::PHOS);
            for (float f : {0.0f, 1.0f})
                DrawLineEx(Vector2{a.x + dx * f, a.y + dy * f},
                           Vector2{a.x + dx * f, a.y + dy * f + 9.0f}, 2.0f,
                           theme::PHOS);
            continue;
        }

        if (ang > 0) {
            DrawLineEx(Vector2{a.x, a.y}, Vector2{b.x, b.y}, 1.0f,
                       theme::PHOS_MID);
        } else {
            // Barras negativas a trazos: convencion real de HUD. Permite
            // saber si estas invertido sin llegar a leer el numero.
            for (int i = 0; i < 5; ++i) {
                const float f0 = i / 5.0f, f1_ = (i + 0.5f) / 5.0f;
                DrawLineEx(Vector2{a.x + dx * f0, a.y + dy * f0},
                           Vector2{a.x + dx * f1_, a.y + dy * f1_}, 1.0f,
                           theme::PHOS_MID);
            }
        }
        // Los ganchos apuntan al horizonte: hacia abajo por encima de el,
        // hacia arriba por debajo.
        const float hook = (ang > 0) ? -8.0f : 8.0f;
        DrawLineEx(Vector2{a.x, a.y}, Vector2{a.x, a.y - hook}, 1.0f,
                   theme::PHOS_MID);
        DrawLineEx(Vector2{b.x, b.y}, Vector2{b.x, b.y - hook}, 1.0f,
                   theme::PHOS_MID);
        const std::string lbl = f1("%.0f", static_cast<double>(std::abs(ang)));
        txt(static_cast<int>(b.x) + 6,
            static_cast<int>((a.y + b.y) * 0.5f) - 5, lbl.c_str(), 10,
            theme::PHOS_MID);
    }

    // --- Cruz fija: hacia donde APUNTA el morro ---------------------------
    {
        const double cp = std::cos(t.pitch), sp = std::sin(t.pitch);
        const double cy = std::cos(t.yaw), sy = std::sin(t.yaw);
        const Proj p = project(O + Vec3{cp * cy, cp * sy, -sp} * 9000.0, c);
        if (p.vis && CheckCollisionPointRec(Vector2{p.x, p.y}, view)) {
            const float x = p.x, y = p.y;
            // Cuatro trazos con un hueco en el centro: la cruz marca el punto
            // sin taparlo, que es justo el que hay que mirar.
            struct Seg { float a, b; };
            for (const Seg& s : {Seg{-15.0f, -5.0f}, Seg{5.0f, 15.0f}}) {
                DrawLineEx(Vector2{x + s.a, y}, Vector2{x + s.b, y}, 1.0f,
                           theme::BONE);
                DrawLineEx(Vector2{x, y + s.a}, Vector2{x, y + s.b}, 1.0f,
                           theme::BONE);
            }
            DrawRectangle(static_cast<int>(x) - 1, static_cast<int>(y) - 1, 2,
                          2, theme::BONE);
        }
    }

    // --- Enganche de armas -------------------------------------------------
    // Un cuadro sobre el blanco y su distancia. El cuadro se dibuja del
    // tamano que le corresponde por perspectiva hasta un minimo: por debajo
    // de unos pixeles dejaria de verse justo cuando mas falta hace.
    if (sim.weapons.locked) {
        const Proj p = project(sim.weapons.lock_pos, c);
        if (p.vis && CheckCollisionPointRec(Vector2{p.x, p.y}, view)) {
            const float s = static_cast<float>(
                clampd(12000.0 / std::max(sim.weapons.lock_range, 1.0),
                       9.0, 70.0));
            const Color col = theme::RED_;
            for (int k = 0; k < 4; ++k) {
                // Esquinas, no un marco cerrado: deja ver el blanco
                const float sx = (k & 1) ? 1.0f : -1.0f;
                const float sy = (k & 2) ? 1.0f : -1.0f;
                const float x = p.x + sx * s, y = p.y + sy * s;
                DrawLineEx(Vector2{x, y}, Vector2{x - sx * s * 0.4f, y}, 2.0f,
                           col);
                DrawLineEx(Vector2{x, y}, Vector2{x, y - sy * s * 0.4f}, 2.0f,
                           col);
            }
            const std::string d = f1("%.1f km", sim.weapons.lock_range / 1000.0);
            txt(static_cast<int>(p.x + s) + 6, static_cast<int>(p.y - s) - 12,
                d.c_str(), 11, col);
            txt(static_cast<int>(p.x + s) + 6, static_cast<int>(p.y + s) + 2,
                sim.weapons.lock_label.c_str(), 10, col);
        }
    }

    // --- Vector velocidad: hacia donde VA de verdad ------------------------
    // La separacion vertical entre esta marca y la cruz ES el angulo de
    // ataque, dibujado a escala. La horizontal es el derrape mas la deriva
    // por viento. El avion nunca va exactamente a donde apunta.
    {
        const double n = glm::length(t.v_ned);
        const Proj p = (n >= 8.0) ? project(O + (t.v_ned / n) * 9000.0, c)
                                  : Proj{0.0f, 0.0f, false};
        if (p.vis) {
            // Anclado al borde si se sale: es la referencia de hacia donde
            // caes, y desaparecer es justo lo que no puede hacer.
            const float x = static_cast<float>(clampd(p.x, view.x + 18.0,
                                        view.x + view.width - 18.0));
            const float y = static_cast<float>(clampd(p.y, view.y + 18.0,
                                        view.y + view.height - 18.0));
            DrawRing(Vector2{x, y}, 7.0f, 9.0f, 0.0f, 360.0f, 28, theme::PHOS);
            DrawLineEx(Vector2{x - 19.0f, y}, Vector2{x - 8.0f, y}, 2.0f,
                       theme::PHOS);
            DrawLineEx(Vector2{x + 8.0f, y}, Vector2{x + 19.0f, y}, 2.0f,
                       theme::PHOS);
            DrawLineEx(Vector2{x, y - 8.0f}, Vector2{x, y - 17.0f}, 2.0f,
                       theme::PHOS);
        }
    }
}

// --------------------------------------------------------------------------
void Hud::tapes(const Telemetry& t, const UnitSystem& u, Rectangle view) {
    const float cy = view.y + view.height * 0.5f;
    // 10.3 m/s son los 20 kt de la cinta original; 61 m son sus 200 ft.
    // Convertidos y redondeados, la regla conserva su densidad en cualquier
    // sistema de unidades.
    tape(view.x + 74.0f, cy, u.spd(t.cas), nice_step(u.spd(10.3)),
         (upper(u.speed_l) + " CAS").c_str(), true);
    tape(view.x + view.width - 80.0f, cy, u.alt(t.altitude),
         nice_step(u.alt(61.0)), (upper(u.alt_l) + " MSL").c_str(), false);
    heading_tape(t.yaw, view);
}

// --------------------------------------------------------------------------
void Hud::cockpit_panel(const Simulator& sim, Rectangle view) {
    const Telemetry& t = sim.dyn.tel;
    const UnitSystem& u = *sim.units;
    const float cx = view.x + view.width * 0.5f;
    const float cy = view.y + view.height * 0.5f;
    const float bot = view.y + view.height;

    // --- Bloques de esquina ------------------------------------------------
    struct BRow { const char* tag; std::string val; Color c; };
    auto blk = [](float x, float y, const BRow* rows, int n) {
        for (int i = 0; i < n; ++i) {
            txt(static_cast<int>(x), static_cast<int>(y) + 3, rows[i].tag, 10,
                theme::PHOS_DIM);
            txt(static_cast<int>(x) + 30, static_cast<int>(y),
                rows[i].val.c_str(), 14, rows[i].c);
            y += 17.0f;
        }
    };
    const BRow left[3] = {
        {"M", f1("%5.3f", t.mach), t.mach > 1.0 ? theme::AMBER : theme::PHOS},
        {"G", f1("%+5.2f", t.nz), t.over_g ? theme::RED_ : theme::PHOS},
        {"A", f1("%+5.1f", t.alpha * R2D),
         t.stalled ? theme::RED_ : theme::PHOS}};
    const BRow right[3] = {
        {"VS", f1("%+6.0f", u.vs(t.vs)), theme::PHOS},
        {"AGL", f1("%6.0f", u.alt(t.agl)),
         t.agl < 300.0 ? theme::RED_ : theme::PHOS},
        {"COMB", f1("%5.0f%%", t.fuel / CFG.fuel_capacity * 100.0),
         theme::PHOS}};
    blk(view.x + 20.0f, cy - 205.0f, left, 3);
    blk(view.x + view.width - 128.0f, cy - 205.0f, right, 3);

    // --- Bloque primario ---------------------------------------------------
    // Los cuatro datos que un piloto mira sin pensar: grandes, siempre en el
    // mismo sitio y con la unidad escrita al lado. Un instrumento que no dice
    // en que unidad esta es un instrumento peligroso.
    constexpr float BW = 470.0f, BH = 62.0f;
    const float x0 = cx - BW * 0.5f, y0 = bot - 92.0f;
    DrawRectangle(static_cast<int>(x0), static_cast<int>(y0),
                  static_cast<int>(BW), static_cast<int>(BH), theme::VOID_);
    DrawRectangleLines(static_cast<int>(x0), static_cast<int>(y0),
                       static_cast<int>(BW), static_cast<int>(BH),
                       theme::PHOS_DIM);
    for (int k = 1; k < 4; ++k) {
        const int px = static_cast<int>(x0 + BW * k / 4.0f);
        DrawLine(px, static_cast<int>(y0) + 6, px,
                 static_cast<int>(y0 + BH) - 6, theme::PHOS_LOW);
    }
    auto cell = [&](int k, const char* label, const char* value,
                    const char* unit, Color col) {
        const float cw = BW / 4.0f;
        const float mid = x0 + cw * k + cw * 0.5f;
        txt(static_cast<int>(mid - mt(label, 10) * 0.5f),
            static_cast<int>(y0) + 6, label, 10, theme::PHOS_DIM);
        txt(static_cast<int>(mid - mt(value, 26) * 0.5f),
            static_cast<int>(y0) + 19, value, 26, col);
        txt(static_cast<int>(mid - mt(unit, 10) * 0.5f),
            static_cast<int>(y0 + BH) - 15, unit, 10, theme::STEEL);
    };

    cell(0, "VELOCIDAD", f1("%.0f", u.spd(t.cas)).c_str(),
         upper(u.speed_l).c_str(), theme::CYAN_);
    // El factor de carga es el numero que mas rapido mata: color propio.
    const Color gcol = (t.nz > CFG.n_limit_pos || t.nz < CFG.n_limit_neg)
                       ? theme::RED_
                       : ((t.nz > 7.0 || t.nz < -2.0) ? theme::AMBER
                                                      : theme::PHOS);
    cell(1, "CARGA", f1("%+.1f", t.nz).c_str(), "G", gcol);
    cell(2, "ALTITUD", f1("%.0f", u.alt(t.altitude)).c_str(),
         upper(u.alt_l).c_str(), theme::PHOS);

    // Cuanto esta interviniendo la computadora. AUTO significa que la ley
    // esta obedeciendo; cualquier otra cosa, que te esta corrigiendo.
    const FlyByWire& fbw = sim.fbw;
    const char* est = "AUTO";
    Color ecol = theme::PHOS;
    if (!fbw.enabled) { est = "OFF"; ecol = theme::RED_; }
    else if (fbw.low_speed > 0.35) { est = "V-MIN"; ecol = theme::RED_; }
    else if (fbw.alpha_protection > 0.35) { est = "A-LIM"; ecol = theme::AMBER; }
    else if (fbw.saturated) { est = "SAT"; ecol = theme::AMBER; }
    cell(3, "ESTABILIZACION", est, "FBW", ecol);

    const double inter = clampd(std::max(fbw.low_speed, fbw.alpha_protection),
                                0.0, 1.0);
    if (inter > 0.02) {
        const int bx = static_cast<int>(x0 + BW * 0.75f) + 8;
        const int bw = static_cast<int>(BW / 4.0f) - 16;
        const int by = static_cast<int>(y0 + BH) - 5;
        DrawRectangle(bx, by, bw, 2, theme::RED_DIM);
        DrawRectangle(bx, by, static_cast<int>(bw * inter), 2, ecol);
    }

    // --- Gas y modo de camara ---------------------------------------------
    const bool ab = sim.controls.afterburner && t.ab > 0.02;
    const std::string gas = f1("GAS %3.0f%%", sim.controls.throttle * 100.0)
                            + (ab ? "  ///AB///" : "");
    txt(static_cast<int>(cx - mt(gas.c_str(), 14) * 0.5f),
        static_cast<int>(bot) - 112, gas.c_str(), 14,
        ab ? theme::RED_ : theme::PHOS);
    const std::string cam_lbl =
        std::string("[") + FlightCamera::NAMES[sim.cam.mode] + "]   F1 AYUDA";
    txt(static_cast<int>(view.x + view.width - 20.0f)
            - mt(cam_lbl.c_str(), 10),
        static_cast<int>(bot) - 112, cam_lbl.c_str(), 10, theme::PHOS_DIM);

    // --- Armamento ---------------------------------------------------------
    const WeaponSystem& w = sim.weapons;
    const std::string arm = f2("CANON %3.0f   R-77 %1.0f",
                               static_cast<double>(w.rounds),
                               static_cast<double>(w.missiles_left));
    // El radar ocupa la esquina inferior izquierda cuando esta puesto, asi
    // que la municion se sube por encima de el en vez de quedar debajo.
    const int arm_y = static_cast<int>(bot) - (sim.show_radar ? 302 : 112);
    txt(static_cast<int>(view.x) + 20, arm_y, arm.c_str(), 12,
        w.rounds == 0 && w.missiles_left == 0 ? theme::RED_ : theme::PHOS_DIM);
    if (w.firing) {
        // Destello de boca: solo mientras el arma dispara de verdad
        const std::string f = "///DISPARANDO///";
        txt(static_cast<int>(cx - mt(f.c_str(), 12) * 0.5f),
            static_cast<int>(bot) - 130, f.c_str(), 12, theme::RED_);
    }
    if (w.event_t > 0.0)
        txt(static_cast<int>(cx - mt(w.last_event.c_str(), 13) * 0.5f),
            static_cast<int>(view.y) + 118, w.last_event.c_str(), 13,
            theme::AMBER);
}

// --------------------------------------------------------------------------
// Vision en tunel: bajo G la sangre abandona la retina antes que el cerebro,
// asi que el campo visual se cierra desde fuera hacia dentro y el piloto
// sigue consciente un par de segundos viendo por una pajita.
void Hud::gloc_overlay(const Telemetry& t, Rectangle view) {
    const double g = clampd(t.gloc, 0.0, 1.0);
    const Vector2 c{view.x + view.width * 0.5f, view.y + view.height * 0.5f};
    const float maxr = std::hypot(view.width, view.height) * 0.5f;
    const float radius = maxr * (1.0f - static_cast<float>(g) * 0.95f);
    BeginScissorMode(static_cast<int>(view.x), static_cast<int>(view.y),
                     static_cast<int>(view.width),
                     static_cast<int>(view.height));

    // --- Cierre del campo --------------------------------------------------
    // El emborronado va aparte, en `Simulator::draw`: el mundo se dibuja a
    // una textura y se recompone desplazado antes de llegar aqui. Este trozo
    // solo cierra el campo, que es lo que ocurre DESPUES de perder nitidez.
    const float band = std::max(3.0f, (maxr - radius) / 18.0f);
    for (int i = 0; i < 18; ++i) {
        const float rr = radius + i * band;
        const int a = static_cast<int>(g * 255.0
                                       * std::pow(1.0 - i / 18.0, 1.5));
        if (a <= 0) continue;
        DrawRing(c, rr, rr + band + 1.0f, 0.0f, 360.0f, 64,
                 Color{0, 0, 0, static_cast<unsigned char>(a)});
    }
    // Velo gris: lo que queda del campo pierde saturacion y contraste antes
    // de apagarse. Es literalmente lo que el piloto llama "grey-out".
    const unsigned char veil =
        static_cast<unsigned char>(clampd(g * 90.0, 0.0, 120.0));
    if (veil > 2) DrawRectangleRec(view, Color{128, 130, 134, veil});
    if (g > 0.9) DrawRectangleRec(view, Color{0, 0, 0, 240});
    EndScissorMode();
}

// --------------------------------------------------------------------------
void Hud::draw(const Simulator& sim, int screen_w, int screen_h) {
    // Se fijan una vez por cuadro y valen para todo el dibujo del panel.
    g_fs = font_scale;
    W = panel_w();

    if (show_panel) panel(sim, screen_h);

    // Superpuesto, la simbologia usa la pantalla ENTERA y el panel flota
    // encima; partiendo la vista, empieza donde acaba el panel.
    const Rectangle view = view_rect(sim.panel_overlay, screen_w, screen_h);
    // El recorte evita que la simbologia invada el panel: la escalera se
    // extiende 26 grados a cada lado y a alabeos altos se sale de la ventana.
    BeginScissorMode(static_cast<int>(view.x), static_cast<int>(view.y),
                     static_cast<int>(view.width),
                     static_cast<int>(view.height));
    symbology(sim, view);
    tapes(sim.dyn.tel, *sim.units, view);
    cockpit_panel(sim, view);
    EndScissorMode();

    // Boton de ajustes, arriba a la derecha. Fuera del recorte: no forma
    // parte de la simbologia de vuelo, es cristaleria de la aplicacion.
    const Rectangle b = sim.settings_button();
    const bool hover = CheckCollisionPointRec(GetMousePosition(), b);
    DrawRectangleRec(b, hover ? theme::PHOS : theme::INK);
    DrawRectangleLinesEx(b, 1, hover ? theme::PHOS : theme::PHOS_DIM);
    txt(static_cast<int>(b.x + b.width * 0.5f) - mt("AJUSTES  O", 11) / 2,
        static_cast<int>(b.y) + 7, "AJUSTES  O", 11,
        hover ? theme::VOID_ : theme::PHOS_MID);

    if (sim.dyn.tel.gloc > 0.02) gloc_overlay(sim.dyn.tel, view);
    if (sim.show_help) help_overlay(view);
}

}  // namespace su57
