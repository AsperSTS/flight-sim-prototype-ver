#include "view/renderer.hpp"

#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>

namespace su57 {

// --------------------------------------------------------------------------
// raylib construye la proyeccion dentro de BeginMode3D con dos constantes de
// compilacion, RL_CULL_DISTANCE_NEAR = 0.01 y RL_CULL_DISTANCE_FAR = 1000.
// Estan pensadas para una escena de interior. En un simulador de vuelo, un
// plano lejano de 1 km significa que a 2 500 m de altura el suelo entero
// queda fuera del tronco de vision y la pantalla se ve toda de color cielo.
//
// No se pueden cambiar recompilando raylib con otro define porque la
// biblioteca ya viene armada; lo que si se puede es sobrescribir la matriz
// justo despues, que es lo que hace begin_3d. rlSetMatrixProjection escribe
// en el mismo estado que luego lee el lote de dibujo, y BeginMode3D deja la
// matriz activa en MODELVIEW, asi que esto no interfiere con nada mas.
void FlightCamera::begin_3d() const {
    BeginMode3D(cam);
    const double aspect = static_cast<double>(GetScreenWidth())
                          / std::max(GetScreenHeight(), 1);
    rlSetMatrixProjection(MatrixPerspective(cam.fovy * DEG2RAD, aspect,
                                            NEAR_PLANE, far_plane));
    (void)0;
}

void FlightCamera::end_3d() const { EndMode3D(); }

const char* FlightCamera::NAMES[4] = {"CABINA", "PERSECUCION", "ORBITA",
                                      "PASADA"};

FlightCamera::FlightCamera() {
    cam.position = Vector3{0.0f, 0.0f, 0.0f};
    cam.target = Vector3{1.0f, 0.0f, 0.0f};
    cam.up = Vector3{0.0f, 1.0f, 0.0f};
    cam.fovy = 65.0f;
    cam.projection = CAMERA_PERSPECTIVE;
}

void FlightCamera::mouse_look(double dx, double dy) {
    const double s = 0.0032;
    look_yaw = clampd(look_yaw + dx * s, -2.7, 2.7);
    look_pitch = clampd(look_pitch + dy * s, -1.35, 1.45);
    orbit_yaw += dx * s;
    orbit_pitch = clampd(orbit_pitch + dy * s, -1.45, 1.45);
}

void FlightCamera::zoom(double delta) {
    orbit_dist = clampd(orbit_dist * (1.0 - delta * 0.12), 12.0, 400.0);
    chase_dist = clampd(chase_dist * (1.0 - delta * 0.12), 12.0, 250.0);
}

void FlightCamera::zoom_fov(double delta) {
    fov = clampd(fov + delta * 4.0, 20.0, 110.0);
}

void FlightCamera::look_at(const Vec3& eye, const Vec3& target,
                           const Vec3& up_hint) {
    cam.position = to_rl(eye);
    cam.target = to_rl(target);
    // `up_hint` es una DIRECCION, no un punto: no lleva traslacion. Como
    // to_rl solo permuta ejes, sirve tal cual.
    cam.up = to_rl(up_hint);
}

void FlightCamera::update(double dt, const Vec3& ac_pos, const Quat& ac_quat,
                          const Vec3& vel_ned) {
    const Mat3 C = quat_to_dcm(ac_quat);      // NED -> cuerpo
    if (mode != CHASE) chase_init_ = false;
    if (!init_) { smooth_pos_ = ac_pos; init_ = true; }

    // El campo de vision se abre con la velocidad para transmitir sensacion
    // visceral de aceleracion y Mach 1-2.
    const double target = fov_effect
        ? clampd((tas_ - 140.0) / 360.0, 0.0, 1.0) * 18.0 : 0.0;
    fov_smooth_ += (target - fov_smooth_) * (1.0 - std::exp(-dt * 2.2));
    cam.fovy = static_cast<float>(fov + fov_smooth_);

    // --- Sacudida ---------------------------------------------------------
    // En cabina 3D NUNCA desplazamos el ojo bruscamente (ni siquiera a Mach 1):
    // solo una micro-vibracion angular imperceptible (<= 0.001 rad) bajo G altos.
    shake_t_ += dt;
    const double g_ex = std::max(std::fabs(shake_nz_) - 2.8, 0.0) * 0.012;
    const double q_ex = std::max(shake_q_ - 45000.0, 0.0) / 90000.0 * 0.012;
    // Buffet aerodinamico en perdida / alto angulo de ataque (> 18 grados)
    const double a_deg = std::fabs(shake_alpha_) * R2D;
    const double stall_ex = clampd((a_deg - 18.0) / 20.0, 0.0, 1.0)
                          * clampd(shake_q_ / 6000.0, 0.0, 1.0) * 0.085;
    hit_shake_ *= std::exp(-dt * 4.2);
    const double ext_amp = std::min(g_ex + q_ex + stall_ex + hit_shake_ * 0.26, 0.56);
    const Vec3 jitter{ext_amp * std::sin(shake_t_ * 39.3),
                      ext_amp * std::sin(shake_t_ * 33.7 + 1.7),
                      ext_amp * std::sin(shake_t_ * 44.1 + 0.4)};

    if (mode == COCKPIT) {
        const Vec3 eye = ac_pos + dcm_mul_T(C, eye_offset);
        // Micro-vibracion angular suave bajo carga G fuerte o buffet en perdida
        const double ang_vib = std::min(g_ex * 0.06 + stall_ex * 0.04, 0.0045) + hit_shake_ * 0.018;
        const double vp = ang_vib * std::sin(shake_t_ * 31.0);
        const double vy = ang_vib * std::cos(shake_t_ * 27.0);
        const Mat3 L = quat_to_dcm(quat_from_euler(0.0, look_pitch + vp, look_yaw + vy));
        const Vec3 fwd_b = dcm_mul_T(L, Vec3{1.0, 0.0, 0.0});
        const Vec3 up_b = dcm_mul_T(L, Vec3{0.0, 0.0, -1.0});
        look_at(eye, eye + dcm_mul_T(C, fwd_b) * 100.0, dcm_mul_T(C, up_b));

    } else if (mode == CHASE) {
        // La camara cuelga de un marco que sigue la ORIENTACION del avion con
        // un retardo corto, no de una posicion suavizada en el mundo. Suavizar
        // la posicion hacia atras dejaba al caza girado y ladeado respecto al
        // encuadre en cada viraje ("vuela chueco"): la camara se quedaba
        // atras y miraba de refilon. Con el marco corporal el jet siempre
        // aparece centrado y alineado; el retardo angular solo da inercia.
        if (!chase_init_) { chase_q_ = ac_quat; chase_init_ = true; }
        {
            const double k = 1.0 - std::exp(-dt * 16.0);
            Quat t = ac_quat;
            const double d = chase_q_.w * t.w + chase_q_.x * t.x
                           + chase_q_.y * t.y + chase_q_.z * t.z;
            if (d < 0.0) t = Quat{-t.w, -t.x, -t.y, -t.z};
            chase_q_ = quat_normalize(Quat{
                chase_q_.w + (t.w - chase_q_.w) * k,
                chase_q_.x + (t.x - chase_q_.x) * k,
                chase_q_.y + (t.y - chase_q_.y) * k,
                chase_q_.z + (t.z - chase_q_.z) * k});
        }
        const Mat3 Cc = quat_to_dcm(chase_q_);
        const double speed_pull = clampd((tas_ - 180.0) / 340.0, 0.0, 1.0) * 3.5;
        const double d = chase_dist + speed_pull;
        const Vec3 pos = ac_pos + dcm_mul_T(Cc, Vec3{-d, 0.0, -d * 0.21});
        const Vec3 aim = ac_pos + dcm_mul_T(Cc, Vec3{4.5, 0.0, -1.4});
        look_at(pos + jitter, aim, dcm_mul_T(Cc, Vec3{0.0, 0.0, -1.0}));

    } else if (mode == ORBIT) {
        const double cy = std::cos(orbit_yaw), sy = std::sin(orbit_yaw);
        const double cp = std::cos(orbit_pitch), sp = std::sin(orbit_pitch);
        look_at(ac_pos - Vec3{cy * cp, sy * cp, sp} * orbit_dist, ac_pos,
                Vec3{0.0, 0.0, -1.0});

    } else {  // FLYBY: camara fija que el avion sobrevuela
        if (!has_flyby_ || glm::length(ac_pos - flyby_) > 1400.0) {
            const double n = std::max(glm::length(vel_ned), 1.0);
            flyby_ = ac_pos + (vel_ned / n) * 700.0 + Vec3{0.0, 220.0, 40.0};
            has_flyby_ = true;
        }
        look_at(flyby_, ac_pos, Vec3{0.0, 0.0, -1.0});
    }
}

// --------------------------------------------------------------------------
ScreenPoint project_ned(const Vec3& p_ned, const Camera3D& c) {
    const Vector3 p = to_rl(p_ned);
    const Vector3 f{c.target.x - c.position.x, c.target.y - c.position.y,
                    c.target.z - c.position.z};
    const Vector3 d{p.x - c.position.x, p.y - c.position.y,
                    p.z - c.position.z};
    if (f.x * d.x + f.y * d.y + f.z * d.z <= 0.0f)
        return ScreenPoint{0.0f, 0.0f, false};
    // Solo x e y interesan, y esas no dependen de los planos de recorte: la
    // matriz de perspectiva escala x/y con el campo de vision y divide por la
    // profundidad. Por eso vale el GetWorldToScreen de raylib aunque su
    // proyeccion interna use otros planos que los nuestros.
    const Vector2 s = GetWorldToScreen(p, c);
    return ScreenPoint{s.x, s.y, true};
}

// --------------------------------------------------------------------------
void draw_wire_mesh(const WireMesh& mesh, const Vec3& pos_ned,
                    const Quat& quat, double tint) {
    const Mat3 C = quat_to_dcm(quat);
    // Los vertices se transforman UNA vez y se reutilizan: cada uno aparece
    // en dos o mas aristas.
    static std::vector<Vector3> world;
    world.clear();
    world.reserve(mesh.vertices.size());
    for (const Vec3& v : mesh.vertices)
        world.push_back(to_rl(pos_ned + dcm_mul_T(C, v)));

    for (const auto& kv : mesh.groups) {
        const Color col = theme::scale(part_color(kv.first), tint);
        for (const Edge& e : kv.second)
            DrawLine3D(world[e.a], world[e.b], col);
    }
}

void draw_arrow(const Vec3& a, const Vec3& b, Color col) {
    DrawLine3D(to_rl(a), to_rl(b), col);
    Vec3 d = b - a;
    const double n = glm::length(d);
    if (n < 1e-3) return;
    d /= n;
    // Dos barbas perpendiculares para que se vea el sentido
    const Vec3 ref = (std::fabs(d.z) < 0.9) ? Vec3{0.0, 0.0, 1.0}
                                            : Vec3{1.0, 0.0, 0.0};
    Vec3 p1 = glm::cross(d, ref);
    p1 /= std::max(glm::length(p1), 1e-6);
    const Vec3 p2 = glm::cross(d, p1);
    const double hl = std::min(n * 0.16, 4.5);
    const Vec3 barbs[4] = {p1, -p1, p2, -p2};
    for (const Vec3& p : barbs)
        DrawLine3D(to_rl(b), to_rl(b - d * hl + p * hl * 0.45), col);
}

}  // namespace su57
