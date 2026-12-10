#include "view/terrain_mesh.hpp"

#include <algorithm>
#include <cmath>
#include <memory>

#include "view/renderer.hpp"
#include "view/pw/pw_view.hpp"

namespace su57 {

// El quadtree copiado genera su nodo raiz en el constructor, y eso muestrea el
// mundo: si se construyera junto con el simulador, la pantalla de carga
// dejaria de avanzar porque la generacion entera ocurriria de golpe. Por eso
// se crea bajo demanda, ya con el relieve listo.
TerrainMesh::TerrainMesh(Terrain& terrain)
    : terrain_(terrain), world_(terrain) {}

void TerrainMesh::ensure_gpu() {
    if (quad_) return;
    props_ = std::make_unique<pw::PropLibrary>();
    quad_ = std::make_unique<pw::Terrain>(world_, *props_);
}

TerrainMesh::~TerrainMesh() = default;

int TerrainMesh::triangle_count() const {
    return quad_ ? quad_->drawnTriangles() : 0;
}

// --------------------------------------------------------------------------
Vector3 TerrainMesh::light_color(const TimeOfDay& tod) {
    const double day = clampd(tod.daylight(), 0.0, 1.0);
    const SkyColor sun = sun_disc_color(tod);
    // De noche no es negro: queda la luz del cielo. El azul del canal bajo es
    // lo que hace que un paisaje nocturno se lea como noche y no como apagon.
    // La luna alta sube el suelo nocturno a un azul plateado legible.
    const double moon = clampd(std::sin(std::max(tod.moon_elevation(), 0.0)), 0.0, 1.0);
    const double nr = 0.16 + 0.14 * moon, ng = 0.21 + 0.18 * moon, nb = 0.38 + 0.26 * moon;
    const double r = (nr + (1.0 - nr) * day) * (0.55 + 0.45 * sun.r / 255.0 * day + 0.45 * (1.0 - day));
    const double g = (ng + (1.0 - ng) * day) * (0.55 + 0.45 * sun.g / 255.0 * day + 0.45 * (1.0 - day));
    const double b = (nb + (1.0 - nb) * day) * (0.55 + 0.45 * sun.b / 255.0 * day + 0.45 * (1.0 - day));
    return Vector3{static_cast<float>(clampd(r, 0.0, 1.4)),
                   static_cast<float>(clampd(g, 0.0, 1.4)),
                   static_cast<float>(clampd(b, 0.0, 1.4))};
}

// --------------------------------------------------------------------------
void TerrainMesh::prepare(const Vec3& ac_pos, const TimeOfDay& tod) {
    ensure_gpu();

    pw::ViewSettings vs;
    vs.distance = static_cast<float>(view_distance());
    vs.propsScale = forest ? 1.0f : 0.45f;
    vs.minNode = static_cast<float>(cell_base * 20.0);
    quad_->applySettings(vs);
    world_.setSun(to_rl(tod.sun_dir()));
    quad_->preload(to_rl(ac_pos));
}

void TerrainMesh::draw(const Vec3& ac_pos, const TimeOfDay& tod, const Camera3D* cam) {
    ensure_gpu();

    const double alt = std::max(-ac_pos.z, 0.0);
    const SkyColor hz = sky_column(tod, alt).back();
    const Vector3 fog{static_cast<float>(hz.r / 255.0),
                      static_cast<float>(hz.g / 255.0),
                      static_cast<float>(hz.b / 255.0)};

    pw::ViewSettings vs;
    vs.distance = static_cast<float>(view_distance());
    // Sin arboles se rebaja el detalle de props sin apagarlos del todo: a
    // 200 km/h un suelo pelado no da sensacion de velocidad.
    vs.propsScale = forest ? 1.0f : 0.45f;
    vs.haze = haze;

    quad_->setFogColor(fog);
    // Sin sombreado, el terreno se dibuja con luz plana: sirve para ver la
    // geometria sin que el relieve la esconda. Con nubes, la luz directa se
    // apaga: un dia cubierto no es "mas oscuro" sin mas, es un dia sin
    // contraste, pero el suelo deja de estar a pleno sol.
    Vector3 lc = shading ? light_color(tod) : Vector3{0.72f, 0.72f, 0.72f};
    const double ov = clampd(overcast, 0.0, 1.0);
    lc.x *= static_cast<float>(1.0 - 0.45 * ov);
    lc.y *= static_cast<float>(1.0 - 0.45 * ov);
    lc.z *= static_cast<float>(1.0 - 0.40 * ov);
    quad_->setLightColor(lc);
    quad_->setAmbientOcclusion(ambient_occlusion ? 1.0f : 0.0f);
    if (cam) {
        const float aspect = static_cast<float>(GetScreenWidth()) /
                             std::max(GetScreenHeight(), 1);
        quad_->setFrustum(*cam, aspect);
    }
    {
        Vector3 sdir = to_rl(tod.sun_dir());
        const float sl = std::sqrt(sdir.x * sdir.x + sdir.y * sdir.y + sdir.z * sdir.z);
        if (sl > 1e-4f) { sdir.x /= sl; sdir.y /= sl; sdir.z /= sl; }
        else sdir = Vector3{0.4f, 0.8f, 0.4f};
        const SkyColor sc = sun_disc_color(tod);
        const float ov_sun = static_cast<float>(1.0 - 0.65 * ov);
        quad_->setSun(sdir, Vector3{
            static_cast<float>(sc.r / 255.0) * ov_sun,
            static_cast<float>(sc.g / 255.0) * ov_sun,
            static_cast<float>(sc.b / 255.0) * ov_sun,
        });
    }
    vs.minNode = static_cast<float>(cell_base * 20.0);
    quad_->applySettings(vs);

    // El sol que ilumina los vertices es el del momento; las sombras largas
    // vienen horneadas del generador y no cambian con la hora. Es un
    // compromiso deliberado: rehornear 4 millones de celdas cada vez que se
    // mueve el reloj costaria segundos.
    world_.setSun(to_rl(tod.sun_dir()));

    const Vector3 eye = to_rl(ac_pos);
    quad_->update(eye);
    quad_->drawOpaque(eye, static_cast<float>(GetTime()));
}

void TerrainMesh::draw_water(const Vec3& ac_pos, const TimeOfDay& tod) {
    if (!quad_) return;
    const Vector3 eye = to_rl(ac_pos);
    (void)tod;
    quad_->drawWater(eye, static_cast<float>(GetTime()));
}

}  // namespace su57
