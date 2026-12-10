#include "view/sky.hpp"

#include <raymath.h>
#include <rlgl.h>

#include <cmath>

#include "view/pw/pw_assets.hpp"
#include "view/theme.hpp"

namespace su57 {
namespace {

constexpr double R_SKY = 1.0e6;   // "infinito" a efectos de proyeccion

// Ruido determinista a partir de un entero. Las estrellas no se guardan en
// ninguna lista: se recalculan cada cuadro a partir de su indice, asi que
// siempre son las mismas y no ocupan memoria. Es la misma idea que el
// bosque procedural.
double hash1(long i, long salt) {
    long h = (i * 73856093L) ^ (salt * 83492791L);
    h = (h ^ (h >> 13)) * 1274126177L;
    return static_cast<double>((h ^ (h >> 16)) & 0xFFFFFF) / 16777216.0;
}

// Direccion de la estrella `i`, repartida uniformemente sobre la esfera.
//
// El reparto uniforme necesita distribuir el COSENO de la colatitud, no el
// angulo: si se sortea el angulo, las estrellas se apinan en los polos, que
// es el error clasico al sembrar puntos en una esfera.
Vec3 star_dir(long i) {
    const double u = hash1(i, 1) * 2.0 - 1.0;         // cos(colatitud)
    const double phi = hash1(i, 2) * 2.0 * M_PI;
    const double s = std::sqrt(std::max(0.0, 1.0 - u * u));
    // NED: z hacia abajo, asi que una estrella alta tiene z negativa
    return Vec3{s * std::cos(phi), s * std::sin(phi), -u};
}

void disc_glow(float x, float y, float r, Color c, int layers = 7) {
    // El halo no es un efecto gratuito: la atmosfera dispersa la luz del sol
    // en un angulo de varios grados alrededor del disco, y por eso el sol
    // real deslumbra en vez de recortarse como una moneda.
    for (int i = layers; i >= 1; --i) {
        const float rr = r * (1.0f + 2.6f * i / layers);
        const unsigned char a =
            static_cast<unsigned char>(46.0 * std::pow(1.0 - i / (layers + 1.0), 2.2));
        if (a == 0) continue;
        DrawCircleV(Vector2{x, y}, rr, Color{c.r, c.g, c.b, a});
    }
    DrawCircleV(Vector2{x, y}, r, c);
}

}  // namespace

// --------------------------------------------------------------------------
// Cupula celeste 3D con dispersion Rayleigh + Mie + cirros altos.
namespace {
struct SkyDomeGPU {
    bool init = false;
    Model sphere{};
    Shader shader{};
    int loc_sun_dir = -1, loc_sun_col = -1;
    int loc_zenith = -1, loc_horizon = -1;
    int loc_day = -1, loc_overcast = -1, loc_time = -1;
};
SkyDomeGPU g_sky{};
}  // namespace

void unload_sky_dome() {
    if (!g_sky.init) return;
    if (g_sky.sphere.meshCount > 0) UnloadModel(g_sky.sphere);
    if (g_sky.shader.id != 0 && g_sky.shader.id != rlGetShaderIdDefault())
        UnloadShader(g_sky.shader);
    g_sky = SkyDomeGPU{};
}

void draw_sky_dome(const TimeOfDay& tod, const FlightCamera& cam,
                   double altitude, double overcast, double time) {
    if (!g_sky.init) {
        g_sky.shader = pw::assets::loadShader("sky");
        g_sky.loc_sun_dir  = GetShaderLocation(g_sky.shader, "sunDir");
        g_sky.loc_sun_col  = GetShaderLocation(g_sky.shader, "sunColor");
        g_sky.loc_zenith   = GetShaderLocation(g_sky.shader, "zenithColor");
        g_sky.loc_horizon  = GetShaderLocation(g_sky.shader, "horizonColor");
        g_sky.loc_day      = GetShaderLocation(g_sky.shader, "daylight");
        g_sky.loc_overcast = GetShaderLocation(g_sky.shader, "overcast");
        g_sky.loc_time     = GetShaderLocation(g_sky.shader, "time");
        g_sky.sphere = LoadModelFromMesh(GenMeshSphere(1.0f, 20, 24));
        g_sky.sphere.materials[0].shader = g_sky.shader;
        g_sky.init = true;
    }

    const auto col = sky_column(tod, altitude);
    const SkyColor zen = col.front();
    const SkyColor hor = col.back();
    const SkyColor sun = sun_disc_color(tod);

    Vector3 sdir = to_rl(tod.sun_dir());
    if (Vector3Length(sdir) > 1e-4f) sdir = Vector3Normalize(sdir);
    else sdir = Vector3{0.4f, 0.8f, 0.4f};

    const float sd[3] = {sdir.x, sdir.y, sdir.z};
    const float sc[3] = {static_cast<float>(sun.r / 255.0),
                         static_cast<float>(sun.g / 255.0),
                         static_cast<float>(sun.b / 255.0)};
    const float zc[3] = {static_cast<float>(zen.r / 255.0),
                         static_cast<float>(zen.g / 255.0),
                         static_cast<float>(zen.b / 255.0)};
    const float hc[3] = {static_cast<float>(hor.r / 255.0),
                         static_cast<float>(hor.g / 255.0),
                         static_cast<float>(hor.b / 255.0)};
    const float dl = static_cast<float>(clampd(tod.daylight(), 0.0, 1.0));
    const float ov = static_cast<float>(clampd(overcast, 0.0, 1.0));
    const float tm = static_cast<float>(time);

    SetShaderValue(g_sky.shader, g_sky.loc_sun_dir, sd, SHADER_UNIFORM_VEC3);
    SetShaderValue(g_sky.shader, g_sky.loc_sun_col, sc, SHADER_UNIFORM_VEC3);
    SetShaderValue(g_sky.shader, g_sky.loc_zenith, zc, SHADER_UNIFORM_VEC3);
    SetShaderValue(g_sky.shader, g_sky.loc_horizon, hc, SHADER_UNIFORM_VEC3);
    SetShaderValue(g_sky.shader, g_sky.loc_day, &dl, SHADER_UNIFORM_FLOAT);
    SetShaderValue(g_sky.shader, g_sky.loc_overcast, &ov, SHADER_UNIFORM_FLOAT);
    SetShaderValue(g_sky.shader, g_sky.loc_time, &tm, SHADER_UNIFORM_FLOAT);

    cam.begin_3d();
    rlDisableDepthTest();
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    const Matrix xf = MatrixMultiply(
        MatrixScale(500.0f, 500.0f, 500.0f),
        MatrixTranslate(cam.cam.position.x, cam.cam.position.y, cam.cam.position.z));
    DrawMesh(g_sky.sphere.meshes[0], g_sky.sphere.materials[0], xf);
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
    rlEnableDepthTest();
    cam.end_3d();
}

void draw_celestial(const TimeOfDay& tod, const Camera3D& cam,
                    double altitude, Rectangle view) {
    BeginScissorMode(static_cast<int>(view.x), static_cast<int>(view.y),
                     static_cast<int>(view.width),
                     static_cast<int>(view.height));

    // --- Estrellas --------------------------------------------------------
    // Compiten con la luz dispersada por el cielo: se ven de noche, y de dia
    // solo si se sube lo bastante como para dejar la atmosfera debajo.
    const double vis = star_visibility(tod, altitude);
    if (vis > 0.01) {
        for (long i = 0; i < 1400; ++i) {
            const Vec3 d = star_dir(i);
            if (d.z > 0.0) continue;              // por debajo del horizonte
            const ScreenPoint p = project_ned(d * R_SKY, cam);
            if (!p.visible) continue;
            if (!CheckCollisionPointRec(Vector2{p.x, p.y}, view)) continue;
            // Magnitud: pocas brillantes y muchas debiles, como el cielo real
            const double mag = std::pow(hash1(i, 3), 2.4);
            // Se apagan cerca del horizonte, donde hay mas aire que atravesar
            const double horiz = clampd(-d.z / 0.28, 0.0, 1.0);
            const double b = vis * (0.30 + 0.70 * mag) * horiz;
            if (b < 0.03) continue;
            const unsigned char a = static_cast<unsigned char>(255.0 * b);
            const float r = (mag > 0.72) ? 1.6f : 1.0f;
            DrawCircleV(Vector2{p.x, p.y}, r, Color{214, 226, 255, a});
        }
    }

    // --- Luna -------------------------------------------------------------
    if (tod.moon_elevation() > -0.06) {
        const ScreenPoint p = project_ned(tod.moon_dir() * R_SKY, cam);
        if (p.visible && CheckCollisionPointRec(Vector2{p.x, p.y}, view)) {
            // Se atenua de dia: sigue ahi, pero el cielo brilla mas que ella
            const double vis_m = clampd(1.0 - tod.daylight() * 0.72, 0.2, 1.0);
            const unsigned char a = static_cast<unsigned char>(255.0 * vis_m);
            const float r = 24.0f;
            // Halo amplio: la luna ilumina el cielo a su alrededor.
            disc_glow(p.x, p.y, r * 3.2f, Color{120, 140, 190, static_cast<unsigned char>(a / 6)}, 6);
            disc_glow(p.x, p.y, r, Color{236, 238, 228, a}, 4);
            // La fase se dibuja tapando con el color del cielo un circulo
            // desplazado: es exactamente lo que hace la sombra de la Tierra
            // sobre el disco, y sale con una sola primitiva.
            const double ph = tod.moon_phase();          // 0 nueva, 1 llena
            const float off = static_cast<float>((1.0 - ph) * 2.0 * r);
            if (off > 0.6f) {
                const auto col = sky_column(tod, altitude);
                const SkyColor s = col[36];
                DrawCircleV(Vector2{p.x - off, p.y}, r * 1.02f,
                            Color{static_cast<unsigned char>(clampd(s.r, 0, 255)),
                                  static_cast<unsigned char>(clampd(s.g, 0, 255)),
                                  static_cast<unsigned char>(clampd(s.b, 0, 255)),
                                  a});
            }
        }
    }

    // --- Sol --------------------------------------------------------------
    if (tod.elevation() > -0.10) {
        const ScreenPoint p = project_ned(tod.sun_dir() * R_SKY, cam);
        if (p.visible && CheckCollisionPointRec(Vector2{p.x, p.y}, view)) {
            const SkyColor s = sun_disc_color(tod);
            const Color c{static_cast<unsigned char>(clampd(s.r, 0, 255)),
                          static_cast<unsigned char>(clampd(s.g, 0, 255)),
                          static_cast<unsigned char>(clampd(s.b, 0, 255)), 255};
            // Bajo en el horizonte se ve mas grande y mas rojo: la misma masa
            // de aire que enrojece el disco lo difumina y lo agranda.
            const double low = clampd(1.0 - tod.elevation() / (12.0 * D2R),
                                      0.0, 1.0);
            disc_glow(p.x, p.y, 20.0f + 9.0f * static_cast<float>(low), c, 8);
        }
    }

    EndScissorMode();
}

}  // namespace su57
