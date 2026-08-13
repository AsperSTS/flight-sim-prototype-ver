#include "vehicles/su57_mesh.hpp"

#include <array>
#include <cmath>

namespace su57 {
namespace {

// Estaciones del fuselaje: (x, semianchura, z_superior(neg), z_inferior(pos)).
// El Su-57 es muy plano y ancho en el centro (fuselaje sustentador) y se
// estrecha en cola dejando entre los dos motores el "aguijon" caracteristico.
struct Station { double x, w, zt, zb; };
constexpr std::array<Station, 13> STATIONS = {{
    {  9.90, 0.05, -0.04, 0.04},   // punta del morro
    {  8.90, 0.34, -0.28, 0.24},
    {  7.60, 0.70, -0.54, 0.46},
    {  6.20, 1.06, -0.82, 0.62},
    {  4.60, 1.44, -0.92, 0.78},
    {  2.80, 1.76, -0.90, 0.94},
    {  1.00, 1.98, -0.78, 1.04},
    { -1.00, 2.06, -0.72, 1.04},   // seccion maxima
    { -3.20, 2.06, -0.72, 1.00},
    { -5.40, 1.98, -0.70, 0.92},
    { -7.60, 1.86, -0.64, 0.80},
    { -9.60, 1.74, -0.56, 0.70},
    {-11.00, 1.62, -0.48, 0.60},   // plano de las toberas
}};

Vec3 lerp3(const Vec3& a, const Vec3& b, double k) { return a + (b - a) * k; }

}  // namespace

WireMesh build_su57() {
    WireMesh m;

    // ---------------- Fuselaje ---------------------------------------------
    std::vector<std::vector<int>> rings;
    for (const Station& s : STATIONS)
        rings.push_back(m.add("fuselage", ring(s.x, s.w, s.zt, s.zb), true));
    for (std::size_t i = 0; i + 1 < rings.size(); ++i)
        m.link_rings("fuselage", rings[i], rings[i + 1]);

    // Aristas longitudinales marcadas (chines): la linea que da la firma radar
    std::vector<Vec3> chine_r, chine_l;
    for (const Station& s : STATIONS) {
        chine_r.push_back(Vec3{s.x, s.w * 1.02, (s.zt + s.zb) * 0.5});
        chine_l.push_back(Vec3{s.x, -s.w * 1.02, (s.zt + s.zb) * 0.5});
    }
    m.add("detail", chine_r);
    m.add("detail", chine_l);

    // ---------------- Cabina ------------------------------------------------
    std::vector<Vec3> canopy;
    for (int i = 0; i < 9; ++i) {
        const double t = i / 8.0;
        const double x = 7.1 - 4.1 * t;
        const double h = 0.72 * std::sin(M_PI * std::min(1.0, t * 1.05 + 0.05));
        canopy.push_back(Vec3{x, 0.0, -0.92 - h});
    }
    const std::vector<int> top = m.add("canopy", canopy);
    for (int side : {1, -1}) {
        std::vector<Vec3> pts;
        for (int i = 0; i < 9; ++i) {
            const double t = i / 8.0;
            const double x = 7.1 - 4.1 * t;
            const double wdt = 0.62 * std::sin(M_PI * std::min(1.0, t * 1.05 + 0.08));
            pts.push_back(Vec3{x, side * wdt,
                               -0.86 - 0.30 * std::sin(M_PI * t)});
        }
        const std::vector<int> s = m.add("canopy", pts);
        for (std::size_t k = 0; k < top.size() && k < s.size(); ++k)
            m.link("canopy", top[k], s[k]);
    }

    // ---------------- Extensiones de raiz (LERX) ----------------------------
    // Generan el vortice que sostiene la sustentacion a alfa alta.
    for (int side : {1, -1}) {
        std::vector<Vec3> pts;
        for (int i = 0; i < 7; ++i) {
            const double t = i / 6.0;
            pts.push_back(Vec3{6.9 - 4.3 * t,
                               side * (0.72 + 1.32 * std::pow(t, 1.6)), -0.10});
        }
        pts.push_back(Vec3{2.60, side * 2.06, -0.12});  // empalma con el ala
        m.add("lerx", pts);
    }

    // ---------------- Alas: trapecio con 48 grados de flecha ----------------
    for (int side : {1, -1}) {
        const Vec3 root_le{2.60, side * 2.06, -0.12};
        const Vec3 root_te{-6.30, side * 2.06, -0.04};
        const Vec3 tip_le{-3.10, side * 7.05, -0.34};
        const Vec3 tip_te{-5.00, side * 7.05, -0.32};
        m.add("wing", {root_le, tip_le, tip_te, root_te}, true);
        // Nervios interiores: dan sensacion de superficie sin usar texturas
        for (double k : {0.25, 0.5, 0.75})
            m.add("wing", {lerp3(root_le, tip_le, k), lerp3(root_te, tip_te, k)});
        // Linea de charnela de los elevones
        m.add("detail", {lerp3(root_le, root_te, 0.75),
                         lerp3(tip_le, tip_te, 0.72)});
    }

    // ---------------- Estabilizadores horizontales todo-moviles -------------
    // No tienen charnela: la superficie entera gira. Por eso el avion
    // conserva control en cabeceo a angulos de ataque muy altos.
    for (int side : {1, -1}) {
        m.add("stab", {{-6.40, side * 2.10, 0.06}, {-8.60, side * 5.15, -0.06},
                       {-10.30, side * 5.15, -0.04}, {-9.80, side * 2.10, 0.08}},
              true);
        m.add("stab", {{-7.20, side * 2.10, 0.06}, {-9.10, side * 5.15, -0.05}});
    }

    // ---------------- Derivas verticales inclinadas 26 grados ---------------
    // La inclinacion desvia el eco radar lejos del emisor y ademas convierte
    // parte del timon en mando de cabeceo.
    {
        const double cant = 26.0 * D2R;
        const double by = 2.20, bz = -0.62, hgt = 2.55;
        const double ty = by + hgt * std::sin(cant);
        const double tz = bz - hgt * std::cos(cant);
        for (int side : {1, -1}) {
            m.add("vtail", {{-5.60, side * by, bz}, {-6.95, side * ty, tz},
                            {-9.30, side * ty, tz}, {-9.60, side * by, bz}},
                  true);
            m.add("detail", {{-8.70, side * by, bz}, {-8.55, side * ty, tz}});
        }
    }

    // ---------------- Aguijon de cola entre motores -------------------------
    // Alberga los sensores de retrovision. Es la firma visual del Su-57.
    m.add("detail", {{-9.20, 0.0, 0.10}, {-12.30, 0.0, 0.14}});
    for (int th = 0; th < 360; th += 60) {
        const double a = th * D2R, b = (th + 60) * D2R;
        m.add("detail", {{-12.30, 0.22 * std::cos(a), 0.14 + 0.22 * std::sin(a)},
                         {-12.30, 0.22 * std::cos(b), 0.14 + 0.22 * std::sin(b)}});
    }

    // ---------------- Toberas vectoriales -----------------------------------
    for (int side : {1, -1}) {
        std::vector<int> prev;
        const double xs[2] = {-10.60, -11.55};
        const double rads[2] = {0.62, 0.54};
        for (int k = 0; k < 2; ++k) {
            std::vector<Vec3> r;
            for (int i = 0; i < 10; ++i) {
                const double th = 2.0 * M_PI * i / 10;
                r.push_back(Vec3{xs[k], side * 1.32 + rads[k] * std::cos(th),
                                 0.14 + rads[k] * std::sin(th)});
            }
            const std::vector<int> idx = m.add("nozzle", r, true);
            if (!prev.empty()) m.link_rings("nozzle", prev, idx);
            prev = idx;
        }
    }

    // ---------------- Tomas de aire ----------------------------------------
    for (int side : {1, -1})
        m.add("intake", {{3.90, side * 1.50, 0.34}, {4.25, side * 2.40, 0.28},
                         {2.55, side * 2.50, 0.88}, {2.30, side * 1.60, 0.94}},
              true);

    // ---------------- Tubo de pitot -----------------------------------------
    m.add("detail", {{9.90, 0.0, 0.0}, {11.45, 0.0, -0.02}});
    return m;
}

WireMesh build_gear() {
    WireMesh m;
    // Pata de morro
    m.add("gear", {{4.60, 0.0, 0.55}, {4.60, 0.0, 2.05}});
    for (int i = 0; i < 8; ++i) {
        const double t0 = 2.0 * M_PI * i / 8, t1 = 2.0 * M_PI * (i + 1) / 8;
        m.add("gear", {{4.60 + 0.34 * std::cos(t0), 0.0,
                        1.75 + 0.34 * std::sin(t0)},
                       {4.60 + 0.34 * std::cos(t1), 0.0,
                        1.75 + 0.34 * std::sin(t1)}});
    }
    // Patas principales
    for (int side : {1, -1}) {
        m.add("gear", {{-1.40, side * 1.20, 0.75}, {-1.40, side * 2.30, 2.05}});
        for (int i = 0; i < 8; ++i) {
            const double t0 = 2.0 * M_PI * i / 8, t1 = 2.0 * M_PI * (i + 1) / 8;
            m.add("gear", {{-1.40 + 0.42 * std::cos(t0), side * 2.30,
                            1.68 + 0.42 * std::sin(t0)},
                           {-1.40 + 0.42 * std::cos(t1), side * 2.30,
                            1.68 + 0.42 * std::sin(t1)}});
        }
    }
    return m;
}

}  // namespace su57
