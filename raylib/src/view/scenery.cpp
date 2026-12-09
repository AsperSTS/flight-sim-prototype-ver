#include "view/scenery.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "view/renderer.hpp"
#include "view/theme.hpp"

namespace su57 {
namespace {

// El bloque de reconstruccion. El bosque se rehace al cruzarlo, no cada
// cuadro: a 300 m/s son unos ocho segundos entre reconstrucciones.
constexpr double BLOCK = 2400.0;

// Ruido determinista en [0,1) a partir de coordenadas enteras. Asi el bosque
// sale siempre en los mismos sitios.
double hash2(long i, long j, long salt) {
    long h = (i * 73856093L) ^ (j * 19349663L) ^ (salt * 83492791L);
    h = (h ^ (h >> 13)) * 1274126177L;
    return static_cast<double>((h ^ (h >> 16)) & 0xFFFFFF) / 16777216.0;
}

}  // namespace

PineForest::~PineForest() { unload(); }

void PineForest::unload() {
    if (has_) {
        UnloadModel(model_);
        has_ = false;
        trees_ = 0;
    }
}

// --------------------------------------------------------------------------
void PineForest::begin_build(long ki, long kj) {
    building_ = true;
    bi_ = ki;
    bj_ = kj;
    scan_ = 0;
    pending_.clear();
    pending_.reserve(4096);
}

// Siembra una franja de filas. El reparto es por FILAS y no por numero de
// arboles porque el coste esta en las consultas al terreno, que se hacen
// mires o no acabe saliendo un arbol.
void PineForest::step_build(const TimeOfDay& tod) {
    const double cn = bi_ * BLOCK + BLOCK * 0.5;
    const double ce = bj_ * BLOCK + BLOCK * 0.5;
    const double sp = spacing;
    const long i0 = static_cast<long>(std::floor((cn - range) / sp));
    const long i1 = static_cast<long>(std::floor((cn + range) / sp));
    const long j0 = static_cast<long>(std::floor((ce - range) / sp));
    const long j1 = static_cast<long>(std::floor((ce + range) / sp));

    const int total = static_cast<int>(i1 - i0) + 1;
    const int slice = std::max(1, total / 8);   // ocho fotogramas
    const int hasta = std::min(scan_ + slice, total);

    for (int s = scan_; s < hasta; ++s) {
        const long i = i0 + s;
        for (long j = j0; j <= j1; ++j) {
            // Desorden pseudoaleatorio: sin el, el bosque seria una
            // cuadricula y se veria al instante que es artificial.
            const double n = i * sp + hash2(i, j, 1) * sp * 0.85;
            const double e = j * sp + hash2(i, j, 2) * sp * 0.85;
            if ((n - cn) * (n - cn) + (e - ce) * (e - ce) > range * range)
                continue;
            // El árbol lo decide el mundo procedural, no una cota fija: no
            // crece en el agua, ni en el cauce de un río, ni donde el clima
            // no da suelo abierto. La densidad sale del bioma (bosque,
            // estepa, selva...) y cae sola al acercarse a la nieve o la roca.
            const WorldSample s = terrain_.sample(n, e);
            if (s.underwater() || s.riverBank > 0.05f) continue;
            if (s.height <= MIN_ALT || s.height >= MAX_ALT) continue;
            const double prob = clampd(
                terrain_.world().surface(s, 0.85f).treeDensity * 1.15,
                0.0, 0.95);
            if (hash2(i, j, 3) >= prob) continue;
            pending_.push_back(Tree{n, e, s.height, 13.0 + 15.0 * hash2(i, j, 4),
                                    0.80 + 0.40 * hash2(i, j, 5)});
        }
    }
    scan_ = hasta;
    if (scan_ < total) return;          // aun quedan franjas

    // Sembrado completo: se teje la malla y se releva al bosque anterior.
    building_ = false;
    ki_ = bi_;
    kj_ = bj_;
    upload(tod);
}

// --------------------------------------------------------------------------
void PineForest::upload(const TimeOfDay& tod) {
    unload();
    const std::vector<Tree>& trees = pending_;
    trees_ = static_cast<int>(trees.size());
    if (trees.empty()) return;

    // --- Malla ------------------------------------------------------------
    // Cada pino son dos conos apilados de cinco caras: la silueta escalonada
    // de una conifera. 10 triangulos por arbol.
    constexpr int SIDES = 5;
    constexpr int TRIS_PER_TREE = SIDES * 2;
    const double day = tod.daylight();
    const Vec3 sun = tod.sun_dir();

    ::Mesh mesh{};
    mesh.triangleCount = trees_ * TRIS_PER_TREE;
    mesh.vertexCount = mesh.triangleCount * 3;
    mesh.vertices = static_cast<float*>(
        MemAlloc(mesh.vertexCount * 3 * sizeof(float)));
    mesh.normals = static_cast<float*>(
        MemAlloc(mesh.vertexCount * 3 * sizeof(float)));
    mesh.colors = static_cast<unsigned char*>(
        MemAlloc(mesh.vertexCount * 4 * sizeof(unsigned char)));

    int v = 0;
    auto emit = [&](const Vec3& p, const Vec3& nrm, Color c) {
        const Vector3 r = to_rl(p);
        mesh.vertices[v * 3 + 0] = r.x;
        mesh.vertices[v * 3 + 1] = r.y;
        mesh.vertices[v * 3 + 2] = r.z;
        const Vector3 nr = to_rl(nrm);
        mesh.normals[v * 3 + 0] = nr.x;
        mesh.normals[v * 3 + 1] = nr.y;
        mesh.normals[v * 3 + 2] = nr.z;
        mesh.colors[v * 4 + 0] = c.r;
        mesh.colors[v * 4 + 1] = c.g;
        mesh.colors[v * 4 + 2] = c.b;
        mesh.colors[v * 4 + 3] = 255;
        ++v;
    };

    for (const Tree& t : trees) {
        // Dos pisos: base ancha abajo, cono mas estrecho arriba.
        const double lvl_z[3] = {-(t.h + t.size * 0.30),
                                 -(t.h + t.size * 0.62),
                                 -(t.h + t.size)};
        const double lvl_r[2] = {t.size * 0.34, t.size * 0.22};
        const double apex_z[2] = {lvl_z[1] + -t.size * 0.14, lvl_z[2]};

        for (int lvl = 0; lvl < 2; ++lvl) {
            const double rad = lvl_r[lvl];
            const double zb = lvl_z[lvl];
            const double zt = (lvl == 0) ? apex_z[0] : apex_z[1];
            for (int k = 0; k < SIDES; ++k) {
                const double a0 = 2.0 * M_PI * k / SIDES;
                const double a1 = 2.0 * M_PI * (k + 1) / SIDES;
                const Vec3 p0{t.n + rad * std::cos(a0),
                              t.e + rad * std::sin(a0), zb};
                const Vec3 p1{t.n + rad * std::cos(a1),
                              t.e + rad * std::sin(a1), zb};
                const Vec3 ap{t.n, t.e, zt};
                // Normal de la cara lateral: hacia fuera y hacia arriba
                const double am = (a0 + a1) * 0.5;
                const Vec3 nrm = glm::normalize(
                    Vec3{std::cos(am) * 0.86, std::sin(am) * 0.86, -0.51});
                // Iluminacion: la misma ley que el terreno, para que el
                // bosque no parezca pegado encima con otro sol.
                const double ndotl = clampd(glm::dot(nrm, sun), 0.0, 1.0);
                const double ov = clampd(overcast, 0.0, 1.0);
                const double lit = (0.26 + 0.18 * day) * (1.0 + 0.62 * ov)
                                   + 0.72 * day * ndotl * (1.0 - 0.88 * ov);
                const double k2 = lit * t.tint;
                const Color c{
                    static_cast<unsigned char>(clampd(30 * k2, 0, 255)),
                    static_cast<unsigned char>(clampd(88 * k2, 0, 255)),
                    static_cast<unsigned char>(clampd(44 * k2, 0, 255)), 255};
                emit(p0, nrm, c);
                emit(p1, nrm, c);
                emit(ap, nrm, c);
            }
        }
    }

    UploadMesh(&mesh, false);
    model_ = LoadModelFromMesh(mesh);
    has_ = true;
}

// --------------------------------------------------------------------------
void PineForest::draw(const Vec3& ac_pos, const TimeOfDay& tod) {
    if (!enabled) return;
    // Desde muy alto un pino no cubre ni un pixel: dibujarlo solo produce
    // centelleo, que es peor que no dibujarlo.
    if (-ac_pos.z > fade_alt) return;

    const long ki = static_cast<long>(std::floor(ac_pos.x / BLOCK));
    const long kj = static_cast<long>(std::floor(ac_pos.y / BLOCK));
    const double hour_q = std::floor(tod.hour * 6.0)
                          + 100.0 * std::floor(clampd(overcast, 0, 1) * 8.0);

    // La luz cambia sin que cambie el bosque: no hace falta volver a sembrar,
    // basta con recolorear los mismos arboles.
    if (has_ && hour_q != key_hour_ && !building_) {
        key_hour_ = hour_q;
        upload(tod);
    }
    if (!building_ && (!has_ || ki != ki_ || kj != kj_)) {
        begin_build(ki, kj);
        key_hour_ = hour_q;
    }
    if (building_) step_build(tod);

    if (has_) DrawModel(model_, Vector3{0, 0, 0}, 1.0f, WHITE);
}

}  // namespace su57
