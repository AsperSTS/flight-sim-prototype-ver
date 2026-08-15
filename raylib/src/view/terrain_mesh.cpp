#include "view/terrain_mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "view/renderer.hpp"

namespace su57 {
namespace {

// Biomas: (altura maxima, color en llano, color en pendiente).
// Que cada bioma tenga DOS colores es lo que hace que una montana no sea un
// plano de color con sombreado: en una ladera vertical no crece hierba ni
// cuaja nieve, asoma la roca.
struct Biome { double h; double flat[3]; double steep[3]; };
constexpr std::array<Biome, 9> BIOMES = {{
    {   -3.0, { 14,  46,  84}, { 18,  54,  96}},   // mar profundo
    {   18.0, { 32,  84, 128}, { 40,  96, 140}},   // bajio
    {   60.0, {206, 192, 148}, {176, 160, 122}},   // playa
    {  330.0, { 86, 132,  58}, {110, 108,  74}},   // pradera / tierra
    {  900.0, { 52,  98,  46}, { 98,  96,  70}},   // bosque / roca
    { 1650.0, { 86, 100,  56}, {112, 104,  82}},   // matorral alpino
    { 2500.0, {118, 106,  82}, {132, 122, 108}},   // roca
    { 3200.0, {146, 138, 128}, {158, 150, 142}},   // roca desnuda
    {10000.0, {240, 244, 250}, {188, 190, 196}},   // nieve / hielo
}};

// --------------------------------------------------------------------------
// Ruido de valor con interpolacion suave.
//
// El moteado anterior eran productos de senos, y un producto de senos es una
// REJILLA: se repite con periodo fijo y el ojo la caza enseguida como un
// patron de tablero. Ademas sus longitudes de onda mas cortas eran de 76 m,
// mucho mayores que una celda de 24 m, asi que de cerca no habia NADA que
// variase y el suelo se veia como un degradado al oleo.
//
// Este ruido no se repite y se puede evaluar a cualquier escala.
double hash2d(long i, long j) {
    long h = (i * 73856093L) ^ (j * 19349663L);
    h = (h ^ (h >> 13)) * 1274126177L;
    return static_cast<double>((h ^ (h >> 16)) & 0xFFFF) / 65535.0;
}

double vnoise(double x, double y) {
    const double xi = std::floor(x), yi = std::floor(y);
    const double xf = x - xi, yf = y - yi;
    const long i = static_cast<long>(xi), j = static_cast<long>(yi);
    // Suavizado de Hermite: sin el, la interpolacion bilineal deja aristas
    // visibles en los bordes de cada celda del ruido.
    const double u = xf * xf * (3.0 - 2.0 * xf);
    const double v = yf * yf * (3.0 - 2.0 * yf);
    const double a = hash2d(i, j), b = hash2d(i + 1, j);
    const double c = hash2d(i, j + 1), d = hash2d(i + 1, j + 1);
    return (a * (1.0 - u) + b * u) * (1.0 - v)
         + (c * (1.0 - u) + d * u) * v;
}

// Tres octavas, con la mas fina activada solo si la celda puede resolverla.
// Devuelve un valor centrado en cero.
double detail_noise(double n, double e, double cell) {
    double s = 0.55 * (vnoise(n / 260.0, e / 260.0) - 0.5)
             + 0.30 * (vnoise(n / 95.0, e / 95.0) - 0.5);
    // Nyquist: una onda de 34 m necesita celdas de 17 m o menos para no
    // convertirse en parpadeo. Se apaga de forma continua, no de golpe.
    const double fine = clampd((34.0 - cell) / 20.0, 0.0, 1.0);
    if (fine > 0.0)
        s += 0.26 * fine * (vnoise(n / 34.0, e / 34.0) - 0.5);
    return s;
}

int biome_index(double h) {
    for (int i = 0; i < static_cast<int>(BIOMES.size()); ++i)
        if (h <= BIOMES[i].h) return i;
    return static_cast<int>(BIOMES.size()) - 1;
}

}  // namespace

TerrainMesh::~TerrainMesh() { unload_all(); }

void TerrainMesh::unload(int level) {
    Level& L = lv_[level];
    if (L.has) {
        UnloadModel(L.model);
        L.has = false;
        L.tris = 0;
    }
}

void TerrainMesh::unload_all() {
    for (int k = 0; k < LEVELS_MAX; ++k) {
        unload(k);
        lv_[k].ki = lv_[k].kj = 1L << 40;
    }
}

int TerrainMesh::triangle_count() const {
    int n = 0;
    for (int k = 0; k < levels; ++k) n += lv_[k].tris;
    return n;
}

// --------------------------------------------------------------------------
void TerrainMesh::rebuild(int level, long ki, long kj, const TimeOfDay& tod,
                          const SkyColor& haze_col) {
    unload(level);

    const double c = cell_of(level);
    const int R = ring;
    const int N = 2 * R + 1;             // vertices por lado
    const int NQ = N - 1;                // celdas por lado

    // Origen absoluto del anillo. `ki`/`kj` cuentan en pasos de DOS celdas:
    // anclar a un multiplo del tamano de celda es lo que garantiza que los
    // vertices caigan siempre en los mismos puntos del mundo y el relieve no
    // se deforme al avanzar.
    const double n0 = ki * (2.0 * c) - R * c;
    const double e0 = kj * (2.0 * c) - R * c;

    // --- Alturas ----------------------------------------------------------
    std::vector<double> H(static_cast<std::size_t>(N) * N);
    for (int i = 0; i < N; ++i)
        for (int j = 0; j < N; ++j)
            H[static_cast<std::size_t>(i) * N + j] =
                terrain_.height(n0 + i * c, e0 + j * c);

    // --- Color por vertice: la "textura" procedural -----------------------
    // No hay imagenes. El color sale de cuatro entradas geometricas:
    // altura (bioma), pendiente (asoma la roca), ruido (moteado que evita
    // que 300 caras contiguas compartan RGB exacto) y orientacion (las
    // laderas al norte retienen mas nieve).
    const double day = tod.daylight();
    const SkyColor sun = sun_disc_color(tod);
    const double wr = 0.55 + 0.45 * sun.r / 255.0;
    const double wg = 0.55 + 0.45 * sun.g / 255.0;
    const double wb = 0.55 + 0.45 * sun.b / 255.0;

    // El moteado fino se apaga segun el tamano de celda, no segun el numero
    // de anillo. Su longitud de onda es de unos 75 m: en cuanto la celda pasa
    // de la mitad de eso, muestrearlo viola el criterio de Nyquist y en vez
    // de textura da parpadeo. Ligarlo a `c` y no a `level` hace que el corte
    // ocurra donde fisicamente debe y no en una frontera arbitraria.
    const double micro_w = 0.11 * clampd((38.0 - c) / 24.0, 0.0, 1.0);

    std::vector<Color> vcol(static_cast<std::size_t>(N) * N);
    std::vector<Vec3> vnrm(static_cast<std::size_t>(N) * N);
    for (int i = 0; i < N; ++i) {
        for (int j = 0; j < N; ++j) {
            const std::size_t k = static_cast<std::size_t>(i) * N + j;
            const double h = H[k];
            const double n = n0 + i * c, e = e0 + j * c;

            // ---------------------------------------------------------------
            // EL GRADIENTE SE MIDE A UNA ESCALA FIJA DEL MUNDO, NO A LA DE LA
            // CELDA. Aqui estaba el parpadeo.
            //
            // Antes la pendiente salia de los vertices vecinos de la malla, y
            // esos estan a `c` metros, que vale 24 en el anillo interior y
            // 1536 en el exterior. Medir la pendiente de una ladera con una
            // regla de 24 m y con otra de 1536 m da numeros distintos, asi que
            // el MISMO punto del terreno recibia un color distinto en cada
            // anillo: la frontera entre hierba y roca saltaba al cruzar de
            // anillo, y al avanzar el avion los anillos se desplazaban y las
            // manchas parecian moverse y cambiar de forma solas.
            //
            // Con un paso fijo, el color y la normal son funcion PURA de la
            // posicion en el mundo: el mismo punto sale igual en todos los
            // anillos y en todos los fotogramas. Cuesta cuatro consultas mas
            // de altura por vertice, y las vale.
            constexpr double GRAD_EPS = 22.0;
            const double hn1 = terrain_.height(n + GRAD_EPS, e);
            const double hn0 = terrain_.height(n - GRAD_EPS, e);
            const double he1 = terrain_.height(n, e + GRAD_EPS);
            const double he0 = terrain_.height(n, e - GRAD_EPS);
            const double dh_dn = (hn1 - hn0) / (2.0 * GRAD_EPS);
            const double dh_de = (he1 - he0) / (2.0 * GRAD_EPS);
            const double inv = 1.0 / std::sqrt(1.0 + dh_dn * dh_dn
                                               + dh_de * dh_de);
            // Normal en NED: la z "hacia arriba" es negativa
            const Vec3 nrm{-dh_dn * inv, -dh_de * inv, -inv};
            vnrm[k] = nrm;
            const double slope = std::sqrt(std::max(0.0, 1.0 - inv * inv));

            const Biome& B = BIOMES[biome_index(h)];
            double col[3];
            if (texture) {
                const double dn = detail_noise(n, e, c);
                // El umbral de roca tambien se moldea con el ruido: si fuera
                // un valor fijo, la frontera entre hierba y roca seria una
                // linea de nivel perfecta rodeando la montana, que es lo que
                // mas delata un terreno generado.
                const double thr = 0.32 + dn * 0.22;
                const double rock = clampd((slope - thr) / 0.30, 0.0, 1.0);
                // Manchas grandes: parcelas y cambios de vegetacion.
                const double big = std::sin(n * 0.0031 + 1.7)
                                   * std::cos(e * 0.0027 - 0.4);
                const double mottle = 1.0 + 0.10 * big + 0.34 * dn
                                      + micro_w * (vnoise(n * 0.11, e * 0.11)
                                                   - 0.5) * 2.0;
                // Las laderas al norte reciben menos sol y guardan nieve
                const double north = clampd(-nrm.x, 0.0, 1.0);
                const double snow = clampd((h - 2400.0) / 900.0, 0.0, 1.0);
                const double extra = snow * north * 0.55 * (1.0 - slope);
                const double snowc[3] = {238.0, 242.0, 248.0};
                for (int t = 0; t < 3; ++t) {
                    double v = B.flat[t] * (1.0 - rock) + B.steep[t] * rock;
                    v *= mottle;
                    col[t] = v * (1.0 - extra) + snowc[t] * extra;
                }

                // --- Rompiente ---------------------------------------------
                // Donde el fondo sube hasta casi la superficie, la ola deja
                // de tener profundidad para propagarse, rompe y genera
                // espuma. Es la razon de que toda costa tenga una linea
                // blanca, y de que esa linea sea mas ancha donde el fondo
                // sube despacio: aqui sale sola, porque la anchura depende
                // del gradiente del fondo y no de un numero elegido a mano.
                const double surf = clampd(1.0 - std::fabs(h + 1.2) / 4.6,
                                           0.0, 1.0);
                if (surf > 0.0) {
                    // El oleaje no es uniforme: entra en trenes.
                    const double wave =
                        0.55 + 0.45 * std::sin(n * 0.021 + e * 0.013
                                               + GetTime() * 0.9);
                    const double f = surf * surf * wave * 0.85;
                    const double foam[3] = {228.0, 240.0, 246.0};
                    for (int t = 0; t < 3; ++t)
                        col[t] = col[t] * (1.0 - f) + foam[t] * f;
                }
            } else {
                for (int t = 0; t < 3; ++t) col[t] = B.flat[t];
            }

            // --- Iluminacion (Lambert + oclusion ambiental) --------------
            double sr = 0.85, sg = 0.85, sb = 0.85;
            if (shading) {
                const double ndotl = clampd(glm::dot(nrm, tod.sun_dir()),
                                            0.0, 1.0);
                // Una cara inclinada ve menos cielo que una llana
                const double sky = 0.62 + 0.38 * std::fabs(nrm.z);
                // Con nubes, la luz directa se apaga y la difusa sube: la
                // energia no desaparece, se reparte en todas direcciones. Por
                // eso un dia cubierto no es "mas oscuro" sin mas, es un dia
                // SIN SOMBRAS.
                const double ov = clampd(overcast, 0.0, 1.0);
                // Oclusion ambiental. Un punto hundido respecto a sus vecinos
                // tiene menos cielo a la vista, y la luz difusa le llega solo
                // por el trozo de boveda que alcanza a ver. Se estima con la
                // diferencia entre la altura del punto y la media de su
                // entorno: negativa = hondonada = mas oscuro.
                double ao = 1.0;
                if (ambient_occlusion) {
                    // Con las MISMAS cuatro muestras de paso fijo: si usara
                    // los vecinos de la malla volveria a depender del anillo
                    // y el sombreado parpadearia igual que la textura.
                    const double around = 0.25 * (hn1 + hn0 + he1 + he0);
                    ao = clampd(1.0 + (h - around) / (GRAD_EPS * 0.62),
                                0.55, 1.12);
                }
                const double amb =
                    (0.22 + 0.16 * day) * sky * (1.0 + 0.62 * ov) * ao;
                const double d = amb + 0.78 * day * ndotl * (1.0 - 0.88 * ov);
                sr = d * wr + (1.0 - day) * 0.12 * 0.5;
                sg = d * wg + (1.0 - day) * 0.12 * 0.7;
                sb = d * wb + (1.0 - day) * 0.12 * 1.3;
            }
            double out[3] = {col[0] * sr, col[1] * sg, col[2] * sb};

            // --- Perspectiva aerea ---------------------------------------
            // Entre el observador y una montana lejana hay kilometros de aire
            // que dispersan luz: por eso lo lejano se aclara y tiende al
            // color del cielo. Aqui se aprovecha ese hecho real para que el
            // borde del ultimo anillo no se vea. Solo se aplica en los dos
            // anillos exteriores; en los interiores restaria detalle justo
            // donde hace falta.
            if (haze && level >= levels - 2) {
                const double di = static_cast<double>(i - R);
                const double dj = static_cast<double>(j - R);
                const double d = std::sqrt(di * di + dj * dj) / R;
                const double base = (level == levels - 1) ? 0.30 : 0.75;
                const double f = clampd((d - base) / (1.05 - base), 0.0, 1.0);
                const double k2 = f * f * 0.96;   // cuadratico: entra suave
                out[0] = out[0] * (1.0 - k2) + haze_col.r * k2;
                out[1] = out[1] * (1.0 - k2) + haze_col.g * k2;
                out[2] = out[2] * (1.0 - k2) + haze_col.b * k2;
            }

            // Cuantizacion final. Con pocos niveles el terreno gana el
            // aspecto duro de una paleta corta; con 256 el color es continuo.
            if (color_levels > 1 && color_levels < 256) {
                const double q = color_levels - 1.0;
                for (int t = 0; t < 3; ++t)
                    out[t] = std::round(clampd(out[t], 0, 255) / 255.0 * q)
                             / q * 255.0;
            }

            vcol[k] = Color{
                static_cast<unsigned char>(clampd(out[0], 0, 255)),
                static_cast<unsigned char>(clampd(out[1], 0, 255)),
                static_cast<unsigned char>(clampd(out[2], 0, 255)), 255};
        }
    }

    // --- Hueco central ----------------------------------------------------
    // El nivel 0 es macizo. Los demas dejan sin dibujar el trozo que ya cubre
    // el anillo interior. El hueco se recorta DOS CELDAS por dentro de lo que
    // en teoria haria falta: cada anillo se ancla a su propia rejilla, asi
    // que sus centros no coinciden exactamente, y ese margen garantiza que
    // los dos se solapen siempre en vez de dejar una rendija al vacio.
    const int hole_a = (level == 0) ? -1 : R / 2 + 2;
    const int hole_b = (level == 0) ? -1 : 3 * R / 2 - 2;

    // Sesgo vertical: cada anillo se hunde un poco mas que el de dentro. En
    // la banda donde dos anillos se solapan hay que decidir cual gana el
    // z-buffer, y sin sesgo los dos estan a la misma cota y se disputan cada
    // pixel (el parpadeo caracteristico). Con el sesgo gana siempre el mas
    // fino, que es el que tiene mejor informacion. Son centimetros vistos
    // desde kilometros: invisible.
    const double bias = level * 0.45;

    // --- Malla de triangulos ---------------------------------------------
    // Dos triangulos por celda. En GPU es obligatorio: el hardware solo sabe
    // rasterizar triangulos.
    int cells = 0;
    for (int i = 0; i < NQ; ++i)
        for (int j = 0; j < NQ; ++j)
            if (!(i >= hole_a && i < hole_b && j >= hole_a && j < hole_b))
                ++cells;
    if (cells == 0) return;

    ::Mesh mesh{};
    mesh.triangleCount = cells * 2;
    mesh.vertexCount = mesh.triangleCount * 3;
    mesh.vertices = static_cast<float*>(
        MemAlloc(mesh.vertexCount * 3 * sizeof(float)));
    mesh.normals = static_cast<float*>(
        MemAlloc(mesh.vertexCount * 3 * sizeof(float)));
    mesh.colors = static_cast<unsigned char*>(
        MemAlloc(mesh.vertexCount * 4 * sizeof(unsigned char)));

    int v = 0;
    auto emit = [&](int i, int j) {
        const std::size_t k = static_cast<std::size_t>(i) * N + j;
        const Vec3 p{n0 + i * c, e0 + j * c, -H[k] + bias};
        const Vector3 r = to_rl(p);
        mesh.vertices[v * 3 + 0] = r.x;
        mesh.vertices[v * 3 + 1] = r.y;
        mesh.vertices[v * 3 + 2] = r.z;
        const Vector3 nr = to_rl(vnrm[k]);
        mesh.normals[v * 3 + 0] = nr.x;
        mesh.normals[v * 3 + 1] = nr.y;
        mesh.normals[v * 3 + 2] = nr.z;
        mesh.colors[v * 4 + 0] = vcol[k].r;
        mesh.colors[v * 4 + 1] = vcol[k].g;
        mesh.colors[v * 4 + 2] = vcol[k].b;
        mesh.colors[v * 4 + 3] = 255;
        ++v;
    };
    for (int i = 0; i < NQ; ++i) {
        for (int j = 0; j < NQ; ++j) {
            if (i >= hole_a && i < hole_b && j >= hole_a && j < hole_b)
                continue;
            // Orden antihorario visto desde arriba, para que la cara mire al
            // cielo y el descarte de caras traseras no la elimine.
            emit(i, j);     emit(i, j + 1);     emit(i + 1, j + 1);
            emit(i, j);     emit(i + 1, j + 1); emit(i + 1, j);
        }
    }
    UploadMesh(&mesh, false);
    lv_[level].model = LoadModelFromMesh(mesh);
    lv_[level].has = true;
    lv_[level].tris = mesh.triangleCount;
}

// --------------------------------------------------------------------------
void TerrainMesh::draw(const Vec3& ac_pos, const TimeOfDay& tod) {
    levels = static_cast<int>(clampd(levels, LEVELS_MIN, LEVELS_MAX));
    const double alt = std::max(-ac_pos.z, 0.0);
    // El color del horizonte a esta altura: es el que tienen que alcanzar
    // los vertices del borde para que el terreno no termine en un escalon.
    const SkyColor haze_col = sky_column(tod, alt).back();

    // El sombreado depende de la hora, pero reconstruir con cada fotograma
    // seria absurdo: se cuantiza a cinco minutos de tiempo simulado.
    const double hour_q = std::floor(tod.hour * 12.0);
    const double over_q = std::floor(clampd(overcast, 0.0, 1.0) * 8.0);
    const bool params_changed =
        hour_q != key_hour_ || over_q != key_over_ || ring != key_ring_
        || cell_base != key_cell_ || texture != key_tex_
        || shading != key_shade_ || haze != key_haze_
        || ambient_occlusion != key_ao_ || color_levels != key_lev_;
    if (params_changed) {
        unload_all();
        key_hour_ = hour_q; key_over_ = over_q; key_ring_ = ring;
        key_cell_ = cell_base;
        key_tex_ = texture; key_shade_ = shading; key_haze_ = haze;
        key_ao_ = ambient_occlusion; key_lev_ = color_levels;
    }

    for (int k = 0; k < levels; ++k) {
        const double snap = 2.0 * cell_of(k);
        const long ki = static_cast<long>(std::floor(ac_pos.x / snap));
        const long kj = static_cast<long>(std::floor(ac_pos.y / snap));
        Level& L = lv_[k];
        // Cada anillo se reconstruye solo cuando el avion cruza una celda
        // SUYA. El interior, que es el pequeno, se rehace a menudo; los
        // exteriores casi nunca. El coste se reparte solo.
        if (!L.has || ki != L.ki || kj != L.kj) {
            rebuild(k, ki, kj, tod, haze_col);
            L.ki = ki; L.kj = kj;
        }
        if (L.has) DrawModel(L.model, Vector3{0, 0, 0}, 1.0f, WHITE);
    }
}

}  // namespace su57
