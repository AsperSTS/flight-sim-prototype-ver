"""
Matematica de actitud: cuaterniones y matrices de rotacion.

Se usan cuaterniones en vez de angulos de Euler porque los angulos de Euler
sufren 'gimbal lock' a 90 grados de cabeceo: si el Su-57 hace un ascenso
vertical puro (cosa que hace, tiene relacion empuje/peso > 1), las ecuaciones
de Euler se dividen por cos(theta) = 0 y el simulador explota.
Con cuaterniones no hay singularidad: el avion puede hacer cualquier actitud.

Convencion de ejes usada en todo el simulador:
  NED  (mundo):  x = Norte, y = Este, z = Abajo
  Body (avion):  x = morro, y = ala derecha, z = hacia el suelo (panza)
El cuaternion q rota vectores de NED -> Body.
"""

import math
import numpy as np


def quat_identity() -> np.ndarray:
    return np.array([1.0, 0.0, 0.0, 0.0])


def quat_mul(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """Producto de Hamilton (a o b): componer dos rotaciones."""
    w1, x1, y1, z1 = a
    w2, x2, y2, z2 = b
    return np.array([
        w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2,
        w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2,
        w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2,
        w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2,
    ])


def quat_normalize(q: np.ndarray) -> np.ndarray:
    n = math.sqrt(float(q @ q))
    if n < 1e-12:
        return quat_identity()
    return q / n


def quat_derivative(q: np.ndarray, omega_body: np.ndarray) -> np.ndarray:
    """dq/dt = 1/2 * q (x) [0, omega_body].

    omega_body = [p, q, r] = velocidades de alabeo, cabeceo y guinada
    medidas por los girometros del avion, en ejes cuerpo.
    """
    p, qq, r = omega_body
    return 0.5 * quat_mul(q, np.array([0.0, p, qq, r]))


def quat_to_dcm(q: np.ndarray) -> np.ndarray:
    """Matriz de cosenos directores C tal que  v_body = C @ v_ned."""
    w, x, y, z = q
    return np.array([
        [1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)],
        [2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)],
        [2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)],
    ])


def quat_from_euler(roll: float, pitch: float, yaw: float) -> np.ndarray:
    """Secuencia aeronautica estandar 3-2-1 (yaw, luego pitch, luego roll)."""
    cr, sr = math.cos(roll * 0.5), math.sin(roll * 0.5)
    cp, sp = math.cos(pitch * 0.5), math.sin(pitch * 0.5)
    cy, sy = math.cos(yaw * 0.5), math.sin(yaw * 0.5)
    return np.array([
        cr * cp * cy + sr * sp * sy,
        sr * cp * cy - cr * sp * sy,
        cr * sp * cy + sr * cp * sy,
        cr * cp * sy - sr * sp * cy,
    ])


def euler_from_quat(q: np.ndarray):
    """Extrae (roll, pitch, yaw) en radianes. Solo para mostrar en el HUD."""
    w, x, y, z = q
    # Roll (rotacion sobre el eje longitudinal)
    roll = math.atan2(2.0 * (w * x + y * z), 1.0 - 2.0 * (x * x + y * y))
    # Pitch (con proteccion frente a errores numericos en +-90 grados)
    sinp = 2.0 * (w * y - z * x)
    pitch = math.asin(max(-1.0, min(1.0, sinp)))
    # Yaw / rumbo
    yaw = math.atan2(2.0 * (w * z + x * y), 1.0 - 2.0 * (y * y + z * z))
    return roll, pitch, yaw


def skew(v: np.ndarray) -> np.ndarray:
    """Matriz antisimetrica tal que skew(a) @ b == cross(a, b)."""
    return np.array([
        [0.0, -v[2], v[1]],
        [v[2], 0.0, -v[0]],
        [-v[1], v[0], 0.0],
    ])


def clamp(v: float, lo: float, hi: float) -> float:
    return lo if v < lo else (hi if v > hi else v)


def lerp(a: float, b: float, t: float) -> float:
    return a + (b - a) * t


def move_toward(current: float, target: float, max_delta: float) -> float:
    """Mueve `current` hacia `target` sin pasarse. Modela actuadores con
    velocidad limitada (las superficies de control no son instantaneas)."""
    d = target - current
    if abs(d) <= max_delta:
        return target
    return current + math.copysign(max_delta, d)
