"""Dibujo de proyectiles. Separado de la fisica, como todo en `view`."""

import numpy as np

from ..view.theme import AMBER, BONE, PHOS, RED, STEEL

TRACER = (255, 246, 120)      # amarillo fosforescente
TRACER_TAIL = (170, 120, 20)
MISSILE = (235, 240, 250)
SMOKE = (110, 116, 126)


def draw_weapons(r, weapons, cam_pos):
    """Trazadoras, misiles y sus estelas."""
    # --- Balas: cada una es un palo orientado con su propia velocidad ---
    for b in weapons.bullets:
        v = b.vel
        n = float(np.linalg.norm(v))
        if n < 1.0:
            continue
        # La longitud del trazo es lo que recorre en un tiempo de exposicion
        # tipico del ojo (~1/40 s). A 900 m/s son 22 m: eso es exactamente
        # lo que hace que una trazadora se vea como una raya y no un punto.
        tail = b.pos - v * (1.0 / 40.0)
        col = TRACER if b.t < 1.6 else TRACER_TAIL
        r.draw_polyline_world([tail, b.pos], col, 2)

    # --- Misiles: cuerpo, aletas y estela ------------------------------
    for m in weapons.missiles:
        v = m.vel
        n = float(np.linalg.norm(v))
        if n < 1.0:
            continue
        fwd = v / n
        ref = np.array([0.0, 0.0, 1.0]) if abs(fwd[2]) < 0.9 else np.array([1.0, 0.0, 0.0])
        side = np.cross(fwd, ref)
        side /= max(np.linalg.norm(side), 1e-6)
        up = np.cross(fwd, side)

        nose = m.pos + fwd * 1.8
        tail = m.pos - fwd * 1.8
        r.draw_polyline_world([tail, nose], MISSILE, 2)
        for d in (side, -side, up, -up):
            r.draw_polyline_world([tail + d * 0.55, tail + fwd * 1.0], MISSILE, 1)

        # Estela: en BLOQUE. Punto a punto eran 219 transformaciones
        # separadas por misil (10 ms). Se agrupa en tres tramos de brillo
        # decreciente y cada tramo va en una sola llamada vectorizada.
        k = len(m.trail)
        if k > 1:
            tr = np.asarray(m.trail)
            pcam = r.to_camera(tr)
            idx = np.arange(k - 1)
            seg = np.stack([idx, idx + 1], axis=1).astype(np.int32)
            thirds = np.array_split(seg, 3)
            for j, sub in enumerate(thirds):
                if not len(sub):
                    continue
                f = 0.25 + 0.35 * j        # el humo reciente es mas denso
                col = (int(SMOKE[0] * f), int(SMOKE[1] * f), int(SMOKE[2] * f))
                r.draw_edges(pcam, sub, col, 1)
        # Llama del cohete mientras dura el impulso
        if 0.25 < m.t < 0.25 + m.BURN:
            r.draw_polyline_world([tail, tail - fwd * 4.5], (255, 170, 60), 2)
