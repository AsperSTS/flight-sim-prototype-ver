#!/usr/bin/env python3
"""
Generador procedural 3D de alta fidelidad para la cabina del Su-57 Felon
en Blender 5.x (Iteracion 3 — geometria organica esculpida + texturas 2K).

Calibrado a blueprints/su57/refcabin1.jpg y blueprints/su57/refcabin2.jpg.

Mejoras de la Iteracion 3:
  - Banera organica lofted y visera continua esculpida (cero geometria de cajas)
  - Arco de cupula de 56 segmentos con perfil biselado, asas/ventanillas laterales,
    consola superior con 5 interruptores 3D y espejo/sensor optico articulado
  - HUD realista con lente colimadora, postes nervados, modulo auxiliar y cristal hexagonal
  - 3 MFDs con marcos octogonales profundos y 20 teclas perimetrales 3D fisicas cada uno
  - Consolas laterales de dos niveles con mas de 40 controles 3D (perillas estriadas,
    interruptores de palanca metalicos, guardas rojas, botones y cuadrante ranurado)
  - Palanca HOTAS Su-57 esculpida con fuelle de 5 pliegues, gatillo rojo y 3 hat-switches
  - Doble acelerador AL-41F1 con brazos curvos y empunaduras ergonomicas
  - Asiento eyectable K-36D-5 con musleras acolchadas, asa tubular amarilla/negra y arneses
  - Atlas de texturas 2048x2048 sin cuadriculas artificiales, con micro-grano aeroespacial

Ojo del piloto en coordenadas Blender: (5.38, 0.0, 0.78), mirando hacia +X.
"""

import math
import os
import bpy
import bmesh
import numpy as np
from mathutils import Vector, Matrix, Euler

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, "..", ".."))
OUT_DIR = os.path.join(REPO_ROOT, "raylib", "resources", "models", "su57")
os.makedirs(OUT_DIR, exist_ok=True)


# ============================================================================
# Regiones UV del atlas 2048x2048 (con margen para mipmaps trilineales)
# ============================================================================
UV_CONSOLE = (0.02, 0.32, 0.52, 0.98)   # Paneles de instrumentos laterales
UV_UFC     = (0.36, 0.64, 0.52, 0.98)   # UFC y anunciadores maestros
UV_QUAD    = (0.68, 0.98, 0.52, 0.98)   # Cuadrante de acelerador + marcas
UV_SLATE   = (0.02, 0.23, 0.02, 0.48)   # Pintura gris-azulada Su-57
UV_DARK    = (0.27, 0.48, 0.02, 0.48)   # Gunmetal / carbono mate anti-reflejo
UV_METAL   = (0.52, 0.66, 0.02, 0.48)   # Metal mecanizado / acero cepillado
UV_FABRIC  = (0.70, 0.82, 0.27, 0.48)   # Tejido acolchado oliva K-36D-5
UV_RUBBER  = (0.70, 0.82, 0.02, 0.23)   # Goma / cuero negro mate (fuelle, grips)
UV_EJECT   = (0.86, 0.98, 0.36, 0.48)   # Franjas amarillas/negras eyeccion
UV_RED     = (0.86, 0.98, 0.20, 0.32)   # Rojo seguridad / gatillo / guardas
UV_OPTIC   = (0.86, 0.98, 0.02, 0.16)   # Lente optica HUD / espejo


# ============================================================================
# Generacion de texturas PBR-lite 2048x2048
# ============================================================================
def _value_noise(h: int, w: int, grid: int, seed: int) -> np.ndarray:
    """Ruido bicubico/bilineal suave vectorizado para micro-textura aeroespacial."""
    rng = np.random.default_rng(seed)
    base = rng.random((grid + 1, grid + 1), dtype=np.float32)
    ys = np.linspace(0.0, grid - 1e-4, h, dtype=np.float32)
    xs = np.linspace(0.0, grid - 1e-4, w, dtype=np.float32)
    y0 = np.floor(ys).astype(np.int32)
    x0 = np.floor(xs).astype(np.int32)
    fy = ys - y0
    fx = xs - x0
    fy = fy * fy * (3.0 - 2.0 * fy)
    fx = fx * fx * (3.0 - 2.0 * fx)
    c00 = base[y0[:, None], x0[None, :]]
    c10 = base[y0[:, None], x0[None, :] + 1]
    c01 = base[y0[:, None] + 1, x0[None, :]]
    c11 = base[y0[:, None] + 1, x0[None, :] + 1]
    return (c00 * (1.0 - fx[None, :]) + c10 * fx[None, :]) * (1.0 - fy[:, None]) + \
           (c01 * (1.0 - fx[None, :]) + c11 * fx[None, :]) * fy[:, None]


def generate_cockpit_textures(albedo_path: str, emissive_path: str, size: int = 2048):
    H, W = size, size
    alb = np.zeros((H, W, 4), dtype=np.float32)
    emi = np.zeros((H, W, 4), dtype=np.float32)
    alb[..., 3] = 1.0
    emi[..., 3] = 1.0

    # Paleta realista calibrada a refcabin1 / refcabin2
    c_slate  = np.array([0.165, 0.205, 0.245], dtype=np.float32)
    c_dark   = np.array([0.082, 0.096, 0.114], dtype=np.float32)
    c_panel  = np.array([0.115, 0.135, 0.160], dtype=np.float32)
    c_metal  = np.array([0.420, 0.455, 0.495], dtype=np.float32)
    c_fabric = np.array([0.295, 0.305, 0.240], dtype=np.float32)
    c_rubber = np.array([0.095, 0.102, 0.112], dtype=np.float32)
    c_phos   = np.array([0.16, 0.94, 0.64], dtype=np.float32)
    c_amber  = np.array([0.96, 0.62, 0.12], dtype=np.float32)
    c_red    = np.array([0.82, 0.12, 0.10], dtype=np.float32)
    c_label  = np.array([0.74, 0.78, 0.80], dtype=np.float32)

    u_1d = np.linspace(0.0, 1.0, W, dtype=np.float32)
    v_1d = np.linspace(0.0, 1.0, H, dtype=np.float32)
    u, v = np.meshgrid(u_1d, v_1d)

    # Ruido fractal multi-escala (micro-grano de pintura + desgaste sutil)
    n_coarse = _value_noise(H, W, 32, seed=11) - 0.5
    n_mid    = _value_noise(H, W, 128, seed=29) - 0.5
    n_fine   = _value_noise(H, W, 512, seed=73) - 0.5
    grain = n_coarse * 0.020 + n_mid * 0.015 + n_fine * 0.018

    # Base general
    alb[..., :3] = c_slate

    # --- 1) Pintura aeroespacial gris-azulada Su-57: u [0.00, 0.25], v [0.00, 0.50] ---
    m_slate = (u < 0.25) & (v < 0.50)
    alb[m_slate, :3] = c_slate + grain[m_slate, None] * 1.15
    # Lineas de panelado finas y remaches sutiles
    seam_s = m_slate & ((np.abs((u * 16.0) % 1.0 - 0.5) > 0.492) | (np.abs((v * 12.0) % 1.0 - 0.5) > 0.493))
    alb[seam_s, :3] *= 0.68

    # --- 2) Gunmetal / carbono mate anti-reflejo: u [0.25, 0.50], v [0.00, 0.50] ---
    m_dark = (u >= 0.25) & (u < 0.50) & (v < 0.50)
    alb[m_dark, :3] = c_dark + grain[m_dark, None] * 0.85
    # Micro-textura de polvo mate (tipo pintura Nextel anti-reflejo en visera)
    alb[m_dark, :3] += n_fine[m_dark, None] * 0.012

    # --- 3) Metal mecanizado / acero cepillado: u [0.50, 0.68], v [0.00, 0.50] ---
    m_metal = (u >= 0.50) & (u < 0.68) & (v < 0.50)
    brush = (_value_noise(H, W, 256, seed=91) - 0.5) * 0.06 + np.sin(v * 900.0) * 0.018
    alb[m_metal, :3] = c_metal + brush[m_metal, None] + n_coarse[m_metal, None] * 0.04

    # --- 4) Tejido acolchado oliva K-36D-5: u [0.68, 0.84], v [0.25, 0.50] ---
    m_fab = (u >= 0.68) & (u < 0.84) & (v >= 0.25) & (v < 0.50)
    weave = (np.sin(u * 1400.0) * np.sin(v * 1400.0)) * 0.012
    quilt_u = np.abs(np.sin((u - 0.68) * 140.0))
    quilt_v = np.abs(np.sin((v - 0.25) * 90.0))
    stitch = (quilt_u < 0.05) | (quilt_v < 0.04)
    alb[m_fab, :3] = c_fabric + grain[m_fab, None] * 1.4 + weave[m_fab, None]
    alb[m_fab & stitch, :3] *= 0.72

    # --- 5) Goma / cuero negro mate: u [0.68, 0.84], v [0.00, 0.25] ---
    m_rub = (u >= 0.68) & (u < 0.84) & (v < 0.25)
    alb[m_rub, :3] = c_rubber + grain[m_rub, None] * 0.95 + n_fine[m_rub, None] * 0.015

    # --- 6) Acentos de seguridad y optica: u [0.84, 1.00], v [0.00, 0.50] ---
    m_ej = (u >= 0.84) & (v >= 0.34) & (v < 0.50)
    stripe = (((u * 48.0 + v * 48.0) % 1.0) > 0.48)
    alb[m_ej & stripe, :3] = np.array([0.92, 0.72, 0.06], dtype=np.float32) + grain[m_ej & stripe, None] * 0.5
    alb[m_ej & (~stripe), :3] = np.array([0.06, 0.06, 0.07], dtype=np.float32)

    m_red = (u >= 0.84) & (v >= 0.18) & (v < 0.34)
    alb[m_red, :3] = c_red + grain[m_red, None] * 0.5

    m_opt = (u >= 0.84) & (v < 0.18)
    ou = (u - 0.92) / 0.08
    ov = (v - 0.09) / 0.09
    orad = np.sqrt(ou * ou + ov * ov)
    alb[m_opt, :3] = np.array([0.04, 0.18, 0.17], dtype=np.float32)
    lens_hl = m_opt & (orad < 0.78)
    alb[lens_hl, :3] = np.array([0.07, 0.30, 0.28], dtype=np.float32) + np.clip(0.35 - orad[lens_hl, None] * 0.4, 0.0, 0.3)
    emi[lens_hl, :3] = np.array([0.03, 0.18, 0.14], dtype=np.float32)

    # --- 7) Paneles de instrumentos de consolas laterales: u [0.00, 0.34], v [0.50, 1.00] ---
    m_con = (u < 0.34) & (v >= 0.50)
    lu = u / 0.34
    lv = (v - 0.50) / 0.50
    alb[m_con, :3] = c_panel + grain[m_con, None] * 0.9

    # Marco de sub-panel con bisel sutil y 4 tornillos en esquinas
    border_c = m_con & ((lu < 0.035) | (lu > 0.965) | (lv < 0.035) | (lv > 0.965))
    alb[border_c, :3] = c_dark * 0.85
    inner_line = m_con & (
        ((np.abs(lu - 0.045) < 0.005) & (lv > 0.045) & (lv < 0.955)) |
        ((np.abs(lu - 0.955) < 0.005) & (lv > 0.045) & (lv < 0.955)) |
        ((np.abs(lv - 0.045) < 0.005) & (lu > 0.045) & (lu < 0.955)) |
        ((np.abs(lv - 0.955) < 0.005) & (lu > 0.045) & (lu < 0.955))
    )
    alb[inner_line, :3] = c_label * 0.42

    # Divisiones limpias de secciones (estilo aviacion rusa, NO cuadricula)
    div_h = m_con & (lu > 0.06) & (lu < 0.94) & ((np.abs(lv - 0.36) < 0.004) | (np.abs(lv - 0.70) < 0.004))
    alb[div_h, :3] = c_label * 0.55

    # Escalas circulares de diales (alrededor de donde iran las perillas 3D)
    dial_centers = [(0.24, 0.53), (0.52, 0.53), (0.78, 0.53), (0.28, 0.19), (0.72, 0.19)]
    for cx, cy in dial_centers:
        dx = lu - cx
        dy = lv - cy
        rr = np.sqrt(dx * dx + dy * dy)
        ang = np.arctan2(dy, dx)
        arc = m_con & (rr > 0.065) & (rr < 0.095) & (ang > -2.35) & (ang < 2.35)
        ticks = arc & (np.abs(((ang + 2.35) * 3.8) % 1.0 - 0.5) < 0.12)
        ring = m_con & (np.abs(rr - 0.062) < 0.004)
        alb[ticks | ring, :3] = c_label * 0.78
        emi[ticks, :3] = c_phos * 0.22

    # Tiras de etiquetas tecnicas finas (barras simulando serigrafia cirilica)
    for ly in (0.90, 0.65, 0.31):
        lbl = m_con & (np.abs(lv - ly) < 0.011) & (lu > 0.10) & (lu < 0.90) & (((lu * 42.0) % 1.0) > 0.22)
        alb[lbl, :3] = c_label * 0.70
        emi[lbl, :3] = c_phos * 0.12

    # Tornillos metalicos en las 4 esquinas del sub-panel
    for sx, sy in ((0.08, 0.08), (0.92, 0.08), (0.08, 0.92), (0.92, 0.92)):
        sr = np.sqrt((lu - sx) ** 2 + (lv - sy) ** 2)
        alb[m_con & (sr < 0.022), :3] = c_metal * 0.75
        alb[m_con & (sr < 0.014) & (np.abs((lu - sx) - (lv - sy)) < 0.004), :3] = c_dark * 0.5

    # Pequenos LEDs de estado discretos (no invasivos)
    leds = [
        (0.18, 0.80, c_phos), (0.28, 0.80, c_phos), (0.38, 0.80, c_amber),
        (0.62, 0.80, c_phos), (0.74, 0.80, c_phos), (0.84, 0.80, c_red),
    ]
    for lx, ly, col in leds:
        led_m = m_con & (np.abs(lu - lx) < 0.026) & (np.abs(lv - ly) < 0.014)
        alb[led_m, :3] = col * 0.85
        emi[led_m, :3] = col * 0.95

    # --- 8) Panel UFC y tiras de anunciadores: u [0.34, 0.66], v [0.50, 1.00] ---
    m_ufc = (u >= 0.34) & (u < 0.66) & (v >= 0.50)
    uu = (u - 0.34) / 0.32
    uv_ = (v - 0.50) / 0.50
    alb[m_ufc, :3] = c_dark * 1.15 + grain[m_ufc, None] * 0.7
    # Ventanita digital verde del UFC (frecuencia / modo)
    ufc_scr = m_ufc & (uu > 0.22) & (uu < 0.78) & (uv_ > 0.60) & (uv_ < 0.88)
    alb[ufc_scr, :3] = np.array([0.02, 0.07, 0.05], dtype=np.float32)
    emi[ufc_scr, :3] = np.array([0.02, 0.14, 0.10], dtype=np.float32)
    # Segmentos digitales simulados en el UFC
    dig = ufc_scr & (uv_ > 0.66) & (uv_ < 0.82) & (np.abs(((uu - 0.24) * 14.0) % 1.0 - 0.5) < 0.32)
    bar_d = dig & ((np.abs(uv_ - 0.74) < 0.012) | (np.abs(uv_ - 0.80) < 0.012) | (np.abs(uv_ - 0.68) < 0.012))
    alb[bar_d, :3] = c_phos
    emi[bar_d, :3] = c_phos * 1.15
    # Fila de anunciadores iluminados (parte inferior del bloque UFC)
    for i in range(6):
        ax0 = 0.08 + i * 0.145
        ann = m_ufc & (uu > ax0) & (uu < ax0 + 0.11) & (uv_ > 0.14) & (uv_ < 0.34)
        col = c_red if i == 0 else (c_amber if i in (1, 5) else c_phos)
        alb[ann, :3] = col * 0.72
        emi[ann, :3] = col * (0.85 if i in (0, 2, 3) else 0.35)

    # --- 9) Cuadrante de acelerador (ranuras + marcas): u [0.66, 1.00], v [0.50, 1.00] ---
    m_q = (u >= 0.66) & (v >= 0.50)
    qu = (u - 0.66) / 0.34
    qv = (v - 0.50) / 0.50
    alb[m_q, :3] = c_dark * 1.1 + grain[m_q, None] * 0.8
    # Dos ranuras paralelas negras para los brazos AL-41F1
    slot_l = m_q & (qu > 0.22) & (qu < 0.35) & (qv > 0.08) & (qv < 0.92)
    slot_r = m_q & (qu > 0.65) & (qu < 0.78) & (qv > 0.08) & (qv < 0.92)
    alb[slot_l | slot_r, :3] = np.array([0.015, 0.018, 0.022], dtype=np.float32)
    # Escala graduada central entre las dos ranuras
    scale_ticks = m_q & (qu > 0.42) & (qu < 0.58) & (qv > 0.12) & (qv < 0.88) & (np.abs((qv * 12.0) % 1.0) < 0.14)
    alb[scale_ticks, :3] = c_label * 0.85
    emi[scale_ticks, :3] = c_phos * 0.35
    # Zona roja de postcombustion arriba (qv > 0.76)
    ab_mark = m_q & (qu > 0.40) & (qu < 0.60) & (qv > 0.78) & (qv < 0.88)
    alb[ab_mark, :3] = c_red
    emi[ab_mark, :3] = c_red * 0.65

    alb[..., :3] = np.clip(alb[..., :3], 0.0, 1.0)
    emi[..., :3] = np.clip(emi[..., :3], 0.0, 1.0)

    for name, data, path in (("cockpit_albedo", alb, albedo_path), ("cockpit_emissive", emi, emissive_path)):
        b_img = bpy.data.images.new(name, width=W, height=H, alpha=True)
        b_img.pixels.foreach_set(data.ravel())
        b_img.filepath_raw = path
        b_img.file_format = 'PNG'
        b_img.save()


# ============================================================================
# Utilidades de modelado organico en Blender / bmesh
# ============================================================================
def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def set_uv_box(obj, u0, u1, v0, v1, axis='YZ'):
    me = obj.data
    if not me.uv_layers:
        me.uv_layers.new(name="UVMap")
    uv = me.uv_layers.active.data
    coords = [v.co for v in me.vertices]
    if not coords:
        return
    if axis == 'YZ':
        a = [-c.y for c in coords]
        b = [c.z for c in coords]
    elif axis == 'XY':
        a = [c.x for c in coords]
        b = [-c.y for c in coords]
    else:
        a = [c.x for c in coords]
        b = [c.z for c in coords]
    amin, amax = min(a), max(a)
    bmin, bmax = min(b), max(b)
    da, db = max(amax - amin, 1e-4), max(bmax - bmin, 1e-4)
    for poly in me.polygons:
        for li in poly.loop_indices:
            c = me.vertices[me.loops[li].vertex_index].co
            if axis == 'YZ':
                ta = (-c.y - amin) / da
                tb = (c.z - bmin) / db
            elif axis == 'XY':
                ta = (c.x - amin) / da
                tb = (-c.y - bmin) / db
            else:
                ta = (c.x - amin) / da
                tb = (c.z - bmin) / db
            uv[li].uv = (float(u0 + ta * (u1 - u0)), float(v0 + tb * (v1 - v0)))


def apply_smooth(obj, sharp_deg=42.0):
    for p in obj.data.polygons:
        p.use_smooth = True
    if sharp_deg < 179.0:
        es = obj.modifiers.new("EdgeSplit", 'EDGE_SPLIT')
        es.split_angle = math.radians(sharp_deg)
        es.use_edge_angle = True


def apply_aero_bevel(obj, width=0.008, segments=3, sharp_deg=42.0):
    mod = obj.modifiers.new("Bevel", 'BEVEL')
    mod.width = width
    mod.segments = segments
    mod.limit_method = 'ANGLE'
    mod.angle_limit = math.radians(28.0)
    apply_smooth(obj, sharp_deg=sharp_deg)


def make_box(name, loc, scale, rot_deg=(0, 0, 0), uv=UV_DARK, axis='YZ', mat=None, bevel=0.006, segs=3):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=loc)
    o = bpy.context.active_object
    o.name = name
    o.scale = scale
    o.rotation_euler = tuple(math.radians(a) for a in rot_deg)
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    if mat:
        o.data.materials.append(mat)
    if bevel > 0.0:
        apply_aero_bevel(o, width=bevel, segments=segs)
    else:
        apply_smooth(o, sharp_deg=35.0)
    set_uv_box(o, *uv, axis=axis)
    return o


def make_cyl(name, loc, rad, depth, rot_deg=(0, 0, 0), segs=20, uv=UV_DARK, mat=None, bevel=0.0):
    bpy.ops.mesh.primitive_cylinder_add(vertices=segs, radius=rad, depth=depth, location=loc)
    o = bpy.context.active_object
    o.name = name
    o.rotation_euler = tuple(math.radians(a) for a in rot_deg)
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    if mat:
        o.data.materials.append(mat)
    if bevel > 0.0:
        apply_aero_bevel(o, width=bevel, segments=2)
    else:
        apply_smooth(o, sharp_deg=45.0)
    set_uv_box(o, *uv, axis='XZ')
    return o


def make_loft(name, rings, closed_loop=True, cap_ends=True, uv=UV_DARK, axis='YZ', mat=None, sharp_deg=44.0):
    """Construye una malla organica suave uniendo anillos de vertices 3D."""
    bm = bmesh.new()
    bm_rings = []
    for ring in rings:
        bm_rings.append([bm.verts.new(Vector(p)) for p in ring])
    n_rings = len(bm_rings)
    n_pts = len(bm_rings[0])
    for i in range(n_rings - 1):
        r0 = bm_rings[i]
        r1 = bm_rings[i + 1]
        lim = n_pts if closed_loop else (n_pts - 1)
        for j in range(lim):
            jn = (j + 1) % n_pts
            bm.faces.new((r0[j], r0[jn], r1[jn], r1[j]))
    if cap_ends and closed_loop and n_pts >= 3:
        bm.faces.new(list(reversed(bm_rings[0])))
        bm.faces.new(bm_rings[-1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(o)
    if mat:
        o.data.materials.append(mat)
    apply_smooth(o, sharp_deg=sharp_deg)
    set_uv_box(o, *uv, axis=axis)
    return o


def make_tube_path(name, pts, radii, segs=16, uv=UV_DARK, axis='YZ', mat=None, cap_ends=True):
    """Extruye un tubo suave con radio variable a lo largo de una curva 3D."""
    rings = []
    n = len(pts)
    prev_up = Vector((0.0, 0.0, 1.0))
    for i, p in enumerate(pts):
        pv = Vector(p)
        if i == 0:
            t = (Vector(pts[1]) - pv).normalized()
        elif i == n - 1:
            t = (pv - Vector(pts[i - 1])).normalized()
        else:
            t = (Vector(pts[i + 1]) - Vector(pts[i - 1])).normalized()
        if abs(t.dot(prev_up)) > 0.96:
            prev_up = Vector((1.0, 0.0, 0.0))
        side = t.cross(prev_up).normalized()
        up = side.cross(t).normalized()
        prev_up = up
        r = radii[i] if isinstance(radii, (list, tuple)) else radii
        ring = []
        for k in range(segs):
            a = 2.0 * math.pi * k / segs
            ring.append(pv + side * (math.cos(a) * r) + up * (math.sin(a) * r))
        rings.append(ring)
    return make_loft(name, rings, closed_loop=True, cap_ends=cap_ends, uv=uv, axis=axis, mat=mat, sharp_deg=60.0)


def make_chamfered_frame(name, center, outer_yz, inner_yz, depth_x, corner_r=0.016,
                         rot_deg=(0, -6, 0), uv=UV_DARK, mat=None):
    """Marco octogonal/chaflanado real con cavidad hueca para MFD."""
    oy, oz = outer_yz[0] * 0.5, outer_yz[1] * 0.5
    iy, iz = inner_yz[0] * 0.5, inner_yz[1] * 0.5
    co = corner_r
    ci = corner_r * 0.45

    def oct_loop(hy, hz, c):
        return [
            ( hy - c,  hz), ( hy,  hz - c),
            ( hy, -hz + c), ( hy - c, -hz),
            (-hy + c, -hz), (-hy, -hz + c),
            (-hy,  hz - c), (-hy + c,  hz),
        ]

    out_pts = oct_loop(oy, oz, co)
    in_pts  = oct_loop(iy, iz, ci)
    dx = depth_x * 0.5
    bm = bmesh.new()

    # 4 anillos: exterior-trasero, exterior-delantero, interior-delantero, interior-fondo
    vo_b = [bm.verts.new(Vector(( dx, y, z))) for (y, z) in out_pts]
    vo_f = [bm.verts.new(Vector((-dx, y, z))) for (y, z) in out_pts]
    vi_f = [bm.verts.new(Vector((-dx, y, z))) for (y, z) in in_pts]
    vi_b = [bm.verts.new(Vector(( dx * 0.35, y, z))) for (y, z) in in_pts]

    n = len(out_pts)
    for i in range(n):
        j = (i + 1) % n
        bm.faces.new((vo_b[i], vo_f[i], vo_f[j], vo_b[j]))   # borde exterior
        bm.faces.new((vo_f[i], vi_f[i], vi_f[j], vo_f[j]))   # cara frontal bisel
        bm.faces.new((vi_f[i], vi_b[i], vi_b[j], vi_f[j]))   # cavidad interna
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()

    o = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(o)
    o.location = center
    o.rotation_euler = tuple(math.radians(a) for a in rot_deg)
    bpy.context.view_layer.objects.active = o
    o.select_set(True)
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    o.select_set(False)
    if mat:
        o.data.materials.append(mat)
    apply_aero_bevel(o, width=0.0025, segments=2, sharp_deg=38.0)
    set_uv_box(o, *uv, axis='YZ')
    return o


# ============================================================================
# Controles fisicos 3D reutilizables (perillas, interruptores, botones)
# ============================================================================
def add_rotary_knob(objs, name, loc, normal_rot_deg, radius=0.013, height=0.016, mat=None):
    """Perilla rotativa 3D con base metalica, cuerpo acanalado y puntero."""
    rot_m = Euler(tuple(math.radians(a) for a in normal_rot_deg), 'XYZ').to_matrix().to_4x4()
    base_pos = Vector(loc)
    z_axis = (rot_m @ Vector((0, 0, 1))).normalized()

    # Anillo base metalico
    objs.append(make_cyl(f"{name}_ring", base_pos + z_axis * (height * 0.14),
                         radius * 1.18, height * 0.28, normal_rot_deg, segs=16, uv=UV_METAL, mat=mat))
    # Cuerpo estriado (12 caras)
    objs.append(make_cyl(f"{name}_body", base_pos + z_axis * (height * 0.62),
                         radius, height * 0.72, normal_rot_deg, segs=12, uv=UV_RUBBER, mat=mat, bevel=0.0015))
    # Tapa metalica con indicador
    objs.append(make_cyl(f"{name}_cap", base_pos + z_axis * (height * 1.02),
                         radius * 0.55, height * 0.14, normal_rot_deg, segs=12, uv=UV_METAL, mat=mat))


def add_toggle_switch(objs, name, loc, normal_rot_deg, tilt_x_deg=18.0, mat=None, guarded=False):
    """Interruptor de palanca metalico 3D con tuerca hexagonal y guarda roja opcional."""
    rot_e = Euler(tuple(math.radians(a) for a in normal_rot_deg), 'XYZ')
    rot_m = rot_e.to_matrix().to_4x4()
    base_pos = Vector(loc)
    z_axis = (rot_m @ Vector((0, 0, 1))).normalized()

    # Tuerca hexagonal metalica
    objs.append(make_cyl(f"{name}_nut", base_pos + z_axis * 0.003,
                         0.0065, 0.006, normal_rot_deg, segs=6, uv=UV_METAL, mat=mat))
    # Vastago inclinado
    tilt_m = rot_m @ Euler((math.radians(tilt_x_deg), 0.0, 0.0), 'XYZ').to_matrix().to_4x4()
    tilt_euler = tuple(math.degrees(a) for a in tilt_m.to_euler('XYZ'))
    t_axis = (tilt_m @ Vector((0, 0, 1))).normalized()
    objs.append(make_cyl(f"{name}_bat", base_pos + t_axis * 0.014,
                         0.0028, 0.022, tilt_euler, segs=10, uv=UV_METAL, mat=mat))
    # Guarda roja abatible de seguridad
    if guarded:
        g_off = (rot_m @ Vector((0.006, 0.0, 0.013)))
        objs.append(make_box(f"{name}_guard", base_pos + g_off,
                             (0.022, 0.014, 0.022), normal_rot_deg, uv=UV_RED, axis='XY', mat=mat, bevel=0.002, segs=2))


def add_mfd_softkeys(objs, prefix, center, w_y, h_z, rot_deg, mat):
    """Agrega 20 teclas fisicas 3D (5 por lado) alrededor del marco del MFD."""
    rot_m = Euler(tuple(math.radians(a) for a in rot_deg), 'XYZ').to_matrix().to_4x4()
    c = Vector(center)
    # 5 arriba y 5 abajo
    for sgn_z, tag_z in ((1, "T"), (-1, "B")):
        for i in range(5):
            ty = (i - 2) * (w_y * 0.165)
            tz = sgn_z * (h_z * 0.455)
            p = c + (rot_m @ Vector((-0.011, ty, tz)))
            objs.append(make_box(f"{prefix}_{tag_z}{i}", p, (0.007, 0.013, 0.009),
                                 rot_deg, uv=UV_RUBBER, axis='YZ', mat=mat, bevel=0.0012, segs=2))
    # 5 izquierda y 5 derecha
    for sgn_y, tag_y in ((1, "L"), (-1, "R")):
        for i in range(5):
            ty = sgn_y * (w_y * 0.455)
            tz = (i - 2) * (h_z * 0.165)
            p = c + (rot_m @ Vector((-0.011, ty, tz)))
            objs.append(make_box(f"{prefix}_{tag_y}{i}", p, (0.007, 0.009, 0.013),
                                 rot_deg, uv=UV_RUBBER, axis='YZ', mat=mat, bevel=0.0012, segs=2))


# ============================================================================
# Construccion de la cabina estatica de alta fidelidad
# ============================================================================
def build_static_cockpit(mat_cockpit, mat_hud):
    objs = []

    # ------------------------------------------------------------------------
    # 1) Banera organica curva sellada (loft longitudinal sin huecos)
    # ------------------------------------------------------------------------
    tub_rings = []
    # Seccion en U suave: de riel izquierdo -> pared izq -> suelo -> pared der -> riel der
    def tub_section(x, y_top, y_mid, y_bot, z_top, z_mid, z_bot):
        pts_half = [
            (y_top, z_top),
            (y_top + 0.025, z_top - 0.045),
            (y_mid + 0.020, z_mid),
            (y_mid, z_bot + 0.14),
            (y_bot, z_bot + 0.03),
            (y_bot - 0.08, z_bot),
        ]
        # Cerrar exterior grueso para que no sea una lamina de 0 mm
        inner = [(x, y, z) for (y, z) in pts_half] + [(x, -y, z) for (y, z) in reversed(pts_half)]
        return inner

    x_stations = [
        (4.78, 0.495, 0.515, 0.44, 0.530, 0.30, 0.045),
        (5.15, 0.505, 0.530, 0.46, 0.528, 0.29, 0.040),
        (5.60, 0.510, 0.535, 0.46, 0.525, 0.28, 0.040),
        (6.05, 0.500, 0.520, 0.44, 0.525, 0.28, 0.045),
        (6.38, 0.475, 0.495, 0.42, 0.525, 0.29, 0.055),
        (6.62, 0.440, 0.460, 0.38, 0.520, 0.31, 0.070),
    ]
    for st in x_stations:
        tub_rings.append(tub_section(*st))
    objs.append(make_loft("cockpit_tub_inner", tub_rings, closed_loop=False, cap_ends=False,
                          uv=UV_SLATE, axis='XY', mat=mat_cockpit, sharp_deg=55.0))

    # Casco exterior envolvente detras de la banera para garantizar sellado 100%
    objs.append(make_box("floor_seal", (5.65, 0.0, 0.015), (1.92, 1.12, 0.05), (0, 0, 0),
                         uv=UV_DARK, axis='XY', mat=mat_cockpit, bevel=0.0))
    objs.append(make_box("rear_bulkhead", (4.79, 0.0, 0.46), (0.09, 1.06, 0.90), (0, 0, 0),
                         uv=UV_DARK, axis='YZ', mat=mat_cockpit, bevel=0.012))

    # Rieles esculpidos de la cupula (canopy sills) con moldura curva y pestillo
    for side, sname in ((1, "L"), (-1, "R")):
        sill_rings = []
        for x, y_base in ((4.80, 0.495), (5.30, 0.506), (5.80, 0.508), (6.24, 0.496), (6.52, 0.462)):
            cy = side * y_base
            cz = 0.526
            # Perfil redondeado de 8 puntos
            prof = [
                (x, cy - side * 0.036, cz - 0.018),
                (x, cy - side * 0.038, cz + 0.012),
                (x, cy - side * 0.018, cz + 0.025),
                (x, cy + side * 0.024, cz + 0.024),
                (x, cy + side * 0.044, cz + 0.008),
                (x, cy + side * 0.042, cz - 0.022),
            ]
            sill_rings.append(prof if side == 1 else list(reversed(prof)))
        objs.append(make_loft(f"canopy_sill_{sname}", sill_rings, closed_loop=True, cap_ends=True,
                              uv=UV_DARK, axis='XY', mat=mat_cockpit, sharp_deg=42.0))
        # Conducto longitudinal de aire/cables bajo el riel
        duct_pts = [(4.92, side * 0.482, 0.485), (5.55, side * 0.490, 0.482), (6.15, side * 0.480, 0.485)]
        objs.append(make_tube_path(f"side_duct_{sname}", duct_pts, 0.014, segs=12,
                                   uv=UV_METAL, axis='XY', mat=mat_cockpit))

    # Manija roja de eyeccion de cupula en el riel derecho (refcabin2)
    objs.append(make_box("canopy_jettison_housing", (5.88, -0.475, 0.475), (0.11, 0.028, 0.044), (0, 0, 0),
                         uv=UV_DARK, axis='XZ', mat=mat_cockpit, bevel=0.004))
    objs.append(make_box("canopy_jettison_handle", (5.88, -0.462, 0.475), (0.068, 0.018, 0.022), (0, 0, 0),
                         uv=UV_RED, axis='XZ', mat=mat_cockpit, bevel=0.004))

    # Cubierta curva del morro visible delante del parabrisas + domo IRST 101KS-V
    nose_rings = []
    for x, hw, ztop, zside in (
        (6.35, 0.46, 0.565, 0.495),
        (6.75, 0.41, 0.515, 0.455),
        (7.25, 0.32, 0.445, 0.395),
    ):
        ring = []
        for k in range(13):
            t = -1.0 + 2.0 * k / 12.0
            y = t * hw
            z = zside + (ztop - zside) * (1.0 - t * t) ** 0.7
            ring.append((x, y, z))
        nose_rings.append(ring)
    objs.append(make_loft("nose_deck_curved", nose_rings, closed_loop=False, cap_ends=False,
                          uv=UV_DARK, axis='XY', mat=mat_cockpit, sharp_deg=60.0))
    # Domo optico IRST 101KS-V delante del parabrisas (desplazado a estribor, caracteristico Su-57)
    bpy.ops.mesh.primitive_uv_sphere_add(segments=20, ring_count=12, radius=0.056, location=(6.68, -0.155, 0.555))
    irst = bpy.context.active_object
    irst.name = "irst_dome"
    irst.data.materials.append(mat_cockpit)
    apply_smooth(irst, sharp_deg=80.0)
    set_uv_box(irst, *UV_OPTIC, axis='YZ')
    objs.append(irst)
    objs.append(make_cyl("irst_collar", (6.68, -0.155, 0.525), 0.064, 0.032, (0, 12, 0),
                         segs=20, uv=UV_DARK, mat=mat_cockpit, bevel=0.003))

    # ------------------------------------------------------------------------
    # 2) Tablero principal y visera continua esculpida (Glareshield lofted)
    # ------------------------------------------------------------------------
    # Mamparo frontal sellado que sigue el contorno de la visera
    n_gl = 20
    gl_top_pts = []
    for i in range(n_gl + 1):
        t = -1.0 + 2.0 * i / n_gl  # -1 (der) a +1 (izq)
        y = t * 0.485
        # Perfil trapezoidal suave con hombro redondeado sobre los MFDs (refcabin1)
        at = abs(t)
        if at <= 0.42:
            z = 0.638 - 0.008 * (at / 0.42) ** 2
        else:
            s = (at - 0.42) / 0.58
            z = 0.630 - 0.145 * (s ** 1.45)
        gl_top_pts.append((y, z))

    # Cuerpo del tablero principal (loft entre cara delantera y cara del piloto)
    dash_front_ring = [(6.56, y, z - 0.015) for (y, z) in gl_top_pts] + [(6.56, 0.485, 0.06), (6.56, -0.485, 0.06)]
    dash_back_ring  = [(6.225 + 0.03 * (z - 0.45), y, z - 0.018) for (y, z) in gl_top_pts] + \
                      [(6.255, 0.485, 0.06), (6.255, -0.485, 0.06)]
    objs.append(make_loft("dash_bulkhead", [dash_front_ring, dash_back_ring],
                          closed_loop=True, cap_ends=True, uv=UV_SLATE, axis='YZ', mat=mat_cockpit, sharp_deg=38.0))

    # Visera anti-reflejo (glareshield) lofted con labio acolchado redondeado hacia el piloto
    cowl_rings = []
    # 5 estaciones longitudinales para un perfil de labio curvo organico
    lip_stations = [
        (6.54,  0.005, 0.022),
        (6.34,  0.012, 0.028),
        (6.18,  0.014, 0.030),
        (6.115, 0.006, 0.022),
        (6.145, -0.014, 0.004),
    ]
    for x_st, dz_off, thick in lip_stations:
        ring = []
        # Arco superior
        for (y, z) in gl_top_pts:
            # La visera sobresale ligeramente mas en el centro sobre el UFC
            x_cur = x_st - 0.022 * max(0.0, 1.0 - (y / 0.34) ** 2)
            ring.append((x_cur, y * 0.99, z + dz_off + thick * 0.5))
        # Arco inferior (regreso)
        for (y, z) in reversed(gl_top_pts):
            x_cur = x_st - 0.022 * max(0.0, 1.0 - (y / 0.34) ** 2)
            ring.append((x_cur, y * 0.95, z + dz_off - thick * 0.5))
        cowl_rings.append(ring)
    objs.append(make_loft("glareshield_hood", cowl_rings, closed_loop=True, cap_ends=True,
                          uv=UV_DARK, axis='YZ', mat=mat_cockpit, sharp_deg=48.0))

    # Consola central inferior entre las piernas + pozo de pies con pedales de timon 3D
    objs.append(make_box("center_pedestal", (6.15, 0.0, 0.24), (0.20, 0.21, 0.24), (0, -8, 0),
                         uv=UV_DARK, axis='YZ', mat=mat_cockpit, bevel=0.010))
    # Matriz de 6 botones en consola central inferior (refcabin1)
    for r in range(2):
        for col in range(3):
            objs.append(make_box(f"ped_btn_{r}_{col}",
                                 (6.048, (col - 1) * 0.044, 0.285 - r * 0.034),
                                 (0.014, 0.028, 0.022), (0, -8, 0),
                                 uv=UV_RUBBER, axis='YZ', mat=mat_cockpit, bevel=0.002, segs=2))
    # Pedales de timon 3D visibles en el pozo de pies (refcabin1)
    for side, sname in ((1, "L"), (-1, "R")):
        objs.append(make_box(f"rudder_pedal_{sname}", (6.16, side * 0.185, 0.215), (0.018, 0.095, 0.135),
                             (0, -14, 0), uv=UV_DARK, axis='YZ', mat=mat_cockpit, bevel=0.006))
        for k in range(3):
            objs.append(make_box(f"rudder_rib_{sname}_{k}", (6.148, side * 0.185, 0.175 + k * 0.036),
                                 (0.010, 0.075, 0.012), (0, -14, 0), uv=UV_METAL, axis='YZ',
                                 mat=mat_cockpit, bevel=0.002, segs=2))

    # ------------------------------------------------------------------------
    # 3) 3 MFDs con marcos octogonales profundos + 20 teclas 3D cada uno
    # ------------------------------------------------------------------------
    mfd_rot = (0, -6, 0)
    mfd_specs = [
        ("L", (6.212,  0.225, 0.462), (0.194, 0.202), (0.162, 0.168), (0.002, 0.331)),
        ("C", (6.212,  0.000, 0.422), (0.232, 0.162), (0.200, 0.130), (0.335, 0.664)),
        ("R", (6.212, -0.225, 0.462), (0.194, 0.202), (0.162, 0.168), (0.669, 0.998)),
    ]
    mfd_screens = []
    for tag, loc, out_yz, in_yz, (u0, u1) in mfd_specs:
        objs.append(make_chamfered_frame(f"mfd_bezel_{tag}", loc, out_yz, in_yz, 0.022,
                                         corner_r=0.015, rot_deg=mfd_rot, uv=UV_DARK, mat=mat_cockpit))
        add_mfd_softkeys(objs, f"mfd_key_{tag}", loc, out_yz[0], out_yz[1], mfd_rot, mat_cockpit)
        # Pantalla viva hundida dentro de la cavidad del bisel
        scr_loc = (loc[0] - 0.005, loc[1], loc[2])
        mfd_screens.append(make_box(f"mfd_scr_{tag}", scr_loc, (0.003, in_yz[0] + 0.004, in_yz[1] + 0.004),
                                    mfd_rot, uv=(u0, u1, 0.99, 0.01), axis='YZ', mat=mat_cockpit, bevel=0.0))

    # ------------------------------------------------------------------------
    # 4) Panel UFC central, anunciadores LED y paneles auxiliares L/R
    # ------------------------------------------------------------------------
    objs.append(make_box("ufc_housing", (6.192, 0.0, 0.556), (0.044, 0.215, 0.078), (0, -8, 0),
                         uv=UV_UFC, axis='YZ', mat=mat_cockpit, bevel=0.006))
    # 2 perillas rotativas 3D en el UFC (refcabin1)
    add_rotary_knob(objs, "ufc_knob_L", (6.170,  0.056, 0.538), (0, -98, 0), radius=0.012, height=0.015, mat=mat_cockpit)
    add_rotary_knob(objs, "ufc_knob_R", (6.170, -0.056, 0.538), (0, -98, 0), radius=0.012, height=0.015, mat=mat_cockpit)
    # Botones luminosos Master Warning (rojo) y Caution (ambar) flanqueando el UFC
    objs.append(make_box("master_warn_L", (6.174,  0.128, 0.578), (0.018, 0.030, 0.024), (0, -8, 0),
                         uv=UV_RED, axis='YZ', mat=mat_cockpit, bevel=0.003, segs=2))
    objs.append(make_box("master_warn_R", (6.174, -0.128, 0.578), (0.018, 0.030, 0.024), (0, -8, 0),
                         uv=UV_UFC, axis='YZ', mat=mat_cockpit, bevel=0.003, segs=2))

    # Tiras de anunciadores LED bajo la visera sobre MFD L y MFD R
    for side, sname in ((1, "L"), (-1, "R")):
        objs.append(make_box(f"annun_bar_{sname}", (6.194, side * 0.242, 0.584), (0.024, 0.135, 0.026),
                             (0, -10, 0), uv=UV_UFC, axis='YZ', mat=mat_cockpit, bevel=0.004))

    # Panel auxiliar izquierdo (indicadores + perilla rotativa) y derecho (instrumentos + 2 perillas)
    objs.append(make_box("aux_panel_L", (6.208,  0.362, 0.448), (0.022, 0.072, 0.168), (0, -6, 10),
                         uv=UV_CONSOLE, axis='YZ', mat=mat_cockpit, bevel=0.005))
    add_rotary_knob(objs, "aux_L_knob", (6.196, 0.360, 0.388), (0, -96, 10), radius=0.012, height=0.014, mat=mat_cockpit)
    for k in range(5):
        objs.append(make_box(f"aux_L_led_{k}", (6.196, 0.364, 0.435 + k * 0.018), (0.008, 0.026, 0.010),
                             (0, -6, 10), uv=UV_UFC, axis='YZ', mat=mat_cockpit, bevel=0.001, segs=2))

    objs.append(make_box("aux_panel_R", (6.208, -0.362, 0.448), (0.022, 0.072, 0.168), (0, -6, -10),
                         uv=UV_CONSOLE, axis='YZ', mat=mat_cockpit, bevel=0.005))
    add_rotary_knob(objs, "aux_R_knob1", (6.196, -0.360, 0.430), (0, -96, -10), radius=0.013, height=0.015, mat=mat_cockpit)
    add_rotary_knob(objs, "aux_R_knob2", (6.196, -0.360, 0.382), (0, -96, -10), radius=0.013, height=0.015, mat=mat_cockpit)
    objs.append(make_cyl("aux_R_gauge", (6.198, -0.362, 0.492), 0.024, 0.014, (0, 84, -10),
                         segs=20, uv=UV_METAL, mat=mat_cockpit, bevel=0.002))

    # ------------------------------------------------------------------------
    # 5) Conjunto HUD realista (lente colimadora, postes nervados y cristal)
    # ------------------------------------------------------------------------
    # Base esculpida del proyector HUD sobre la visera
    objs.append(make_box("hud_projector_base", (6.285, 0.0, 0.654), (0.165, 0.235, 0.036), (0, 0, 0),
                         uv=UV_DARK, axis='XY', mat=mat_cockpit, bevel=0.008))
    # Lente colimadora circular brillante en el centro de la base del HUD
    objs.append(make_cyl("hud_lens_ring", (6.285, 0.0, 0.674), 0.068, 0.012, (0, 0, 0),
                         segs=28, uv=UV_METAL, mat=mat_cockpit, bevel=0.002))
    objs.append(make_cyl("hud_lens_glass", (6.285, 0.0, 0.676), 0.058, 0.008, (0, 0, 0),
                         segs=28, uv=UV_OPTIC, mat=mat_cockpit))

    # Postes laterales perfilados y nervados (refcabin1)
    for side, sname in ((1, "L"), (-1, "R")):
        post_rings = []
        for t, w_x, w_y in ((0.0, 0.034, 0.020), (0.35, 0.028, 0.018), (0.85, 0.022, 0.015), (1.0, 0.018, 0.013)):
            z = 0.664 + t * 0.195
            x = 6.272 - (z - 0.664) * math.tan(math.radians(17.5))
            y = side * (0.114 - t * 0.002)
            post_rings.append([
                (x + w_x * 0.5, y - w_y * 0.5, z),
                (x + w_x * 0.5, y + w_y * 0.5, z),
                (x - w_x * 0.5, y + w_y * 0.5, z),
                (x - w_x * 0.5, y - w_y * 0.5, z),
            ])
        objs.append(make_loft(f"hud_post_{sname}", post_rings, closed_loop=True, cap_ends=True,
                              uv=UV_DARK, axis='XZ', mat=mat_cockpit, sharp_deg=36.0))
        # Bisagra/anclaje inferior metalico
        objs.append(make_cyl(f"hud_bolt_{sname}", (6.272, side * 0.122, 0.676), 0.008, 0.012, (90, 0, 0),
                             segs=12, uv=UV_METAL, mat=mat_cockpit))
    # Modulo auxiliar lateral izquierdo del HUD (refcabin1)
    objs.append(make_box("hud_side_module", (6.258, 0.132, 0.715), (0.040, 0.022, 0.072), (0, -17.5, 0),
                         uv=UV_DARK, axis='YZ', mat=mat_cockpit, bevel=0.004))

    # Cristal combinador hexagonal biselado del HUD (cockpit_hud_glass.glb)
    bm_h = bmesh.new()
    def hpt(y, z):
        dx = -(z - 0.666) * math.tan(math.radians(17.5))
        return Vector((6.274 + dx, y, z))
    h_poly = [(-0.105, 0.666), (0.105, 0.666), (0.105, 0.842), (0.056, 0.896), (-0.056, 0.896), (-0.105, 0.842)]
    vf = [bm_h.verts.new(hpt(y, z) + Vector(( 0.0025, 0, 0))) for (y, z) in h_poly]
    vb = [bm_h.verts.new(hpt(y, z) + Vector((-0.0025, 0, 0))) for (y, z) in h_poly]
    bm_h.faces.new(vf)
    bm_h.faces.new(list(reversed(vb)))
    for i in range(len(h_poly)):
        inext = (i + 1) % len(h_poly)
        bm_h.faces.new((vf[i], vb[i], vb[inext], vf[inext]))
    bmesh.ops.recalc_face_normals(bm_h, faces=bm_h.faces)
    me_h = bpy.data.meshes.new("hud_glass")
    bm_h.to_mesh(me_h)
    bm_h.free()
    hud_glass = bpy.data.objects.new("hud_glass", me_h)
    bpy.context.collection.objects.link(hud_glass)
    hud_glass.data.materials.append(mat_hud)
    apply_smooth(hud_glass, sharp_deg=35.0)
    set_uv_box(hud_glass, *UV_OPTIC, axis='YZ')

    # ------------------------------------------------------------------------
    # 6) Arco de cupula 56-seg + asas laterales + consola superior + espejo
    # ------------------------------------------------------------------------
    n_arc = 56
    arch_rings = []
    # Seccion hexagonal biselada de 6 puntos (aspecto real de estructura fresada)
    sec_local = [
        ( 0.028, -0.015),
        ( 0.022,  0.022),
        (-0.022,  0.024),
        (-0.030,  0.006),
        (-0.024, -0.018),
        ( 0.014, -0.020),
    ]
    for i in range(n_arc + 1):
        a = math.pi * i / n_arc
        y = 0.506 * math.cos(a)
        z = 0.525 + 0.505 * (math.sin(a) ** 0.85)
        x = 6.205 - 0.145 * math.sin(a)
        ny = math.cos(a)
        nz = math.sin(a)
        ring = []
        for dx, dr in sec_local:
            ring.append((x + dx, y + ny * dr, z + nz * dr))
        arch_rings.append(ring)
    objs.append(make_loft("canopy_arch_main", arch_rings, closed_loop=True, cap_ends=True,
                          uv=UV_DARK, axis='YZ', mat=mat_cockpit, sharp_deg=44.0))

    # Asas / ventanillas laterales integradas en el arco (icónicas de refcabin1.jpg!)
    for side, sname in ((1, "L"), (-1, "R")):
        handle_pts = []
        for k in range(13):
            t = k / 12.0
            a = math.radians(16.0 + t * 34.0) if side == 1 else math.radians(164.0 - t * 34.0)
            # Curva hacia adentro del arco formando el asa ovalada
            inward = 0.068 * math.sin(math.pi * t)
            y = (0.506 - inward) * math.cos(a)
            z = 0.525 + (0.505 - inward) * (math.sin(a) ** 0.85)
            x = 6.185 - 0.145 * math.sin(a) - 0.010 * math.sin(math.pi * t)
            handle_pts.append((x, y, z))
        objs.append(make_tube_path(f"canopy_grab_bar_{sname}", handle_pts, 0.011, segs=12,
                                   uv=UV_DARK, axis='YZ', mat=mat_cockpit))

    # Consola superior trapezoidal integrada en la corona del arco + 5 interruptores 3D
    objs.append(make_box("overhead_console", (6.058, 0.0, 1.008), (0.072, 0.255, 0.044), (0, 10, 0),
                         uv=UV_DARK, axis='YZ', mat=mat_cockpit, bevel=0.007))
    objs.append(make_box("overhead_face", (6.020, 0.0, 1.002), (0.008, 0.228, 0.032), (0, 10, 0),
                         uv=UV_UFC, axis='YZ', mat=mat_cockpit, bevel=0.002, segs=2))
    for i in range(5):
        sy = -0.088 + i * 0.044
        add_toggle_switch(objs, f"ovh_sw_{i}", (6.018, sy, 0.996), (0, -80, 0),
                          tilt_x_deg=(-16.0 if i % 2 == 0 else 16.0), mat=mat_cockpit)

    # Espejo / sensor optico redondo articulado a la derecha de la corona (refcabin1)
    objs.append(make_tube_path("mirror_arm",
                               [(6.060, -0.145, 0.995), (6.052, -0.150, 0.968), (6.046, -0.152, 0.946)],
                               0.007, segs=10, uv=UV_METAL, mat=mat_cockpit))
    objs.append(make_cyl("mirror_housing", (6.048, -0.152, 0.940), 0.034, 0.028, (0, 96, -8),
                         segs=24, uv=UV_DARK, mat=mat_cockpit, bevel=0.004))
    objs.append(make_cyl("mirror_lens", (6.033, -0.152, 0.939), 0.027, 0.006, (0, 96, -8),
                         segs=24, uv=UV_OPTIC, mat=mat_cockpit))

    # ------------------------------------------------------------------------
    # 7) Consolas laterales de dos niveles + instrumentos fisicos 3D reales
    # ------------------------------------------------------------------------
    # Base estructural de ambas consolas (nivel horizontal inferior + nivel lateral inclinado)
    for side, sname in ((1, "L"), (-1, "R")):
        # Nivel horizontal inferior (donde apoya el acelerador a izq y botones a der)
        objs.append(make_box(f"console_low_{sname}", (5.64, side * 0.365, 0.225), (1.18, 0.215, 0.145),
                             (side * -10, 0, 0), uv=UV_SLATE, axis='XY', mat=mat_cockpit, bevel=0.010))
        # Nivel lateral inclinado (hacia la pared de la banera, mirando al piloto)
        objs.append(make_box(f"console_side_{sname}", (5.64, side * 0.455, 0.355), (1.16, 0.175, 0.068),
                             (side * -54, 0, 0), uv=UV_SLATE, axis='XY', mat=mat_cockpit, bevel=0.008))

    # --- CONSOLA IZQUIERDA (+Y): Cuadrante de acelerador + paneles de radio/motores ---
    # Cuadrante elevado y ranurado del doble acelerador AL-41F1 (alineado al pivote 5.68, +0.39, 0.26)
    objs.append(make_box("throttle_quad_box", (5.71, 0.375, 0.305), (0.285, 0.165, 0.044), (-10, 0, 0),
                         uv=UV_QUAD, axis='XY', mat=mat_cockpit, bevel=0.006))
    # Rieles metalicos flanqueando el cuadrante
    for dy in (-0.068, 0.068):
        objs.append(make_box(f"thr_rail_{dy:.2f}", (5.71, 0.375 + dy, 0.326), (0.255, 0.012, 0.014), (-10, 0, 0),
                             uv=UV_METAL, axis='XY', mat=mat_cockpit, bevel=0.002, segs=2))

    # Sub-panel delantero izquierdo (antes del acelerador)
    objs.append(make_box("l_panel_fwd", (6.01, 0.365, 0.305), (0.21, 0.175, 0.016), (-10, -8, 0),
                         uv=UV_CONSOLE, axis='XY', mat=mat_cockpit, bevel=0.003))
    add_rotary_knob(objs, "l_fwd_knob", (6.03, 0.355, 0.316), (-10, -8, 0), radius=0.015, height=0.016, mat=mat_cockpit)
    add_toggle_switch(objs, "l_fwd_sw1", (5.96, 0.335, 0.312), (-10, -8, 0), mat=mat_cockpit, guarded=True)
    add_toggle_switch(objs, "l_fwd_sw2", (5.96, 0.385, 0.318), (-10, -8, 0), mat=mat_cockpit)

    # Sub-panel trasero izquierdo (detras del acelerador)
    objs.append(make_box("l_panel_aft", (5.36, 0.365, 0.296), (0.34, 0.178, 0.016), (-10, 0, 0),
                         uv=UV_CONSOLE, axis='XY', mat=mat_cockpit, bevel=0.003))
    for i, xk in enumerate((5.46, 5.38, 5.29)):
        add_rotary_knob(objs, f"l_aft_knob_{i}", (xk, 0.345, 0.304), (-10, 0, 0), radius=0.013, height=0.015, mat=mat_cockpit)
        add_toggle_switch(objs, f"l_aft_sw_{i}", (xk, 0.398, 0.312), (-10, 0, 0),
                          tilt_x_deg=(18.0 if i != 1 else -18.0), mat=mat_cockpit)

    # Sub-panel inclinado lateral izquierdo (radio/navegacion con perillas grandes, refcabin1)
    objs.append(make_box("l_side_panel_1", (5.84, 0.448, 0.375), (0.36, 0.135, 0.014), (-54, 0, 0),
                         uv=UV_CONSOLE, axis='XY', mat=mat_cockpit, bevel=0.003))
    objs.append(make_box("l_side_panel_2", (5.42, 0.448, 0.375), (0.38, 0.135, 0.014), (-54, 0, 0),
                         uv=UV_CONSOLE, axis='XY', mat=mat_cockpit, bevel=0.003))
    for i, xk in enumerate((5.94, 5.82, 5.71, 5.52, 5.38, 5.28)):
        add_rotary_knob(objs, f"l_side_k_{i}", (xk, 0.436, 0.372), (-54, 0, 0), radius=0.014, height=0.016, mat=mat_cockpit)
    add_toggle_switch(objs, "l_side_guard1", (5.88, 0.456, 0.402), (-54, 0, 0), mat=mat_cockpit, guarded=True)
    add_toggle_switch(objs, "l_side_sw1", (5.76, 0.456, 0.402), (-54, 0, 0), mat=mat_cockpit)

    # --- CONSOLA DERECHA (-Y): Radar, armas, sistemas y contramedidas ---
    # Sub-panel delantero derecho (selector radar + boton rojo)
    objs.append(make_box("r_panel_fwd", (5.98, -0.365, 0.305), (0.28, 0.178, 0.016), (10, -6, 0),
                         uv=UV_CONSOLE, axis='XY', mat=mat_cockpit, bevel=0.003))
    add_rotary_knob(objs, "r_radar_sel", (6.02, -0.355, 0.316), (10, -6, 0), radius=0.018, height=0.018, mat=mat_cockpit)
    objs.append(make_box("r_arm_btn", (5.92, -0.390, 0.318), (0.028, 0.028, 0.014), (10, -6, 0),
                         uv=UV_RED, axis='XY', mat=mat_cockpit, bevel=0.002, segs=2))
    add_toggle_switch(objs, "r_arm_sw1", (5.92, -0.340, 0.312), (10, -6, 0), mat=mat_cockpit, guarded=True)

    # Sub-panel medio derecho (matriz de botones iluminados + perillas, refcabin1)
    objs.append(make_box("r_panel_mid", (5.60, -0.365, 0.298), (0.42, 0.180, 0.016), (10, 0, 0),
                         uv=UV_CONSOLE, axis='XY', mat=mat_cockpit, bevel=0.003))
    for r in range(3):
        for c in range(3):
            buv = UV_RED if (r == 1 and c == 0) else (UV_UFC if (r == 0 and c == 2) else UV_RUBBER)
            objs.append(make_box(f"r_mid_btn_{r}_{c}",
                                 (5.74 - r * 0.052, -0.320 - c * 0.044, 0.308 + c * 0.007),
                                 (0.026, 0.026, 0.012), (10, 0, 0),
                                 uv=buv, axis='XY', mat=mat_cockpit, bevel=0.002, segs=2))
    for i, yk in enumerate((-0.325, -0.370, -0.415)):
        add_rotary_knob(objs, f"r_mid_k_{i}", (5.47, yk, 0.304 + i * 0.007), (10, 0, 0),
                        radius=0.013, height=0.015, mat=mat_cockpit)

    # Sub-paneles inclinados laterales derechos (interruptores de palanca + perillas)
    objs.append(make_box("r_side_panel_1", (5.84, -0.448, 0.375), (0.36, 0.135, 0.014), (54, 0, 0),
                         uv=UV_CONSOLE, axis='XY', mat=mat_cockpit, bevel=0.003))
    objs.append(make_box("r_side_panel_2", (5.42, -0.448, 0.375), (0.38, 0.135, 0.014), (54, 0, 0),
                         uv=UV_CONSOLE, axis='XY', mat=mat_cockpit, bevel=0.003))
    for i, xs in enumerate((5.94, 5.86, 5.78, 5.54, 5.44, 5.34)):
        add_toggle_switch(objs, f"r_side_sw_{i}", (xs, -0.438, 0.372), (54, 0, 0),
                          tilt_x_deg=(20.0 if i % 2 == 0 else -18.0), mat=mat_cockpit)
    for i, xk in enumerate((5.90, 5.74, 5.50, 5.32)):
        add_rotary_knob(objs, f"r_side_k_{i}", (xk, -0.454, 0.402), (54, 0, 0),
                        radius=0.012, height=0.014, mat=mat_cockpit)
    objs.append(make_cyl("r_emerg_btn", (5.68, -0.442, 0.386), 0.014, 0.016, (54, 0, 0),
                         segs=16, uv=UV_RED, mat=mat_cockpit, bevel=0.002))

    # ------------------------------------------------------------------------
    # 8) Asiento eyectable K-36D-5 esculpido (refcabin1 y refcabin2)
    # ------------------------------------------------------------------------
    # Estructura base del asiento
    objs.append(make_box("seat_frame", (5.24, 0.0, 0.135), (0.48, 0.46, 0.11), (0, -6, 0),
                         uv=UV_DARK, axis='XY', mat=mat_cockpit, bevel=0.016))
    # Dos musleras acolchadas redondeadas (tejido oliva, dejando hueco central para el asa)
    for side, sname in ((1, "L"), (-1, "R")):
        thigh_rings = []
        for x, w_y, h_z, z_c in (
            (5.05, 0.088, 0.044, 0.195),
            (5.26, 0.092, 0.050, 0.212),
            (5.48, 0.086, 0.048, 0.232),
            (5.56, 0.068, 0.036, 0.235),
        ):
            ring = []
            for k in range(14):
                a = 2.0 * math.pi * k / 14
                ring.append((x, side * 0.132 + math.cos(a) * w_y, z_c + math.sin(a) * h_z))
            thigh_rings.append(ring)
        objs.append(make_loft(f"seat_cushion_{sname}", thigh_rings, closed_loop=True, cap_ends=True,
                              uv=UV_FABRIC, axis='XY', mat=mat_cockpit, sharp_deg=65.0))
        # Laterales blindados del asiento + palancas de emergencia
        objs.append(make_box(f"seat_side_{sname}", (5.26, side * 0.238, 0.265), (0.44, 0.036, 0.145),
                             (0, -6, 0), uv=UV_DARK, axis='XZ', mat=mat_cockpit, bevel=0.008))

    # Asa de eyeccion tubular curvada amarilla/negra entre las piernas (icónica de refcabin1!)
    eject_pts = [
        (5.49,  0.072, 0.185),
        (5.545, 0.070, 0.235),
        (5.565, 0.048, 0.258),
        (5.570, 0.000, 0.262),
        (5.565, -0.048, 0.258),
        (5.545, -0.070, 0.235),
        (5.49, -0.072, 0.185),
    ]
    objs.append(make_tube_path("eject_handle_loop", eject_pts, 0.0115, segs=14,
                               uv=UV_EJECT, axis='YZ', mat=mat_cockpit))

    # Respaldo anatomico + almohadillas + reposacabezas K-36D-5 + arneses
    objs.append(make_box("seat_back_shell", (4.99, 0.0, 0.49), (0.11, 0.45, 0.62), (0, -18, 0),
                         uv=UV_DARK, axis='YZ', mat=mat_cockpit, bevel=0.022))
    objs.append(make_box("seat_back_pad", (5.04, 0.0, 0.48), (0.06, 0.34, 0.52), (0, -18, 0),
                         uv=UV_FABRIC, axis='YZ', mat=mat_cockpit, bevel=0.020))
    objs.append(make_box("seat_headrest", (4.90, 0.0, 0.85), (0.15, 0.27, 0.21), (0, -14, 0),
                         uv=UV_RUBBER, axis='YZ', mat=mat_cockpit, bevel=0.032))
    # Correas de arnes de hombro + hebilla metalica central
    for side, sname in ((1, "L"), (-1, "R")):
        strap_pts = [
            (4.97, side * 0.11, 0.72),
            (5.05, side * 0.12, 0.54),
            (5.12, side * 0.10, 0.36),
            (5.22, side * 0.05, 0.24),
        ]
        objs.append(make_tube_path(f"harness_{sname}", strap_pts, 0.016, segs=8,
                                   uv=UV_FABRIC, axis='YZ', mat=mat_cockpit))
    objs.append(make_cyl("harness_buckle", (5.24, 0.0, 0.245), 0.028, 0.016, (0, 62, 0),
                         segs=16, uv=UV_METAL, mat=mat_cockpit, bevel=0.002))

    return objs, hud_glass, mfd_screens


# ============================================================================
# Palanca HOTAS Su-57 esculpida (pivote exacto: 5.92, 0.0, 0.16)
# ============================================================================
def build_animated_stick(mat_cockpit):
    pivot = Vector((5.92, 0.0, 0.16))
    parts = []

    # 1) Anillo base atornillado + fuelle de goma con 5 pliegues (loft suave)
    parts.append(make_cyl("stick_base_ring", (5.92, 0.0, 0.168), 0.068, 0.016,
                          segs=24, uv=UV_METAL, mat=mat_cockpit, bevel=0.002))
    boot_rings = []
    n_boot = 24
    for i in range(n_boot + 1):
        t = i / n_boot
        z = 0.175 + t * 0.095
        # 4.5 pliegues tipo acordeon que se estrechan hacia arriba
        r_base = 0.058 * (1.0 - t) + 0.022 * t
        r = r_base + 0.0075 * math.sin(t * 4.5 * 2.0 * math.pi) * (1.0 - 0.35 * t)
        ring = [(5.92 + math.cos(a) * r, math.sin(a) * r, z)
                for a in [2.0 * math.pi * k / 20 for k in range(20)]]
        boot_rings.append(ring)
    parts.append(make_loft("stick_boot", boot_rings, closed_loop=True, cap_ends=True,
                           uv=UV_RUBBER, axis='XZ', mat=mat_cockpit, sharp_deg=70.0))

    # 2) Mastil ergonomico curvado hacia el piloto con seccion ovalada variable
    grip_stations = [
        # (x, y, z, rx, ry)
        (5.920, 0.000, 0.268, 0.020, 0.018),
        (5.915, 0.000, 0.305, 0.023, 0.020),
        (5.902, 0.000, 0.345, 0.026, 0.022),
        (5.890, 0.000, 0.388, 0.028, 0.023),
        (5.882, -0.002, 0.428, 0.031, 0.025),
        (5.880, -0.004, 0.456, 0.036, 0.032),
        (5.886, -0.003, 0.482, 0.034, 0.035),
        (5.894, -0.002, 0.494, 0.022, 0.024),
    ]
    grip_rings = []
    for x, y, z, rx, ry in grip_stations:
        ring = []
        for k in range(20):
            a = 2.0 * math.pi * k / 20
            ring.append((x + math.cos(a) * rx, y + math.sin(a) * ry, z))
        grip_rings.append(ring)
    parts.append(make_loft("stick_grip_ergo", grip_rings, closed_loop=True, cap_ends=True,
                           uv=UV_RUBBER, axis='XZ', mat=mat_cockpit, sharp_deg=65.0))

    # 3) Apoya-palma anatomico lateral inferior (refcabin1 / refcabin2)
    parts.append(make_box("stick_palm_rest", (5.892, -0.026, 0.322), (0.044, 0.036, 0.014), (10, -14, 0),
                          uv=UV_DARK, axis='XY', mat=mat_cockpit, bevel=0.005))

    # 4) Gatillo delantero rojo de 2 etapas (refcabin2)
    parts.append(make_box("stick_trigger", (5.922, 0.0, 0.432), (0.024, 0.012, 0.034), (0, 22, 0),
                          uv=UV_RED, axis='XZ', mat=mat_cockpit, bevel=0.003, segs=2))

    # 5) Controles en la cabeza HOTAS: 3 hat-switches 3D + boton rojo de armas
    # Hat superior izquierdo (trim)
    parts.append(make_cyl("stick_hat1_stem", (5.862, 0.016, 0.474), 0.006, 0.014, (0, -72, 10),
                          segs=12, uv=UV_METAL, mat=mat_cockpit))
    parts.append(make_cyl("stick_hat1_cap", (5.855, 0.017, 0.476), 0.012, 0.009, (0, -72, 10),
                          segs=8, uv=UV_DARK, mat=mat_cockpit, bevel=0.002))
    # Hat superior derecho (sensor / radar)
    parts.append(make_cyl("stick_hat2_stem", (5.862, -0.018, 0.478), 0.006, 0.014, (0, -72, -10),
                          segs=12, uv=UV_METAL, mat=mat_cockpit))
    parts.append(make_cyl("stick_hat2_cap", (5.855, -0.019, 0.480), 0.011, 0.009, (0, -72, -10),
                          segs=12, uv=UV_RUBBER, mat=mat_cockpit, bevel=0.002))
    # Boton rojo de lanzamiento de armas (centro-izquierda superior)
    parts.append(make_cyl("stick_weapon_red", (5.868, 0.002, 0.492), 0.009, 0.014, (0, -52, 0),
                          segs=14, uv=UV_RED, mat=mat_cockpit, bevel=0.002))
    # Hat lateral para el pulgar
    parts.append(make_cyl("stick_thumb_hat", (5.882, 0.026, 0.432), 0.010, 0.014, (82, 0, 0),
                          segs=10, uv=UV_DARK, mat=mat_cockpit, bevel=0.002))

    bpy.ops.object.select_all(action='DESELECT')
    for o in parts:
        o.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    stick = bpy.context.active_object
    stick.name = "cockpit_stick"
    for v in stick.data.vertices:
        v.co -= pivot
    return stick, pivot


# ============================================================================
# Doble acelerador AL-41F1 esculpido (pivote exacto: 5.68, +0.39, 0.26)
# ============================================================================
def build_animated_throttle(mat_cockpit):
    pivot = Vector((5.68, 0.39, 0.26))
    parts = []

    for side_off, tag in ((0.032, "L"), (-0.032, "R")):
        yc = 0.39 + side_off
        # Brazo curvo aerodinamico emergiendo de la ranura del cuadrante
        arm_pts = [
            (5.680, yc, 0.260),
            (5.676, yc, 0.305),
            (5.684, yc, 0.352),
            (5.704, yc, 0.396),
            (5.716, yc, 0.422),
        ]
        parts.append(make_tube_path(f"thr_arm_{tag}", arm_pts, [0.012, 0.011, 0.010, 0.010, 0.011],
                                    segs=12, uv=UV_METAL, mat=mat_cockpit))

        # Empunadura ergonomica redondeada (loft horizontal a lo largo de Y)
        grip_rings = []
        y_segs = [(-0.028, 0.016, 0.016), (-0.022, 0.026, 0.024), (0.0, 0.029, 0.026),
                  (0.022, 0.026, 0.024), (0.028, 0.016, 0.016)]
        for dy, rx, rz in y_segs:
            ring = []
            for k in range(18):
                a = 2.0 * math.pi * k / 18
                ring.append((5.722 + math.cos(a) * rx, yc + dy, 0.432 + math.sin(a) * rz))
            grip_rings.append(ring)
        parts.append(make_loft(f"thr_grip_{tag}", grip_rings, closed_loop=True, cap_ends=True,
                               uv=UV_RUBBER, axis='XY', mat=mat_cockpit, sharp_deg=65.0))

    # Boton rojo de pulgar y hat-switch en la empunadura interior (refcabin1 / refcabin2)
    parts.append(make_cyl("thr_red_btn", (5.724, 0.326, 0.434), 0.010, 0.014, (90, 0, 0),
                          segs=14, uv=UV_RED, mat=mat_cockpit, bevel=0.002))
    parts.append(make_cyl("thr_hat_sw", (5.744, 0.356, 0.440), 0.009, 0.012, (0, 75, 0),
                          segs=10, uv=UV_METAL, mat=mat_cockpit, bevel=0.002))

    bpy.ops.object.select_all(action='DESELECT')
    for o in parts:
        o.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    thr = bpy.context.active_object
    thr.name = "cockpit_throttle"
    for v in thr.data.vertices:
        v.co -= pivot
    return thr, pivot


# ============================================================================
# Exportacion GLB
# ============================================================================
def export_glb(objs, path, join_meshes=True):
    bpy.ops.object.select_all(action='DESELECT')
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    if join_meshes and len(objs) > 1:
        # Aplicar modificadores (Bevel/EdgeSplit) y unir en 1 solo draw call
        bpy.ops.object.convert(target='MESH')
        bpy.ops.object.join()
    bpy.ops.export_scene.gltf(
        filepath=path,
        export_format='GLB',
        use_selection=True,
        export_yup=True,
        export_apply=True,
        export_normals=True,
        export_texcoords=True,
        export_materials='NONE',
    )


def main():
    clear_scene()
    alb_path = os.path.join(OUT_DIR, "cockpit_albedo.png")
    emi_path = os.path.join(OUT_DIR, "cockpit_emissive.png")
    generate_cockpit_textures(alb_path, emi_path, size=2048)

    mat_cockpit = bpy.data.materials.new("CockpitMat")
    mat_hud = bpy.data.materials.new("HudGlass")

    static_objs, hud_glass, mfd_screens = build_static_cockpit(mat_cockpit, mat_hud)
    stick, _ = build_animated_stick(mat_cockpit)
    thr, _ = build_animated_throttle(mat_cockpit)

    export_glb(static_objs, os.path.join(OUT_DIR, "cockpit.glb"))
    export_glb([hud_glass], os.path.join(OUT_DIR, "cockpit_hud_glass.glb"))
    export_glb(mfd_screens, os.path.join(OUT_DIR, "cockpit_mfds.glb"))
    export_glb([stick], os.path.join(OUT_DIR, "cockpit_stick.glb"))
    export_glb([thr], os.path.join(OUT_DIR, "cockpit_throttle.glb"))

    print(f"SUCCESS: Exported Iteration 3 high-detail Su-57 cockpit GLBs + 2K textures to {OUT_DIR}")


if __name__ == "__main__":
    main()
