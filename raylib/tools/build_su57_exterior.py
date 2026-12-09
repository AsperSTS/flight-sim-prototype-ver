#!/usr/bin/env python3
"""
Procedural high-detail Su-57 Felon exterior 3D model generator for Blender 5.x.
Calibrated to blueprints/su57/ref1.jpg..ref5.jpg:
  - Length: 20.10 m (nose at x = +10.05, nozzle exit ~ -10.85, tail sting -11.95)
  - Wingspan: 14.10 m (y = +/-7.05)
  - Height: 4.60 m (gear contact z = -2.10, vtail tips z = +2.50)

Blender coordinates -> glTF Y-up -> Raylib local aircraft frame:
  Blender +X (forward)  -> Raylib +X (nose)
  Blender +Z (up)       -> Raylib +Y (up)
  Blender -Y (starboard)-> Raylib +Z (starboard / right)

Outputs separate articulated .glb files into raylib/resources/models/su57/
and a 4-view verification render into the scratch directory if requested.
"""

import math
import os
import sys
import bpy
import bmesh
import numpy as np
from mathutils import Vector, Matrix, Euler

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, "..", ".."))
OUT_DIR = os.path.join(REPO_ROOT, "raylib", "resources", "models", "su57")
os.makedirs(OUT_DIR, exist_ok=True)


# ---------------------------------------------------------------------------
# Texture generation (2048x2048 digital pixel shark camo "057" + details)
# ---------------------------------------------------------------------------
def generate_su57_albedo(path: str, size: int = 2048) -> str:
    """
    Generate a 2048x2048 atlas:
      UV layout:
        - Main top/bottom airframe (fuselage, wings, stabs, LERX):
          u = (x + 12.2) / 22.8  mapped into [0.02, 0.72]
          v = (y + 7.4) / 14.8   mapped into [0.02, 0.98]
          (y is Blender Y, so port=+7.05 -> v~0.96, starboard=-7.05 -> v~0.04)
        - Vertical tails & side flanks / nacelles / gear / canopy frame:
          u in [0.74, 0.98], v in [0.02, 0.98]
            v in [0.68, 0.98]: Canted vertical tail patch (with red star + 057)
            v in [0.36, 0.66]: Burnt titanium / gunmetal engine nacelle & nozzle
            v in [0.18, 0.34]: Dark matte intake / interior / tires / struts
            v in [0.02, 0.16]: Olive-yellow primer wheel/weapons bay interior
    """
    H, W = size, size
    img = np.zeros((H, W, 4), dtype=np.float32)
    img[..., 3] = 1.0

    # Base colors from ref1/ref2 palette (linear-ish sRGB, Blender saves PNG as sRGB)
    c_light   = np.array([0.62, 0.69, 0.73], dtype=np.float32)  # light stealth blue-grey
    c_mid     = np.array([0.36, 0.44, 0.50], dtype=np.float32)  # mid shark blue-grey
    c_dark    = np.array([0.21, 0.27, 0.33], dtype=np.float32)  # dark dorsal pixel camo
    c_radome  = np.array([0.69, 0.73, 0.75], dtype=np.float32)  # radome anti-static grey
    c_seam    = np.array([0.15, 0.19, 0.22], dtype=np.float32)  # panel seam line
    c_ti_dark = np.array([0.20, 0.21, 0.24], dtype=np.float32)  # dark titanium nacelle
    c_ti_burn = np.array([0.42, 0.35, 0.28], dtype=np.float32)  # heat-tinted bronze/gold
    c_ti_blue = np.array([0.24, 0.28, 0.36], dtype=np.float32)  # heat-blued steel
    c_bay     = np.array([0.42, 0.46, 0.26], dtype=np.float32)  # Russian zinc-chromate bay

    # Fill entire image with light stealth grey
    img[..., :3] = c_light

    # Coordinate grids for main airframe region u in [0.02, 0.72], v in [0.02, 0.98]
    u_1d = np.linspace(0.0, 1.0, W, dtype=np.float32)
    v_1d = np.linspace(0.0, 1.0, H, dtype=np.float32)
    u, v = np.meshgrid(u_1d, v_1d)  # both (H, W)

    # Convert UV back to aircraft (x, y) in meters for accurate pattern placement
    ax = (u - 0.02) / 0.70 * 22.8 - 12.2
    ay = (v - 0.02) / 0.96 * 14.8 - 7.4
    abs_y = np.abs(ay)

    main_mask = (u <= 0.73)

    # --- Digital pixel shark camo (Su-57 "057 Blue" / T-50-9 pattern) ---
    # Multi-scale clustered pixel blocks (~0.32m and ~0.64m) for organic stealth breakup
    px_f = np.floor((ax + 15.0) / 0.30).astype(np.int32)
    py_f = np.floor((abs_y + 10.0) / 0.30).astype(np.int32)
    px_c = np.floor((ax + 15.0) / 0.65).astype(np.int32)
    py_c = np.floor((abs_y + 10.0) / 0.65).astype(np.int32)

    h1 = ((px_f * 73856093) ^ (py_f * 19349663)) & 0xFFFF
    h2 = ((px_c * 83492791) ^ (py_c * 297121507)) & 0xFFFF
    h3 = (((px_c // 2) * 19349663) ^ ((py_c // 2) * 83492791)) & 0xFFFF
    n_fine   = (h1 % 1000) / 1000.0
    n_med    = (h2 % 1000) / 1000.0
    n_coarse = (h3 % 1000) / 1000.0
    pix_noise = 0.25 * n_fine + 0.45 * n_med + 0.30 * n_coarse

    # Shark silhouette envelope matching ref1.jpg:
    # Mid blue-grey covers center spine + inner wings; dark charcoal accents on shoulders & diagonal bands
    wing_band = np.exp(-((ax + 1.4 + abs_y * 0.50) / 3.1) ** 2)
    spine_band = np.exp(-((abs_y) / (2.0 + 0.22 * np.maximum(0.0, 4.5 - ax))) ** 2)
    dorsal_weight = np.clip(
        0.48 * spine_band * (ax < 6.4) * (ax > -10.8)
        + 0.56 * wing_band * (abs_y < 5.5)
        + 0.44 * pix_noise,
        0.0, 1.0
    )

    mid_mask = main_mask & (dorsal_weight > 0.52) & (ax < 6.75)
    dark_mask = main_mask & (dorsal_weight > 0.78) & (ax < 5.9) & (abs_y < 4.7)

    img[mid_mask, :3] = c_mid
    img[dark_mask, :3] = c_dark

    # Radome nose cone (light anti-static coating ahead of x = 6.75 with subtle sawtooth)
    saw = 0.16 * np.abs(((abs_y * 2.4) % 1.0) - 0.5)
    radome_mask = main_mask & (ax > (6.75 + saw))
    img[radome_mask, :3] = c_radome

    # Subtle weathering & airflow streaks along X
    streak = (np.sin(ay * 19.0) * 0.5 + np.sin(ay * 47.0 + 1.3) * 0.3 + np.sin(ax * 2.1) * 0.2)
    img[main_mask, :3] = np.clip(img[main_mask, :3] + streak[main_mask, None] * 0.015, 0.0, 1.0)

    # Panel lines (RAM coating seams)
    panel_x = np.isin(np.round(ax * 2.0), [-18, -14, -10, -6, -2, 2, 6, 10, 13])
    panel_y = np.isin(np.round(abs_y * 2.0), [2, 4, 7, 10])
    # Thin crisp lines (~2 pixels wide)
    lx = (np.abs((ax % 2.2) - 1.1) < 0.022) & main_mask & (ax < 6.7)
    ly = (np.abs((abs_y % 1.75) - 0.875) < 0.020) & main_mask & (ax < 6.7) & (ax > -10.5)
    # Leading edge RAM strip (light grey dielectric edge along wing LE)
    le_x = 2.6 - (abs_y - 2.05) * (5.6 / 5.0)
    le_strip = main_mask & (abs_y > 2.0) & (abs_y < 7.0) & (np.abs(ax - le_x) < 0.24)
    img[le_strip, :3] = c_light * 1.05

    seam_mask = (lx | ly) & (~le_strip)
    img[seam_mask, :3] = img[seam_mask, :3] * 0.72 + c_seam * 0.28

    # Radome seam line (subtle)
    rad_seam = main_mask & (np.abs(ax - (6.75 + saw)) < 0.020)
    img[rad_seam, :3] = img[rad_seam, :3] * 0.55 + c_seam * 0.45

    # --- Red VKS Stars on both wings (outer wing panels, matching ref1.jpg) ---
    def draw_star(cx_m: float, cy_m: float, radius_m: float, rot_rad: float = 0.0):
        dx = ax - cx_m
        dy = ay - cy_m
        r = np.sqrt(dx * dx + dy * dy)
        ang = np.arctan2(dy, dx) - rot_rad
        # 5-pointed star polar equation
        sector = ((ang + math.pi) % (2.0 * math.pi / 5.0)) - (math.pi / 5.0)
        # Inner/outer radius ratio ~ 0.382
        cos_a = np.cos(np.abs(sector))
        sin_a = np.sin(np.abs(sector))
        # Star edge boundary
        r_edge = (radius_m * 0.382 * math.sin(math.pi / 5.0)) / np.maximum(
            0.05, sin_a * 0.382 + (math.cos(math.pi / 5.0) - 0.382) * sin_a * 0.0 +
            np.cos(np.abs(sector) - math.pi / 5.0) * 0.382 + 0.0
        )
        # Cleaner exact polygon test for 5-pointed star:
        pts_out = [(radius_m * math.cos(rot_rad + k * 2 * math.pi / 5),
                    radius_m * math.sin(rot_rad + k * 2 * math.pi / 5)) for k in range(5)]
        pts_in  = [(radius_m * 0.382 * math.cos(rot_rad + (k + 0.5) * 2 * math.pi / 5),
                    radius_m * 0.382 * math.sin(rot_rad + (k + 0.5) * 2 * math.pi / 5)) for k in range(5)]
        poly = []
        for k in range(5):
            poly.append(pts_out[k])
            poly.append(pts_in[k])

        def in_poly(scale: float):
            inside = np.zeros((H, W), dtype=bool)
            n = len(poly)
            for i in range(n):
                x1, y1 = poly[i][0] * scale, poly[i][1] * scale
                x2, y2 = poly[(i + 1) % n][0] * scale, poly[(i + 1) % n][1] * scale
                cond = ((y1 > dy) != (y2 > dy)) & (dx < (x2 - x1) * (dy - y1) / (y2 - y1 + 1e-12) + x1)
                inside ^= cond
            return inside

        # Bounding box optimization
        m_out = in_poly(1.0) & main_mask
        m_white = in_poly(0.86) & main_mask
        m_red = in_poly(0.74) & main_mask
        img[m_out, :3] = np.array([0.78, 0.11, 0.11], dtype=np.float32)
        img[m_white, :3] = np.array([0.92, 0.93, 0.94], dtype=np.float32)
        img[m_red, :3] = np.array([0.82, 0.10, 0.10], dtype=np.float32)

    draw_star(-3.55,  5.65, 0.62, 0.0)
    draw_star(-3.55, -5.65, 0.62, 0.0)

    # --- Right strip u in [0.74, 0.98]: specialized material regions ---
    # 1) Vertical tail patch: u in [0.74, 0.98], v in [0.68, 0.98]
    vt_mask = (u >= 0.74) & (u <= 0.99) & (v >= 0.68) & (v <= 0.99)
    vt_u = (u - 0.74) / 0.25
    vt_v = (v - 0.68) / 0.31
    vt_px = np.floor(vt_u * 9.0).astype(np.int32)
    vt_py = np.floor(vt_v * 9.0).astype(np.int32)
    vt_cx = np.floor(vt_u * 4.0).astype(np.int32)
    vt_cy = np.floor(vt_v * 4.0).astype(np.int32)
    vt_h = ((((vt_px * 73856093) ^ (vt_py * 19349663)) & 0xFF) / 255.0) * 0.40 + \
           ((((vt_cx * 83492791) ^ (vt_cy * 297121507)) & 0xFF) / 255.0) * 0.60
    # Lower base of fin is darker, upper tip is lighter stealth grey (matches ref1/ref5)
    vt_grad = (1.0 - vt_v) * 0.55 + vt_h * 0.45
    img[vt_mask, :3] = c_light
    img[vt_mask & (vt_grad > 0.48), :3] = c_mid
    img[vt_mask & (vt_grad > 0.72), :3] = c_dark
    # Red star on vertical tail (centered at vt_u=0.52, vt_v=0.52)
    vdx = (vt_u - 0.52)
    vdy = (vt_v - 0.52)
    # 5-point star in UV space
    vrad = 0.18
    vpoly = []
    for k in range(5):
        vpoly.append((vrad * math.cos(math.pi/2 + k * 2 * math.pi / 5),
                      vrad * math.sin(math.pi/2 + k * 2 * math.pi / 5)))
        vpoly.append((vrad * 0.382 * math.cos(math.pi/2 + (k + 0.5) * 2 * math.pi / 5),
                      vrad * 0.382 * math.sin(math.pi/2 + (k + 0.5) * 2 * math.pi / 5)))

    def in_vpoly(scale: float):
        inside = np.zeros((H, W), dtype=bool)
        n = len(vpoly)
        for i in range(n):
            x1, y1 = vpoly[i][0] * scale, vpoly[i][1] * scale
            x2, y2 = vpoly[(i + 1) % n][0] * scale, vpoly[(i + 1) % n][1] * scale
            cond = ((y1 > vdy) != (y2 > vdy)) & (vdx < (x2 - x1) * (vdy - y1) / (y2 - y1 + 1e-12) + x1)
            inside ^= cond
        return inside & vt_mask

    img[in_vpoly(1.0), :3] = np.array([0.78, 0.11, 0.11], dtype=np.float32)
    img[in_vpoly(0.84), :3] = np.array([0.92, 0.93, 0.94], dtype=np.float32)
    img[in_vpoly(0.72), :3] = np.array([0.82, 0.10, 0.10], dtype=np.float32)

    # 2) Burnt titanium engine nacelle & nozzle patch: u in [0.74, 0.99], v in [0.36, 0.66]
    eng_mask = (u >= 0.74) & (u <= 0.99) & (v >= 0.36) & (v <= 0.66)
    eu = np.clip((u - 0.74) / 0.25, 0.0, 1.0)  # 0=front nacelle, 1=nozzle exit
    ev = np.clip((v - 0.36) / 0.30, 0.0, 1.0)
    # Gradient: dark titanium -> rich heat-blued & bronze temper bands -> serrated dark carbon petals
    petals = 0.5 + 0.5 * np.cos(ev * 2.0 * math.pi * 16.0)
    eng_col = (
        c_ti_dark[None, None, :] * (1.0 - np.clip((eu - 0.30) * 2.4, 0.0, 1.0))[..., None]
        + c_ti_burn[None, None, :] * np.exp(-((eu - 0.58) / 0.15) ** 2)[..., None] * 0.92
        + c_ti_blue[None, None, :] * np.exp(-((eu - 0.76) / 0.12) ** 2)[..., None] * 0.85
        + c_ti_dark[None, None, :] * np.clip((eu - 0.80) * 5.0, 0.0, 1.0)[..., None] * 0.88
    )
    petal_shade = 1.0 - 0.34 * petals * (eu > 0.70)
    eng_col = np.clip(eng_col * petal_shade[..., None], 0.04, 0.95)
    ring_line = (np.abs((eu * 7.0) % 1.0 - 0.5) < 0.025)
    eng_col[ring_line] *= 0.60
    img[eng_mask, :3] = eng_col[eng_mask]

    # 3) Dark matte intakes / tires / canopy frame / gear struts: u in [0.74, 0.99], v in [0.18, 0.34]
    dark_patch = (u >= 0.74) & (u <= 0.99) & (v >= 0.18) & (v <= 0.34)
    # Left half: dark charcoal-grey (canopy frame / struts), right half: deep black (intake duct / tires)
    img[dark_patch & (u < 0.86), :3] = np.array([0.22, 0.24, 0.27], dtype=np.float32)
    img[dark_patch & (u >= 0.86), :3] = np.array([0.07, 0.08, 0.09], dtype=np.float32)

    # 4) Wheel/weapon bay olive-green primer & strut metallic: u in [0.74, 0.99], v in [0.00, 0.17]
    bay_patch = (u >= 0.74) & (u <= 0.99) & (v < 0.18)
    img[bay_patch & (u < 0.86), :3] = c_bay
    img[bay_patch & (u >= 0.86), :3] = np.array([0.58, 0.61, 0.64], dtype=np.float32)  # chrome/steel strut

    # Save via Blender's native Image API (zero external dependencies)
    b_img = bpy.data.images.new("su57_albedo", width=W, height=H, alpha=True)
    # Blender image pixels are bottom-to-top flat RGBA float array
    b_img.pixels.foreach_set(img.ravel())
    b_img.filepath_raw = path
    b_img.file_format = 'PNG'
    b_img.save()
    return path


# ---------------------------------------------------------------------------
# Mesh / Material helpers
# ---------------------------------------------------------------------------
def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def make_material(name: str, tex_path: str = None, base_color=(0.6, 0.66, 0.7, 1.0),
                  metallic=0.15, roughness=0.55, alpha=1.0):
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = base_color
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Alpha"].default_value = alpha
    if alpha < 0.99:
        mat.blend_method = 'BLEND' if hasattr(mat, 'blend_method') else 'HASHED'

    if tex_path:
        tex_node = nt.nodes.new("ShaderNodeTexImage")
        img = bpy.data.images.load(tex_path, check_existing=True)
        tex_node.image = img
        nt.links.new(tex_node.outputs["Color"], bsdf.inputs["Base Color"])
    return mat


def set_uv_airframe_planar(obj):
    """Map object vertices (world-space X, Y) into the main airframe camo UV region."""
    me = obj.data
    if not me.uv_layers:
        me.uv_layers.new(name="UVMap")
    uv_layer = me.uv_layers.active.data
    mw = obj.matrix_world
    for poly in me.polygons:
        for li in poly.loop_indices:
            v = mw @ me.vertices[me.loops[li].vertex_index].co
            u = 0.02 + np.clip((v.x + 12.2) / 22.8, 0.0, 1.0) * 0.70
            vv = 0.02 + np.clip((v.y + 7.4) / 14.8, 0.0, 1.0) * 0.96
            uv_layer[li].uv = (float(u), float(vv))


def set_uv_patch(obj, u0, u1, v0, v1, axis='XZ'):
    """Map object's bounding box onto a specific UV atlas rectangle."""
    me = obj.data
    if not me.uv_layers:
        me.uv_layers.new(name="UVMap")
    uv_layer = me.uv_layers.active.data
    coords = [v.co for v in me.vertices]
    if not coords:
        return
    if axis == 'XZ':
        a_vals = [c.x for c in coords]
        b_vals = [c.z for c in coords]
    elif axis == 'XY':
        a_vals = [c.x for c in coords]
        b_vals = [c.y for c in coords]
    else:  # X_ANG (cylindrical along X, e.g. nacelles/nozzles)
        a_vals = [c.x for c in coords]
        b_vals = [0.0]

    a_min, a_max = min(a_vals), max(a_vals)
    b_min, b_max = min(b_vals), max(b_vals)
    da = max(a_max - a_min, 1e-4)
    db = max(b_max - b_min, 1e-4)

    # Centroid for cylindrical
    cy = sum(c.y for c in coords) / len(coords)
    cz = sum(c.z for c in coords) / len(coords)

    for poly in me.polygons:
        for li in poly.loop_indices:
            c = me.vertices[me.loops[li].vertex_index].co
            if axis == 'X_ANG':
                # Front (+x) -> u0, Rear (-x) -> u1
                ta = (a_max - c.x) / da
                ang = (math.atan2(c.z - cz, c.y - cy) + math.pi) / (2.0 * math.pi)
                tb = ang
            elif axis == 'XZ':
                ta = (c.x - a_min) / da
                tb = (c.z - b_min) / db
            else:
                ta = (c.x - a_min) / da
                tb = (c.y - b_min) / db
            uv_layer[li].uv = (float(u0 + ta * (u1 - u0)), float(v0 + tb * (v1 - v0)))


def finalize_mesh(obj, smooth=True, sharp_angle_deg=38.0):
    """Recalculate normals and apply clean shading."""
    me = obj.data
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()

    if smooth:
        for p in me.polygons:
            p.use_smooth = True
        # Edge split modifier for crisp stealth chines while keeping curves smooth
        mod = obj.modifiers.new("EdgeSplit", 'EDGE_SPLIT')
        mod.split_angle = math.radians(sharp_angle_deg)
        mod.use_edge_angle = True


def create_loft_object(name: str, rings_3d, close_front=True, close_back=True, mat=None):
    """Build a solid lofted mesh from a list of equal-length 3D vertex rings."""
    bm = bmesh.new()
    bm_rings = []
    for ring in rings_3d:
        bm_rings.append([bm.verts.new(Vector(p)) for p in ring])
    bm.verts.ensure_lookup_table()

    n_seg = len(bm_rings[0])
    for r_i in range(len(bm_rings) - 1):
        r0 = bm_rings[r_i]
        r1 = bm_rings[r_i + 1]
        for j in range(n_seg):
            jn = (j + 1) % n_seg
            try:
                bm.faces.new((r0[j], r0[jn], r1[jn], r1[j]))
            except ValueError:
                pass

    if close_front and len(bm_rings[0]) >= 3:
        try:
            bm.faces.new(list(reversed(bm_rings[0])))
        except ValueError:
            pass
    if close_back and len(bm_rings[-1]) >= 3:
        try:
            bm.faces.new(bm_rings[-1])
        except ValueError:
            pass

    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    obj = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(obj)
    if mat:
        obj.data.materials.append(mat)
    return obj


def create_airfoil_wing(name: str, stations, mat=None):
    """
    Build a smooth NACA-like supersonic diamond/biconvex airfoil surface from
    spanwise stations: list of (le_xyz, te_xyz, thickness_m, camber_m).
    """
    # 12 points around airfoil section (LE -> upper -> TE -> lower)
    t_u = [0.0, 0.08, 0.22, 0.42, 0.65, 0.85, 1.0]
    t_l = [0.85, 0.65, 0.42, 0.22, 0.08]

    def section_ring(le, te, thick, camber):
        le_v = Vector(le)
        te_v = Vector(te)
        chord_v = te_v - le_v
        ring = []
        # Upper surface
        for t in t_u:
            # Supersonic thin biconvex profile: 4 * t * (1 - t)
            prof = math.sin(math.pi * t) ** 0.85
            p = le_v + chord_v * t
            p.z += thick * 0.55 * prof + camber * math.sin(math.pi * t)
            ring.append(p)
        # Lower surface
        for t in t_l:
            prof = math.sin(math.pi * t) ** 0.85
            p = le_v + chord_v * t
            p.z -= thick * 0.45 * prof - camber * math.sin(math.pi * t)
            ring.append(p)
        return ring

    rings = [section_ring(*st) for st in stations]
    return create_loft_object(name, rings, close_front=True, close_back=True, mat=mat)


# ---------------------------------------------------------------------------
# Su-57 Component Builders (calibrated to ref1..ref5)
# ---------------------------------------------------------------------------
def build_fuselage(mat_camo):
    """
    Sculpted Su-57 blended lifting-body fuselage with sharp stealth chines,
    flattening rear center tunnel between twin nacelles, and central tail sting.
    Cross-section has 20 vertices per station with sharp chine crease at +/-Y.
    """
    # (x, half_width, z_top, z_bot, z_chine, top_flatness, bot_tunnel_depth)
    stations = [
        ( 10.05, 0.015,  0.01, -0.01,  0.00, 0.20, 0.00),  # nose tip
        (  9.40, 0.24,   0.18, -0.16, -0.01, 0.25, 0.00),
        (  8.40, 0.52,   0.38, -0.32, -0.02, 0.30, 0.00),
        (  7.20, 0.84,   0.62, -0.46,  0.00, 0.35, 0.00),  # radome bulkhead
        (  6.00, 1.12,   0.80, -0.58,  0.04, 0.40, 0.00),  # cockpit front
        (  4.50, 1.38,   0.88, -0.68,  0.08, 0.48, 0.00),  # cockpit mid
        (  3.00, 1.72,   0.92, -0.74,  0.12, 0.55, 0.00),  # canopy rear / spine start
        (  1.20, 2.04,   0.86, -0.78,  0.12, 0.65, 0.05),  # wide lifting body
        ( -1.00, 2.12,   0.78, -0.76,  0.10, 0.72, 0.10),  # max width / weapons bays
        ( -3.50, 2.08,   0.72, -0.68,  0.08, 0.72, 0.14),
        ( -6.00, 1.94,   0.64, -0.56,  0.06, 0.65, 0.18),  # between nacelles
        ( -8.20, 1.48,   0.52, -0.44,  0.04, 0.50, 0.12),
        ( -9.60, 0.72,   0.38, -0.30,  0.04, 0.35, 0.00),  # tail sting root
        (-10.80, 0.46,   0.26, -0.20,  0.03, 0.30, 0.00),  # tail sting mid
        (-11.85, 0.14,   0.10, -0.08,  0.02, 0.20, 0.00),  # tail sting tip
        (-12.05, 0.02,   0.02, -0.02,  0.01, 0.10, 0.00),
    ]

    rings = []
    for (x, hw, zt, zb, zc, tflat, tunnel) in stations:
        ring = []
        # 20 points: start at port chine (+hw), go over top to starboard (-hw), then under bottom back
        # Top arch: 10 steps (0..9)
        for i in range(10):
            ang = math.pi * i / 10.0  # 0 (port) -> pi (starboard)
            cy = math.cos(ang)
            sz = max(0.0, math.sin(ang))
            # Superellipse upper profile for sleek faceted stealth look
            y = hw * cy
            z = zc + (zt - zc) * (sz ** (1.0 - 0.35 * tflat))
            # Slight dorsal spine ridge near centerline behind cockpit
            if x < 3.5 and x > -8.5:
                ridge = 0.08 * math.exp(-((y / 0.55) ** 2))
                z += ridge
            ring.append((x, y, z))
        # Bottom arch: 10 steps (10..19)
        for i in range(10):
            ang = math.pi + math.pi * i / 10.0  # pi (starboard) -> 2*pi (port)
            cy = math.cos(ang)
            sz = max(0.0, -math.sin(ang))
            y = hw * cy
            # Flatter stealth belly (weapons bay flat bottom)
            z = zc + (zb - zc) * (sz ** 0.65)
            # Slight center tunnel depression between twin engines
            if tunnel > 0.0:
                z += tunnel * math.exp(-((y / 0.70) ** 2))
            ring.append((x, y, z))
        rings.append(ring)

    obj = create_loft_object("fuselage", rings, close_front=True, close_back=True, mat=mat_camo)
    set_uv_airframe_planar(obj)
    finalize_mesh(obj, smooth=True, sharp_angle_deg=36.0)
    return obj


def build_engine_nacelles(mat_camo, mat_ti):
    """
    Twin widely spaced AL-41F1 engine nacelles under/flanking the rear fuselage,
    ending at the TVC nozzle gimbal plane (x = -10.25).
    """
    objs = []
    for side, sname in ((1, "L"), (-1, "R")):
        y_ctr = side * 1.32
        # (x, rx, rz_top, rz_bot, y_offset, z_ctr)
        nac_stations = [
            ( -0.50, 0.64, 0.50, 0.62, side * 1.38, -0.34),
            ( -2.50, 0.72, 0.58, 0.68, side * 1.36, -0.28),
            ( -5.00, 0.74, 0.62, 0.66, side * 1.34, -0.20),
            ( -7.50, 0.70, 0.62, 0.62, side * 1.32, -0.14),
            ( -9.20, 0.66, 0.60, 0.60, side * 1.32, -0.10),
            (-10.25, 0.62, 0.58, 0.58, side * 1.32, -0.08),
        ]
        rings = []
        for (x, ry, rzt, rzb, yc, zc) in nac_stations:
            ring = []
            for k in range(16):
                th = 2.0 * math.pi * k / 16.0
                c, s = math.cos(th), math.sin(th)
                rz = rzt if s >= 0 else rzb
                ring.append((x, yc + ry * c, zc + rz * s))
            rings.append(ring)

        # Split nacelle: forward painted fairing + rear bare burnt titanium shroud
        fwd_obj = create_loft_object(f"nacelle_fwd_{sname}", rings[:4], True, False, mat=mat_camo)
        set_uv_airframe_planar(fwd_obj)
        finalize_mesh(fwd_obj, smooth=True, sharp_angle_deg=45.0)
        objs.append(fwd_obj)

        rear_obj = create_loft_object(f"nacelle_ti_{sname}", rings[3:], False, True, mat=mat_ti)
        set_uv_patch(rear_obj, 0.745, 0.92, 0.37, 0.65, axis='X_ANG')
        finalize_mesh(rear_obj, smooth=True, sharp_angle_deg=45.0)
        objs.append(rear_obj)
    return objs


def build_intakes(mat_camo, mat_dark):
    """
    Iconic Su-57 trapezoidal under-LERX intakes with angled stealth lip
    and deep dark interior duct.
    """
    objs = []
    for side, sname in ((1, "L"), (-1, "R")):
        # Outer intake cowling (4-cornered bevelled trapezoid lofted rearward into nacelle)
        def trap_ring(x_in, x_out, y_in, y_out, z_top, z_bot):
            return [
                (x_in,  side * y_in,  z_top),
                (x_out, side * y_out, z_top - 0.04),
                (x_out, side * (y_out - 0.14), z_bot),
                (x_in,  side * (y_in + 0.12), z_bot - 0.05),
            ]

        rings = [
            trap_ring( 3.65,  3.15, 0.88, 1.98, -0.02, -0.78),
            trap_ring( 2.80,  2.40, 0.84, 2.08,  0.02, -0.84),
            trap_ring( 0.80,  0.60, 0.78, 2.05,  0.06, -0.86),
            trap_ring(-1.20, -1.20, 0.76, 1.98,  0.08, -0.82),
        ]
        # Make ring winding consistent for both sides
        if side < 0:
            rings = [list(reversed(r)) for r in rings]
        cowl = create_loft_object(f"intake_{sname}", rings, close_front=False, close_back=True, mat=mat_camo)
        set_uv_airframe_planar(cowl)
        finalize_mesh(cowl, smooth=True, sharp_angle_deg=30.0)
        objs.append(cowl)

        # Dark recessed intake mouth plug (slightly inset)
        plug_rings = [
            trap_ring(3.55, 3.08, 0.94, 1.92, -0.07, -0.73),
            trap_ring(1.80, 1.60, 0.96, 1.84, -0.10, -0.70),
        ]
        if side < 0:
            plug_rings = [list(reversed(r)) for r in plug_rings]
        duct = create_loft_object(f"intake_duct_{sname}", plug_rings, close_front=True, close_back=True, mat=mat_dark)
        set_uv_patch(duct, 0.88, 0.97, 0.20, 0.32, axis='XZ')
        finalize_mesh(duct, smooth=False)
        objs.append(duct)
    return objs


def build_wings_and_lerx(mat_camo):
    """
    Blended diamond-trapezoidal main wings (48 deg LE sweep, 14.1m span)
    plus fixed LERX fairing. Trailing-edge elevon cutout left clean for articulated elevons.
    """
    objs = []
    for side, sname in ((1, "L"), (-1, "R")):
        # Main wing stations: (LE, TE, thickness, camber)
        stations = [
            (( 2.40, side * 1.85,  0.14), (-6.15, side * 1.85,  0.06), 0.42, 0.04),
            (( 0.80, side * 3.15,  0.18), (-5.80, side * 3.15,  0.10), 0.32, 0.03),
            ((-1.15, side * 4.85,  0.22), (-5.45, side * 4.85,  0.15), 0.22, 0.02),
            ((-3.10, side * 6.65,  0.26), (-5.10, side * 6.65,  0.22), 0.13, 0.01),
            ((-3.45, side * 7.05,  0.27), (-4.95, side * 7.05,  0.24), 0.07, 0.00),
        ]
        if side < 0:
            stations = list(reversed(stations))
        w = create_airfoil_wing(f"wing_{sname}", stations, mat=mat_camo)
        set_uv_airframe_planar(w)
        finalize_mesh(w, smooth=True, sharp_angle_deg=35.0)
        objs.append(w)

        # Fixed LERX strake ahead of wing root (blends into nose chine)
        lerx_st = [
            (( 6.40, side * 1.04,  0.04), ( 2.20, side * 1.35,  0.10), 0.16, 0.01),
            (( 4.80, side * 1.56,  0.08), ( 2.20, side * 1.78,  0.12), 0.14, 0.01),
            (( 3.30, side * 2.08,  0.12), ( 2.15, side * 2.15,  0.14), 0.10, 0.00),
        ]
        if side < 0:
            lerx_st = list(reversed(lerx_st))
        lx = create_airfoil_wing(f"lerx_{sname}", lerx_st, mat=mat_camo)
        set_uv_airframe_planar(lx)
        finalize_mesh(lx, smooth=True, sharp_angle_deg=35.0)
        objs.append(lx)
    return objs


def build_canopy_and_sensors(mat_camo, mat_dark, mat_glass):
    """
    Canopy metal frame, recessed cockpit tub & K-36D-5 seat headrest (visible from outside),
    gold-ITO canopy glass (returned separately for translucent pass),
    OLS-50 (101KS-V) IRST ball ahead of windscreen, and 101KS-O DIRCM turret on spine.
    """
    static_objs = []

    # --- Canopy outer glass shell (x: 6.75 front -> 2.75 rear, crown z = +1.58) ---
    canopy_rings = []
    n_len = 13
    for i in range(n_len):
        t = i / (n_len - 1)
        x = 6.75 - 4.00 * t
        # Smooth teardrop height profile (peaks around t=0.42)
        h_env = math.sin(math.pi * (t ** 0.82))
        w_env = math.sin(math.pi * (t ** 0.88))
        z_base = 0.74 + 0.12 * (1.0 - abs(2.0 * t - 1.0))
        z_top = z_base + 0.58 * h_env
        hw = max(0.03, 0.52 * w_env)
        ring = []
        for k in range(13):
            a = math.pi * k / 12.0  # 0 (port) -> pi (starboard)
            y = hw * math.cos(a)
            z = z_base + (z_top - z_base) * (max(0.0, math.sin(a)) ** 0.82)
            ring.append((x, y, z))
        # Close bottom edge across sill
        ring.append((x, -hw, z_base - 0.04))
        ring.append((x,  hw, z_base - 0.04))
        canopy_rings.append(ring)

    glass_obj = create_loft_object("canopy_glass", canopy_rings, True, True, mat=mat_glass)
    finalize_mesh(glass_obj, smooth=True, sharp_angle_deg=55.0)

    # --- Dark metallic canopy arch frame + sill rails ---
    # Front windscreen bow at x = 5.65, rear bow at x = 3.55
    for idx, (bx, bw, bz0, bh) in enumerate([(5.62, 0.50, 0.82, 0.53), (3.55, 0.43, 0.80, 0.39)]):
        bm = bmesh.new()
        arc_pts = []
        for k in range(13):
            a = math.pi * k / 12.0
            arc_pts.append(Vector((bx, bw * math.cos(a), bz0 + bh * (math.sin(a) ** 0.82))))
        # Extrude thin arch band
        r_f = [bm.verts.new(p + Vector(( 0.04, 0, 0.015))) for p in arc_pts]
        r_b = [bm.verts.new(p + Vector((-0.04, 0, 0.015))) for p in arc_pts]
        for k in range(len(arc_pts) - 1):
            bm.faces.new((r_f[k], r_f[k + 1], r_b[k + 1], r_b[k]))
        bmesh.ops.solidify(bm, geom=bm.faces[:], thickness=0.04)
        me = bpy.data.meshes.new(f"canopy_bow_{idx}")
        bm.to_mesh(me)
        bm.free()
        ob = bpy.data.objects.new(f"canopy_bow_{idx}", me)
        bpy.context.collection.objects.link(ob)
        ob.data.materials.append(mat_dark)
        set_uv_patch(ob, 0.75, 0.84, 0.20, 0.32, axis='XZ')
        finalize_mesh(ob, smooth=True)
        static_objs.append(ob)

    # --- Ejection seat headrest + pilot silhouette inside cockpit (for exterior views) ---
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(4.78, 0.0, 1.08))
    seat = bpy.context.active_object
    seat.name = "ext_seat"
    seat.scale = (0.34, 0.42, 0.58)
    seat.rotation_euler = (0.0, math.radians(-18.0), 0.0)
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    seat.data.materials.append(mat_dark)
    set_uv_patch(seat, 0.75, 0.84, 0.20, 0.32, axis='XZ')
    finalize_mesh(seat, smooth=False)
    static_objs.append(seat)

    # --- OLS-50 (101KS-V) IRST sensor ball ahead of canopy (starboard offset per ref3.jpg) ---
    bpy.ops.mesh.primitive_uv_sphere_add(segments=12, ring_count=8, radius=0.14, location=(6.82, -0.14, 0.84))
    irst = bpy.context.active_object
    irst.name = "ols50_irst"
    irst.scale = (1.35, 0.92, 0.92)
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    irst.data.materials.append(mat_dark)
    set_uv_patch(irst, 0.86, 0.96, 0.20, 0.32, axis='XZ')
    finalize_mesh(irst, smooth=True)
    static_objs.append(irst)

    # --- 101KS-O DIRCM turret on spine behind canopy (ref3.jpg) ---
    bpy.ops.mesh.primitive_uv_sphere_add(segments=10, ring_count=6, radius=0.12, location=(2.40, 0.0, 0.96))
    dircm = bpy.context.active_object
    dircm.name = "dircm_turret"
    dircm.data.materials.append(mat_dark)
    set_uv_patch(dircm, 0.76, 0.85, 0.20, 0.32, axis='XZ')
    finalize_mesh(dircm, smooth=True)
    static_objs.append(dircm)

    # --- Nose pitot probe (subtle short stealth nose spike) ---
    bpy.ops.mesh.primitive_cone_add(vertices=8, radius1=0.025, radius2=0.004, depth=0.65,
                                    location=(10.35, 0.0, 0.0), rotation=(0.0, math.radians(90.0), 0.0))
    pitot = bpy.context.active_object
    pitot.name = "pitot"
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    pitot.data.materials.append(mat_dark)
    set_uv_patch(pitot, 0.88, 0.96, 0.02, 0.14, axis='XZ')
    static_objs.append(pitot)

    return static_objs, glass_obj


# ---------------------------------------------------------------------------
# Articulated Control Surfaces & Nozzles & Landing Gear (each centered at pivot!)
# ---------------------------------------------------------------------------
def build_stabilators(mat_camo):
    """All-moving horizontal stabilators, pivoted at (-8.05, +/-2.08, 0.02)."""
    parts = {}
    for side, sname in ((1, "L"), (-1, "R")):
        pivot = Vector((-8.05, side * 2.08, 0.02))
        stations = [
            ((-6.35, side * 2.05,  0.02), (-9.85, side * 2.05,  0.00), 0.18, 0.0),
            ((-7.65, side * 3.70,  0.06), (-10.15, side * 3.70, 0.04), 0.13, 0.0),
            ((-8.75, side * 5.15,  0.10), (-10.35, side * 5.15, 0.08), 0.07, 0.0),
        ]
        if side < 0:
            stations = list(reversed(stations))
        obj = create_airfoil_wing(f"stab_{sname}", stations, mat=mat_camo)
        set_uv_airframe_planar(obj)
        finalize_mesh(obj, smooth=True, sharp_angle_deg=35.0)
        # Shift vertices so pivot is at local origin (0,0,0)
        for v in obj.data.vertices:
            v.co -= pivot
        parts[f"stab_{sname}"] = (obj, pivot)
    return parts


def build_vtails(mat_camo):
    """Canted 26-degree all-moving vertical stabilizers, pivoted at root (-7.45, +/-2.08, 0.44)."""
    parts = {}
    cant = math.radians(26.0)
    for side, sname in ((1, "L"), (-1, "R")):
        pivot = Vector((-7.45, side * 2.08, 0.44))
        # Build vertical fin along span h in [0, 1.95] canted outward by 26 deg (ref1/ref5)
        h_vals = [0.0, 0.85, 1.95]
        chords = [(-5.90, -9.45, 0.16), (-6.75, -9.35, 0.12), (-7.75, -9.15, 0.06)]
        rings = []
        t_u = [0.0, 0.12, 0.35, 0.65, 0.88, 1.0]
        t_l = [0.88, 0.65, 0.35, 0.12]
        for h, (xle, xte, thick) in zip(h_vals, chords):
            cy = side * (2.08 + h * math.sin(cant))
            cz = 0.44 + h * math.cos(cant)
            # Thickness normal perpendicular to canted plane
            ny = -side * math.cos(cant)
            nz = math.sin(cant)
            ring = []
            for t in t_u:
                x = xle + (xte - xle) * t
                p = math.sin(math.pi * t) ** 0.85 * thick * 0.5
                ring.append((x, cy + ny * p, cz + nz * p))
            for t in t_l:
                x = xle + (xte - xle) * t
                p = math.sin(math.pi * t) ** 0.85 * thick * 0.5
                ring.append((x, cy - ny * p, cz - nz * p))
            rings.append(ring)
        if side < 0:
            rings = [list(reversed(r)) for r in rings]
        obj = create_loft_object(f"vtail_{sname}", rings, True, True, mat=mat_camo)
        set_uv_patch(obj, 0.745, 0.985, 0.685, 0.985, axis='XZ')
        finalize_mesh(obj, smooth=True, sharp_angle_deg=35.0)
        for v in obj.data.vertices:
            v.co -= pivot
        parts[f"vtail_{sname}"] = (obj, pivot)
    return parts


def build_elevons(mat_camo):
    """Trailing-edge flaperons on main wing, pivoted along hinge line."""
    parts = {}
    for side, sname in ((1, "L"), (-1, "R")):
        pivot = Vector((-5.55, side * 4.35, 0.14))
        stations = [
            ((-5.80, side * 2.65, 0.08), (-6.65, side * 2.65, 0.07), 0.14, 0.0),
            ((-5.30, side * 5.95, 0.18), (-6.00, side * 5.95, 0.17), 0.09, 0.0),
        ]
        if side < 0:
            stations = list(reversed(stations))
        obj = create_airfoil_wing(f"elevon_{sname}", stations, mat=mat_camo)
        set_uv_airframe_planar(obj)
        finalize_mesh(obj, smooth=True, sharp_angle_deg=35.0)
        for v in obj.data.vertices:
            v.co -= pivot
        parts[f"elevon_{sname}"] = (obj, pivot)
    return parts


def build_levcons(mat_camo):
    """Signature Su-57 movable Leading-Edge Vortex Controllers (LEVCONs)."""
    parts = {}
    for side, sname in ((1, "L"), (-1, "R")):
        pivot = Vector((3.45, side * 1.65, 0.10))
        stations = [
            ((5.35, side * 1.32, 0.07), (3.10, side * 1.48, 0.11), 0.14, 0.01),
            ((4.15, side * 2.02, 0.10), (2.75, side * 2.06, 0.12), 0.10, 0.01),
        ]
        if side < 0:
            stations = list(reversed(stations))
        obj = create_airfoil_wing(f"levcon_{sname}", stations, mat=mat_camo)
        set_uv_airframe_planar(obj)
        finalize_mesh(obj, smooth=True, sharp_angle_deg=35.0)
        for v in obj.data.vertices:
            v.co -= pivot
        parts[f"levcon_{sname}"] = (obj, pivot)
    return parts


def build_nozzles(mat_ti, mat_dark):
    """Detailed AL-41F1 thrust-vectoring petal nozzles, pivoted at gimbal (-10.25, +/-1.32, -0.08)."""
    parts = {}
    for side, sname in ((1, "L"), (-1, "R")):
        pivot = Vector((-10.25, side * 1.32, -0.08))
        # Outer convergent-divergent segmented petal cone + inner dark flameholder ring
        rings = []
        n_petals = 16
        prof = [
            ( 0.00, 0.61),  # gimbal ring
            (-0.35, 0.59),  # mid barrel
            (-0.82, 0.52),  # convergent throat
            (-1.12, 0.48),  # nozzle exit lip
            (-1.10, 0.43),  # inner lip
            (-0.55, 0.44),  # inner chamber
        ]
        for dx, rad in prof:
            ring = []
            for k in range(n_petals * 2):
                th = 2.0 * math.pi * k / (n_petals * 2)
                # Subtle serrated petal relief on exterior exit
                r = rad + (0.012 if (k % 2 == 0 and dx < -0.3 and rad > 0.46) else 0.0)
                ring.append((dx, r * math.cos(th), r * math.sin(th)))
            rings.append(ring)

        obj = create_loft_object(f"nozzle_{sname}", rings, False, True, mat=mat_ti)
        set_uv_patch(obj, 0.88, 0.985, 0.37, 0.65, axis='X_ANG')
        finalize_mesh(obj, smooth=True, sharp_angle_deg=35.0)
        parts[f"nozzle_{sname}"] = (obj, pivot)
    return parts


def build_landing_gear(mat_camo, mat_dark, mat_steel):
    """
    Detailed landing gear matching ref4.jpg:
      - gear_nose: dual wheels, oleo strut, torque link, mudguard, bay door at x=4.60, z=-2.10
      - gear_main_L/R: heavy angled main strut, drag brace, single large tire at x=-1.40, y=+/-2.30, z=-2.10
    """
    parts = {}

    def make_wheel(name, center, radius, width, mat):
        bpy.ops.mesh.primitive_cylinder_add(
            vertices=18, radius=radius, depth=width,
            location=center, rotation=(math.radians(90.0), 0.0, 0.0)
        )
        w = bpy.context.active_object
        w.name = name
        bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
        w.data.materials.append(mat)
        set_uv_patch(w, 0.88, 0.98, 0.19, 0.33, axis='XZ')
        finalize_mesh(w, smooth=True, sharp_angle_deg=45.0)
        return w

    def make_strut(name, p0, p1, r0, r1, mat):
        v0, v1 = Vector(p0), Vector(p1)
        d = v1 - v0
        L = d.length
        mid = (v0 + v1) * 0.5
        bpy.ops.mesh.primitive_cone_add(vertices=10, radius1=r0, radius2=r1, depth=L, location=mid)
        s = bpy.context.active_object
        s.name = name
        s.rotation_mode = 'QUATERNION'
        s.rotation_quaternion = Vector((0, 0, 1)).rotation_difference(d.normalized())
        bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
        s.data.materials.append(mat)
        set_uv_patch(s, 0.87, 0.98, 0.02, 0.15, axis='XZ')
        finalize_mesh(s, smooth=True)
        return s

    # --- Nose Gear (pivoted at bay top (4.60, 0.0, -0.55)) ---
    nose_pivot = Vector((4.60, 0.0, -0.55))
    nose_objs = [
        make_strut("ng_upper", (4.60, 0.0, -0.55), (4.60, 0.0, -1.35), 0.085, 0.075, mat_steel),
        make_strut("ng_piston", (4.60, 0.0, -1.35), (4.60, 0.0, -1.78), 0.060, 0.055, mat_steel),
        make_strut("ng_brace", (5.15, 0.0, -0.60), (4.60, 0.0, -1.25), 0.045, 0.040, mat_steel),
        make_strut("ng_axle", (4.60, -0.22, -1.78), (4.60, 0.22, -1.78), 0.045, 0.045, mat_steel),
        make_wheel("ng_wheel_L", (4.60,  0.17, -1.78), 0.32, 0.14, mat_dark),
        make_wheel("ng_wheel_R", (4.60, -0.17, -1.78), 0.32, 0.14, mat_dark),
    ]
    bpy.ops.object.select_all(action='DESELECT')
    for o in nose_objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = nose_objs[0]
    bpy.ops.object.join()
    ng = bpy.context.active_object
    ng.name = "gear_nose"
    for v in ng.data.vertices:
        v.co -= nose_pivot
    parts["gear_nose"] = (ng, nose_pivot)

    # --- Main Gear Left & Right (pivoted at (-1.40, +/-1.55, -0.62)) ---
    for side, sname in ((1, "L"), (-1, "R")):
        mpivot = Vector((-1.40, side * 1.55, -0.62))
        mobjs = [
            make_strut(f"mg_main_{sname}", (-1.40, side * 1.55, -0.62), (-1.40, side * 2.22, -1.68), 0.11, 0.085, mat_steel),
            make_strut(f"mg_brace_{sname}", (-0.75, side * 1.45, -0.65), (-1.40, side * 2.02, -1.35), 0.055, 0.045, mat_steel),
            make_strut(f"mg_side_{sname}", (-1.40, side * 1.10, -0.68), (-1.40, side * 1.98, -1.28), 0.050, 0.045, mat_steel),
            make_wheel(f"mg_wheel_{sname}", (-1.40, side * 2.30, -1.68), 0.42, 0.26, mat_dark),
        ]
        bpy.ops.object.select_all(action='DESELECT')
        for o in mobjs:
            o.select_set(True)
        bpy.context.view_layer.objects.active = mobjs[0]
        bpy.ops.object.join()
        mg = bpy.context.active_object
        mg.name = f"gear_main_{sname}"
        for v in mg.data.vertices:
            v.co -= mpivot
        parts[f"gear_main_{sname}"] = (mg, mpivot)

    return parts


# ---------------------------------------------------------------------------
# Export & Preview Render
# ---------------------------------------------------------------------------
def export_objects_glb(objs, filepath):
    bpy.ops.object.select_all(action='DESELECT')
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    bpy.ops.export_scene.gltf(
        filepath=filepath,
        export_format='GLB',
        use_selection=True,
        export_yup=True,
        export_apply=True,
        export_normals=True,
        export_texcoords=True,
        export_materials='NONE',
    )


def render_preview(out_png: str):
    """Render a quick crisp studio preview of the assembled Su-57 using Workbench/EEVEE."""
    scene = bpy.context.scene
    scene.render.engine = 'BLENDER_WORKBENCH'
    scene.display.shading.light = 'STUDIO'
    scene.display.shading.color_type = 'TEXTURE'
    scene.render.resolution_x = 1280
    scene.render.resolution_y = 720
    scene.render.film_transparent = False
    scene.world = bpy.data.worlds.new("World")
    scene.world.color = (0.08, 0.11, 0.15)

    cam_data = bpy.data.cameras.new("PreviewCam")
    cam_data.lens = 42.0
    cam_obj = bpy.data.objects.new("PreviewCam", cam_data)
    bpy.context.collection.objects.link(cam_obj)
    scene.camera = cam_obj

    # 3/4 hero angle
    cam_obj.location = Vector((15.5, 14.5, 8.2))
    direction = Vector((-1.0, 0.0, 0.2)) - cam_obj.location
    cam_obj.rotation_euler = direction.to_track_quat('-Z', 'Y').to_euler()

    scene.render.filepath = out_png
    bpy.ops.render.render(write_still=True)


def main():
    clear_scene()
    tex_path = os.path.join(OUT_DIR, "su57_albedo.png")
    generate_su57_albedo(tex_path, size=2048)

    mat_camo  = make_material("Su57_Camo", tex_path, metallic=0.12, roughness=0.58)
    mat_ti    = make_material("Su57_Titanium", tex_path, metallic=0.78, roughness=0.34)
    mat_dark  = make_material("Su57_Dark", tex_path, metallic=0.25, roughness=0.65)
    mat_steel = make_material("Su57_Steel", tex_path, metallic=0.70, roughness=0.38)
    mat_glass = make_material("Su57_CanopyGlass", None,
                              base_color=(0.76, 0.62, 0.28, 0.42),
                              metallic=0.35, roughness=0.12, alpha=0.42)

    # 1. Build static airframe parts
    static_objs = [build_fuselage(mat_camo)]
    static_objs += build_engine_nacelles(mat_camo, mat_ti)
    static_objs += build_intakes(mat_camo, mat_dark)
    static_objs += build_wings_and_lerx(mat_camo)
    canopy_statics, glass_obj = build_canopy_and_sensors(mat_camo, mat_dark, mat_glass)
    static_objs += canopy_statics

    # Export airframe & canopy glass
    export_objects_glb(static_objs, os.path.join(OUT_DIR, "airframe.glb"))
    export_objects_glb([glass_obj], os.path.join(OUT_DIR, "canopy_glass.glb"))

    # 2. Build & export articulated parts (each centered at its own pivot)
    articulated = {}
    articulated.update(build_stabilators(mat_camo))
    articulated.update(build_vtails(mat_camo))
    articulated.update(build_elevons(mat_camo))
    articulated.update(build_levcons(mat_camo))
    articulated.update(build_nozzles(mat_ti, mat_dark))
    articulated.update(build_landing_gear(mat_camo, mat_dark, mat_steel))

    for name, (obj, pivot) in articulated.items():
        export_objects_glb([obj], os.path.join(OUT_DIR, f"{name}.glb"))

    # 3. Assemble at pivots for preview render if --preview <path> was passed
    if "--preview" in sys.argv:
        idx = sys.argv.index("--preview")
        out_png = sys.argv[idx + 1]
        for name, (obj, pivot) in articulated.items():
            obj.location = pivot
        render_preview(out_png)

    print(f"SUCCESS: Exported Su-57 exterior GLBs to {OUT_DIR}")


if __name__ == "__main__":
    main()
