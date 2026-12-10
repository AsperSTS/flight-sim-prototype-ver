#include "view/hud.hpp"

#include <rlgl.h>

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "app/sim_loop.hpp"
#include "view/theme.hpp"
#include "view/ui.hpp"

namespace su57 {
namespace {

// Ancho del panel y desplazamiento de tamano de letra, fijados al empezar
// cada cuadro desde el Hud. Son de archivo y no parametros porque los usan
// las tres docenas de primitivas de dibujo de abajo, y pasarlos a mano por
// todas seria ruido sin informacion.
int W = Hud::PANEL_W;
int g_fs = 0;

// Todas las medidas y todos los dibujos pasan por la capa de interfaz, para
// que `mt` y `txt` no puedan discrepar del ancho real de la letra.
int mt(const char* s, int size, float tr = 0.0f) {
    return static_cast<int>(ui::width(s, static_cast<float>(size + g_fs), tr));
}
void txt(int x, int y, const char* s, int size, Color c, float tr = 0.0f) {
    ui::text(static_cast<float>(x), static_cast<float>(y), s,
             static_cast<float>(size + g_fs), c, tr);
}
void txt_right(int right, int y, const char* s, int size, Color c,
               float tr = 0.0f) {
    ui::text_right(static_cast<float>(right), static_cast<float>(y), s,
                   static_cast<float>(size + g_fs), c, tr);
}

// Colocador de etiquetas del fotograma. Con varios blancos en pantalla las
// etiquetas se montaban unas sobre otras ("SECTOR... J20-2... MIG..." en un
// solo borron). Cada etiqueta se coloca en el primer hueco libre hacia abajo;
// si no hay hueco en 5 intentos se omite, porque una etiqueta ilegible es
// peor que ninguna.
std::vector<Rectangle> g_labels;
bool place_label(int x, int y, const char* s, int size, Color c) {
    const float w = ui::width(s, static_cast<float>(size + g_fs)) + 4.0f;
    const float h = static_cast<float>(size + g_fs) + 3.0f;
    Rectangle r{static_cast<float>(x), static_cast<float>(y), w, h};
    for (int k = 0; k < 5; ++k) {
        bool hit = false;
        for (const Rectangle& u : g_labels)
            if (CheckCollisionRecs(r, u)) { hit = true; r.y = u.y + u.height; break; }
        if (!hit) {
            g_labels.push_back(r);
            txt(static_cast<int>(r.x), static_cast<int>(r.y), s, size, c);
            return true;
        }
    }
    return false;
}
void reserve_label(float x, float y, const char* s, int size) {
    g_labels.push_back(Rectangle{x, y, ui::width(s, static_cast<float>(size + g_fs)) + 4.0f,
                                 static_cast<float>(size + g_fs) + 3.0f});
}
constexpr Color SAM_C{255, 120, 210, 255};      // SAM: magenta, no se confunde con el rojo hostil
constexpr Color MSL_C{255, 245, 200, 255};      // misil propio: blanco calido

// Hexagono hueco: la forma de "hostil" en los HUD de Ace Combat.
void hex_marker(float x, float y, float r, Color c, float th = 1.6f) {
    DrawPolyLinesEx(Vector2{x, y}, 6, r, 0.0f, th, c);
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
// conserva y el compilador comprueba cada llamada contra su formato. MSVC no
// entiende `__attribute__`, pero tiene el equivalente `_Printf_format_string_`
// en <sal.h>, que llega por <cstdarg>/<cstdio> segun el SDK.
#if defined(__GNUC__) || defined(__clang__)
#define SU57_PRINTF_LIKE(a, b) __attribute__((format(printf, a, b)))
#else
#define SU57_PRINTF_LIKE(a, b)
#endif
SU57_PRINTF_LIKE(1, 2)
std::string f1(const char* fmt, ...) {
    char b[128];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    return b;
}
SU57_PRINTF_LIKE(1, 2)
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
    txt(18, y + 1, label, 9, theme::STEEL, 0.7f);
    txt_right(W - 72, y - 2, value, 13, col);
    // La unidad tiene columna propia y alineada a la derecha: sin esto, cada
    // fila la colocaba pegada a su numero y la columna dejaba de leerse.
    if (unit && unit[0]) txt_right(W - 18, y + 3, unit, 8, theme::STEEL_DIM, 0.6f);
    // El paso de linea CRECE con la letra. Era fijo en 15 px y el valor se
    // escribe a 13 + aumento: con el aumento por defecto (+3) cada fila
    // dibujaba 16 px de texto en 15 de sitio y pisaba a la siguiente.
    return y + 16 + g_fs;
}

int Hud::vec_row(int y, Color c, const char* label, const char* value,
                 const char* unit) {
    // La muestra de color permite cruzar el numero del panel con la flecha
    // dibujada en 3D de un vistazo. Ahora es una hairline de color, no un
    // rectangulo macizo: menos tinta, la misma informacion.
    DrawRectangle(18, y + 6, 10, 2, c);
    txt(34, y + 1, label, 9, theme::STEEL, 0.7f);
    txt_right(W - 72, y - 2, value, 13, c);
    if (unit && unit[0]) txt_right(W - 18, y + 3, unit, 8, theme::STEEL_DIM, 0.6f);
    return y + 16 + g_fs;
}

int Hud::section(int y, const char* num, const char* title) {
    // Encabezado sin bloque invertido: numero tenue, titulo en hueso y una
    // hairline que cierra la linea. El contraste lo da la regla, no un
    // rectangulo de color entero.
    txt(18, y, num, 9, theme::PHOS_DIM, 1.2f);
    const int tx = 18 + mt(num, 9, 1.2f) + 9;
    txt(tx, y - 1, title, 10, theme::BONE, 1.1f);
    const int lx = tx + mt(title, 10, 1.1f) + 10;
    ui::hline(static_cast<float>(lx), static_cast<float>(W - 18),
              static_cast<float>(y + 5), theme::HAIRLINE);
    return y + 24 + g_fs;
}

int Hud::note(int y, const char* line) {
    txt(18, y, line, 8, theme::PHOS_DIM, 0.5f);
    return y + 13 + g_fs;
}

void Hud::seg_bar(int x, int y, int w, double frac, Color col, double warn,
                  int segments, int h) {
    // Barra fina y continua, con el carril visible: la lectura es la misma
    // que la del vumetro de diodos, sin las costuras que a este tamano solo
    // se leen como suciedad. `warn` deja una marca de un pixel en el limite.
    (void)segments;
    const float bh = static_cast<float>(std::max(2, h - 1));
    ui::bar(Rectangle{static_cast<float>(x), static_cast<float>(y),
                      static_cast<float>(w), bh},
            frac, col, theme::with_alpha(theme::PHOS_LOW, 190));
    if (warn > 0.0 && warn < 1.0)
        ui::vline(static_cast<float>(x) + static_cast<float>(warn * w),
                  static_cast<float>(y) - 2.0f, static_cast<float>(y) + bh + 2.0f,
                  theme::with_alpha(theme::AMBER, 150));
}

void Hud::center_bar(int x, int y, int w, double frac, Color col) {
    const Rectangle r{static_cast<float>(x), static_cast<float>(y),
                      static_cast<float>(w), 3.0f};
    ui::bar_center(r, frac, col, theme::with_alpha(theme::PHOS_LOW, 190));
    ui::vline(static_cast<float>(x + w / 2), static_cast<float>(y) - 2.0f,
              static_cast<float>(y) + 5.0f, theme::STEEL_DIM);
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
    y += 14;
}

void Hud::page_forces(const Telemetry& t, int& y) {
    y = section(y, "02", "FUERZAS SOBRE EL AVION");
    y = vec_row(y, theme::C_LIFT,   "SUSTENTACION  L", f1("%8.1f", t.lift / 1000).c_str(), "kN");
    y = vec_row(y, theme::C_DRAG,   "RESISTENCIA   D", f1("%8.1f", t.drag / 1000).c_str(), "kN");
    y = vec_row(y, theme::C_THRUST, "EMPUJE        T", f1("%8.1f", t.thrust / 1000).c_str(), "kN");
    y = vec_row(y, theme::C_WEIGHT, "PESO          W", f1("%8.1f", t.weight / 1000).c_str(), "kN");
    y = vec_row(y, theme::C_CENTRI, "CENTRIPETA    Fc", f1("%8.1f", t.centripetal / 1000).c_str(), "kN");
    y = vec_row(y, theme::C_NET,    "RESULTANTE    F", f1("%8.1f", t.net_force / 1000).c_str(), "kN");
    y += 8;
    // "L>W sube" es falso en cuanto hay alabeo: a 60 grados L = 2W y el
    // avion no sube, solo vira. Cuenta la parte VERTICAL de la sustentacion,
    // y a lo largo de la trayectoria la gravedad tambien tira hacia atras.
    y = note(y, "VERTICAL: L COS(ALABEO) CONTRA W");
    y = note(y, "TRAYECTORIA: T CONTRA D + W SEN(GAMMA)");
    y = note(y, "Fc CURVA LA TRAYECTORIA");
    y += 6;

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
    y += 6;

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
    y += 6;

    y = section(y, "03", "COEFICIENTES");
    y = row(y, "SUSTENTACION  CL", f1("%7.3f", t.CL).c_str(), "", theme::C_LIFT);
    y = row(y, "RESISTENCIA   CD", f1("%7.4f", t.CD).c_str(), "", theme::C_DRAG);
    y = row(y, "  PARASITA  FRICCION+FORMA", f1("%7.4f", t.CD_para).c_str(), "", theme::STEEL);
    y = row(y, "  INDUCIDA  PRECIO DE SUSTENTAR", f1("%7.4f", t.CD_ind).c_str(), "", theme::STEEL);
    y = row(y, "  DE ONDA   CHOQUE SUPERSONICO", f1("%7.4f", t.CD_wave).c_str(), "",
            t.CD_wave > 0.01 ? theme::AMBER : theme::STEEL);
    y = row(y, "EFICIENCIA  L/D", f1("%7.2f", t.ld_ratio).c_str(), "",
            t.ld_ratio > 8 ? theme::PHOS : theme::AMBER);
    y += 6;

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
    y += 6;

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
    y += 6;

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
    y += 6;

    y = section(y, "03", "MASA Y COMBUSTIBLE");
    y = row(y, "MASA TOTAL", f1("%8.0f", t.mass).c_str(), "kg", theme::BONE);
    const double fr = t.fuel / CFG.fuel_capacity;
    y = row(y, "COMBUSTIBLE", f1("%8.0f", t.fuel).c_str(), "kg",
            fr < 0.08 ? theme::RED_ : (fr < 0.2 ? theme::AMBER : theme::PHOS));
    seg_bar(16, y, W - 74, fr, theme::PHOS);
    y += 12;
    y += 6;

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
    y = note(y, "AIRE FRENADO EN EL MORRO: SE COMPRIME Y SE CALIENTA");
    y = note(y, "A MACH 2 PASA DE 100 C. LIMITA LA VELOCIDAD.");
    y += 6;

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
    y += 8;
    y = row(y, "LEY DE MANDO",
            sim.fbw.enabled ? sim.fbw.mode_name() : "DIRECTO · SIN LEY",
            "", sim.fbw.enabled ? theme::PHOS : theme::RED_);
    y = row(y, "MEZCLA DE TOBERA", f1("%8.0f", sim.tvc.blend * 100).c_str(), "%",
            sim.tvc.enabled ? theme::C_THRUST : theme::STEEL);
    y += 6;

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
    y = row(y, "BLANCO ENGANCHADO",
            w.locked ? w.lock_label.c_str() : "SIN ENGANCHE", "",
            w.locked ? theme::RED_ : theme::STEEL);
    if (w.locked)
        y = row(y, "DISTANCIA AL BLANCO", f1("%8.1f", w.lock_range / 1000).c_str(),
                "km", theme::RED_);
    y = note(y, "LA BALA HEREDA LA VELOCIDAD DEL AVION: EN VIRAJE SALE CURVA");
}

void Hud::alerts(const Telemetry& t, Rectangle view) {
    struct Msg { const char* s; Color c; };
    std::vector<Msg> msgs;
    if (t.crashed) msgs.push_back({t.crash_reason.c_str(), theme::RED_});
    if (t.stalled) msgs.push_back({"PERDIDA: BAJA EL MORRO", theme::RED_});
    if (t.over_g) msgs.push_back({"SOBRECARGA ESTRUCTURAL", theme::RED_});
    if (t.over_q) msgs.push_back({"PRESION DINAMICA EXCESIVA", theme::RED_});
    if (t.gloc > 0.55) msgs.push_back({"BLACKOUT (+G): SUELTA PALANCA", theme::RED_});
    if (t.redout > 0.45) msgs.push_back({"REDOUT (-G): TIRA SUAVE", theme::RED_});
    if (t.agl < 300 && t.vs < -25 && !t.on_ground)
        msgs.push_back({"AVISO DE TERRENO: TIRA", theme::RED_});
    if (t.over_temp) msgs.push_back({"REVESTIMIENTO SOBRECALENTADO", theme::AMBER});
    if (t.fuel < CFG.fuel_capacity * 0.08)
        msgs.push_back({"COMBUSTIBLE BAJO", theme::AMBER});
    if (t.mach > 1.0 && t.mach < 1.05)
        msgs.push_back({"BARRERA DEL SONIDO", theme::CYAN_});
    if (msgs.empty()) return;
    // Los avisos van bajo el arco de rumbo, centrados: es la zona que el
    // piloto ya mira para orientarse y no tapa ni la mira ni las cintas.
    const bool blink = (static_cast<int>(GetTime() * 3.0) % 2) == 0;
    const float cx = view.x + view.width * 0.5f;
    float y = view.y + 106.0f;
    for (const Msg& m : msgs) {
        const bool red = same(m.c, theme::RED_);
        const bool on = blink || !red;
        const Color c = on ? m.c : theme::RED_DIM;
        const float tw = ui::width(m.s, 11.0f, 1.2f, ui::Weight::SemiBold);
        const Rectangle r{cx - tw * 0.5f - 15.0f, y, tw + 30.0f, 21.0f};
        ui::glass(r, 0.66f, 3.0f);
        DrawRectangle(static_cast<int>(r.x),
                      static_cast<int>(r.y) + 3, 2,
                      static_cast<int>(r.height) - 6, c);
        ui::text_center(cx, y + 5.0f, m.s, 11.0f, c, 1.2f,
                        ui::Weight::SemiBold);
        y += 25.0f;
    }
}

void Hud::panel(const Simulator& sim, int h) {
    const Telemetry& t = sim.dyn.tel;
    // Cristal, no pared: el mundo se sigue viendo a traves del panel. La
    // opacidad sale de los ajustes para poder subirla de noche o en cabina.
    const float a = static_cast<float>(clampd(sim.panel_alpha, 0.0, 1.0));
    DrawRectangle(0, 0, W, h, theme::with_alpha(theme::INK,
                                                static_cast<unsigned char>(a * 255)));
    // Sombra proyectada hacia el mundo: separa el cristal sin dibujar un
    // borde duro, que a pantalla completa se lee como una costura.
    for (int i = 0; i < 10; ++i)
        DrawRectangle(W + i, 0, 1, h,
                      theme::with_alpha(theme::VOID_,
                                        static_cast<unsigned char>(20 - i * 2)));
    ui::vline(static_cast<float>(W) - 1.0f, 0.0f, static_cast<float>(h),
              theme::HAIRLINE_HI);
    // Filo superior de acento: la unica marca saturada del panel.
    DrawRectangle(0, 0, W - 1, 1, theme::with_alpha(theme::PHOS, 110));

    // --- Cabecera ---------------------------------------------------------
    txt(18, 18, "SU-57", 21, theme::BONE, 2.4f);
    txt(18 + mt("SU-57", 21, 2.4f) + 8, 25, "FELON", 10, theme::PHOS_MID, 2.2f);
    const char* st = t.crashed ? "AVERIA" : (t.on_ground ? "TIERRA" : "EN VUELO");
    const Color sc = t.crashed ? theme::RED_
                   : (t.on_ground ? theme::AMBER : theme::PHOS);
    txt_right(W - 18, 24, st, 9, sc, 1.6f);
    ui::hline(18.0f, static_cast<float>(W - 18), 52.0f, theme::HAIRLINE);
    txt(18, 58, "ANALISIS DE DINAMICA DE VUELO", 8, theme::PHOS_DIM, 1.4f);
    if (panel_max_scroll > 1.0f)
        txt_right(W - 18, 58, "RUEDA DESPLAZA", 7, theme::STEEL_DIM, 1.0f);

    // --- Pestanas ---------------------------------------------------------
    // Texto y subrayado, sin cajas: el estado activo se lee por color y por
    // la regla que lo subraya, no por un bloque invertido.
    static const char* PAGES[4] = {"FUERZAS", "AERO", "ENERGIA", "SISTEMAS"};
    const float tab_w = (W - 36.0f) / 4.0f;
    for (int i = 0; i < 4; ++i) {
        const bool act = (i == page);
        const float cx = 18.0f + tab_w * (i + 0.5f);
        const Color c = act ? theme::BONE : theme::STEEL_DIM;
        ui::text_center(cx, 80.0f, PAGES[i], 9.0f + g_fs, c, 1.4f,
                        act ? ui::Weight::SemiBold : ui::Weight::Regular);
        if (act) {
            const float tw = ui::width(PAGES[i], 9.0f + g_fs, 1.4f,
                                       ui::Weight::SemiBold);
            ui::hline(cx - tw * 0.5f - 4.0f, cx + tw * 0.5f + 4.0f, 99.0f,
                      theme::AMBER);
        }
    }
    ui::hline(18.0f, static_cast<float>(W - 18), 100.0f, theme::HAIRLINE);
    int y = 118;

    // Recorte: la pagina de sistemas es la mas larga y en pantallas bajas
    // llegaria al pie. Se corta en la franja del teletipo en vez de pintar
    // texto encima de ella.
    BeginScissorMode(0, 112, W, std::max(0, h - 136));
    // La rueda recorre el contenido. Se hace con la matriz de rlgl para no
    // reescribir las tres docenas de primitivas que dibujan el panel.
    rlPushMatrix();
    rlTranslatef(0.0f, -panel_scroll, 0.0f);
    basics(t, *sim.units, y);
    if (page == 0) page_forces(t, y);
    else if (page == 1) page_aero(t, y);
    else if (page == 2) page_energy(t, *sim.units, y);
    else page_systems(sim, y);
    rlPopMatrix();
    EndScissorMode();

    // Cuanto sobra por debajo. Se guarda para el cuadro siguiente: la rueda
    // se lee antes de saber cuanto mide el contenido.
    const float visible = static_cast<float>(h - 136 - 6);
    panel_max_scroll = std::max(0.0f, static_cast<float>(y - 118) - visible);
    if (panel_scroll > panel_max_scroll) panel_scroll = panel_max_scroll;

    // Indicador de desplazamiento: carril tenue y testigo. Sin el, el panel
    // parece cortado en vez de desplazable.
    if (panel_max_scroll > 1.0f) {
        const float top = 118.0f, bottom = static_cast<float>(h - 24);
        ui::vline(static_cast<float>(W) - 5.0f, top, bottom, theme::HAIRLINE);
        const float frac = visible / (visible + panel_max_scroll);
        const float th = (bottom - top) * frac;
        const float ty = top + (bottom - top - th)
                         * (panel_scroll / panel_max_scroll);
        DrawRectangle(static_cast<int>(W) - 6, static_cast<int>(ty), 3,
                      std::max(10, static_cast<int>(th)),
                      theme::with_alpha(theme::PHOS, 130));
    }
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

// Trazo con sombra: sobre un cielo claro, una linea de un pixel desaparece.
// El duplicado oscuro desplazado un pixel no encierra el simbolo, solo lo
// separa del fondo, que es lo que hace un HUD pintado sobre cristal.
void sline(Vector2 a, Vector2 b, float thick, Color c) {
    DrawLineEx(Vector2{a.x + 0.6f, a.y + 1.2f}, Vector2{b.x + 0.6f, b.y + 1.2f},
               thick + 0.8f, Color{0, 0, 0, 80});
    DrawLineEx(a, b, thick, c);
}

// Cinta vertical deslizante, como la de un PFD real: los numeros se mueven y
// el indice se queda quieto. El valor actual no va en un bloque invertido
// sino en una caja de cristal con chevrones, que es la lectura primaria y la
// unica que necesita marco.
void tape(float x, float cy, double value, double step, const char* label,
          const char* unit, float below = 150.0f) {
    // `below` recorta solo la mitad inferior: la cinta SPD no puede bajar al
    // marco del radar, que ocupa la esquina inferior izquierda.
    constexpr float H = 150.0f;
    constexpr float PX_PER_STEP = 24.0f;
    const int COUNT = static_cast<int>(H / PX_PER_STEP);

    // Etiqueta del instrumento, encima de la regla.
    ui::text_center(x - 30.0f, cy - H - 22.0f, label, 10.0f, theme::PHOS_DIM,
                    1.6f, ui::Weight::SemiBold);

    // Franja de cristal tenue bajo los numeros de la regla: sobre nieve o
    // cielo blanco la menta tiene la misma luminancia que el fondo y la
    // sombra de un pixel no la rescata. Un solo rectangulo por cinta.
    // Velo plano, sin borde ni sombra: con ui::glass la franja se leia como
    // una losa gris pegada al cielo.
    DrawRectangleRec(Rectangle{x - 46.0f, cy - H - 6.0f, 50.0f, H + below + 12.0f},
                     Color{4, 6, 10, 36});
    ui::vline(x, cy - H, cy + below, theme::with_alpha(theme::PHOS_DIM, 150));

    // Banda que ocupan la caja de lectura y su unidad. Los numeros de la
    // regla que caen dentro se omiten: antes asomaban por detras ("800"
    // sobre el valor, "700" sobre "KM/H") y competian con la lectura
    // primaria, que es la unica que debe ganar ahi.
    const float bh = 24.0f;
    const float hide_top = cy - bh * 0.5f - 7.0f;
    const float hide_bot = cy + bh * 0.5f + 20.0f;

    const double base = std::round(value / step) * step;
    for (int k = -COUNT; k <= COUNT; ++k) {
        const double v = base + k * step;
        const float py = cy - static_cast<float>((v - value) / step) * PX_PER_STEP;
        if (py < cy - H || py > cy + below) continue;
        const bool major = (std::llround(v / step) % 2) == 0;
        const float L = major ? 10.0f : 5.0f;
        ui::hline(x - L, x, py,
                  major ? theme::with_alpha(theme::PHOS, 190)
                        : theme::with_alpha(theme::PHOS_DIM, 170));
        if (major && (py < hide_top || py > hide_bot)) {
            const std::string s = f1("%.0f", v);
            // Centrado por altura de mayuscula: el numero queda a la altura
            // de su marca y no medio pixel por encima.
            ui::text_right_vmid(x - 14.0f, py, s.c_str(), 9.0f,
                                theme::PHOS_MID);
        }
    }

    // Ventana del valor actual. Va a la izquierda de la regla en las dos
    // cintas: la lectura queda entre el borde de la pantalla y la regla, que
    // es la zona que el ojo ya peina.
    const std::string val = f1("%.0f", value);
    const float bw = ui::width(val.c_str(), 17.0f, 0.5f) + 20.0f;
    const float bx = x - bw - 14.0f;
    const Rectangle box{bx, cy - bh * 0.5f, bw, bh};
    ui::glass(box, theme::A_READOUT, theme::R_READOUT);
    ui::outline(box, theme::with_alpha(theme::PHOS, 180), theme::R_READOUT);
    ui::text_center(bx + bw * 0.5f, cy - bh * 0.5f + 5.0f, val.c_str(), 17.0f,
                    theme::BONE, 0.5f, ui::Weight::Medium);
    // Chevrones fuera de la caja: marcan la ventana sin cerrarla.
    for (float sx : {bx - 7.0f, bx + bw + 7.0f}) {
        const float d = (sx < bx) ? -1.0f : 1.0f;
        DrawTriangleLines(Vector2{sx, cy - 5.0f},
                          Vector2{sx + d * 4.0f, cy},
                          Vector2{sx, cy + 5.0f},
                          theme::with_alpha(theme::PHOS, 220));
    }
    ui::text_center(bx + bw * 0.5f, cy + bh * 0.5f + 6.0f, unit, 8.0f,
                    theme::STEEL_DIM, 1.2f);
}

void heading_tape(double yaw, Rectangle view) {
    const double hdg = std::fmod(yaw * R2D + 360.0, 360.0);
    const float cx = view.x + view.width * 0.5f;
    const float y0 = view.y + 22.0f;
    constexpr float TW = 320.0f;
    const float ly = y0 + 26.0f;
    ui::hline(cx - TW * 0.5f, cx + TW * 0.5f, ly, theme::with_alpha(theme::PHOS_DIM, 150));
    for (int d = -45; d <= 45; d += 5) {
        const double hh = std::round((hdg + d) / 5.0) * 5.0;
        const float px = cx + static_cast<float>(hh - hdg) * (TW / 90.0f);
        if (std::fabs(px - cx) > TW * 0.5f) continue;
        const bool big = (std::llround(hh) % 10) == 0;
        ui::vline(px, ly - (big ? 7.0f : 4.0f), ly,
                  big ? theme::with_alpha(theme::PHOS_DIM, 220)
                      : theme::with_alpha(theme::PHOS_LOW, 220));
        if (big) {
            const int deg = ((static_cast<int>(hh) % 360) + 360) % 360;
            const std::string s = f1("%02.0f", static_cast<double>(deg));
            ui::text_center(px, ly + 9.0f, s.c_str(), 9.0f, theme::PHOS_MID);
        }
    }
    // Indice fijo: el rumbo se lee siempre en el mismo punto de la pantalla.
    DrawTriangle(Vector2{cx, ly + 1.0f}, Vector2{cx - 5.0f, ly + 7.0f},
                 Vector2{cx + 5.0f, ly + 7.0f}, theme::PHOS);

    // Caja de lectura, centrada arriba con la etiqueta dentro.
    const std::string box = f1("%03.0f", hdg);
    const float bw = ui::width(box.c_str(), 16.0f, 1.0f) + 62.0f;
    const Rectangle r{cx - bw * 0.5f, y0, bw, 22.0f};
    ui::glass(r, theme::A_READOUT, theme::R_READOUT);
    ui::outline(r, theme::with_alpha(theme::PHOS_DIM, 190), theme::R_READOUT);
    ui::text(static_cast<float>(r.x) + 10.0f, y0 + 4.0f, "HDG", 8.0f,
             theme::PHOS_DIM, 1.4f, ui::Weight::SemiBold);
    ui::text_right(static_cast<float>(r.x + r.width) - 10.0f, y0 + 1.0f,
                   box.c_str(), 16.0f, theme::BONE, 1.0f,
                   ui::Weight::Medium);
}

}  // namespace

// --------------------------------------------------------------------------
// Ayuda (F1). Es la unica pantalla del programa donde se admite un muro de
// texto: aparece solo cuando se pide y desaparece al soltarla.
void Hud::help_overlay(Rectangle view) {
    // Dos columnas: el muro de texto cabe de un vistazo y no tapa la mitad
    // inferior del vuelo. La izquierda es pilotar y disparar; la derecha es
    // lo que se consulta de vez en cuando.
    static const char* LEFT[] = {
        "MANDOS DE VUELO",
        "  W / S       cabeceo (W pica, S encabrita)",
        "  A / D       alabeo",
        "  Q / E       guinada / rueda de morro",
        "  ARRIBA/ABAJO gas        SHIFT / B(mando)  AB",
        "  B  aerofreno            ESPACIO  frenos",
        "  G  tren                 V  flaps",
        "",
        "ARMAMENTO",
        "  ENTER / A(mando)        canon 30 mm (mantener)",
        "  BACKSPACE / SHIFT+ENT   misil R-77 (X en mando)",
        "  L                       reponer municion",
        "  VEL. MAXIMA: 10-12 km + SHIFT (AB) -> Mach 2+",
    };
    static const char* RIGHT[] = {
        "PANEL Y VISTA",
        "  TAB  panel lateral (oculto por defecto)",
        "  I  panel lateral       1-4  paginas del panel",
        "  RUEDA  recorrer el panel",
        "  C  camara              Z  centrar mirilla",
        "  H  vectores de fuerza  J  traza",
        "  F7 campo de viento     F8  vista alambrica",
        "  F5 / F6  distancia de vision",
        "  Y  radar               , / .  alcance",
        "  M  mapa                U  nubes",
        "  RUEDA  campo de vision (CTRL  acercar)",
        "  RATON  mirilla / orbita",
        "",
        "SISTEMAS Y TIEMPO",
        "  F  ley de mandos        X  limitador de alfa",
        "  T  empuje vectorial     K  motor izquierdo",
        "  N  clima                R / SHIFT+R  reinicio",
        "  O  ajustes en marcha    P  pausa",
        "  [ / ]  camara lenta / normal",
        "  F1 esta ayuda           ESC  menu",
    };
    constexpr int NL = sizeof(LEFT) / sizeof(LEFT[0]);
    constexpr int NR = sizeof(RIGHT) / sizeof(RIGHT[0]);

    const float step = 17.0f + g_fs;
    const float col_l = 372.0f, col_r = 420.0f;
    const int bw = static_cast<int>(col_l + col_r + 64.0f);
    const int bh = static_cast<int>(52.0f + step * std::max(NL, NR));
    const int x = static_cast<int>(view.x + view.width * 0.5f) - bw / 2;
    const int y = static_cast<int>(view.y + view.height * 0.5f) - bh / 2;
    const Rectangle box{static_cast<float>(x), static_cast<float>(y),
                        static_cast<float>(bw), static_cast<float>(bh)};
    ui::glass(box, 0.97f, 6.0f);
    ui::brackets(box, 14.0f, theme::with_alpha(theme::PHOS, 120));
    ui::text(static_cast<float>(x) + 24.0f, static_cast<float>(y) + 14.0f,
             "REFERENCIA DE MANDOS", 10.0f, theme::PHOS, 2.2f,
             ui::Weight::SemiBold);
    ui::text_right(static_cast<float>(x + bw) - 24.0f,
                   static_cast<float>(y) + 15.0f, "F1 CIERRA", 9.0f,
                   theme::STEEL_DIM, 1.4f);
    ui::hline(static_cast<float>(x) + 24.0f,
              static_cast<float>(x + bw) - 24.0f,
              static_cast<float>(y) + 36.0f, theme::HAIRLINE);
    // Separador central
    ui::vline(static_cast<float>(x) + col_l + 32.0f,
              static_cast<float>(y) + 46.0f,
              static_cast<float>(y + bh) - 20.0f, theme::HAIRLINE);

    auto column = [&](float cx, float cw, const char* const* lines, int n) {
        float ly = y + 48.0f;
        for (int i = 0; i < n; ++i) {
            const char* s = lines[i];
            if (!s[0]) { ly += step * 0.55f; continue; }
            const bool head = (s[0] != ' ');
            if (head) {
                ui::text(cx, ly, s, 9.5f + g_fs, theme::AMBER, 1.6f,
                         ui::Weight::SemiBold);
                const float hx = cx + ui::width(s, 9.5f + g_fs, 1.6f,
                                                ui::Weight::SemiBold) + 12.0f;
                ui::hline(hx, cx + cw - 12.0f, ly + 6.0f, theme::HAIRLINE);
            } else {
                // La tecla en menta y la accion en gris: dos columnas sin
                // partir la tabla a mano.
                const char* cut = s + 2;
                while (*cut && !(*cut == ' ' && cut[1] == ' ')) ++cut;
                const std::string key(s, static_cast<std::size_t>(cut - s));
                ui::text(cx + 4.0f, ly, key.c_str(), 10.0f + g_fs,
                         theme::PHOS_MID, 0.4f);
                if (*cut)
                    ui::text(cx + 124.0f, ly, cut, 10.0f + g_fs, theme::STEEL,
                             0.3f);
            }
            ly += step;
        }
    };
    column(static_cast<float>(x) + 24.0f, col_l + 8.0f, LEFT, NL);
    column(static_cast<float>(x) + col_l + 56.0f, col_r - 32.0f, RIGHT, NR);
}

// --------------------------------------------------------------------------
void Hud::symbology(const Simulator& sim, Rectangle view) {
    const Telemetry& t = sim.dyn.tel;
    const Camera3D& c = sim.cam.cam;
    const Vec3 O = from_rl(c.position);      // el ojo, en NED

    g_labels.clear();

    // --- Escalera de cabeceo ---------------------------------------------
    // Cada barra se construye proyectando dos puntos a 12 km en la direccion
    // (rumbo actual, angulo de la barra). Al pasarlos por la misma camara que
    // el mundo, el alabeo y el cabeceo salen solos: no hay que rotar nada a
    // mano y la escalera queda exactamente donde la fisica dice que esta.
    for (int ang = -45; ang <= 45; ang += 5) {
        const double th = ang * D2R;
        const double half = (ang == 0 ? 20.0 : 2.4) * D2R;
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
        // El arco de rumbo ocupa la franja superior y el bloque primario la inferior:
        // las barras que caen fuera del area util se omiten para no solapar instrumentos.
        const float mid_y = (a.y + b.y) * 0.5f;
        if (ang != 0 && (mid_y < view.y + 96.0f || mid_y > view.y + view.height - 148.0f)) continue;
        const float dx = b.x - a.x, dy = b.y - a.y;

        if (ang == 0) {
            // Horizonte: linea gruesa con un hueco central limpio, para no
            // tapar justo lo que el piloto mira.
            sline(Vector2{a.x, a.y}, Vector2{a.x + dx * 0.40f, a.y + dy * 0.40f},
                  1.6f, theme::PHOS);
            sline(Vector2{a.x + dx * 0.60f, a.y + dy * 0.60f},
                  Vector2{b.x, b.y}, 1.6f, theme::PHOS);
            for (float f : {0.0f, 1.0f})
                DrawLineEx(Vector2{a.x + dx * f, a.y + dy * f},
                           Vector2{a.x + dx * f, a.y + dy * f + 9.0f}, 2.0f,
                           theme::PHOS);
            continue;
        }

        if (ang > 0) {
            sline(Vector2{a.x, a.y}, Vector2{b.x, b.y}, 1.0f,
                  theme::with_alpha(theme::PHOS, 220));
        } else {
            // Barras negativas a trazos: convencion real de HUD. Permite
            // saber si estas invertido sin llegar a leer el numero.
            for (int i = 0; i < 5; ++i) {
                const float f0 = i / 5.0f, f1_ = (i + 0.5f) / 5.0f;
                sline(Vector2{a.x + dx * f0, a.y + dy * f0},
                      Vector2{a.x + dx * f1_, a.y + dy * f1_}, 1.0f,
                      theme::with_alpha(theme::PHOS, 200));
            }
        }
        // Los ganchos apuntan al horizonte: hacia abajo por encima de el,
        // hacia arriba por debajo.
        const float hook = (ang > 0) ? -8.0f : 8.0f;
        sline(Vector2{a.x, a.y}, Vector2{a.x, a.y - hook}, 1.0f,
              theme::with_alpha(theme::PHOS, 200));
        sline(Vector2{b.x, b.y}, Vector2{b.x, b.y - hook}, 1.0f,
              theme::with_alpha(theme::PHOS, 200));
        const std::string lbl = f1("%.0f", static_cast<double>(std::abs(ang)));
        txt(static_cast<int>(b.x) + 7,
            static_cast<int>((a.y + b.y) * 0.5f) - 5, lbl.c_str(), 9,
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
                sline(Vector2{x + s.a, y}, Vector2{x + s.b, y}, 1.0f,
                      theme::BONE);
                sline(Vector2{x, y + s.a}, Vector2{x, y + s.b}, 1.0f,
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
            // El blanco fijado manda: sus etiquetas se reservan primero y las
            // demas se acomodan a su alrededor.
            reserve_label(p.x - s - 26.0f, p.y - s - 2.0f, "TGT", 9);
            reserve_label(p.x + s + 6.0f, p.y - s - 12.0f, d.c_str(), 11);
            reserve_label(p.x + s + 6.0f, p.y + s + 2.0f, sim.weapons.lock_label.c_str(), 10);
            reserve_label(p.x - s, p.y + s + 16.0f, "FIJADO [BKSP] LANZAR", 10);
            txt(static_cast<int>(p.x - s) - 26, static_cast<int>(p.y - s) - 2,
                "TGT", 9, theme::RED_);
            txt(static_cast<int>(p.x + s) + 6, static_cast<int>(p.y - s) - 12,
                d.c_str(), 11, col);
            txt(static_cast<int>(p.x + s) + 6, static_cast<int>(p.y + s) + 2,
                sim.weapons.lock_label.c_str(), 10, col);
            if (sim.weapons.lock_bandit >= 0
                && sim.weapons.lock_bandit < static_cast<int>(sim.weapons.bandits.size())) {
                const Bandit& lb = sim.weapons.bandits[static_cast<std::size_t>(sim.weapons.lock_bandit)];
                if (lb.alive) {
                    const char* stag = bandit_state_tag(lb.state);
                    if (!lb.remote && stag[0]) {
                        txt(static_cast<int>(p.x + s) + 6, static_cast<int>(p.y - s) + 2,
                            stag, 9, theme::AMBER);
                    }
                    const float bw = std::max(36.0f, s * 2.0f);
                    const float bx = p.x - bw * 0.5f;
                    const float by = p.y - s - 8.0f;
                    const double hfr = clampd(lb.hp / 100.0, 0.0, 1.0);
                    DrawRectangle(static_cast<int>(bx), static_cast<int>(by),
                                  static_cast<int>(bw), 4, theme::with_alpha(theme::VOID_, 190));
                    DrawRectangle(static_cast<int>(bx), static_cast<int>(by),
                                  static_cast<int>(bw * hfr), 4,
                                  hfr > 0.5 ? theme::AMBER : theme::RED_);
                }
            }
            const bool use_gp = sim.gamepad_enabled && IsGamepadAvailable(0);
            txt(static_cast<int>(p.x - s), static_cast<int>(p.y + s) + 16,
                use_gp ? "FIJADO [X] LANZAR" : "FIJADO [BKSP] LANZAR", 10, theme::AMBER);

            // Predictor balistico de canon 30 mm (lead pipper) cuando el blanco esta a < 2.8 km
            if (sim.weapons.lock_range < 2800.0) {
                const double tof = sim.weapons.lock_range / std::max(Bullet::MUZZLE + t.tas, 300.0);
                const Vec3 lead_pos = sim.weapons.lock_pos
                                    + sim.weapons.lock_vel * tof
                                    + Vec3{0.0, 0.0, 0.5 * G0 * tof * tof};
                const Proj lp = project(lead_pos, c);
                if (lp.vis && CheckCollisionPointRec(Vector2{lp.x, lp.y}, view)) {
                    DrawLineEx(Vector2{p.x, p.y}, Vector2{lp.x, lp.y}, 1.0f,
                               theme::with_alpha(theme::AMBER, 130));
                    DrawRing(Vector2{lp.x, lp.y}, 9.0f, 11.0f, 0.0f, 360.0f, 24, theme::AMBER);
                    DrawRectangle(static_cast<int>(lp.x) - 1, static_cast<int>(lp.y) - 1, 3, 3, theme::AMBER);
                    txt(static_cast<int>(lp.x) + 13, static_cast<int>(lp.y) - 5, "CANON", 9, theme::AMBER);
                }
            }
        }
    }

    // --- Flecha direccional al hostil mas cercano (cuando queda fuera del centro) ---
    if (sim.weapons.has_nearest_hostile) {
        const float cx = view.x + view.width * 0.5f;
        const float cy = view.y + view.height * 0.5f;
        const Proj np = project(sim.weapons.nearest_hostile_pos, c);
        bool draw_arrow = !np.vis;
        float dx = 0.0f, dy = 0.0f;
        if (np.vis) {
            dx = np.x - cx;
            dy = np.y - cy;
            if (std::hypot(dx, dy) > 175.0f) draw_arrow = true;
        } else {
            // Objetivo detras de la camara: proyectar direccion relativa en plano del avion
            const Mat3 C = quat_to_dcm(sim.dyn.quat);
            const Vec3 rel_b = dcm_mul(C, sim.weapons.nearest_hostile_pos - sim.dyn.pos);
            dx = static_cast<float>(rel_b.y);
            dy = static_cast<float>(rel_b.z);
        }
        if (draw_arrow) {
            const float len = std::hypot(dx, dy);
            if (len > 1e-3f) {
                const float ux = dx / len, uy = dy / len;
                const float rad = 112.0f;
                const Vector2 tip{cx + ux * (rad + 14.0f), cy + uy * (rad + 14.0f)};
                const Vector2 left_p{cx + ux * rad - uy * 6.0f, cy + uy * rad + ux * 6.0f};
                const Vector2 right_p{cx + ux * rad + uy * 6.0f, cy + uy * rad - ux * 6.0f};
                DrawTriangle(tip, left_p, right_p, theme::with_alpha(theme::RED_, 210));
                DrawTriangle(tip, right_p, left_p, theme::with_alpha(theme::RED_, 210));
                const std::string lbl = f1("%.1f km", sim.weapons.nearest_hostile_dist / 1000.0);
                ui::text_center(cx + ux * (rad + 28.0f), cy + uy * (rad + 28.0f) - 5.0f,
                                lbl.c_str(), 9.0f, theme::AMBER, 0.8f, ui::Weight::SemiBold);
            }
        }
    }

    // --- Marcador 3D del objetivo de mision (canon, base a capturar, sector) ---
    if (!sim.net_mode && sim.weapons.mission.has_objective
        && sim.weapons.mission.phase != MissionPhase::DEBRIEF) {
        const Vec3& op = sim.weapons.mission.objective_pos;
        const Proj p = project(op, c);
        if (p.vis && CheckCollisionPointRec(Vector2{p.x, p.y}, view)) {
            const float r = 10.0f;
            const Color oc = (sim.weapons.mission.phase == MissionPhase::RTB)
                ? theme::PHOS : theme::AMBER;
            DrawLineEx(Vector2{p.x, p.y - r}, Vector2{p.x + r, p.y}, 2.0f, oc);
            DrawLineEx(Vector2{p.x + r, p.y}, Vector2{p.x, p.y + r}, 2.0f, oc);
            DrawLineEx(Vector2{p.x, p.y + r}, Vector2{p.x - r, p.y}, 2.0f, oc);
            DrawLineEx(Vector2{p.x - r, p.y}, Vector2{p.x, p.y - r}, 2.0f, oc);
            const double dist = glm::length(op - sim.dyn.pos);
            place_label(static_cast<int>(p.x + r) + 6, static_cast<int>(p.y) - 9,
                        f1("%s %.1fkm", sim.weapons.mission.objective_name.c_str(), dist / 1000.0).c_str(),
                        10, oc);
        }
    }

    // --- Marcadores 3D en HUD de bandidos, ala aliada, misiles y SAM -------
    // Forma por tipo (hexagono = hostil, circulo = aliado, rombo = misil/SAM) y
    // atenuacion por distancia: lo lejano queda como una marca discreta y solo
    // los 4 blancos mas cercanos llevan etiqueta.
    {
        struct Draw { const Bandit* b; double dist; Proj p; };
        std::vector<Draw> list;
        for (const Bandit& bd : sim.weapons.bandits) {
            if (!bd.alive) continue;
            const Proj p = project(bd.pos, c);
            if (!p.vis || !CheckCollisionPointRec(Vector2{p.x, p.y}, view)) continue;
            list.push_back({&bd, glm::length(bd.pos - sim.dyn.pos), p});
        }
        std::sort(list.begin(), list.end(),
                  [](const Draw& a, const Draw& b) { return a.dist < b.dist; });
        int labeled = 0;
        for (const Draw& d : list) {
            const Bandit& bd = *d.b;
            const Proj& p = d.p;
            const bool is_friend = bd.ally || bd.friendly;
            const double near_k = 1.0 - clampd((d.dist - 3000.0) / 17000.0, 0.0, 1.0);
            const float r = static_cast<float>(5.0 + 4.0 * near_k);
            const unsigned char al = static_cast<unsigned char>(90.0 + 150.0 * near_k);
            const Color bc = theme::with_alpha(is_friend ? theme::CYAN_ : theme::RED_, al);
            if (is_friend)
                DrawCircleLines(static_cast<int>(p.x), static_cast<int>(p.y), r, bc);
            else
                hex_marker(p.x, p.y, r + 1.0f, bc);
            // Solo los cercanos (o el aliado cercano) se etiquetan.
            const bool is_locked = sim.weapons.locked && sim.weapons.lock_bandit >= 0
                && &bd == &sim.weapons.bandits[static_cast<std::size_t>(sim.weapons.lock_bandit)];
            if (!is_locked && labeled < 4 && d.dist < 16000.0) {
                ++labeled;
                place_label(static_cast<int>(p.x + r) + 6, static_cast<int>(p.y - r) - 2,
                            f1("%s %.1fkm", bd.label.c_str(), d.dist / 1000.0).c_str(), 9,
                            theme::with_alpha(is_friend ? theme::CYAN_ : theme::RED_, 235));
            }
            // Barra de integridad del blanco cuando ya recibio dano: evita disparar
            // a ciegas sin saber cuanto le falta para caer.
            if (!is_friend && bd.hp < 99.5 && d.dist < 9000.0) {
                const float bw = 34.0f;
                const float bx = p.x - bw * 0.5f;
                const float by = p.y + r + 4.0f;
                const double frac = clampd(bd.hp / 100.0, 0.0, 1.0);
                const Color hcol = (frac > 0.5) ? theme::AMBER : theme::RED_;
                DrawRectangle(static_cast<int>(bx), static_cast<int>(by),
                              static_cast<int>(bw), 3, theme::with_alpha(theme::VOID_, 180));
                DrawRectangle(static_cast<int>(bx), static_cast<int>(by),
                              static_cast<int>(bw * frac), 3, hcol);
            }
        }
    }
    for (const Missile& m : sim.weapons.missiles) {
        const Proj p = project(m.pos, c);
        if (!p.vis || !CheckCollisionPointRec(Vector2{p.x, p.y}, view)) continue;
        const float r = 6.0f;
        DrawLineEx(Vector2{p.x, p.y - r}, Vector2{p.x + r, p.y}, 1.6f, MSL_C);
        DrawLineEx(Vector2{p.x + r, p.y}, Vector2{p.x, p.y + r}, 1.6f, MSL_C);
        DrawLineEx(Vector2{p.x, p.y + r}, Vector2{p.x - r, p.y}, 1.6f, MSL_C);
        DrawLineEx(Vector2{p.x - r, p.y}, Vector2{p.x, p.y - r}, 1.6f, MSL_C);
        const double dist = glm::length(m.pos - sim.dyn.pos);
        place_label(static_cast<int>(p.x) + 10, static_cast<int>(p.y) - 6,
                    f1("R-77 %.1fkm", dist / 1000.0).c_str(), 9, MSL_C);
    }
    for (const SamMissile& sm : sim.weapons.sam_missiles) {
        const Proj p = project(sm.pos, c);
        if (!p.vis) continue;
        const float px = static_cast<float>(clampd(p.x, view.x + 28.0, view.x + view.width - 28.0));
        const float py = static_cast<float>(clampd(p.y, view.y + 28.0, view.y + view.height - 28.0));
        const float r = 9.0f;
        DrawLineEx(Vector2{px, py - r}, Vector2{px + r, py}, 2.0f, SAM_C);
        DrawLineEx(Vector2{px + r, py}, Vector2{px, py + r}, 2.0f, SAM_C);
        DrawLineEx(Vector2{px, py + r}, Vector2{px - r, py}, 2.0f, SAM_C);
        DrawLineEx(Vector2{px - r, py}, Vector2{px, py - r}, 2.0f, SAM_C);
        const double dist = glm::length(sm.pos - sim.dyn.pos);
        place_label(static_cast<int>(px) + 12, static_cast<int>(py) - 6,
                    f1("SAM %.1fkm", dist / 1000.0).c_str(), 10, SAM_C);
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
            DrawRing(Vector2{x + 1.0f, y + 1.0f}, 7.0f, 9.0f, 0.0f, 360.0f, 28,
                     Color{0, 0, 0, 90});
            DrawRing(Vector2{x, y}, 7.0f, 9.0f, 0.0f, 360.0f, 28, theme::PHOS);
            sline(Vector2{x - 19.0f, y}, Vector2{x - 8.0f, y}, 2.0f, theme::PHOS);
            sline(Vector2{x + 8.0f, y}, Vector2{x + 19.0f, y}, 2.0f, theme::PHOS);
            sline(Vector2{x, y - 8.0f}, Vector2{x, y - 17.0f}, 2.0f, theme::PHOS);
        }
    }
}

// --------------------------------------------------------------------------
void Hud::tapes(const Telemetry& t, const UnitSystem& u, Rectangle view) {
    const float cy = view.y + view.height * 0.5f;
    // 10.3 m/s son los 20 kt de la cinta original; 61 m son sus 200 ft.
    // Convertidos y redondeados, la regla conserva su densidad en cualquier
    // sistema de unidades.
    // La cinta de velocidad queda debajo del panel lateral cuando esta
    // abierto: dibujarla es gastar pixeles para manchar el cristal.
    if (!show_panel) {
        // El marco del radar arranca ~270 px sobre el borde inferior; se
        // corta la cinta un poco antes en vez de dibujarla encima.
        const float below = std::clamp(
            view.y + view.height - 290.0f - cy, 40.0f, 150.0f);
        tape(view.x + 92.0f, cy, u.spd(t.cas), nice_step(u.spd(10.3)), "SPD",
             upper(u.speed_l).c_str(), below);
    }
    tape(view.x + view.width - 92.0f, cy, u.alt(t.altitude),
         nice_step(u.alt(61.0)), "ALT", upper(u.alt_l).c_str());
    heading_tape(t.yaw, view);
}

// --------------------------------------------------------------------------
void Hud::cockpit_panel(const Simulator& sim, Rectangle view) {
    const Telemetry& t = sim.dyn.tel;
    const UnitSystem& u = *sim.units;
    const float cx = view.x + view.width * 0.5f;
    const float cy = view.y + view.height * 0.5f;
    const float bot = view.y + view.height;
    const float right = view.x + view.width;

    // --- Columna de datos, arriba a la izquierda ---------------------------
    // Cuatro lecturas que no caben en las cintas y que se consultan de reojo.
    // Etiqueta tenue y valor en menta: la misma jerarquia que el resto.
    struct BRow { const char* tag; std::string val; Color c; };
    const bool ab_on = sim.controls.afterburner && t.ab > 0.02;
    const std::string mot_val = ab_on
        ? f1("AB  %3.0f%%", t.ab * 100.0)
        : (sim.controls.throttle >= 0.95
            ? std::string("MIL 100% [SHIFT]")
            : f1("MIL %3.0f%%", sim.controls.throttle * 100.0));
    const BRow left[5] = {
        {"MACH", f1("%4.2f", t.mach), t.mach > 1.0 ? theme::AMBER : theme::PHOS},
        {"TAS",  f1("%4.0f %s", u.spd(t.tas), upper(u.speed_l).c_str()),
         t.mach > 1.0 ? theme::AMBER : theme::CYAN_},
        {"MOTOR", mot_val, ab_on ? theme::RED_ : theme::PHOS},
        {"AGL", f1("%5.0f %s", u.alt(t.agl), upper(u.alt_l).c_str()),
         t.agl < 300.0 ? theme::RED_ : theme::PHOS},
        {"COMB", f1("%3.0f %%", t.fuel / CFG.fuel_capacity * 100.0),
         theme::PHOS}};
    if (!show_panel) {
        // Cristal detras del bloque: era el unico grupo de datos sin fondo, y
        // sobre cielo de mediodia o nieve la sombra de un pixel no basta para
        // sostener cinco lineas de texto pequeno. El ancho sale del valor
        // mas largo para que "MIL 100% [SHIFT]" no se salga del marco.
        float vw = 0.0f;
        for (const BRow& r : left)
            vw = std::max(vw, ui::width(r.val.c_str(), 14.0f, 0.6f,
                                        ui::Weight::Medium));
        // Tope alineado con la tarjeta de mision y ancho limitado para que
        // quede un hueco de cristal antes de la columna tactica (x + 206).
        const Rectangle lb{view.x + 14.0f, view.y + 22.0f,
                           std::clamp(76.0f + vw, 150.0f, 186.0f), 132.0f};
        ui::glass(lb, theme::A_PANEL, theme::R_PANEL);
        float bx = view.x + 26.0f, by = view.y + 32.0f;
        for (const BRow& r : left) {
            // Etiqueta en STEEL y no STEEL_DIM: sobre cristal el gris oscuro
            // casi desaparecia. Sigue por debajo del valor en tamano y brillo.
            ui::text(bx, by + 1.0f, r.tag, 9.0f, theme::STEEL, 1.4f,
                     ui::Weight::SemiBold);
            ui::text(bx + 52.0f, by - 2.0f, r.val.c_str(), 14.0f, r.c, 0.6f,
                     ui::Weight::Medium);
            by += 19.0f;
        }
    }

    // --- Contador tactico de combate (arriba derecha, bajo AJUSTES O) ------
    if (!show_panel) {
        const WeaponSystem& w0 = sim.weapons;
        int alive_b = 0;
        for (const Bandit& b : w0.bandits) if (b.alive) ++alive_b;
        const Rectangle sc_box{right - 224.0f, view.y + 60.0f, 208.0f, 44.0f};
        ui::glass(sc_box, theme::A_PANEL, theme::R_PANEL);
        ui::outline(sc_box, theme::HAIRLINE, theme::R_PANEL);
        ui::text(sc_box.x + 12.0f, sc_box.y + 6.0f,
                 TextFormat("OLA %d   HOSTILES %d", w0.wave, alive_b),
                 9.5f, theme::AMBER, 1.2f, ui::Weight::SemiBold);
        ui::text(sc_box.x + 12.0f, sc_box.y + 23.0f,
                 TextFormat("PTS %04d   BAJAS %d", w0.score, w0.kills_air + w0.sams_destroyed),
                 11.0f, theme::PHOS, 1.0f, ui::Weight::Medium);
    }

    // --- Gas y velocidad vertical, debajo de la cinta de altitud (sin solapar) ---
    const bool ab = sim.controls.afterburner && t.ab > 0.02;
    const float tx = right - 92.0f;
    const std::string thr = ab
        ? f1("AB  %3.0f%%", t.ab * 100.0)
        : f1("THR %3.0f%%", sim.controls.throttle * 100.0);
    // Por debajo del final de la cinta (cy + 150) y no dentro: a 144 el
    // ultimo numero de la regla de altitud caia encima de THR.
    ui::text_center(tx, cy + 162.0f, thr.c_str(), 11.0f,
                    ab ? theme::RED_ : theme::PHOS_MID, 1.2f,
                    ui::Weight::SemiBold);
    ui::text_center(tx, cy + 180.0f,
                    f1("VS %+5.0f", u.vs(t.vs)).c_str(), 9.5f, theme::PHOS_DIM, 1.0f);

    // Modo de camara y teclas de consulta: arriba, bajo la columna de datos,
    // donde no compiten con la escalera de cabeceo.
    if (!show_panel) {
        const std::string cam_lbl =
            std::string("CAM [") + FlightCamera::NAMES[sim.cam.mode] + "]  F1";
        ui::text(view.x + 26.0f, view.y + 132.0f, cam_lbl.c_str(), 8.5f,
                 theme::STEEL_DIM, 1.2f);
    }

    // --- Bloque primario (solo en vistas externas: en CABINA deja libres las 3 pantallas MFD) ---
    if (sim.cam.mode != FlightCamera::COCKPIT) {
    constexpr float BW = 460.0f, BH = 62.0f;
    const float x0 = cx - BW * 0.5f, y0 = bot - 116.0f;
    const Rectangle block{x0, y0, BW, BH};
    ui::glass(block, 0.66f, 4.0f);
    ui::brackets(block, 9.0f, theme::with_alpha(theme::PHOS, 90));
    for (int k = 1; k < 4; ++k) {
        const float px = x0 + BW * k / 4.0f;
        ui::vline(px, y0 + 10.0f, y0 + BH - 10.0f, theme::HAIRLINE);
    }
    auto cell = [&](int k, const char* label, const char* value,
                    const char* unit, Color col) {
        const float cw = BW / 4.0f;
        const float mid = x0 + cw * k + cw * 0.5f;
        ui::text_center(mid, y0 + 7.0f, label, 9.5f, theme::STEEL, 1.4f,
                        ui::Weight::SemiBold);
        ui::text_center(mid, y0 + 21.0f, value, 24.0f, col, 0.5f,
                        ui::Weight::Medium);
        ui::text_center(mid, y0 + BH - 14.0f, unit, 8.5f, theme::STEEL,
                        1.0f);
    };

    cell(0, "VELOCIDAD TAS", f1("%.0f", u.spd(t.tas)).c_str(),
         upper(u.speed_l).c_str(), t.mach > 1.0 ? theme::AMBER : theme::BONE);
    // El factor de carga es el numero que mas rapido mata: color propio.
    const Color gcol = (t.nz > CFG.n_limit_pos || t.nz < CFG.n_limit_neg)
                       ? theme::RED_
                       : ((t.nz > 7.0 || t.nz < -2.0) ? theme::AMBER
                                                      : theme::BONE);
    cell(1, "CARGA", f1("%+.1f", t.nz).c_str(), "G", gcol);
    cell(2, "ALTITUD", f1("%.0f", u.alt(t.altitude)).c_str(),
         upper(u.alt_l).c_str(), theme::BONE);

    // Cuanto esta interviniendo la computadora. AUTO significa que la ley
    // esta obedeciendo; cualquier otra cosa, que te esta corrigiendo.
    const FlyByWire& fbw = sim.fbw;
    const char* est = "AUTO";
    Color ecol = theme::PHOS;
    if (!fbw.enabled) { est = "OFF"; ecol = theme::RED_; }
    else if (fbw.low_speed > 0.35) { est = "V-MIN"; ecol = theme::RED_; }
    else if (fbw.alpha_protection > 0.35) { est = "A-LIM"; ecol = theme::AMBER; }
    else if (fbw.saturated) { est = "SAT"; ecol = theme::AMBER; }
    cell(3, "ESTABILIZACION", est, sim.arcade_mode ? "ARCADE" : "FBW", ecol);

    const double inter = clampd(std::max(fbw.low_speed, fbw.alpha_protection),
                                0.0, 1.0);
    if (inter > 0.02) {
        const float bx2 = x0 + BW * 0.75f + 10.0f;
        const float bw2 = BW / 4.0f - 20.0f;
        ui::bar(Rectangle{bx2, y0 + BH - 6.0f, bw2, 2.0f}, inter, ecol,
                theme::with_alpha(theme::RED_DIM, 150));
    }
    }

    // --- Armamento y configuracion, abajo a la derecha (tarjeta visual) ----
    const WeaponSystem& w = sim.weapons;
    const float sx = right - 246.0f;
    const float sw = 226.0f;
    const float sh = 114.0f;
    const float sy = bot - 144.0f;
    const Rectangle sbox{sx, sy, sw, sh};
    ui::glass(sbox, 0.66f, 6.0f);
    ui::outline(sbox, theme::HAIRLINE, 6.0f);

    // Fila 1: Misiles R-77 con icono + pastillas visuales
    const int max_m = sim.arcade_mode ? 8 : WeaponSystem::MISSILE_COUNT;
    ui::icon(ui::Icon::Missile, sx + 16.0f, sy + 18.0f, 13.0f,
             w.missiles_left > 0 ? theme::PHOS : theme::STEEL_DIM);
    ui::text(sx + 30.0f, sy + 12.0f, "R-77", 9.5f, theme::STEEL, 1.0f, ui::Weight::SemiBold);
    ui::pips(sx + 74.0f, sy + 14.0f, std::min(w.missiles_left, max_m), max_m,
             11.0f, 7.0f, theme::PHOS, theme::with_alpha(theme::HAIRLINE, 160), 3.0f);
    ui::text_right(sx + sw - 12.0f, sy + 11.0f, f1("%d", w.missiles_left).c_str(),
                   12.0f, w.missiles_left > 0 ? theme::PHOS : theme::STEEL_DIM, 0.6f,
                   ui::Weight::SemiBold);

    // Fila 2: Canon GSh-30-1 con icono + barra de municion
    const int max_r = sim.arcade_mode ? WeaponSystem::GUN_ROUNDS_ARCADE : WeaponSystem::GUN_ROUNDS;
    ui::icon(ui::Icon::Bullet, sx + 16.0f, sy + 42.0f, 13.0f,
             w.rounds > 0 ? theme::PHOS : theme::STEEL_DIM);
    ui::text(sx + 30.0f, sy + 36.0f, "30MM", 9.5f, theme::STEEL, 1.0f, ui::Weight::SemiBold);
    ui::bar(Rectangle{sx + 74.0f, sy + 40.0f, 96.0f, 5.0f},
            clampd(static_cast<double>(w.rounds) / std::max(max_r, 1), 0.0, 1.0),
            w.rounds > 25 ? theme::PHOS : theme::AMBER,
            theme::with_alpha(theme::HAIRLINE, 160));
    ui::text_right(sx + sw - 12.0f, sy + 35.0f, f1("%d", w.rounds).c_str(),
                   12.0f, w.rounds > 0 ? theme::BONE : theme::STEEL_DIM, 0.6f,
                   ui::Weight::Medium);

    // Fila 3: Bengalas con icono + barra ambar
    const int max_f = sim.arcade_mode ? WeaponSystem::FLARE_COUNT_ARCADE : WeaponSystem::FLARE_COUNT;
    ui::icon(ui::Icon::Flare, sx + 16.0f, sy + 66.0f, 13.0f,
             w.flares_left > 0 ? theme::AMBER : theme::STEEL_DIM);
    ui::text(sx + 30.0f, sy + 60.0f, "FLR", 9.5f, theme::STEEL, 1.0f, ui::Weight::SemiBold);
    ui::bar(Rectangle{sx + 74.0f, sy + 64.0f, 96.0f, 5.0f},
            clampd(static_cast<double>(w.flares_left) / std::max(max_f, 1), 0.0, 1.0),
            theme::AMBER, theme::with_alpha(theme::HAIRLINE, 160));
    ui::text_right(sx + sw - 12.0f, sy + 59.0f, f1("%d", w.flares_left).c_str(),
                   12.0f, w.flares_left > 0 ? theme::AMBER : theme::STEEL_DIM, 0.6f,
                   ui::Weight::Medium);

    // Fila 4: Pildoras visuales de configuracion (TREN / FLAPS / MODO)
    ui::hline(sx + 10.0f, sx + sw - 10.0f, sy + 82.0f, theme::HAIRLINE);
    auto pill = [](float px, float py, float pw, const char* lbl, bool active, Color on_c) {
        const Rectangle r{px, py, pw, 20.0f};
        DrawRectangleRounded(r, 0.35f, 4,
                             active ? theme::with_alpha(on_c, 42)
                                    : theme::with_alpha(theme::VOID_, 110));
        ui::outline(r, active ? on_c : theme::with_alpha(theme::HAIRLINE, 140), 4.0f);
        ui::text_center(px + pw * 0.5f, py + 4.5f, lbl, 8.5f,
                        active ? on_c : theme::STEEL_DIM, 0.9f, ui::Weight::SemiBold);
    };
    pill(sx + 10.0f,  sy + 88.0f, 64.0f, "TREN",  sim.controls.gear > 0.5, theme::AMBER);
    pill(sx + 80.0f,  sy + 88.0f, 64.0f, "FLAPS", sim.controls.flaps > 0.5, theme::CYAN_);
    pill(sx + 150.0f, sy + 88.0f, 66.0f, sim.arcade_mode ? "ARCADE" : "REAL",
         sim.arcade_mode, theme::PHOS);

    // --- Avisos RWR (pildora visual con tecla/boton) -----------------------
    // En primera persona va justo bajo la cinta de rumbo (y=58), con maxima
    // prioridad visual y sin solapar subtitulos de radio ni notificaciones.
    const bool has_gp = sim.gamepad_enabled && IsGamepadAvailable(0);
    if (w.rwr_launch) {
        const bool blink = (static_cast<int>(GetTime() * 6.0) % 2) == 0;
        if (blink) {
            const Rectangle rb{cx - 178.0f, view.y + 58.0f, 356.0f, 26.0f};
            ui::glass(rb, 0.86f, 5.0f);
            ui::outline(rb, theme::RED_, 5.0f, 1.5f);
            ui::text(rb.x + 14.0f, rb.y + 6.0f, "MISIL ENTRANTE", 11.5f, theme::RED_,
                     1.6f, ui::Weight::SemiBold);
            ui::hint(rb.x + 178.0f, rb.y + 5.0f, has_gp ? "L3" : "ESPACIO",
                     "BENGALAS", has_gp, theme::AMBER);
        }
    } else if (w.rwr_tracking) {
        const Rectangle rb{cx - 135.0f, view.y + 58.0f, 270.0f, 24.0f};
        ui::glass(rb, 0.72f, 5.0f);
        ui::outline(rb, theme::with_alpha(theme::AMBER, 180), 5.0f);
        ui::text_center(cx, rb.y + 6.0f, "RWR · RADAR RASTREANDO", 10.0f,
                        theme::AMBER, 1.4f, ui::Weight::SemiBold);
    }

    // --- Guia rapida visual de controles (centrada exactamente al pixel) ---
    if (!show_panel) {
        struct HintItem { const char* k; const char* a; };
        const HintItem gp_h[5] = {{"RT", "AB"}, {"A", "CANON"}, {"X", "MISIL"}, {"L3", "BENGALAS"}, {"Y", "CAM"}};
        const HintItem kb_h[5] = {{"SHF", "AB"}, {"ENT", "CANON"}, {"BKS", "MISIL"}, {"ESP", "BENGALAS"}, {"C", "CAM"}};
        const HintItem* list = has_gp ? gp_h : kb_h;
        // Medir ancho exacto antes de dibujar para centrar sin desfase
        auto item_w = [&](const HintItem& it) -> float {
            // Mismo calculo que usa hint() al dibujar: con iconos el ancho es
            // el del cuadrado, y duplicar la formula aqui lo desalineaba.
            const float kw = ui::prompt_width(it.k, has_gp, 10.0f);
            return kw + 6.0f + ui::width(it.a, 10.0f, 1.2f, ui::Weight::Medium);
        };
        float total_w = 0.0f;
        for (int i = 0; i < 5; ++i) total_w += item_w(list[i]) + (i < 4 ? 16.0f : 0.0f);
        float hx = cx - total_w * 0.5f;
        const float hy = bot - 47.0f;
        for (int i = 0; i < 5; ++i) {
            hx += ui::hint(hx, hy, list[i].k, list[i].a, has_gp, theme::STEEL);
        }
    }

    // --- Indicador de fuego / aviso puntual (sin solapar RWR ni radio) -----
    if (w.firing) {
        ui::text_center(cx, cy + 88.0f, "FUEGO", 10.0f, theme::RED_,
                        2.0f, ui::Weight::SemiBold);
    } else if (w.event_t > 0.0 && w.kill_banner_t <= 0.01
               && !w.rwr_launch && !w.rwr_tracking && sim.message_t <= 0.0) {
        const float ev_y = view.y + 94.0f;
        const float ew = ui::width(w.last_event.c_str(), 10.0f, 1.2f, ui::Weight::SemiBold) + 28.0f;
        const Rectangle eb{cx - ew * 0.5f, ev_y, ew, 22.0f};
        ui::glass(eb, 0.72f, 4.0f);
        ui::outline(eb, theme::with_alpha(theme::AMBER, 175), 4.0f);
        ui::text_center(cx, eb.y + 5.0f, w.last_event.c_str(), 10.0f,
                        theme::AMBER, 1.2f, ui::Weight::SemiBold);
    }
}

// --------------------------------------------------------------------------
// Vision en tunel: bajo G la sangre abandona la retina antes que el cerebro,
// asi que el campo visual se cierra desde fuera hacia dentro y el piloto
// sigue consciente un par de segundos viendo por una pajita.
void Hud::gloc_overlay(const Telemetry& t, Rectangle view) {
    const double gp = clampd(t.gloc, 0.0, 1.0);
    const double gn = clampd(t.redout, 0.0, 1.0);
    const Vector2 c{view.x + view.width * 0.5f, view.y + view.height * 0.5f};
    const float maxr = std::hypot(view.width, view.height) * 0.5f;
    BeginScissorMode(static_cast<int>(view.x), static_cast<int>(view.y),
                     static_cast<int>(view.width),
                     static_cast<int>(view.height));

    // +G Blackout (tunel gris -> negro, identico en todas las camaras)
    if (gp > 0.02) {
        const float radius = maxr * (1.0f - static_cast<float>(gp) * 0.95f);
        const float band = std::max(3.0f, (maxr - radius) / 18.0f);
        for (int i = 0; i < 18; ++i) {
            const float rr = radius + i * band;
            const int a = static_cast<int>(gp * 255.0
                                           * std::pow(1.0 - i / 18.0, 1.5));
            if (a <= 0) continue;
            DrawRing(c, rr, rr + band + 1.0f, 0.0f, 360.0f, 64,
                     Color{0, 0, 0, static_cast<unsigned char>(a)});
        }
        const unsigned char veil =
            static_cast<unsigned char>(clampd(gp * 90.0, 0.0, 120.0));
        if (veil > 2) DrawRectangleRec(view, Color{128, 130, 134, veil});
        if (gp > 0.90) DrawRectangleRec(view, Color{0, 0, 0, 240});
    }

    // -G Redout (velo carmesi periferico -> rojo intenso, identico en todas las camaras)
    if (gn > 0.02) {
        const float radius = maxr * (1.0f - static_cast<float>(gn) * 0.85f);
        const float band = std::max(3.0f, (maxr - radius) / 14.0f);
        for (int i = 0; i < 14; ++i) {
            const float rr = radius + i * band;
            const int a = static_cast<int>(gn * 220.0
                                           * std::pow(1.0 - i / 14.0, 1.4));
            if (a <= 0) continue;
            DrawRing(c, rr, rr + band + 1.0f, 0.0f, 360.0f, 64,
                     Color{175, 16, 18, static_cast<unsigned char>(a)});
        }
        const unsigned char rveil =
            static_cast<unsigned char>(clampd(gn * 135.0, 0.0, 175.0));
        if (rveil > 2) DrawRectangleRec(view, Color{165, 18, 22, rveil});
    }
    EndScissorMode();
}

// --------------------------------------------------------------------------
void Hud::draw(const Simulator& sim, int screen_w, int screen_h) {
    // Se fijan una vez por cuadro y valen para todo el dibujo del panel.
    g_fs = font_scale;
    W = panel_w();

    // Con el panel delante, la rueda es suya: recorre el contenido en vez de
    // abrir el campo de vision. El zoom sigue en las teclas + y -.
    if (show_panel) {
        const float wheel = GetMouseWheelMove();
        if (wheel != 0.0f)
            panel_scroll = static_cast<float>(clampd(
                panel_scroll - wheel * 62.0, 0.0, panel_max_scroll));
    }

    // El mundo ocupa toda la pantalla. El panel es un cristal encima, asi que
    // la simbologia se calcula igual lo encienda TAB o no: al abrirlo no se
    // descoloca ni una cinta.
    const Rectangle view = view_rect(true, screen_w, screen_h);

    // Velo de contraste: arriba y abajo, donde viven el arco de rumbo y el
    // bloque primario. Sobre un cielo de mediodia o nieve, la menta sola se
    // pierde; el degradado devuelve la lectura sin una caja por dato.
    for (int i = 0; i < 16; ++i)
        DrawRectangle(0, i * 8, screen_w, 9,
                      theme::with_alpha(theme::VOID_,
                                        static_cast<unsigned char>((16 - i) * 3)));
    for (int i = 0; i < 20; ++i)
        DrawRectangle(0, screen_h - 160 + i * 8, screen_w, 9,
                      theme::with_alpha(theme::VOID_,
                                        static_cast<unsigned char>(i * 4)));

    ui::set_text_shadow(true);

    // El recorte evita que la escalera se salga de la ventana a alabeos altos.
    BeginScissorMode(static_cast<int>(view.x), static_cast<int>(view.y),
                     static_cast<int>(view.width),
                     static_cast<int>(view.height));
    symbology(sim, view);
    tapes(sim.dyn.tel, *sim.units, view);
    cockpit_panel(sim, view);
    EndScissorMode();

    alerts(sim.dyn.tel, view);

    // Panel lateral (TAB). Va despues de la simbologia: cuando esta abierto es
    // lo que se consulta y tiene que tapar las cintas, no al reves.
    if (show_panel) panel(sim, screen_h);

    // Boton de ajustes, arriba a la derecha. Fuera del recorte: no forma
    // parte de la simbologia de vuelo, es cristaleria de la aplicacion.
    const Rectangle b = sim.settings_button();
    const bool hover = CheckCollisionPointRec(GetMousePosition(), b);
    // Mismo cristal que los paneles: es un boton de la aplicacion, no una
    // lectura de vuelo, y no debe parecer otra caja de dato.
    ui::glass(b, hover ? 0.85f : theme::A_PANEL, theme::R_PANEL);
    ui::outline(b, hover ? theme::AMBER : theme::HAIRLINE, theme::R_PANEL);
    ui::text_center(b.x + b.width * 0.5f, b.y + 6.0f, "AJUSTES  O", 10.0f,
                    hover ? theme::AMBER : theme::STEEL, 1.4f,
                    ui::Weight::SemiBold);

    if (sim.dyn.tel.gloc > 0.02 || sim.dyn.tel.redout > 0.02)
        gloc_overlay(sim.dyn.tel, view);
    if (sim.show_help) help_overlay(view);
    ui::set_text_shadow(false);
}

}  // namespace su57
