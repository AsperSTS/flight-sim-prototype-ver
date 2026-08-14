#pragma once
// Camara y dibujo de la escena.
//
// DIFERENCIA DELIBERADA CON EL PYTHON. El original implementa a mano la
// proyeccion perspectiva, el recorte contra el plano cercano y el algoritmo
// del pintor, porque pygame no tiene 3D. raylib SI lo tiene, con z-buffer
// por hardware.
//
// Portar esa proyeccion linea a linea seria fiel al codigo pero infiel al
// proposito: daria un render mas lento, en la CPU, y con los artefactos de
// ordenacion que el z-buffer no tiene. El Volumen 11 de la documentacion
// explica esa proyeccion precisamente como "lo que hay que hacer cuando no
// tienes 3D".
//
// Lo que SI se conserva exactamente: la geometria, los colores, los cuatro
// modos de camara, el suavizado de la persecucion, el campo de vision y el
// comportamiento de la mirilla.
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

    Mode mode = CHASE;
    double fov = 65.0;                 // grados, ajustable con la rueda
    // Mirilla / vista libre controlada con el trackpad
    double look_yaw = 0.0, look_pitch = 0.0;
    double orbit_yaw = 150.0 * D2R, orbit_pitch = -18.0 * D2R;
    double orbit_dist = 58.0, chase_dist = 54.0;
    Vec3 eye_offset{5.35, 0.0, -0.72};   // ojo del piloto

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

    // Sacudida por factor de carga y por presion dinamica. No esta en el
    // Python: se anade porque en el original faltaba sensacion de G y de
    // velocidad, y la camara es donde el piloto la sentiria.
    void set_shake(double nz, double qbar) { shake_nz_ = nz; shake_q_ = qbar; }

    // Campo de vision dinamico. Al acelerar, el encuadre se abre unos grados
    // y todo lo periferico barre mas deprisa. Es el truco con el que un
    // videojuego transmite velocidad sin cambiarla: la sensacion de rapidez
    // viene del flujo optico en la periferia, no del numero del velocimetro.
    bool fov_effect = true;
    void set_speed(double tas) { tas_ = tas; }

private:
    Vec3 smooth_pos_{0.0};
    bool init_ = false;
    Vec3 flyby_{0.0};
    bool has_flyby_ = false;
    double shake_nz_ = 1.0, shake_q_ = 0.0, shake_t_ = 0.0;
    double tas_ = 0.0, fov_smooth_ = 0.0;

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
