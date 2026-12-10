#include "core/procedural_world.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numeric>
#include <queue>
#include <utility>

namespace su57 {
namespace {

// --------------------------------------------------------------------------
// Ruido de valor. Devuelve un número suave en [0, 1].
//
// El hash es puro: el mismo (i, j, seed) da siempre el mismo valor, así que
// el mundo no necesita semilla guardada ni tabla de alturas en disco.
uint32_t hash2(int x, int y, uint32_t seed) {
    uint32_t h = seed;
    h ^= static_cast<uint32_t>(x) * 0x27d4eb2dU;
    h ^= static_cast<uint32_t>(y) * 0x165667b1U;
    h ^= h >> 15;
    h *= 0x2c1b3c6dU;
    h ^= h >> 12;
    h *= 0x297a2d39U;
    h ^= h >> 15;
    return h;
}

float lattice(int x, int y, uint32_t seed) {
    return static_cast<float>(hash2(x, y, seed)) / 4294967295.0f;
}

float smooth(float t) { return t * t * (3.0f - 2.0f * t); }

float value_noise(float x, float y, uint32_t seed) {
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const float tx = smooth(x - static_cast<float>(x0));
    const float ty = smooth(y - static_cast<float>(y0));
    const float a = lattice(x0, y0, seed);
    const float b = lattice(x0 + 1, y0, seed);
    const float c = lattice(x0, y0 + 1, seed);
    const float d = lattice(x0 + 1, y0 + 1, seed);
    const float top = a + (b - a) * tx;
    const float bottom = c + (d - c) * tx;
    return top + (bottom - top) * ty;
}

float fbm(float x, float y, uint32_t seed, int octaves) {
    float sum = 0.0f, amplitude = 0.5f, frequency = 1.0f, norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amplitude * value_noise(x * frequency, y * frequency,
                                       seed + static_cast<uint32_t>(i) * 101u);
        norm += amplitude;
        amplitude *= 0.5f;
        frequency *= 2.0f;
    }
    return sum / norm;
}

// Ruido de crestas: 1 - |2n - 1|. Los picos forman líneas, que son las
// cordilleras; elevarlo al cuadrado afila las cumbres.
float ridged(float x, float y, uint32_t seed, int octaves) {
    float sum = 0.0f, amplitude = 0.5f, frequency = 1.0f, norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        const float n = value_noise(x * frequency, y * frequency,
                                    seed + static_cast<uint32_t>(i) * 131u);
        float r = 1.0f - std::fabs(2.0f * n - 1.0f);
        r *= r;
        sum += amplitude * r;
        norm += amplitude;
        amplitude *= 0.5f;
        frequency *= 2.0f;
    }
    return sum / norm;
}

float lerp(float a, float b, float t) { return a + (b - a) * t; }

float ss(float e0, float e1, float x) {
    const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Número entre 0 y 1 que depende solo de (i, j, seed).
float hash01(int i, int j, uint32_t seed) {
    return static_cast<float>(hash2(i, j, seed)) / 4294967295.0f;
}

constexpr int DI[8] = {1, 1, 0, -1, -1, -1, 0, 1};
constexpr int DJ[8] = {0, 1, 1, 1, 0, -1, -1, -1};

}  // namespace

// --------------------------------------------------------------------------
ProceduralWorld::ProceduralWorld(const WorldParams& params, bool lazy)
    : p_(params),
      res_(std::max(16, params.res)),
      cell_(params.size / static_cast<float>(std::max(16, params.res))),
      half_(params.size * 0.5f) {
    if (!lazy) generate();
}

// La generación son tres pasadas caras y secuenciales. Partirlas permite
// enseñar la barra de carga y, sobre todo, no bloquear el primer fotograma
// varios segundos de golpe con un mundo de 4 millones de celdas.
void ProceduralWorld::generate() {
    while (!generate_stage()) {}
}

bool ProceduralWorld::generate_stage() {
    if (ready_) return true;
    switch (stage_) {
    case 0: build_heights(); break;
    case 1: fill_depressions(); break;
    case 2: build_drainage(); break;
    default:
        build_lighting();
        coast_anchor(anchor_x_, anchor_z_);
        ready_ = true;
        break;
    }
    ++stage_;
    return ready_;
}

// ---------------------------------------------------------------- forma

float ProceduralWorld::base_height(float x, float z) const {
    // 1. Continentalidad. > 0 tierra, < 0 mar. La costa está donde vale 0.
    //    En modo ARCHIPIELAGO se abre el continente en islas y estrechos.
    const float r = std::sqrt(x * x + z * z) / half_;
    const float warp = (fbm(x / 10000.0f, z / 10000.0f, p_.seed + 11u, 4) - 0.5f) * 0.62f +
                       (fbm(x / 3200.0f, z / 3200.0f, p_.seed + 12u, 3) - 0.5f) * 0.16f;
    const float geology = fbm(x / 12000.0f, z / 12000.0f, p_.seed + 44u, 3);
    float coast = ((p_.preset == 3 ? 0.56f : 0.70f) - r) + warp;
    if (p_.preset == 3) {
        // Archipielago: mas canales marinos e islas volcanicas escarpadas
        const float arch_n = fbm(x / 7500.0f, z / 7500.0f, p_.seed + 19u, 3);
        coast += (arch_n - 0.48f) * 0.75f;
    }

    // La misma mascara geologica deja islas en la plataforma exterior.
    const float island_zone = ss(0.64f, 0.70f, r) * ss(0.96f, 0.84f, r);
    const float island_side = ss(0.02f, 0.16f, z / half_);
    const float islands = ss(0.60f, 0.76f, geology) * island_zone * island_side;
    coast = std::max(coast, islands * 0.24f - 0.08f);

    // La rejilla es cuadrada, pero el borde exterior debe quedar en mar para
    // que el quadtree pueda prolongar el oceano sin cortar una peninsula.
    const float edge = std::max(std::fabs(x), std::fabs(z)) / half_;
    const float ocean_band = ss(0.84f, 0.98f, edge);
    if (ocean_band > 0.0f) {
        coast = lerp(coast, -0.30f, ocean_band);
    }

    // 2. Fondo marino o tierras bajas.
    float h = coast < 0.0f
        ? std::max(coast / 0.25f * p_.ocean_depth, -p_.ocean_depth)
        : p_.lowland * ss(0.0f, 0.30f, coast) + coast * 12.0f * (p_.lowland / 60.0f);

    const float land = ss(0.0f, 0.08f, coast);

    // 3. Colinas, solo donde el ruido de relieve las deja crecer.
    const float rough = ss(0.30f, 0.62f,
                           fbm(x / 8500.0f, z / 8500.0f, p_.seed + 33u, 2));
    const float hills = (fbm(x / 2400.0f, z / 2400.0f, p_.seed + 22u, 4) - 0.5f) * 2.0f;
    h += hills * p_.hills * rough * land;

    // 4. Montañas monumentales (Himalaya / Iztaccihuatl) y cañones tipo Colorado.
    //    `range` agrupa cordilleras; dos escalas de `ridged` dan crestas afiladas
    //    y contrafuertes secundarios sin crear ruido pixelado.
    const float range_lo = (p_.preset == 1) ? 0.34f : 0.42f;
    const float range = ss(range_lo, range_lo + 0.16f, geology);
    const float inland = ss(0.04f, 0.18f, coast);
    const float ridge = ridged(x / p_.mountain_wavelength,
                               z / p_.mountain_wavelength, p_.seed + 55u, 6);
    const float sub_ridge = ridged(x / (p_.mountain_wavelength * 0.42f),
                                   z / (p_.mountain_wavelength * 0.42f), p_.seed + 59u, 4);
    const float peak = std::clamp((ridge - 0.30f) / 0.54f, 0.0f, 1.0f);
    const float massif = std::pow(peak, 1.45f) * (0.80f + 0.20f * sub_ridge);
    h += massif * p_.mountain * range * inland;

    // Cañones tallados en mesetas interiores (estilo Colorado / Top Gun):
    // en zonas de meseta (`mesa`), una banda estrecha de ruido ridged excava
    // un desfiladero profundo con paredes escarpadas y fondo navegable.
    const float canyon_zone = ss(0.30f, 0.48f, geology) * ss(0.66f, 0.50f, geology) * inland * land;
    if (canyon_zone > 0.001f) {
        const float mesa_h = (p_.preset == 2) ? 620.0f : 340.0f;
        const float cr = ridged(x / 4200.0f, z / 4200.0f, p_.seed + 91u, 3);
        // `cr` cerca de 1.0 marca la linea del cañon; se invierte para excavar.
        const float gorge = ss(0.76f, 0.93f, cr);
        h += canyon_zone * mesa_h * (1.0f - 0.86f * gorge);
    }

    // 5. Relieve fino, para que el suelo cercano no sea un plano.
    h += (fbm(x / 140.0f, z / 140.0f, p_.seed + 66u, 3) - 0.5f) * 2.0f
         * p_.detail * land;
    return h;
}

void ProceduralWorld::climate(float x, float z, float h,
                              float& t, float& m) const {
    // Escala compacta (~6.5 km) para que en un teatro de 40-60 km se crucen
    // playas, bosques densos, desiertos/canones y cordilleras nevadas con
    // transiciones suaves.
    const float tn = fbm(x / 6800.0f, z / 6800.0f, p_.seed + 77u, 4);
    const float mn = fbm(x / 6200.0f, z / 6200.0f, p_.seed + 88u, 4);
    const float lat = std::clamp(x / half_, -1.0f, 1.0f);
    float t_bias = 0.56f;
    float m_bias = 0.50f;
    if (p_.preset == 1) { t_bias = 0.42f; m_bias = 0.48f; }       // Himalaya: mas frio y nevado
    else if (p_.preset == 2) { t_bias = 0.68f; m_bias = 0.30f; }  // Canon Rojo: arido/desierto
    else if (p_.preset == 3) { t_bias = 0.64f; m_bias = 0.62f; }  // Archipielago: tropical
    t = std::clamp((tn - 0.5f) * 3.2f + t_bias - lat * 0.14f, 0.0f, 1.0f);
    // Gradiente termico: cumbres por encima de ~2200-3500 m quedan nevadas.
    t = std::clamp(t - std::max(h, 0.0f) / 1400.0f * 0.52f, 0.0f, 1.0f);
    m = std::clamp((mn - 0.5f) * 3.2f + m_bias, 0.0f, 1.0f);
}

// ---------------------------------------------------------------- rejilla

void ProceduralWorld::build_heights() {
    base_.resize(static_cast<std::size_t>(res_) * res_);
    for (int j = 0; j < res_; ++j)
        for (int i = 0; i < res_; ++i)
            base_[index(i, j)] = base_height(node_coord(i), node_coord(j));
    max_height_ = *std::max_element(base_.begin(), base_.end());
}

// Priority flood: el agua entra desde el borde del mundo y llena cada hoyo
// hasta su borde más bajo. Las celdas bajo el nivel del mar son mar y no se
// rellenan. El EPS de 1 mm deja una pendiente mínima dentro de los lagos para
// que el drenaje siempre encuentre salida.
void ProceduralWorld::fill_depressions() {
    constexpr float EPS = 0.001f;
    const int n = res_ * res_;
    filled_ = base_;
    std::vector<uint8_t> done(static_cast<std::size_t>(n), 0);

    using Item = std::pair<float, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;

    const auto seed = [&](int i, int j) {
        const int c = index(i, j);
        if (done[c]) return;
        done[c] = 1;
        queue.push({filled_[c], c});
    };
    for (int k = 0; k < res_; ++k) {
        seed(k, 0);
        seed(k, res_ - 1);
        seed(0, k);
        seed(res_ - 1, k);
    }

    while (!queue.empty()) {
        const int c = queue.top().second;
        queue.pop();
        const int ci = c % res_, cj = c / res_;

        for (int k = 0; k < 8; ++k) {
            const int ni = ci + DI[k], nj = cj + DJ[k];
            if (!in_grid(ni, nj)) continue;
            const int nc = index(ni, nj);
            if (done[nc]) continue;
            done[nc] = 1;
            filled_[nc] = (base_[nc] < p_.sea_level)
                ? base_[nc]
                : std::max(base_[nc], filled_[c] + EPS);
            queue.push({filled_[nc], nc});
        }
    }
}

// Drenaje, caudal y cauces. Se recorre la rejilla de mayor a menor altura para
// que cada celda reciba todo lo de arriba antes de pasarlo aguas abajo.
void ProceduralWorld::build_drainage() {
    const int n = res_ * res_;

    down_.assign(static_cast<std::size_t>(n), -1);
    for (int j = 1; j < res_ - 1; ++j)
        for (int i = 1; i < res_ - 1; ++i) {
            const int c = index(i, j);
            if (base_[c] < p_.sea_level) continue;
            float best = filled_[c];
            for (int k = 0; k < 8; ++k) {
                const int nc = index(i + DI[k], j + DJ[k]);
                if (filled_[nc] < best) {
                    best = filled_[nc];
                    down_[c] = nc;
                }
            }
        }

    std::vector<int> order(static_cast<std::size_t>(n));
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(),
              [&](int a, int b) { return filled_[a] > filled_[b]; });

    flow_.assign(static_cast<std::size_t>(n), 0.0f);
    for (int j = 0; j < res_; ++j)
        for (int i = 0; i < res_; ++i) {
            const int c = index(i, j);
            if (base_[c] < p_.sea_level) continue;
            float t, m;
            climate(node_coord(i), node_coord(j), base_[c], t, m);
            flow_[c] = 0.3f + 0.7f * m;
        }
    for (int c : order)
        if (down_[c] >= 0) flow_[down_[c]] += flow_[c];

    lake_.assign(static_cast<std::size_t>(n), 0);
    river_.assign(static_cast<std::size_t>(n), 0);
    for (int c = 0; c < n; ++c) {
        if (base_[c] < p_.sea_level) continue;
        lake_[c] = (filled_[c] - base_[c] > p_.lake_min_depth) ? 1 : 0;
        river_[c] = (!lake_[c] && down_[c] >= 0 && flow_[c] >= p_.river_min_flow)
            ? 1 : 0;
        lake_count_ += lake_[c];
        river_count_ += river_[c];
    }

    // Nodos con azar: el centro de la celda se mueve hasta un 30 % de la
    // celda para que el cauce no siga líneas rectas de 45 grados.
    node_x_.resize(static_cast<std::size_t>(n));
    node_z_.resize(static_cast<std::size_t>(n));
    for (int j = 0; j < res_; ++j)
        for (int i = 0; i < res_; ++i) {
            const float jx = (hash01(i, j, p_.seed + 1u) - 0.5f) * 0.6f * cell_;
            const float jz = (hash01(i, j, p_.seed + 2u) - 0.5f) * 0.6f * cell_;
            const int c = index(i, j);
            node_x_[c] = node_coord(i) + jx;
            node_z_[c] = node_coord(j) + jz;
        }

    // Ancho y profundidad crecen con la raíz del caudal.
    width_.resize(static_cast<std::size_t>(n));
    depth_.resize(static_cast<std::size_t>(n));
    for (int c = 0; c < n; ++c) {
        const float f = std::sqrt(std::max(0.0f, flow_[c] - p_.river_min_flow));
        width_[c] = std::clamp(p_.river_min_width + 0.30f * f,
                               p_.river_min_width, p_.river_max_width);
        depth_[c] = std::clamp(p_.river_min_depth + 0.040f * f,
                               p_.river_min_depth, p_.river_max_depth);
    }

    // Nivel del agua por nodo, forzando que siempre baje río abajo.
    surface_.resize(static_cast<std::size_t>(n));
    for (int c = 0; c < n; ++c) {
        if (lake_[c]) surface_[c] = filled_[c];
        else if (base_[c] < p_.sea_level) surface_[c] = p_.sea_level;
        else if (river_[c]) surface_[c] = base_height(node_x_[c], node_z_[c]);
        else surface_[c] = filled_[c];
    }
    for (int c : order) {
        if (!river_[c]) continue;
        const int d = down_[c];
        if (d < 0 || lake_[d] || base_[d] < p_.sea_level) continue;
        surface_[d] = std::min(surface_[d], surface_[c] - 0.01f);
    }
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        const int c = *it;
        if (!river_[c]) continue;
        surface_[c] = std::max(surface_[c], surface_[down_[c]] + 0.01f);
    }
}

// ---------------------------------------------------------------- agua

// Excava el cauce de los ríos cercanos y anota el nivel de lagos y mar.
//
// Se buscan los tramos en las celdas vecinas y se usa el más cercano medido
// DESDE EL BORDE del cauce: así un río ancho gana a uno estrecho igual de
// lejos. Dentro del cauce el suelo sigue una parábola (lo más hondo en el
// centro); fuera hay orilla y el perfil se funde con el terreno original.
void ProceduralWorld::apply_water(float x, float z, float base,
                                  WorldSample& s) const {
    const int ci = static_cast<int>(std::lround((x + half_) / cell_));
    const int cj = static_cast<int>(std::lround((z + half_) / cell_));
    constexpr int R = 3;

    // Camino rápido: si no hay ningún río en el entorno inmediato, no se
    // recorre el bloque 7x7. La mayoría del continente está lejos de un río y
    // esto es lo que mantiene barata la consulta por vértice de la malla.
    bool near_river = false;
    for (int dj = -2; dj <= 2 && !near_river; ++dj)
        for (int di = -2; di <= 2; ++di) {
            const int i = ci + di, j = cj + dj;
            if (in_grid(i, j) && river_[index(i, j)]) { near_river = true; break; }
        }

    float best_edge = 1e30f;
    float best_dist = 0.0f, best_hw = 0.0f, best_surface = 0.0f, best_depth = 0.0f;
    if (near_river) {
        for (int dj = -R; dj <= R; ++dj)
            for (int di = -R; di <= R; ++di) {
                const int i = ci + di, j = cj + dj;
                if (!in_grid(i, j)) continue;
                const int c = index(i, j);
                if (!river_[c]) continue;
                const int d = down_[c];
                if (d < 0) continue;

                const float ax = node_x_[c], az = node_z_[c];
                const float bx = node_x_[d], bz = node_z_[d];
                const float abx = bx - ax, abz = bz - az;
                const float len2 = abx * abx + abz * abz;
                const float t = len2 > 0.0f
                    ? std::clamp(((x - ax) * abx + (z - az) * abz) / len2,
                                 0.0f, 1.0f) : 0.0f;
                const float qx = ax + abx * t, qz = az + abz * t;
                const float dist = std::sqrt((x - qx) * (x - qx) +
                                             (z - qz) * (z - qz));

                const float hw = 0.5f * lerp(width_[c], width_[d], t);
                if (dist > hw + p_.river_valley_width) continue;
                if (dist - hw >= best_edge) continue;
                best_edge = dist - hw;
                best_dist = dist;
                best_hw = hw;
                best_surface = lerp(surface_[c], surface_[d], t);
                best_depth = depth_[c];
            }
    }

    if (best_edge < 1e30f) {
        const float profile = best_dist < best_hw
            ? best_surface - best_depth *
                  (1.0f - (best_dist / best_hw) * (best_dist / best_hw))
            : best_surface + 0.1f + (best_dist - best_hw) * p_.river_bank_slope;

        const float w = ss(best_hw + 6.0f, best_hw + p_.river_valley_width,
                           best_dist);
        s.height = lerp(profile, base, w);
        if (best_dist < best_hw + 4.0f)
            s.water = std::max(s.water, best_surface);
        s.riverBank = 1.0f - ss(best_hw, best_hw + 8.0f, best_dist);
    }

    // Lagos: nivel del lago más cercano entre las 3x3 celdas vecinas.
    float best_d2 = 1e30f;
    float level = NO_WATER;
    for (int dj = -1; dj <= 1; ++dj)
        for (int di = -1; di <= 1; ++di) {
            const int i = ci + di, j = cj + dj;
            if (!in_grid(i, j)) continue;
            const int c = index(i, j);
            if (!lake_[c]) continue;
            const float dx = node_coord(i) - x, dz = node_coord(j) - z;
            const float d2 = dx * dx + dz * dz;
            if (d2 < best_d2) {
                best_d2 = d2;
                level = filled_[c];
            }
        }
    if (level != NO_WATER && level > s.water) {
        s.water = level;
        s.lake = true;
    }
}

float ProceduralWorld::height(float x, float z) const {
    const float base = base_height(x, z);
    WorldSample s;
    s.height = base;
    apply_water(x, z, base, s);
    return s.height;
}

WorldSample ProceduralWorld::ground(float x, float z) const {
    WorldSample s;
    const float base = base_height(x, z);
    s.height = base;
    apply_water(x, z, base, s);

    // Mar: el agua está a nivel del mar cerca de la costa y en el océano.
    if (s.height < p_.sea_level + 8.0f && p_.sea_level >= s.water) {
        s.water = p_.sea_level;
        s.sea = true;
        s.lake = false;
    }
    return s;
}

WorldSample ProceduralWorld::sample(float x, float z) const {
    WorldSample s = ground(x, z);
    climate(x, z, s.height, s.temperature, s.moisture);
    s.moisture = std::min(1.0f, s.moisture + 0.15f * s.riverBank);
    return s;
}

float ProceduralWorld::bilinear(const std::vector<float>& field,
                                float x, float z) const {
    const float maxIndex = static_cast<float>(res_ - 1) - 0.001f;
    const float gx = std::clamp((x + half_) / cell_, 0.0f, maxIndex);
    const float gz = std::clamp((z + half_) / cell_, 0.0f, maxIndex);
    const int i = static_cast<int>(gx);
    const int j = static_cast<int>(gz);
    const float fx = gx - static_cast<float>(i);
    const float fz = gz - static_cast<float>(j);
    const float a = field[index(i, j)];
    const float b = field[index(i + 1, j)];
    const float c = field[index(i, j + 1)];
    const float d = field[index(i + 1, j + 1)];
    return lerp(lerp(a, b, fx), lerp(c, d, fx), fz);
}

// --------------------------------------------------------------------------
// Luz horneada: sombra de montaña y oclusión ambiental.
//
// Se calcula sobre una rejilla GRUESA (una muestra cada `stride` celdas) y se
// interpola al consultarla. Con la rejilla fina serían cuatro millones de
// rayos al arrancar; con esta, unos cientos de miles, y el ojo no distingue
// una sombra de montaña de 500 m de una de 125.
void ProceduralWorld::build_lighting() {
    const int stride = std::max(1, res_ / 512);
    light_res_ = res_ / stride;
    light_cell_ = cell_ * static_cast<float>(stride);
    const int n = light_res_ * light_res_;
    shadow_.assign(static_cast<std::size_t>(n), 1.0f);
    ao_.assign(static_cast<std::size_t>(n), 1.0f);

    // Sol de referencia para hornear: alto y algo al sureste. El sombreado
    // fino lo pone el renderizador con la hora real; esto solo decide dónde
    // caen las sombras largas de las cordilleras.
    const float sx = 0.35f, sy = 0.86f, sz = 0.37f;

    const float shadow_dist = 9000.0f;
    const float ao_radius = 700.0f;
    const float aoDist[4] = {ao_radius * 0.3f, ao_radius * 0.6f,
                             ao_radius, ao_radius * 2.0f};

    for (int lj = 0; lj < light_res_; ++lj) {
        for (int li = 0; li < light_res_; ++li) {
            const float x = -half_ + (static_cast<float>(li) + 0.5f) * light_cell_;
            const float z = -half_ + (static_cast<float>(lj) + 0.5f) * light_cell_;
            const int k = lj * light_res_ + li;
            const float h = std::max(bilinear(base_, x, z), p_.sea_level) + 1.0f;

            // Sombra: rayo hacia el sol en pasos de una celda de luz.
            float sh = 1.0f;
            for (float t = light_cell_; t <= shadow_dist; t += light_cell_) {
                const float qy = h + sy * t;
                if (qy > max_height_) break;
                if (bilinear(base_, x + sx * t, z + sz * t) > qy) {
                    sh = 0.0f;
                    break;
                }
            }
            shadow_[k] = sh;

            // Oclusión: pendiente máxima en ocho direcciones. Una pared
            // cercana tapa el cielo y deja el valle en penumbra.
            float occ = 0.0f;
            for (int d = 0; d < 8; ++d) {
                const float a = static_cast<float>(d) * 0.785398163f;
                const float dx = std::cos(a), dz = std::sin(a);
                float maxSlope = 0.0f;
                for (float dist : aoDist) {
                    const float slope =
                        (bilinear(base_, x + dx * dist, z + dz * dist) - h) / dist;
                    maxSlope = std::max(maxSlope, slope);
                }
                occ += std::atan(maxSlope) / 1.570796327f;
            }
            ao_[k] = 1.0f - 0.5f * occ / 8.0f;
        }
    }
}

float ProceduralWorld::light_bilinear(const std::vector<float>& f,
                                      float x, float z) const {
    if (light_res_ <= 0) return 1.0f;
    const float maxIndex = static_cast<float>(light_res_ - 1) - 0.001f;
    const float gx = std::clamp((x + half_) / light_cell_, 0.0f, maxIndex);
    const float gz = std::clamp((z + half_) / light_cell_, 0.0f, maxIndex);
    const int i = static_cast<int>(gx), j = static_cast<int>(gz);
    const float fx = gx - static_cast<float>(i), fz = gz - static_cast<float>(j);
    const int i1 = std::min(i + 1, light_res_ - 1);
    const int j1 = std::min(j + 1, light_res_ - 1);
    const auto at = [&](int a, int b) {
        return f[static_cast<std::size_t>(b) * light_res_ + a];
    };
    return lerp(lerp(at(i, j), at(i1, j), fx),
                lerp(at(i, j1), at(i1, j1), fx), fz);
}

float ProceduralWorld::shadow_at(float x, float z) const {
    return light_bilinear(shadow_, x, z);
}

float ProceduralWorld::ao_at(float x, float z) const {
    return light_bilinear(ao_, x, z);
}

// ---------------------------------------------------------------- materiales

SurfaceWeights ProceduralWorld::surface(const WorldSample& s, float ny) const {
    SurfaceWeights out;
    const float T = s.temperature;
    const float M = s.moisture;
    const float h = s.height;

    // Pesos de biome: productos de smoothsteps ("caliente Y seco", etc.).
    const float desert = ss(0.55f, 0.63f, T) * ss(0.42f, 0.34f, M);
    const float jungle = ss(0.56f, 0.64f, T) * ss(0.58f, 0.66f, M);
    const float arctic = ss(0.20f, 0.12f, T);
    const float swamp = ss(0.62f, 0.70f, M) * ss(60.0f, 20.0f, h)
                        * ss(0.30f, 0.40f, T) * (1.0f - desert);
    const float steppe = ss(0.44f, 0.34f, M) * (1.0f - desert) * (1.0f - arctic);
    const float forest = ss(0.46f, 0.54f, M) * (1.0f - jungle)
                         * (1.0f - swamp) * (1.0f - arctic);
    const float mountain = ss(500.0f, 1200.0f, h);
    const float beach = s.sea ? ss(2.5f, 1.0f, h) : 0.0f;

    const float others = std::max({desert, jungle, arctic, swamp, steppe, forest});
    const float plains = std::clamp(1.0f - others, 0.0f, 1.0f);

    // Materiales.
    const float slope_rock = ss(0.80f, 0.62f, ny);
    out.rock = std::max(slope_rock, mountain * 0.35f * ss(0.92f, 0.78f, ny));
    out.snow = ss(0.16f, 0.06f, T) * (1.0f - slope_rock * 0.7f);
    const float river_sand = s.riverBank * (1.0f - swamp) * 0.8f;
    out.sand = std::max({desert, beach, river_sand});

    // Tono del césped: la media de los tonos de bioma ponderada por su peso.
    struct Tint { float r, g, b; };
    const Tint tints[7] = { {0.85f, 1.05f, 0.80f},   // llanura
                            {0.70f, 0.95f, 0.70f},   // bosque
                            {0.55f, 1.05f, 0.55f},   // selva
                            {1.30f, 1.12f, 0.62f},   // estepa
                            {0.78f, 0.92f, 0.62f},   // pantano
                            {0.95f, 1.00f, 0.95f},   // ártico
                            {1.30f, 1.10f, 0.70f} }; // desierto
    const float w[7] = {plains, forest, jungle, steppe, swamp, arctic, desert};
    float sum = 0.0f, tr = 0.0f, tg = 0.0f, tb = 0.0f;
    for (int k = 0; k < 7; ++k) {
        sum += w[k];
        tr += tints[k].r * w[k];
        tg += tints[k].g * w[k];
        tb += tints[k].b * w[k];
    }
    if (sum < 0.001f) { tr = tg = tb = 1.0f; sum = 1.0f; }
    const float grass_r = std::clamp(108.0f * (tr / sum), 0.0f, 255.0f);
    const float grass_g = std::clamp(152.0f * (tg / sum), 0.0f, 255.0f);
    const float grass_b = std::clamp(74.0f * (tb / sum), 0.0f, 255.0f);

    // Mezcla de materiales. Si los pesos suman más de 1 se normalizan, para
    // que una cumbre nevada y rocosa no salga más clara que la nieve.
    float ws = out.sand, wr = out.rock, wn = out.snow;
    float wo = 1.0f - ws - wr - wn;
    if (wo < 0.0f) {
        const float total = ws + wr + wn;
        ws /= total; wr /= total; wn /= total; wo = 0.0f;
    }
    out.r = grass_r * wo + 214.0f * ws + 124.0f * wr + 236.0f * wn;
    out.g = grass_g * wo + 198.0f * ws + 116.0f * wr + 240.0f * wn;
    out.b = grass_b * wo + 148.0f * ws + 104.0f * wr + 246.0f * wn;

    // Densidad de árboles. El suelo abierto (sin arena, nieve ni roca) es el
    // requisito; el clima decide cuánto crece. El cauce de un río, nada.
    const float open = (1.0f - out.sand) * (1.0f - out.snow) * (1.0f - out.rock);
    out.treeDensity = open * (forest * 0.85f + plains * 0.18f + steppe * 0.10f
                              + jungle * 0.90f + swamp * 0.25f + arctic * 0.08f
                              + mountain * 0.15f)
                      * (1.0f - std::clamp(s.riverBank, 0.0f, 1.0f) * 0.8f);
    out.treeDensity = std::clamp(out.treeDensity, 0.0f, 1.0f);
    return out;
}

// ---------------------------------------------------------------- puertos

// Fondeadero: mar abierto junto a la costa, mirando al norte. Se busca la
// costa SUR del continente columna a columna (de este a oeste) y se elige la
// mas cercana al centro del mapa: desde el ancla, la proa apunta a tierra.
//
// La version original anclaba al OESTE de la costa, valido para su camara
// libre pero no para este simulador: el avion despega hacia el norte y se
// encontraba 5 km de mar abierto con el continente a un costado.
void ProceduralWorld::coast_anchor(float& x, float& z) const {
    constexpr int OPEN = 12;      // celdas de agua libre alrededor (750 m)
    int best_i = -1, best_j = -1;
    int best_score = 1 << 30;

    for (int j = 4; j < res_ - 4; ++j) {
        int coast_i = -1;
        for (int i = 2; i < res_ - 2; ++i) {
            if (base_[index(i, j)] >= p_.sea_level) { coast_i = i; break; }
        }
        if (coast_i < 0) continue;
        const int ci = coast_i - 8;
        if (ci < OPEN + 1) continue;

        bool open = true;
        // Solo el lado de mar: el ancla esta a 1 km de la costa, asi que
        // exigir agua libre tambien al norte seria exigir que la costa no
        // exista. Se comprueba el semicirculo de mar (750 m al sur, este y
        // oeste) y la costa queda a 1 km al norte.
        for (int di = -OPEN; di <= 0 && open; ++di)
            for (int dj = -OPEN; dj <= OPEN; ++dj) {
                const int ii = ci + di, jj = j + dj;
                if (!in_grid(ii, jj)) { open = false; break; }
                if (base_[index(ii, jj)] >= p_.sea_level) { open = false; break; }
            }
        if (!open) continue;

        const int score = std::abs(j - res_ / 2);
        if (score < best_score) {
            best_score = score;
            best_i = ci;
            best_j = j;
        }
    }

    if (best_i >= 0) {
        x = node_coord(best_i);
        z = node_coord(best_j);
    } else {
        // Sin costa utilizable: mar abierto lejos del borde del mundo.
        x = -half_ * 1.15f;
        z = 0.0f;
    }
}

// Sitios planos de tierra firme. Se recorre la rejilla gruesa con un paso
// grande y se descartan los que tienen agua o pendiente; luego se comprueba
// el punto fino, porque la rejilla no ve los ríos estrechos.
std::vector<LandSite> ProceduralWorld::land_sites(int stride) const {
    std::vector<LandSite> out;
    stride = std::max(2, stride);

    for (int j = stride; j < res_ - stride; j += stride)
        for (int i = stride; i < res_ - stride; i += stride) {
            const int c = index(i, j);
            const float h = base_[c];
            if (h < 12.0f || h > p_.mountain * 0.75f) continue;
            if (lake_[c] || river_[c]) continue;

            const float a = (base_[index(i + 2, j)] - base_[index(i - 2, j)]) / (4.0f * cell_);
            const float b = (base_[index(i, j + 2)] - base_[index(i, j - 2)]) / (4.0f * cell_);
            const float slope = std::sqrt(a * a + b * b);
            if (slope > 0.06f) continue;

            const float x = node_coord(i), z = node_coord(j);
            const WorldSample s = sample(x, z);
            if (s.underwater() || s.riverBank > 0.0f || s.water != NO_WATER)
                continue;
            if (s.height < 8.0f) continue;

            LandSite site;
            site.x = x;
            site.z = z;
            site.height = s.height;
            site.slope = slope;
            // La pista va en la curva de nivel: perpendicular al gradiente.
            site.heading = std::atan2(a, -b);
            site.temperature = s.temperature;
            site.moisture = s.moisture;
            out.push_back(site);
        }
    return out;
}

}  // namespace su57
