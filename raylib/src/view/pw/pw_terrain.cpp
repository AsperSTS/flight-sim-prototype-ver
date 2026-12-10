#include "view/pw/pw_terrain.hpp"

#include "view/pw/pw_assets.hpp"
#include "view/pw/pw_biome.hpp"
#include "view/pw/pw_config.hpp"
#include "view/pw/pw_props.hpp"
#include "view/pw/pw_world.hpp"
#include "view/pw/pw_textures.hpp"
#include "view/pw/pw_world.hpp"

#include "raymath.h"
#include "rlgl.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace su57 {
namespace pw {

namespace {

// Copia un vector a memoria de raylib (MemAlloc). UnloadMesh la libera con MemFree.
template <typename T>
T* toRaylib(const std::vector<T>& v)
{
    T* p = static_cast<T*>(MemAlloc(static_cast<unsigned int>(v.size() * sizeof(T))));
    std::memcpy(p, v.data(), v.size() * sizeof(T));
    return p;
}

unsigned char toByte(float x)
{
    return static_cast<unsigned char>(std::clamp(x * 255.0f, 0.0f, 255.0f));
}

// Pasa la niebla a un shader: color del cielo y distancias de inicio y fin.
void setFog(Shader shader, Vector3 fog, float fogStart, float fogEnd)
{
    const float fogColor[3] = {fog.x, fog.y, fog.z};
    SetShaderValue(shader, GetShaderLocation(shader, "fogColor"), fogColor, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, GetShaderLocation(shader, "fogStart"), &fogStart, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader, GetShaderLocation(shader, "fogEnd"), &fogEnd, SHADER_UNIFORM_FLOAT);
}

void setVec3(Shader shader, int loc, Vector3 v)
{
    const float p[3] = {v.x, v.y, v.z};
    SetShaderValue(shader, loc, p, SHADER_UNIFORM_VEC3);
}

}  // namespace

Terrain::Terrain(const World& world, const PropLibrary& props)
    : world_(world), props_(props)
{
    // Niveles del árbol: el nivel más profundo tiene nodos de minNode_.
    while (nodeSize(maxLevel_) > minNode_) ++maxLevel_;

    // --- Material del terreno: shader + 5 texturas ---
    terrainMat_ = LoadMaterialDefault();
    Shader ts = assets::loadShader("terrain");   // assets/shaders/terrain.vs y terrain.fs
    // raylib solo conoce de fábrica texture0, texture1 y texture2.
    // Para los slots ROUGHNESS y OCCLUSION se le dice qué uniform usar.
    ts.locs[SHADER_LOC_MAP_ROUGHNESS] = GetShaderLocation(ts, "texMud");
    ts.locs[SHADER_LOC_MAP_OCCLUSION] = GetShaderLocation(ts, "texSand");
    terrainMat_.shader = ts;

    const uint32_t seed = world.seed();
    terrainMat_.maps[MATERIAL_MAP_DIFFUSE].texture = makeGrassTexture(seed + 1u);
    terrainMat_.maps[MATERIAL_MAP_SPECULAR].texture = makeRockTexture(seed + 3u);
    terrainMat_.maps[MATERIAL_MAP_NORMAL].texture = makeDirtTexture(seed + 2u);
    terrainMat_.maps[MATERIAL_MAP_ROUGHNESS].texture = makeMudTexture(seed + 4u);
    terrainMat_.maps[MATERIAL_MAP_OCCLUSION].texture = makeSandTexture(seed + 5u);

    const float tile = cfg::TERRAIN_TEXTURE_SCALE;
    SetShaderValue(ts, GetShaderLocation(ts, "tileScale"), &tile, SHADER_UNIFORM_FLOAT);
    terrainViewLoc_ = GetShaderLocation(ts, "viewPos");
    terrainLightLoc_ = GetShaderLocation(ts, "lightColor");
    terrainSunDirLoc_ = GetShaderLocation(ts, "sunDir");
    terrainSunColLoc_ = GetShaderLocation(ts, "sunColor");
    terrainAoLoc_ = GetShaderLocation(ts, "aoStrength");
    const float defaultAo = 1.0f;
    SetShaderValue(ts, terrainAoLoc_, &defaultAo, SHADER_UNIFORM_FLOAT);

    // --- Material del agua ---
    waterMat_ = LoadMaterialDefault();
    waterMat_.shader = assets::loadShader("water");
    waterViewLoc_ = GetShaderLocation(waterMat_.shader, "viewPos");
    waterTimeLoc_ = GetShaderLocation(waterMat_.shader, "time");
    waterLightLoc_ = GetShaderLocation(waterMat_.shader, "lightColor");
    waterSunDirLoc_ = GetShaderLocation(waterMat_.shader, "sunDir");
    waterSunColLoc_ = GetShaderLocation(waterMat_.shader, "sunColor");

    // Color de bruma inicial: el del modelo de cielo. El simulador lo
    // actualiza cada fotograma, porque el horizonte cambia con la hora.
    fogColor_ = Vector3{cfg::SKY_R / 255.0f, cfg::SKY_G / 255.0f,
                        cfg::SKY_B / 255.0f};

    // Ajustes por defecto (niebla y distancia). main los vuelve a aplicar si cambian.
    applySettings(ViewSettings{});

    // La raíz siempre existe. Así el recorrido del árbol siempre tiene algo que dibujar.
    nodes_.emplace(key(0, 0, 0), generate(0, 0, 0));
}

int Terrain::drawnTriangles() const
{
    if (hasFrustum_ && lastVisibleTris_ > 0) return lastVisibleTris_;
    int n = 0;
    for (uint64_t k : drawList_) {
        auto it = nodes_.find(k);
        if (it != nodes_.end()) n += it->second.terrain.triangleCount;
    }
    return n;
}

int Terrain::drawnPropTriangles() const
{
    int n = 0;
    for (uint64_t k : drawList_) {
        auto it = nodes_.find(k);
        if (it != nodes_.end() && it->second.hasProps)
            n += it->second.props.triangleCount;
    }
    return n;
}

void Terrain::applySettings(const ViewSettings& v)
{
    viewDistance_ = v.distance;
    propsScale_ = v.propsScale;
    if (v.minNode != minNode_) {
        minNode_ = v.minNode;
        maxLevel_ = 0;
        while (nodeSize(maxLevel_) > minNode_) ++maxLevel_;
    }
    setFog(terrainMat_.shader, fogColor_, v.fogStart(), v.fogEnd());
    setFog(waterMat_.shader, fogColor_, v.fogStart(), v.fogEnd());
    props_.setFog(v.fogStart(), v.fogEnd());
    props_.setFogColor(fogColor_);
}

void Terrain::setFogColor(Vector3 c) { fogColor_ = c; }

void Terrain::setLightColor(Vector3 c) {
    lightColor_ = c;
    const float v[3] = {c.x, c.y, c.z};
    SetShaderValue(terrainMat_.shader, terrainLightLoc_, v, SHADER_UNIFORM_VEC3);
    SetShaderValue(waterMat_.shader, waterLightLoc_, v, SHADER_UNIFORM_VEC3);
    props_.setLightColor(c);
}

void Terrain::setSun(Vector3 dir, Vector3 color)
{
    setVec3(terrainMat_.shader, terrainSunDirLoc_, dir);
    setVec3(terrainMat_.shader, terrainSunColLoc_, color);
    setVec3(waterMat_.shader, waterSunDirLoc_, dir);
    setVec3(waterMat_.shader, waterSunColLoc_, color);
}

void Terrain::setAmbientOcclusion(float strength)
{
    SetShaderValue(terrainMat_.shader, terrainAoLoc_, &strength, SHADER_UNIFORM_FLOAT);
}

void Terrain::setFrustum(const Camera3D& cam, float aspect)
{
    fPos_ = cam.position;
    fFwd_ = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    fRight_ = Vector3Normalize(Vector3CrossProduct(fFwd_, cam.up));
    fUp_ = Vector3CrossProduct(fRight_, fFwd_);
    // Margen conservador (1.28x) para cero parpadeos en esquinas o alabeos rapidos
    fTanY_ = std::tan(cam.fovy * 0.5f * DEG2RAD) * 1.28f;
    fTanX_ = fTanY_ * std::max(aspect, 0.5f);
    hasFrustum_ = true;
}

bool Terrain::nodeVisible(uint64_t k, const Node& n) const
{
    if (!hasFrustum_) return true;
    const int level = static_cast<int>(k >> 48);
    const int ix = static_cast<int>((k >> 24) & 0xFFFFFF);
    const int iz = static_cast<int>(k & 0xFFFFFF);
    const float s = nodeSize(level);
    const float cx = world_.minX() + (static_cast<float>(ix) + 0.5f) * s;
    const float cz = world_.minZ() + (static_cast<float>(iz) + 0.5f) * s;
    const float cy = 0.5f * (n.minH + n.maxH);
    const float hy = 0.5f * (n.maxH - n.minH) + 80.0f;
    // Radio envolvente generoso + prueba por cono invariante al alabeo (cero parpadeo en montanas)
    const float radius = std::sqrt(0.55f * s * s + hy * hy);

    const Vector3 d{cx - fPos_.x, cy - fPos_.y, cz - fPos_.z};
    const float dist2 = d.x * d.x + d.y * d.y + d.z * d.z;
    if (dist2 <= (radius * 1.6f) * (radius * 1.6f)) return true;

    const float z = Vector3DotProduct(d, fFwd_);
    if (z < -radius * 1.6f) return false;
    if (z > viewDistance_ * 1.55f + radius) return false;

    const float maxTan = std::sqrt(fTanX_ * fTanX_ + fTanY_ * fTanY_) * 1.18f;
    const float lateral2 = std::max(0.0f, dist2 - z * z);
    const float limit = std::max(0.0f, z) * maxTan + radius * 1.45f;
    return lateral2 <= limit * limit;
}

Terrain::~Terrain()
{
    for (auto& [k, n] : nodes_) unload(n);
    // UnloadMaterial libera el shader y las texturas de sus slots.
    UnloadMaterial(terrainMat_);
    UnloadMaterial(waterMat_);
}

uint64_t Terrain::key(int level, int ix, int iz)
{
    return (static_cast<uint64_t>(level) << 48) | (static_cast<uint64_t>(ix) << 24) | static_cast<uint64_t>(iz);
}

float Terrain::nodeSize(int level) const
{
    return cfg::WORLD_SIZE / static_cast<float>(1 << level);
}

// ---------------------------------------------------------------- recorrido del árbol

void Terrain::update(Vector3 camPos)
{
    step(camPos, false);
}

void Terrain::preload(Vector3 camPos)
{
    // Repite hasta que el recorrido ya no pida nodos nuevos (o un máximo de vueltas).
    for (int k = 0; k < 64; ++k) {
        step(camPos, true);
        if (requests_.empty()) break;
    }
}

void Terrain::step(Vector3 camPos, bool unlimited)
{
    ++frame_;
    drawList_.clear();
    requests_.clear();
    stale_.clear();
    select(0, 0, 0, camPos);

    // Genera los pedidos, los más cercanos a la cámara primero.
    const auto dist2 = [&](const NodeId& id) {
        const float s = nodeSize(id[0]);
        const float cx = world_.minX() + (static_cast<float>(id[1]) + 0.5f) * s;
        const float cz = world_.minZ() + (static_cast<float>(id[2]) + 0.5f) * s;
        return (cx - camPos.x) * (cx - camPos.x) + (cz - camPos.z) * (cz - camPos.z);
    };
    std::sort(requests_.begin(), requests_.end(),
              [&](const NodeId& a, const NodeId& b) { return dist2(a) < dist2(b); });

    const double start = GetTime();
    for (const NodeId& id : requests_) {
        // Siempre genera al menos uno. Luego para si se acaba el presupuesto.
        if (!unlimited && (GetTime() - start) * 1000.0 > cfg::GEN_BUDGET_MS) break;
        const uint64_t k = key(id[0], id[1], id[2]);
        if (nodes_.count(k)) continue;
        nodes_.emplace(k, generate(id[0], id[1], id[2]));
    }

    // Props pendientes, los más cercanos primero y con presupuesto propio:
    // son lo caro de generar y no deben bloquear el fotograma.
    {
        std::vector<uint64_t> pending;
        for (auto& [k, n] : nodes_)
            if (n.propsPending && n.lastUsed == frame_) pending.push_back(k);
        std::sort(pending.begin(), pending.end(), [&](uint64_t a, uint64_t b) {
            const Node& na = nodes_.at(a);
            const Node& nb = nodes_.at(b);
            const int la = static_cast<int>(a >> 48), lb = static_cast<int>(b >> 48);
            const float sa = nodeSize(la), sb = nodeSize(lb);
            const float ax = world_.minX() + (static_cast<float>((a >> 24) & 0xFFFFFF) + 0.5f) * sa;
            const float az = world_.minZ() + (static_cast<float>(a & 0xFFFFFF) + 0.5f) * sa;
            const float bx = world_.minX() + (static_cast<float>((b >> 24) & 0xFFFFFF) + 0.5f) * sb;
            const float bz = world_.minZ() + (static_cast<float>(b & 0xFFFFFF) + 0.5f) * sb;
            const float da = (ax - camPos.x) * (ax - camPos.x) + (az - camPos.z) * (az - camPos.z);
            const float db = (bx - camPos.x) * (bx - camPos.x) + (bz - camPos.z) * (bz - camPos.z);
            (void)na; (void)nb;
            return da < db;
        });
        const double p0 = GetTime();
        const double budget = unlimited ? 1.0e9 : 1.5;
        for (uint64_t k : pending) {
            if ((GetTime() - p0) * 1000.0 > budget) break;
            buildProps(k, nodes_.at(k), unlimited);
        }
    }

    // Nodos dibujados con props desactualizados (cambió el detalle de props).
    // Se rehacen con el mismo presupuesto, los más cercanos primero.
    // La versión vieja se sigue dibujando hasta que la nueva esté lista, así no hay saltos.
    std::sort(stale_.begin(), stale_.end(),
              [&](const NodeId& a, const NodeId& b) { return dist2(a) < dist2(b); });
    for (const NodeId& id : stale_) {
        if (!unlimited && (GetTime() - start) * 1000.0 > cfg::GEN_BUDGET_MS) break;
        auto it = nodes_.find(key(id[0], id[1], id[2]));
        if (it == nodes_.end()) continue;
        Node fresh = generate(id[0], id[1], id[2]);
        fresh.lastUsed = frame_;
        unload(it->second);
        it->second = fresh;
    }

    evict();
}

// Recorre el árbol desde un nodo.
// Si conviene dividirlo y sus 4 hijos están listos, baja a los hijos.
// Si falta algún hijo, lo pide y dibuja este nodo mientras tanto.
void Terrain::select(int level, int ix, int iz, Vector3 camPos)
{
    const float s = nodeSize(level);
    const float x0 = world_.minX() + static_cast<float>(ix) * s;
    const float z0 = world_.minZ() + static_cast<float>(iz) * s;

    // Cuadrado de carga: de (cam - R) a (cam + R) en X y en Z.
    // Un nodo totalmente fuera no se genera, no se dibuja y no se marca como usado.
    const float R = viewDistance_;
    const float minX = camPos.x - R, maxX = camPos.x + R;
    const float minZ = camPos.z - R, maxZ = camPos.z + R;
    if (x0 > maxX || x0 + s < minX || z0 > maxZ || z0 + s < minZ) return;

    // El nodo cruza el borde del cuadrado si no está completamente dentro.
    const bool straddles = x0 < minX || x0 + s > maxX || z0 < minZ || z0 + s > maxZ;

    const uint64_t k = key(level, ix, iz);
    auto it = nodes_.find(k);
    if (it == nodes_.end()) return;
    Node& n = it->second;
    n.lastUsed = frame_;

    // Se divide si la cámara está cerca, o si cruza el borde y aún es grande (más de R/4).
    // Dividir los nodos del borde deja el borde del cuadrado bien definido.
    const bool wantSplit = (straddles && s > R * 0.25f) || shouldSplit(level, ix, iz, n, camPos);
    if (level < maxLevel_ && wantSplit) {
        const float cs = s * 0.5f;
        bool ready = true;
        for (int c = 0; c < 4; ++c) {
            const int cx = ix * 2 + (c & 1), cz = iz * 2 + (c >> 1);
            const float cx0 = x0 + static_cast<float>(c & 1) * cs;
            const float cz0 = z0 + static_cast<float>(c >> 1) * cs;

            // Los hijos fuera del cuadrado no hacen falta: no se piden ni se esperan.
            if (cx0 > maxX || cx0 + cs < minX || cz0 > maxZ || cz0 + cs < minZ) continue;

            if (!nodes_.count(key(level + 1, cx, cz))) {
                requests_.push_back({level + 1, cx, cz});
                ready = false;
            }
        }
        if (ready) {
            for (int c = 0; c < 4; ++c) select(level + 1, ix * 2 + (c & 1), iz * 2 + (c >> 1), camPos);
            return;
        }
    }

    // Se dibuja este nodo. Si su detalle de props no coincide con el actual, hay que rehacerlo.
    // Los nodos demasiado grandes para tener props no cambian: solo se actualiza el número.
    if (n.propsScale != propsScale_) {
        const float eligible = cfg::PROPS_MAX_NODE * std::max(n.propsScale, propsScale_);
        if (s <= eligible) stale_.push_back({level, ix, iz});
        else n.propsScale = propsScale_;
    }
    drawList_.push_back(k);
}

// Se divide si la cámara está a menos de LOD_FACTOR * tamaño del nodo.
// La distancia es al rectángulo del nodo (no a su centro), y en altura a su rango de alturas.
bool Terrain::shouldSplit(int level, int ix, int iz, const Node& n, Vector3 camPos) const
{
    const float s = nodeSize(level);
    const float x0 = world_.minX() + static_cast<float>(ix) * s;
    const float z0 = world_.minZ() + static_cast<float>(iz) * s;
    const float dx = std::max({0.0f, x0 - camPos.x, camPos.x - (x0 + s)});
    const float dz = std::max({0.0f, z0 - camPos.z, camPos.z - (z0 + s)});
    const float dy = camPos.y > n.maxH ? camPos.y - n.maxH : (camPos.y < n.minH ? n.minH - camPos.y : 0.0f);
    return dx * dx + dy * dy + dz * dz < (s * cfg::LOD_FACTOR) * (s * cfg::LOD_FACTOR);
}

// Borra de memoria los nodos que no se usaron en este frame, los más viejos primero.
void Terrain::evict()
{
    if (static_cast<int>(nodes_.size()) <= cfg::NODE_CACHE) return;

    std::vector<std::pair<long, uint64_t>> old;
    for (const auto& [k, n] : nodes_)
        if (n.lastUsed < frame_ && k != key(0, 0, 0)) old.push_back({n.lastUsed, k});
    std::sort(old.begin(), old.end());

    const size_t target = static_cast<size_t>(cfg::NODE_CACHE * 9 / 10);
    for (const auto& [used, k] : old) {
        if (nodes_.size() <= target) break;
        unload(nodes_[k]);
        nodes_.erase(k);
    }
}

// Cose la vegetación de un nodo ya muestreado. Los datos vienen del propio
// nodo, así que no se vuelve a consultar el mundo.
void Terrain::buildProps(uint64_t k, Node& n, bool unlimited) const
{
    if (n.propSamples.empty()) {
        n.propsPending = false;
        n.propBuilder.reset();
        return;
    }

    // El builder y el cursor viven en el nodo hasta que termina. Cada llamada
    // procesa una tanda de celdas; asi un nodo de cesped no bloquea el frame.
    if (!n.propBuilder) {
        n.propBuilder = std::make_shared<MeshBuilder>();
        n.propBuilder->setSun(world_.sun());
        n.propScatter = ScatterState{};
    }

    const int level = static_cast<int>(k >> 48);
    const int ix = static_cast<int>((k >> 24) & 0xFFFFFF);
    const int iz = static_cast<int>(k & 0xFFFFFF);
    const float size = nodeSize(level);
    const int R = cfg::CHUNK_RES;

    NodeGrid ng;
    ng.x0 = world_.minX() + static_cast<float>(ix) * size;
    ng.z0 = world_.minZ() + static_cast<float>(iz) * size;
    ng.spacing = size / static_cast<float>(R);
    ng.count = R + 1;
    ng.samples = &n.propSamples;
    ng.surfaces = &n.propSurfaces;

    const int budget = unlimited ? (1 << 30) : 256;
    const bool done = scatterPropsChunk(*n.propBuilder, world_, ng, size,
                                        n.propsScale, n.propScatter, budget);
    if (!done) return;

    if (!n.propBuilder->empty()) {
        n.props = n.propBuilder->upload();
        n.hasProps = true;
    }
    n.propBuilder.reset();
    n.propScatter = ScatterState{};
    n.propSamples.clear();
    n.propSamples.shrink_to_fit();
    n.propSurfaces.clear();
    n.propSurfaces.shrink_to_fit();
    n.propsPending = false;
}

void Terrain::unload(Node& n) const
{
    n.propSamples.clear();
    n.propSurfaces.clear();
    n.propBuilder.reset();
    n.propScatter = ScatterState{};
    UnloadMesh(n.terrain);
    if (n.hasWater) UnloadMesh(n.water);
    if (n.hasProps) UnloadMesh(n.props);
}

// ---------------------------------------------------------------- generación de un nodo

// Pasos:
//   1. Muestrea el mundo en una rejilla de (R+3) x (R+3) puntos.
//      Tiene un borde extra de 1 punto por lado, para calcular normales en los bordes.
//   2. Para cada vértice: normal, bioma (Surface) y luz (sol, sombra gruesa y oclusión).
//   3. Malla del terreno con faldones.
//   4. Malla del agua, solo si hay agua en el nodo.
//   5. Props, solo en nodos pequeños (cercanos).
Terrain::Node Terrain::generate(int level, int ix, int iz) const
{
    using namespace cfg;
    Node node;
    node.propsScale = propsScale_;

    const float size = nodeSize(level);
    const float x0 = world_.minX() + static_cast<float>(ix) * size;
    const float z0 = world_.minZ() + static_cast<float>(iz) * size;
    const int R = CHUNK_RES;
    const float sp = size / static_cast<float>(R);   // metros entre vértices
    const int V = R + 1;                               // vértices por lado
    const int G = R + 3;                               // con el borde extra

    // 1. Muestreo con borde.
    std::vector<TerrainSample> grid(static_cast<size_t>(G * G));
    for (int gj = 0; gj < G; ++gj)
        for (int gi = 0; gi < G; ++gi)
            grid[static_cast<size_t>(gj * G + gi)] =
                world_.sample(x0 + static_cast<float>(gi - 1) * sp, z0 + static_cast<float>(gj - 1) * sp);
    const auto gh = [&](int i, int j) { return grid[static_cast<size_t>((j + 1) * G + (i + 1))].height; };

    // 2. Datos por vértice.
    std::vector<TerrainSample> samples(static_cast<size_t>(V * V));
    std::vector<Surface> surfaces(static_cast<size_t>(V * V));
    std::vector<float> light(static_cast<size_t>(V * V));
    const Vector3 sun = world_.sun();
    node.minH = 1e30f;
    node.maxH = -1e30f;

    for (int j = 0; j < V; ++j)
        for (int i = 0; i < V; ++i) {
            const size_t v = static_cast<size_t>(j * V + i);
            const TerrainSample& s = grid[static_cast<size_t>((j + 1) * G + (i + 1))];
            samples[v] = s;
            node.minH = std::min(node.minH, s.height);
            node.maxH = std::max(node.maxH, s.height);

            // Normal por diferencias centrales, con los vecinos del borde extra.
            const float dhdx = (gh(i + 1, j) - gh(i - 1, j)) / (2.0f * sp);
            const float dhdz = (gh(i, j + 1) - gh(i, j - 1)) / (2.0f * sp);
            const float ny = 1.0f / std::sqrt(dhdx * dhdx + dhdz * dhdz + 1.0f);
            const float nx = -dhdx * ny, nz = -dhdz * ny;

            surfaces[v] = computeSurface(s, ny);

            // Luz: el sol usa la normal fina; la sombra y la oclusión vienen de la rejilla gruesa.
            const float x = x0 + static_cast<float>(i) * sp, z = z0 + static_cast<float>(j) * sp;
            const float diffuse = std::max(0.0f, nx * sun.x + ny * sun.y + nz * sun.z);
            const float aoFactor = 1.0f - AO_STRENGTH * (1.0f - world_.aoAt(x, z));
            light[v] = (AMBIENT_LIGHT + (1.0f - AMBIENT_LIGHT) * diffuse * world_.shadowAt(x, z)) * aoFactor;
        }

    // 3. Malla del terreno: V*V vértices de superficie + 4 bordes de V vértices de faldón.
    const int surfaceVerts = V * V;
    const int totalVerts = surfaceVerts + 4 * V;
    std::vector<float> pos(static_cast<size_t>(totalVerts) * 3);
    std::vector<float> tc(static_cast<size_t>(totalVerts) * 2);
    std::vector<float> tc2(static_cast<size_t>(totalVerts) * 2);
    std::vector<float> tan(static_cast<size_t>(totalVerts) * 4);
    std::vector<unsigned char> col(static_cast<size_t>(totalVerts) * 4);

    // Escribe el vértice "dst" con la posición dada y los atributos del vértice de superficie "src".
    const auto put = [&](int dst, float x, float y, float z, int src) {
        const Surface& f = surfaces[static_cast<size_t>(src)];
        const size_t d = static_cast<size_t>(dst);
        pos[d * 3 + 0] = x;
        pos[d * 3 + 1] = y;
        pos[d * 3 + 2] = z;
        tc[d * 2 + 0] = f.rock;
        tc[d * 2 + 1] = f.sand;
        tc2[d * 2 + 0] = f.snow;
        tc2[d * 2 + 1] = f.dirtBias;
        tan[d * 4 + 0] = f.mudBias;
        tan[d * 4 + 1] = f.stoneBias;
        tan[d * 4 + 2] = light[static_cast<size_t>(src)];
        tan[d * 4 + 3] = 0.0f;
        col[d * 4 + 0] = toByte(f.grassTint.x / 1.5f);   // el shader multiplica por 1.5
        col[d * 4 + 1] = toByte(f.grassTint.y / 1.5f);
        col[d * 4 + 2] = toByte(f.grassTint.z / 1.5f);
        col[d * 4 + 3] = 255;
    };

    for (int j = 0; j < V; ++j)
        for (int i = 0; i < V; ++i) {
            const int v = j * V + i;
            put(v, x0 + static_cast<float>(i) * sp, samples[static_cast<size_t>(v)].height,
                z0 + static_cast<float>(j) * sp, v);
        }

    std::vector<unsigned short> idx;
    idx.reserve(static_cast<size_t>(R * R * 6 + 4 * R * 6));

    // Superficie: dos triángulos por cuadrado.
    for (int j = 0; j < R; ++j)
        for (int i = 0; i < R; ++i) {
            const auto a = static_cast<unsigned short>(j * V + i);
            const auto b = static_cast<unsigned short>(a + 1);
            const auto c = static_cast<unsigned short>(a + V);
            const auto d = static_cast<unsigned short>(c + 1);
            idx.insert(idx.end(), {a, c, b, b, c, d});
        }

    // Faldones: cada borde copia sus vértices un poco más abajo y los une con triángulos.
    // La profundidad crece con la separación de vértices (nodos grandes = errores más grandes).
    const float skirt = 5.0f + sp * 1.5f;
    const auto edgeVertex = [&](int edge, int k) {
        switch (edge) {
            case 0: return k;                 // borde de abajo (j = 0)
            case 1: return (V - 1) * V + k;   // borde de arriba (j = R)
            case 2: return k * V;             // borde izquierdo (i = 0)
            default: return k * V + (V - 1); // borde derecho (i = R)
        }
    };
    for (int edge = 0; edge < 4; ++edge) {
        const int base = surfaceVerts + edge * V;
        for (int k = 0; k < V; ++k) {
            const int src = edgeVertex(edge, k);
            const size_t s3 = static_cast<size_t>(src) * 3;
            put(base + k, pos[s3], pos[s3 + 1] - skirt, pos[s3 + 2], src);
        }
        for (int k = 0; k < R; ++k) {
            const auto e0 = static_cast<unsigned short>(edgeVertex(edge, k));
            const auto e1 = static_cast<unsigned short>(edgeVertex(edge, k + 1));
            const auto s0 = static_cast<unsigned short>(base + k);
            const auto s1 = static_cast<unsigned short>(base + k + 1);
            idx.insert(idx.end(), {e0, s0, e1, e1, s0, s1});
        }
    }

    Mesh tm = {};
    tm.vertexCount = totalVerts;
    tm.triangleCount = static_cast<int>(idx.size() / 3);
    tm.vertices = toRaylib(pos);
    tm.texcoords = toRaylib(tc);
    tm.texcoords2 = toRaylib(tc2);
    tm.tangents = toRaylib(tan);
    tm.colors = toRaylib(col);
    tm.indices = toRaylib(idx);
    UploadMesh(&tm, false);
    node.terrain = tm;

    // 4. Agua. Un vértice tiene agua si su sample define un nivel.
    //    Solo se crean triángulos con sus 3 vértices definidos.
    //    La profundidad (nivel - suelo) va al shader, que recorta donde es negativa.
    {
        std::vector<float> wpos(static_cast<size_t>(surfaceVerts) * 3);
        std::vector<float> wtc(static_cast<size_t>(surfaceVerts) * 2);
        bool anyWet = false;
        for (int v = 0; v < surfaceVerts; ++v) {
            const TerrainSample& s = samples[static_cast<size_t>(v)];
            const size_t u = static_cast<size_t>(v);
            const bool defined = s.water != NO_WATER;
            wpos[u * 3 + 0] = pos[u * 3 + 0];
            wpos[u * 3 + 1] = defined ? s.water : s.height - 5.0f;
            wpos[u * 3 + 2] = pos[u * 3 + 2];
            wtc[u * 2 + 0] = defined ? s.water - s.height : -10.0f;
            wtc[u * 2 + 1] = 0.0f;
            if (defined && s.water > s.height) anyWet = true;
        }

        std::vector<unsigned short> widx;
        if (anyWet) {
            const auto ok = [&](int v) { return samples[static_cast<size_t>(v)].water != NO_WATER; };
            for (int j = 0; j < R; ++j)
                for (int i = 0; i < R; ++i) {
                    const int a = j * V + i, b = a + 1, c = a + V, d = c + 1;
                    if (ok(a) && ok(c) && ok(b))
                        widx.insert(widx.end(), {static_cast<unsigned short>(a), static_cast<unsigned short>(c),
                                                 static_cast<unsigned short>(b)});
                    if (ok(b) && ok(c) && ok(d))
                        widx.insert(widx.end(), {static_cast<unsigned short>(b), static_cast<unsigned short>(c),
                                                 static_cast<unsigned short>(d)});
                }
        }

        if (!widx.empty()) {
            Mesh wm = {};
            wm.vertexCount = surfaceVerts;
            wm.triangleCount = static_cast<int>(widx.size() / 3);
            wm.vertices = toRaylib(wpos);
            wm.texcoords = toRaylib(wtc);
            wm.indices = toRaylib(widx);
            UploadMesh(&wm, false);
            node.water = wm;
            node.hasWater = true;
        }
    }

    // 5. Props: se dejan pendientes. Ver el comentario de Node::propsPending.
    if (size <= PROPS_MAX_NODE * propsScale_) {
        node.propSamples = samples;
        node.propSurfaces = surfaces;
        node.propSize = size;
        node.propsPending = true;
    }

    return node;
}

// ---------------------------------------------------------------- dibujo

void Terrain::drawOpaque(Vector3 camPos, float time) const
{
    setVec3(terrainMat_.shader, terrainViewLoc_, camPos);
    props_.setViewPos(camPos);
    props_.setTime(time);

    // Sin culling de caras: los faldones y props se ven por ambos lados.
    // Si hay frustum culling de nodos: se saltan ~65% de nodos fuera de camara.
    rlDisableBackfaceCulling();
    const Matrix id = MatrixIdentity();
    int visTris = 0;
    for (uint64_t k : drawList_) {
        const Node& n = nodes_.at(k);
        if (!nodeVisible(k, n)) continue;
        DrawMesh(n.terrain, terrainMat_, id);
        visTris += n.terrain.triangleCount;
    }
    for (uint64_t k : drawList_) {
        const Node& n = nodes_.at(k);
        if (!n.hasProps || !nodeVisible(k, n)) continue;
        DrawMesh(n.props, props_.material(), id);
        visTris += n.props.triangleCount;
    }
    lastVisibleTris_ = visTris;
    rlEnableBackfaceCulling();
}

void Terrain::drawWater(Vector3 camPos, float time) const
{
    setVec3(waterMat_.shader, waterViewLoc_, camPos);
    SetShaderValue(waterMat_.shader, waterTimeLoc_, &time, SHADER_UNIFORM_FLOAT);

    rlDisableBackfaceCulling();
    const Matrix id = MatrixIdentity();
    for (uint64_t k : drawList_) {
        const Node& n = nodes_.at(k);
        if (n.hasWater && nodeVisible(k, n)) DrawMesh(n.water, waterMat_, id);
    }
    rlEnableBackfaceCulling();
}

}  // namespace pw
}  // namespace su57
