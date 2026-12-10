#pragma once
// Camara y dibujo de la escena.
//
// La proyeccion la hace la GPU: el z-buffer de raylib sustituye al algoritmo
// del pintor. Se conservan la geometria, los colores, los cuatro modos de
// camara, el suavizado de la persecucion, el campo de vision y la mirilla.
//
// --------------------------------------------------------------------------
// CONVENIO DE COORDENADAS
// --------------------------------------------------------------------------
// La fisica trabaja en NED (x norte, y este, z ABAJO). raylib espera Y
// arriba. La correspondencia que preserva la orientacion (ambos sistemas
// dextrogiros) es:
//
//     raylib.x =  NED.x   (norte)
//     raylib.y = -NED.z   (arriba: la z de NED va hacia abajo)
//     raylib.z =  NED.y   (este)
//
// Comprobacion: en NED, N x E = D. Con este mapeo, x_r x y_r = z_r exige
// N x (-D) = E, y como N x D = -E, se cumple. Si en vez de esto se usara
// (E, -D, N) el sistema saldria levogiro y todos los giros irian al reves.

#include <raylib.h>

#include <string>
#include <vector>

#include "core/vecmath.hpp"
#include "view/geometry.hpp"

namespace su57 {

// NED -> raylib. Es la unica funcion que conoce el convenio; todo lo demas
// la usa y no se preocupa.
inline Vector3 to_rl(const Vec3& ned) {
    return Vector3{static_cast<float>(ned.x), static_cast<float>(-ned.z),
                   static_cast<float>(ned.y)};
}

// La inversa. El HUD la necesita: la camara guarda su posicion en ejes de
// raylib y la simbologia se construye en NED, apuntando a 12 km desde el ojo.
inline Vec3 from_rl(const Vector3& r) {
    return Vec3{static_cast<double>(r.x), static_cast<double>(r.z),
                static_cast<double>(-r.y)};
}

// --------------------------------------------------------------------------
class FlightCamera {
public:
    enum Mode { COCKPIT = 0, CHASE = 1, ORBIT = 2, FLYBY = 3 };
    static const char* NAMES[4];

    // Primera persona (cabina) por defecto; F1 alterna a persecucion/orbita.
    Mode mode = COCKPIT;
    double fov = 65.0;                 // grados, ajustable con la rueda
    // Mirilla / vista libre controlada con el trackpad
    double look_yaw = 0.0, look_pitch = 0.0;
    double orbit_yaw = 148.0 * D2R, orbit_pitch = 16.0 * D2R;
    // Distancias de 3.a persona: 30 % mas cerca que antes (32 / 24 m).
    double orbit_dist = 22.4, chase_dist = 16.8;
    // Ojo del piloto. Estaba en x = 5.38; se retrasa 0.30 m para que la cabina
    // se vea ~30 % mas lejos y quepa el tablero entero en pantalla.
    static constexpr double EYE_X_BASE = 5.08;
    Vec3 eye_offset{EYE_X_BASE, 0.0, -0.78};

    Camera3D cam{};

    // Plano lejano [m]. NO es un detalle: raylib recorta a 1000 m dentro de
    // BeginMode3D, y con ese valor un avion a 2500 m no ve el suelo, solo
    // cielo. Lo ajusta el simulador a la distancia de terreno vigente.
    double far_plane = 30000.0;
    // El plano cercano se pone lo mas lejos que se tolere: la precision del
    // z-buffer depende de la RAZON lejano/cercano, no de su diferencia, asi
    // que bajarlo a 0.01 m arruinaria la profundidad a 40 km. A 4 m no hay
    // nada que recortar (en cabina no se dibuja el propio avion).
    static constexpr double NEAR_PLANE = 4.0;

    FlightCamera();

    // Sustituyen a BeginMode3D/EndMode3D: ademas de la camara, reescriben la
    // matriz de proyeccion con los planos de recorte correctos.
    void begin_3d() const;
    void end_3d() const;

    void cycle() { mode = static_cast<Mode>((mode + 1) % 4); }
    void center_look() { look_yaw = look_pitch = 0.0; }
    void mouse_look(double dx, double dy);
    void zoom(double delta);
    void zoom_fov(double delta);
    void update(double dt, const Vec3& ac_pos, const Quat& ac_quat,
                const Vec3& vel_ned);

    // Sacudida por factor de carga, presion dinamica y buffet en perdida (alto alfa).
    void set_shake(double nz, double qbar, double alpha = 0.0) {
        shake_nz_ = nz;
        shake_q_ = qbar;
        shake_alpha_ = alpha;
    }

    // Campo de vision dinamico. Al acelerar, el encuadre se abre unos grados
    // y todo lo periferico barre mas deprisa. Es el truco con el que un
    // videojuego transmite velocidad sin cambiarla: la sensacion de rapidez
    // viene del flujo optico en la periferia, no del numero del velocimetro.
    bool fov_effect = true;
    void set_speed(double tas) { tas_ = tas; }
    // Golpe seco: impacto de bala, explosion cercana. Decae solo.
    void add_hit_shake(double a) { hit_shake_ = std::max(hit_shake_, a); }

private:
    Vec3 smooth_pos_{0.0};
    bool init_ = false;
    Vec3 flyby_{0.0};
    // Orientacion suavizada de la camara de persecucion (ver update()).
    Quat chase_q_{};
    bool chase_init_ = false;
    bool has_flyby_ = false;
    double shake_nz_ = 1.0, shake_q_ = 0.0, shake_alpha_ = 0.0, shake_t_ = 0.0;
    double tas_ = 0.0, fov_smooth_ = 0.0;
    double hit_shake_ = 0.0;

    void look_at(const Vec3& eye, const Vec3& target, const Vec3& up_hint);
};

// --------------------------------------------------------------------------
// Proyeccion mundo -> pantalla.
//
// raylib trae GetWorldToScreen, pero devuelve coordenadas TAMBIEN para los
// puntos que estan detras de la camara: al dividir por w, que ahi es
// negativo, el punto reaparece reflejado al otro lado de la pantalla. Quien
// se fie de eso dibuja el horizonte invertido en cuanto mira al cenit, o el
// sol de medianoche a plena luz. El producto escalar con la direccion de
// vista es la comprobacion que falta.
struct ScreenPoint { float x, y; bool visible; };
ScreenPoint project_ned(const Vec3& p_ned, const Camera3D& c);

// --------------------------------------------------------------------------
// Dibuja una malla alambrica en el mundo. Cada grupo con su color.
void draw_wire_mesh(const WireMesh& mesh, const Vec3& pos_ned,
                    const Quat& quat, double tint = 1.0);

// Flecha 3D con barbas, para los vectores de fuerza.
void draw_arrow(const Vec3& a, const Vec3& b, Color col);

}  // namespace su57
