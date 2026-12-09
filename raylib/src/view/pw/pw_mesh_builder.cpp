#include "view/pw/pw_mesh_builder.hpp"

#include "view/pw/pw_config.hpp"
#include "view/pw/pw_world.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace su57 {
namespace pw {

namespace {

Vector3 sub(Vector3 a, Vector3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }

Vector3 cross(Vector3 a, Vector3 b)
{
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

float dot(Vector3 a, Vector3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vector3 normalize(Vector3 v)
{
    const float len = std::sqrt(dot(v, v));
    return len > 0.0f ? Vector3{v.x / len, v.y / len, v.z / len} : Vector3{0.0f, 1.0f, 0.0f};
}

// Número entre 0 y 1 para una dirección. Direcciones iguales dan el mismo número,
// así los vértices compartidos de un blob se deforman igual y no aparecen grietas.
float hashDir(Vector3 d, uint32_t seed)
{
    uint32_t h = seed;
    h ^= static_cast<uint32_t>(std::lround(d.x * 1000.0f)) * 0x27d4eb2dU;
    h ^= static_cast<uint32_t>(std::lround(d.y * 1000.0f)) * 0x165667b1U;
    h ^= static_cast<uint32_t>(std::lround(d.z * 1000.0f)) * 0x9e3779b1U;
    h ^= h >> 15;
    h *= 0x2c1b3c6dU;
    h ^= h >> 12;
    h *= 0x297a2d39U;
    h ^= h >> 15;
    return static_cast<float>(h) / 4294967295.0f;
}

}  // namespace

Vector3 MeshBuilder::toWorld(Vector3 local) const
{
    // Escala, luego giro en Y, luego traslación.
    const float c = std::cos(xf_.yaw), s = std::sin(xf_.yaw);
    const float x = local.x * xf_.scale, y = local.y * xf_.scale, z = local.z * xf_.scale;
    return {x * c + z * s + xf_.pos.x, y + xf_.pos.y, -x * s + z * c + xf_.pos.z};
}

// Guarda un triángulo ya en coordenadas de mundo, con la luz horneada en el color.
void MeshBuilder::emit(Vector3 a, Vector3 b, Vector3 c, Color ca, Color cb, Color cc)
{
    // Normal del triángulo. Si apunta hacia el centro de la pieza, se invierte.
    Vector3 n = normalize(cross(sub(b, a), sub(c, a)));
    if (flat_) {
        n = {0.0f, 1.0f, 0.0f};
    } else {
        const Vector3 centroid = {(a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f, (a.z + b.z + c.z) / 3.0f};
        if (dot(n, sub(centroid, center_)) < 0.0f) n = {-n.x, -n.y, -n.z};
    }

    // Luz: ambiente + sol (si no hay sombra), todo multiplicado por la oclusión.
    const float lambert = std::max(0.0f, dot(n, sunDir_));
    const float k = (cfg::AMBIENT_LIGHT + (1.0f - cfg::AMBIENT_LIGHT) * lambert * sun_) * ao_;

    const Vector3 v[3] = {a, b, c};
    const Color col[3] = {ca, cb, cc};
    for (int i = 0; i < 3; ++i) {
        pos_.push_back(v[i].x);
        pos_.push_back(v[i].y);
        pos_.push_back(v[i].z);
        col_.push_back(static_cast<unsigned char>(std::min(255.0f, col[i].r * k)));
        col_.push_back(static_cast<unsigned char>(std::min(255.0f, col[i].g * k)));
        col_.push_back(static_cast<unsigned char>(std::min(255.0f, col[i].b * k)));
        // El alfa no pinta transparencia: guarda cuánto se mueve el vértice con
        // el viento (255 = rígido, 0 = suelto). Ver props.vs. Casi todo va rígido.
        col_.push_back(col[i].a);
    }
}

void MeshBuilder::triangle(Vector3 a, Vector3 b, Vector3 c, Color ca, Color cb, Color cc)
{
    emit(toWorld(a), toWorld(b), toWorld(c), ca, cb, cc);
}

void MeshBuilder::prism(Vector3 base, float radius, float height, int sides, Color bottom, Color top, bool cap)
{
    beginShape({base.x, base.y + height * 0.5f, base.z});
    for (int k = 0; k < sides; ++k) {
        const float a0 = 2.0f * PI * static_cast<float>(k) / static_cast<float>(sides);
        const float a1 = 2.0f * PI * static_cast<float>(k + 1) / static_cast<float>(sides);
        const Vector3 p0 = {base.x + radius * std::cos(a0), base.y, base.z + radius * std::sin(a0)};
        const Vector3 p1 = {base.x + radius * std::cos(a1), base.y, base.z + radius * std::sin(a1)};
        const Vector3 q0 = {p0.x, p0.y + height, p0.z};
        const Vector3 q1 = {p1.x, p1.y + height, p1.z};

        // Cara lateral: un quad partido en dos triángulos.
        triangle(p0, p1, q1, bottom, bottom, top);
        triangle(p0, q1, q0, bottom, top, top);

        // Tapa de arriba: abanico desde el centro.
        if (cap) triangle(q0, q1, {base.x, base.y + height, base.z}, top, top, top);
    }
}

void MeshBuilder::limb(Vector3 a, Vector3 b, float radiusA, float radiusB, int sides, Color colA, Color colB, bool cap)
{
    const Vector3 d = sub(b, a);
    const float len = std::sqrt(dot(d, d));
    if (len < 1.0e-5f) return;
    const Vector3 dir = {d.x / len, d.y / len, d.z / len};
    const Vector3 ref = (std::abs(dir.y) < 0.99f) ? Vector3{0.0f, 1.0f, 0.0f} : Vector3{1.0f, 0.0f, 0.0f};
    const Vector3 u = normalize(cross(dir, ref));
    const Vector3 v = cross(dir, u);

    beginShape({(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f});
    for (int k = 0; k < sides; ++k) {
        const float a0 = 2.0f * PI * static_cast<float>(k) / static_cast<float>(sides);
        const float a1 = 2.0f * PI * static_cast<float>(k + 1) / static_cast<float>(sides);
        const float c0 = std::cos(a0), s0 = std::sin(a0);
        const float c1 = std::cos(a1), s1 = std::sin(a1);
        const Vector3 n0 = {u.x * c0 + v.x * s0, u.y * c0 + v.y * s0, u.z * c0 + v.z * s0};
        const Vector3 n1 = {u.x * c1 + v.x * s1, u.y * c1 + v.y * s1, u.z * c1 + v.z * s1};
        const Vector3 p0 = {a.x + n0.x * radiusA, a.y + n0.y * radiusA, a.z + n0.z * radiusA};
        const Vector3 p1 = {a.x + n1.x * radiusA, a.y + n1.y * radiusA, a.z + n1.z * radiusA};
        const Vector3 q0 = {b.x + n0.x * radiusB, b.y + n0.y * radiusB, b.z + n0.z * radiusB};
        const Vector3 q1 = {b.x + n1.x * radiusB, b.y + n1.y * radiusB, b.z + n1.z * radiusB};

        triangle(p0, p1, q1, colA, colA, colB);
        triangle(p0, q1, q0, colA, colB, colB);
        if (cap) triangle(q0, q1, b, colB, colB, colB);
    }
}

void MeshBuilder::cone(Vector3 base, float radius, float height, int sides, Color baseColor, Color tipColor)
{
    beginShape({base.x, base.y + height * 0.3f, base.z});
    const Vector3 tip = {base.x, base.y + height, base.z};

    // La tapa de abajo, un poco más oscura.
    const Color under = {static_cast<unsigned char>(baseColor.r * 0.8f),
                         static_cast<unsigned char>(baseColor.g * 0.8f),
                         static_cast<unsigned char>(baseColor.b * 0.8f), 255};

    for (int k = 0; k < sides; ++k) {
        const float a0 = 2.0f * PI * static_cast<float>(k) / static_cast<float>(sides);
        const float a1 = 2.0f * PI * static_cast<float>(k + 1) / static_cast<float>(sides);
        const Vector3 p0 = {base.x + radius * std::cos(a0), base.y, base.z + radius * std::sin(a0)};
        const Vector3 p1 = {base.x + radius * std::cos(a1), base.y, base.z + radius * std::sin(a1)};
        triangle(p0, p1, tip, baseColor, baseColor, tipColor);
        triangle(p1, p0, base, under, under, under);
    }
}

void MeshBuilder::blob(Vector3 center, float radius, float squashY, float rough, uint32_t seed, Color color,
                       bool smooth)
{
    beginShape(center);

    // Octaedro: 6 vértices en los ejes y 8 caras.
    const Vector3 px{1, 0, 0}, nx{-1, 0, 0}, py{0, 1, 0}, ny{0, -1, 0}, pz{0, 0, 1}, nz{0, 0, -1};
    const Vector3 faces[8][3] = {
        {py, px, pz}, {py, pz, nx}, {py, nx, nz}, {py, nz, px},
        {ny, pz, px}, {ny, nx, pz}, {ny, nz, nx}, {ny, px, nz},
    };

    // Punto de la superficie para una dirección: radio deformado por el hash de la dirección.
    const auto surfacePoint = [&](Vector3 dir) {
        const Vector3 d = normalize(dir);
        const float r = radius * (1.0f + rough * (hashDir(d, seed) - 0.5f));
        return Vector3{center.x + d.x * r, center.y + d.y * r * squashY, center.z + d.z * r};
    };
    const auto mid = [](Vector3 a, Vector3 b) {
        return Vector3{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f};
    };

    // Subdivisión: cada cara se parte en 4 usando los puntos medios de sus lados.
    for (const auto& f : faces) {
        const Vector3 a = f[0], b = f[1], c = f[2];
        if (!smooth) {
            triangle(surfacePoint(a), surfacePoint(b), surfacePoint(c), color, color, color);
            continue;
        }
        const Vector3 ab = mid(a, b), bc = mid(b, c), ca = mid(c, a);
        const Vector3 tris[4][3] = {{a, ab, ca}, {ab, b, bc}, {ca, bc, c}, {ab, bc, ca}};
        for (const auto& t : tris)
            triangle(surfacePoint(t[0]), surfacePoint(t[1]), surfacePoint(t[2]), color, color, color);
    }
}

void MeshBuilder::disc(Vector3 center, float radius, int segments, float notch, Color color)
{
    beginShape(center);
    const bool wasFlat = flat_;
    flat_ = true;
    for (int k = 0; k < segments; ++k) {
        const float a0 = notch + (2.0f * PI - notch) * static_cast<float>(k) / static_cast<float>(segments);
        const float a1 = notch + (2.0f * PI - notch) * static_cast<float>(k + 1) / static_cast<float>(segments);
        const Vector3 p0 = {center.x + radius * std::cos(a0), center.y, center.z + radius * std::sin(a0)};
        const Vector3 p1 = {center.x + radius * std::cos(a1), center.y, center.z + radius * std::sin(a1)};
        triangle(center, p0, p1, color, color, color);
    }
    flat_ = wasFlat;
}

void MeshBuilder::quad(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color low, Color high)
{
    beginShape({(a.x + b.x) * 0.5f, a.y, (a.z + b.z) * 0.5f});
    triangle(a, b, c, low, low, high);
    triangle(a, c, d, low, high, high);
}

Mesh MeshBuilder::upload() const
{
    // Sin índices: cada 3 vértices son un triángulo. Así no hay límite de 65535 vértices.
    Mesh mesh = {};
    mesh.vertexCount = static_cast<int>(vertexCount());
    mesh.triangleCount = mesh.vertexCount / 3;
    mesh.vertices = static_cast<float*>(MemAlloc(static_cast<unsigned int>(pos_.size() * sizeof(float))));
    mesh.colors = static_cast<unsigned char*>(MemAlloc(static_cast<unsigned int>(col_.size())));
    std::memcpy(mesh.vertices, pos_.data(), pos_.size() * sizeof(float));
    std::memcpy(mesh.colors, col_.data(), col_.size());
    UploadMesh(&mesh, false);
    return mesh;
}

}  // namespace pw
}  // namespace su57
