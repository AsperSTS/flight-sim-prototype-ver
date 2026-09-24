#pragma once
// Cuaterniones y matrices de rotacion.
//
// Traduccion de notocar/pygame/src/core/vecmath.py. Se usa GLM para los tipos, pero
// las FORMULAS se escriben a mano en vez de delegarlas en GLM, por una razon
// concreta: GLM ordena el cuaternion como (x,y,z,w) mientras que el codigo
// Python usa (w,x,y,z). La conversion silenciosa entre ambos convenios es una
// fuente clasica de rotaciones invertidas. Manteniendo el orden del original,
// los dos codigos se comparan linea a linea.

#include <cmath>
#include <glm/glm.hpp>

#include "constants.hpp"

namespace su57 {

using Vec3 = glm::dvec3;
using Mat3 = glm::dmat3;

// Cuaternion en el MISMO orden que el Python: (w, x, y, z)
struct Quat {
    double w = 1.0, x = 0.0, y = 0.0, z = 0.0;
};

inline double clampd(double v, double lo, double hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

// Avanza `cur` hacia `target` como mucho `rate`. Modelo de actuador con
// velocidad limitada: la superficie no salta, recorre.
inline double move_toward(double cur, double target, double rate) {
    const double d = target - cur;
    if (std::fabs(d) <= rate) return target;
    return cur + (d > 0.0 ? rate : -rate);
}

inline Quat quat_normalize(const Quat& q) {
    const double n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (n < 1e-12) return Quat{1.0, 0.0, 0.0, 0.0};
    return Quat{q.w / n, q.x / n, q.y / n, q.z / n};
}

// dq/dt = 1/2 * q (x) (0, omega). Doce multiplicaciones, ninguna funcion
// trascendente y ninguna singularidad: por eso se integra el cuaternion y no
// los angulos de Euler (docs/vol-00-matematicas.md § 8).
inline Quat quat_derivative(const Quat& q, const Vec3& om) {
    const double p = om.x, qq = om.y, r = om.z;
    return Quat{
        0.5 * (-q.x * p  - q.y * qq - q.z * r),
        0.5 * ( q.w * p  + q.y * r  - q.z * qq),
        0.5 * ( q.w * qq + q.z * p  - q.x * r),
        0.5 * ( q.w * r  + q.x * qq - q.y * p)
    };
}

// Matriz de cosenos directores: transforma de NED a ejes cuerpo.
// La fila i es el eje i del cuerpo expresado en coordenadas NED.
inline Mat3 quat_to_dcm(const Quat& q) {
    const double w = q.w, x = q.x, y = q.y, z = q.z;
    Mat3 C;
    // glm::dmat3 se indexa [columna][fila]; se rellena por filas a mano para
    // que la disposicion coincida exactamente con la matriz del Python.
    C[0][0] = 1.0 - 2.0 * (y * y + z * z);
    C[1][0] = 2.0 * (x * y + w * z);
    C[2][0] = 2.0 * (x * z - w * y);
    C[0][1] = 2.0 * (x * y - w * z);
    C[1][1] = 1.0 - 2.0 * (x * x + z * z);
    C[2][1] = 2.0 * (y * z + w * x);
    C[0][2] = 2.0 * (x * z + w * y);
    C[1][2] = 2.0 * (y * z - w * x);
    C[2][2] = 1.0 - 2.0 * (x * x + y * y);
    return C;
}

// Angulos de Euler (alabeo, cabeceo, guinada) para MOSTRAR, nunca para
// integrar. El asin se acota porque el error de redondeo puede sacar el
// argumento de [-1,1] y devolver NaN justo en vuelo vertical.
inline void euler_from_quat(const Quat& q, double& roll, double& pitch,
                            double& yaw) {
    const double w = q.w, x = q.x, y = q.y, z = q.z;
    roll  = std::atan2(2.0 * (w * x + y * z), 1.0 - 2.0 * (x * x + y * y));
    pitch = std::asin(clampd(2.0 * (w * y - z * x), -1.0, 1.0));
    yaw   = std::atan2(2.0 * (w * z + x * y), 1.0 - 2.0 * (y * y + z * z));
}

inline Quat quat_from_euler(double roll, double pitch, double yaw) {
    const double cr = std::cos(roll * 0.5),  sr = std::sin(roll * 0.5);
    const double cp = std::cos(pitch * 0.5), sp = std::sin(pitch * 0.5);
    const double cy = std::cos(yaw * 0.5),   sy = std::sin(yaw * 0.5);
    return Quat{
        cr * cp * cy + sr * sp * sy,
        sr * cp * cy - cr * sp * sy,
        cr * sp * cy + sr * cp * sy,
        cr * cp * sy - sr * sp * cy
    };
}

// C * v : NED -> cuerpo, con C dada por filas (ver quat_to_dcm)
inline Vec3 dcm_mul(const Mat3& C, const Vec3& v) {
    return Vec3{
        C[0][0] * v.x + C[1][0] * v.y + C[2][0] * v.z,
        C[0][1] * v.x + C[1][1] * v.y + C[2][1] * v.z,
        C[0][2] * v.x + C[1][2] * v.y + C[2][2] * v.z
    };
}

// C^T * v : cuerpo -> NED. La transpuesta es la inversa porque C es
// ortogonal, y transponer no cuesta nada.
inline Vec3 dcm_mul_T(const Mat3& C, const Vec3& v) {
    return Vec3{
        C[0][0] * v.x + C[0][1] * v.y + C[0][2] * v.z,
        C[1][0] * v.x + C[1][1] * v.y + C[1][2] * v.z,
        C[2][0] * v.x + C[2][1] * v.y + C[2][2] * v.z
    };
}

}  // namespace su57
