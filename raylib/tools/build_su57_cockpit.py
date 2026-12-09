#!/usr/bin/env python3
"""
Procedural 3D Su-57 cockpit generator for Blender 5.x (Iteration 2 — refined).
Calibrated to blueprints/su57/refcabin1.jpg and refcabin2.jpg.

Improvements in Iteration 2:
  - Fully sealed cockpit tub & sloped side consoles (zero outside gaps)
  - Sleek continuous trapezoidal glareshield wrapping over all 3 MFDs
  - Smooth 36-segment beveled canopy windscreen arch + flush overhead pod
  - Authentic angled-top HUD combiner glass & sculpted dark frame (refcabin1)
  - MFD bezels with backlit perimeter soft-keys
  - Raised ergonomic HOTAS stick + clearly visible dual AL-41F1 throttles

Pilot eye in Blender coords: (5.35, 0.0, 0.72), looking along +X.
"""

import math
import os
import sys
import bpy
import bmesh
import numpy as np
from mathutils import Vector

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, "..", ".."))
OUT_DIR = os.path.join(REPO_ROOT, "raylib", "resources", "models", "su57")
os.makedirs(OUT_DIR, exist_ok=True)


def generate_cockpit_textures(albedo_path: str, emissive_path: str, size: int = 1024):
    H, W = size, size
    alb = np.zeros((H, W, 4), dtype=np.float32)
    emi = np.zeros((H, W, 4), dtype=np.float32)
    alb[..., 3] = 1.0
    emi[..., 3] = 1.0

    c_slate = np.array([0.20, 0.24, 0.28], dtype=np.float32)
    c_dark  = np.array([0.11, 0.13, 0.16], dtype=np.float32)
    c_bezel = np.array([0.09, 0.11, 0.13], dtype=np.float32)
    c_scr   = np.array([0.025, 0.075, 0.065], dtype=np.float32)
    c_phos  = np.array([0.16, 0.94, 0.64], dtype=np.float32)
    c_cyan  = np.array([0.25, 0.86, 0.96], dtype=np.float32)
    c_amber = np.array([0.96, 0.65, 0.14], dtype=np.float32)
    c_red   = np.array([0.95, 0.18, 0.14], dtype=np.float32)

    alb[..., :3] = c_slate

    u_1d = np.linspace(0.0, 1.0, W, dtype=np.float32)
    v_1d = np.linspace(0.0, 1.0, H, dtype=np.float32)
    u, v = np.meshgrid(u_1d, v_1d)

    def draw_bezel_keys(mask, lx, ly):
        # Perimeter MFD soft-keys along bezel borders (matching refcabin1.jpg)
        top_bot = mask & ((ly < 0.06) | (ly > 0.94)) & (lx > 0.14) & (lx < 0.86) & (((lx * 10.0) % 1.0) > 0.30) & (((lx * 10.0) % 1.0) < 0.70)
        lft_rgt = mask & ((lx < 0.06) | (lx > 0.94)) & (ly > 0.14) & (ly < 0.86) & (((ly * 10.0) % 1.0) > 0.30) & (((ly * 10.0) % 1.0) < 0.70)
        keys = top_bot | lft_rgt
        alb[keys, :3] = np.array([0.24, 0.28, 0.31], dtype=np.float32)
        emi[keys, :3] = c_phos * 0.18

    # --- 1) Left MFD (PFD): u in [0.00, 0.33], v in [0.50, 1.00] ---
    m1 = (u < 0.33) & (v >= 0.50)
    lu = (u - 0.00) / 0.33
    lv = (v - 0.50) / 0.50
    alb[m1, :3] = c_bezel
    draw_bezel_keys(m1, lu, lv)
    scr1 = m1 & (lu > 0.09) & (lu < 0.91) & (lv > 0.09) & (lv < 0.91)
    alb[scr1, :3] = c_scr
    emi[scr1, :3] = c_scr * 0.55
    horiz = scr1 & (np.abs(lv - 0.50) < 0.009) & (lu > 0.26) & (lu < 0.74)
    ladder = scr1 & (np.abs((lv - 0.50) % 0.10) < 0.006) & (lu > 0.37) & (lu < 0.63)
    tapes = scr1 & ((np.abs(lu - 0.21) < 0.007) | (np.abs(lu - 0.79) < 0.007)) & (lv > 0.18) & (lv < 0.82)
    ticks = scr1 & (((lu > 0.15) & (lu < 0.21)) | ((lu > 0.79) & (lu < 0.85))) & (np.abs((lv * 16.0) % 1.0) < 0.12)
    border1 = scr1 & ((lu < 0.105) | (lu > 0.895) | (lv < 0.105) | (lv > 0.895))
    g1 = horiz | ladder | tapes | ticks | border1
    alb[g1, :3] = c_phos
    emi[g1, :3] = c_phos * 0.95

    # --- 2) Center MFD (Radar): u in [0.33, 0.67], v in [0.50, 1.00] ---
    m2 = (u >= 0.33) & (u < 0.67) & (v >= 0.50)
    cu = (u - 0.33) / 0.34
    cv = (v - 0.50) / 0.50
    alb[m2, :3] = c_bezel
    draw_bezel_keys(m2, cu, cv)
    scr2 = m2 & (cu > 0.07) & (cu < 0.93) & (cv > 0.09) & (cv < 0.91)
    alb[scr2, :3] = c_scr
    emi[scr2, :3] = c_scr * 0.55
    rdx = cu - 0.50
    rdy = cv - 0.15
    rr = np.sqrt(rdx * rdx + rdy * rdy)
    rang = np.arctan2(rdx, np.maximum(rdy, 1e-5))
    in_cone = scr2 & (rdy > 0.0) & (np.abs(rang) < 1.05) & (rr < 0.70)
    rings = in_cone & (np.abs((rr * 5.0) % 1.0) < 0.042)
    spokes = in_cone & ((np.abs(rang) < 0.014) | (np.abs(np.abs(rang) - 0.52) < 0.014) | (np.abs(np.abs(rang) - 1.04) < 0.018))
    sweep = in_cone & (np.abs(rang - 0.26) < 0.020)
    blip = scr2 & (
        ((cu - 0.42) ** 2 + (cv - 0.58) ** 2 < 0.0004) |
        ((cu - 0.63) ** 2 + (cv - 0.46) ** 2 < 0.0004) |
        ((cu - 0.52) ** 2 + (cv - 0.70) ** 2 < 0.0004)
    )
    g2 = rings | spokes | sweep
    alb[g2, :3] = c_phos
    emi[g2, :3] = c_phos * 0.92
    alb[blip, :3] = c_amber
    emi[blip, :3] = c_amber * 1.0

    # --- 3) Right MFD (Tactical Map): u in [0.67, 1.00], v in [0.50, 1.00] ---
    m3 = (u >= 0.67) & (v >= 0.50)
    ru = (u - 0.67) / 0.33
    rv = (v - 0.50) / 0.50
    alb[m3, :3] = c_bezel
    draw_bezel_keys(m3, ru, rv)
    scr3 = m3 & (ru > 0.09) & (ru < 0.91) & (rv > 0.09) & (rv < 0.91)
    land = np.sin(ru * 7.0 + 0.5) * np.cos(rv * 6.0 - 0.3) + 0.4 * np.sin((ru + rv) * 11.0)
    alb[scr3 & (land > 0.0), :3] = np.array([0.23, 0.45, 0.33], dtype=np.float32)
    alb[scr3 & (land <= 0.0), :3] = np.array([0.11, 0.27, 0.38], dtype=np.float32)
    emi[scr3, :3] = alb[scr3, :3] * 0.55
    grid3 = scr3 & ((np.abs((ru * 6.0) % 1.0) < 0.022) | (np.abs((rv * 6.0) % 1.0) < 0.022))
    route = scr3 & (np.abs((ru - 0.50) - (rv - 0.50) * 0.45) < 0.012)
    alb[grid3, :3] = c_cyan * 0.6
    emi[grid3, :3] = c_cyan * 0.4
    alb[route, :3] = np.array([0.95, 0.96, 0.92], dtype=np.float32)
    emi[route, :3] = np.array([0.95, 0.96, 0.92], dtype=np.float32)

    # --- 4) Side console switches & annunciators: u in [0.00, 0.50], v in [0.00, 0.50] ---
    con = (u < 0.50) & (v < 0.50)
    cu4 = u / 0.50
    cv4 = v / 0.50
    alb[con, :3] = np.array([0.15, 0.18, 0.22], dtype=np.float32)
    bx = (cu4 * 10.0) % 1.0
    by = (cv4 * 10.0) % 1.0
    btn = con & (bx > 0.22) & (bx < 0.78) & (by > 0.26) & (by < 0.74)
    alb[btn, :3] = np.array([0.07, 0.08, 0.10], dtype=np.float32)
    led_i = (np.floor(cu4 * 10.0).astype(np.int32) * 31 + np.floor(cv4 * 10.0).astype(np.int32) * 17) % 8
    led = con & (bx > 0.36) & (bx < 0.64) & (by > 0.42) & (by < 0.58)
    alb[led & (led_i == 0), :3] = c_phos
    emi[led & (led_i == 0), :3] = c_phos * 0.85
    alb[led & (led_i == 1), :3] = c_amber
    emi[led & (led_i == 1), :3] = c_amber * 0.85
    alb[led & (led_i == 2), :3] = c_red
    emi[led & (led_i == 2), :3] = c_red * 0.85

    # --- 5) Matte cockpit metal: u in [0.50, 0.75], v in [0.00, 0.50] ---
    met = (u >= 0.50) & (u < 0.75) & (v < 0.50)
    alb[met, :3] = c_slate
    # Darker gunmetal upper strip for glareshield/arch (v in [0.28, 0.50])
    alb[met & (v >= 0.28), :3] = c_dark
    grain = (np.sin(u * 260.0) * np.sin(v * 260.0)) * 0.008
    alb[met, :3] = np.clip(alb[met, :3] + grain[met, None], 0.0, 1.0)

    # --- 6) K-36D-5 Seat & Harness: u in [0.75, 1.00], v in [0.00, 0.50] ---
    seat_m = (u >= 0.75) & (v < 0.50)
    alb[seat_m & (v >= 0.25), :3] = np.array([0.14, 0.15, 0.17], dtype=np.float32)
    alb[seat_m & (v < 0.25) & (u < 0.88), :3] = np.array([0.44, 0.42, 0.34], dtype=np.float32)
    stripe = (((u * 40.0 + v * 40.0) % 1.0) > 0.5)
    handle_m = seat_m & (v < 0.25) & (u >= 0.88)
    alb[handle_m & stripe, :3] = np.array([0.92, 0.74, 0.08], dtype=np.float32)
    alb[handle_m & (~stripe), :3] = np.array([0.08, 0.08, 0.08], dtype=np.float32)

    for name, data, path in (("cockpit_albedo", alb, albedo_path), ("cockpit_emissive", emi, emissive_path)):
        b_img = bpy.data.images.new(name, width=W, height=H, alpha=True)
        b_img.pixels.foreach_set(data.ravel())
        b_img.filepath_raw = path
        b_img.file_format = 'PNG'
        b_img.save()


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


def apply_aero_bevel(obj, width=0.010, segments=3, sharp_deg=38.0):
    """Apply smooth aerospace chamfer/bevel + smooth shading (no Minecraft blocks)."""
    mod = obj.modifiers.new("Bevel", 'BEVEL')
    mod.width = width
    mod.segments = segments
    mod.limit_method = 'ANGLE'
    mod.angle_limit = math.radians(30.0)
    for p in obj.data.polygons:
        p.use_smooth = True
    es = obj.modifiers.new("EdgeSplit", 'EDGE_SPLIT')
    es.split_angle = math.radians(sharp_deg)
    es.use_edge_angle = True


def make_box(name, loc, scale, rot_deg=(0, 0, 0), uv=(0.52, 0.72, 0.04, 0.24), axis='YZ', mat=None, bevel=0.009):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=loc)
    o = bpy.context.active_object
    o.name = name
    o.scale = scale
    o.rotation_euler = tuple(math.radians(a) for a in rot_deg)
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    if mat:
        o.data.materials.append(mat)
    if bevel > 0.0:
        apply_aero_bevel(o, width=bevel, segments=3)
    set_uv_box(o, *uv, axis=axis)
    return o


def make_cyl(name, loc, rad, depth, rot_deg=(0, 0, 0), segs=16, uv=(0.52, 0.72, 0.30, 0.46), mat=None):
    bpy.ops.mesh.primitive_cylinder_add(vertices=segs, radius=rad, depth=depth, location=loc)
    o = bpy.context.active_object
    o.name = name
    o.rotation_euler = tuple(math.radians(a) for a in rot_deg)
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    if mat:
        o.data.materials.append(mat)
    set_uv_box(o, *uv, axis='XZ')
    return o


def make_prism(name, profile_yz, x_front, x_back, uv=(0.52, 0.72, 0.30, 0.46), mat=None):
    """Extrude a 2D (y, z) polygon cleanly between x_back and x_front."""
    bm = bmesh.new()
    vf = [bm.verts.new(Vector((x_front, y, z))) for (y, z) in profile_yz]
    vb = [bm.verts.new(Vector((x_back,  y, z))) for (y, z) in profile_yz]
    n = len(profile_yz)
    bm.faces.new(vf)
    bm.faces.new(list(reversed(vb)))
    for i in range(n):
        inext = (i + 1) % n
        bm.faces.new((vf[i], vb[i], vb[inext], vf[inext]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(o)
    if mat:
        o.data.materials.append(mat)
    apply_aero_bevel(o, width=0.014, segments=3)
    set_uv_box(o, *uv, axis='YZ')
    return o


def export_glb(objs, path):
    bpy.ops.object.select_all(action='DESELECT')
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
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


def build_static_cockpit(mat_cockpit, mat_hud):
    objs = []
    uv_slate = (0.52, 0.72, 0.04, 0.24)
    uv_dark  = (0.52, 0.72, 0.30, 0.46)

    # --- 1) Fully Sealed Front Bulkhead & Unified Trapezoidal Glareshield ---
    # Wide bulkhead seals completely to side walls & floor (zero outside gaps!)
    dash_profile = [
        (-0.54, 0.04), ( 0.54, 0.04),
        ( 0.54, 0.49), ( 0.38, 0.58), ( 0.24, 0.625),
        (-0.24, 0.625), (-0.38, 0.58), (-0.54, 0.49),
    ]
    objs.append(make_prism("dash_bulkhead", dash_profile, 6.56, 6.22, uv=uv_slate, mat=mat_cockpit))

    # Continuous sleek trapezoidal glareshield coaming over the 3 MFDs
    cowl_profile = [
        ( 0.46, 0.48), ( 0.36, 0.595), ( 0.22, 0.642),
        (-0.22, 0.642), (-0.36, 0.595), (-0.46, 0.48),
        (-0.42, 0.47), (-0.33, 0.565), (-0.20, 0.612),
        ( 0.20, 0.612), ( 0.33, 0.565), ( 0.42, 0.47),
    ]
    objs.append(make_prism("glareshield_cowl", cowl_profile, 6.50, 6.13, uv=uv_dark, mat=mat_cockpit))

    # Forward nose deck visible ahead of windscreen
    objs.append(make_box("nose_deck", (6.72, 0.0, 0.52), (0.58, 0.88, 0.12), (0, -8, 0),
                         uv=uv_dark, mat=mat_cockpit))

    # --- 2) Beveled MFD Bezels + Separate Live Dynamic MFD Screens ---
    # Dark machined bezels recessed into dash
    objs.append(make_box("mfd_bezel_L", (6.212,  0.225, 0.465), (0.018, 0.192, 0.200), (0, -6, 0),
                         uv=uv_dark, axis='YZ', mat=mat_cockpit, bevel=0.006))
    objs.append(make_box("mfd_bezel_C", (6.212,  0.000, 0.425), (0.018, 0.232, 0.160), (0, -6, 0),
                         uv=uv_dark, axis='YZ', mat=mat_cockpit, bevel=0.006))
    objs.append(make_box("mfd_bezel_R", (6.212, -0.225, 0.465), (0.018, 0.192, 0.200), (0, -6, 0),
                         uv=uv_dark, axis='YZ', mat=mat_cockpit, bevel=0.006))

    # Separate live screen quads mapped to [0..1/3], [1/3..2/3], [2/3..1] for C++ RenderTexture2D
    # (V flipped 0.99->0.01 to match OpenGL RenderTexture2D bottom-up origin)
    mfd_screens = [
        make_box("mfd_scr_L", (6.198,  0.225, 0.465), (0.004, 0.168, 0.174), (0, -6, 0),
                 uv=(0.002, 0.331, 0.99, 0.01), axis='YZ', mat=mat_cockpit, bevel=0.0),
        make_box("mfd_scr_C", (6.198,  0.000, 0.425), (0.004, 0.206, 0.136), (0, -6, 0),
                 uv=(0.335, 0.664, 0.99, 0.01), axis='YZ', mat=mat_cockpit, bevel=0.0),
        make_box("mfd_scr_R", (6.198, -0.225, 0.465), (0.004, 0.168, 0.174), (0, -6, 0),
                 uv=(0.669, 0.998, 0.99, 0.01), axis='YZ', mat=mat_cockpit, bevel=0.0),
    ]
    # UFC & warning annunciator strip above center MFD
    objs.append(make_box("ufc_panel",  (6.195,  0.000, 0.548), (0.028, 0.20, 0.064), (0, -6, 0),
                         uv=(0.02, 0.48, 0.02, 0.48), axis='YZ', mat=mat_cockpit, bevel=0.005))
    objs.append(make_box("aux_L", (6.205,  0.355, 0.445), (0.018, 0.065, 0.135), (0, -6, 0),
                         uv=(0.02, 0.48, 0.02, 0.48), axis='YZ', mat=mat_cockpit, bevel=0.004))
    objs.append(make_box("aux_R", (6.205, -0.355, 0.445), (0.018, 0.065, 0.135), (0, -6, 0),
                         uv=(0.02, 0.48, 0.02, 0.48), axis='YZ', mat=mat_cockpit, bevel=0.004))

    # --- 3) Authentic Wide-Angle HUD Combiner Frame & Beveled Glass (refcabin1) ---
    objs.append(make_box("hud_base",   (6.26,  0.00, 0.652), (0.14, 0.22, 0.028), (0, 0, 0),
                         uv=uv_dark, mat=mat_cockpit))
    objs.append(make_box("hud_post_L", (6.24,  0.115, 0.770), (0.020, 0.014, 0.215), (0, -18, 0),
                         uv=uv_dark, mat=mat_cockpit))
    objs.append(make_box("hud_post_R", (6.24, -0.115, 0.770), (0.020, 0.014, 0.215), (0, -18, 0),
                         uv=uv_dark, mat=mat_cockpit))
    # Beveled hexagonal combiner glass tilted cleanly flush between hud_post_L and hud_post_R
    bm_h = bmesh.new()
    # Base at x=6.27, z=0.66 tilted backward 18 deg toward pilot as z rises to 0.885
    def hpt(y, z):
        dx = -(z - 0.66) * math.tan(math.radians(18.0))
        return Vector((6.275 + dx, y, z))
    h_poly = [(-0.105, 0.66), (0.105, 0.66), (0.105, 0.835), (0.060, 0.888), (-0.060, 0.888), (-0.105, 0.835)]
    vf = [bm_h.verts.new(hpt(y, z) + Vector(( 0.003, 0, 0))) for (y, z) in h_poly]
    vb = [bm_h.verts.new(hpt(y, z) + Vector((-0.003, 0, 0))) for (y, z) in h_poly]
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
    set_uv_box(hud_glass, *uv_dark, axis='YZ')

    # --- 4) Sealed Side Consoles, Sidewalls, Canopy Sills & Floor ---
    for side, sname in ((1, "L"), (-1, "R")):
        # Angled switch console sweeping smoothly from dash back beside pilot
        objs.append(make_box(f"console_{sname}", (5.68, side * 0.42, 0.30), (1.16, 0.26, 0.20),
                             (side * -22, 0, 0), uv=(0.02, 0.48, 0.02, 0.48), axis='XY', mat=mat_cockpit))
        # Sealed outer cockpit tub wall
        objs.append(make_box(f"wall_{sname}", (5.65, side * 0.53, 0.30), (1.50, 0.06, 0.52),
                             (0, 0, 0), uv=uv_slate, mat=mat_cockpit))
        # Sleek dark canopy sill rail
        objs.append(make_box(f"sill_{sname}", (5.65, side * 0.51, 0.53), (1.50, 0.075, 0.042),
                             (0, 0, 0), uv=uv_dark, mat=mat_cockpit))

    objs.append(make_box("floor", (5.60, 0.0, 0.04), (1.55, 1.12, 0.06), (0, 0, 0),
                         uv=uv_dark, mat=mat_cockpit))
    # Rear cockpit bulkhead behind seat
    objs.append(make_box("rear_bulkhead", (4.82, 0.0, 0.45), (0.08, 1.06, 0.85), (0, 0, 0),
                         uv=uv_dark, mat=mat_cockpit))

    # --- 5) Smooth 36-Segment Sleek Canopy Windscreen Arch + Flush Overhead Console ---
    bm = bmesh.new()
    n_arc = 36
    arch_rings = []
    for i in range(n_arc + 1):
        a = math.pi * i / n_arc
        y = 0.505 * math.cos(a)
        z = 0.525 + 0.505 * (math.sin(a) ** 0.86)
        x = 6.20 - 0.14 * math.sin(a)
        ny = math.cos(a)
        nz = math.sin(a)
        r_in, r_out = 0.015, 0.022
        arch_rings.append([
            bm.verts.new(Vector((x + 0.026, y - ny * r_in, z - nz * r_in))),
            bm.verts.new(Vector((x + 0.026, y + ny * r_out, z + nz * r_out))),
            bm.verts.new(Vector((x - 0.026, y + ny * r_out, z + nz * r_out))),
            bm.verts.new(Vector((x - 0.026, y - ny * r_in, z - nz * r_in))),
        ])
    for i in range(n_arc):
        r0, r1 = arch_rings[i], arch_rings[i + 1]
        for k in range(4):
            kn = (k + 1) % 4
            bm.faces.new((r0[k], r0[kn], r1[kn], r1[k]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new("canopy_arch")
    bm.to_mesh(me)
    bm.free()
    arch = bpy.data.objects.new("canopy_arch", me)
    bpy.context.collection.objects.link(arch)
    arch.data.materials.append(mat_cockpit)
    set_uv_box(arch, *uv_dark, axis='YZ')
    for p in arch.data.polygons:
        p.use_smooth = True
    objs.append(arch)

    # Flush overhead switch strip integrated into canopy crown + IRST mirror (refcabin1)
    objs.append(make_box("overhead_pod", (6.06, 0.0, 1.015), (0.06, 0.22, 0.036), (0, 0, 0),
                         uv=(0.04, 0.44, 0.04, 0.22), mat=mat_cockpit))
    objs.append(make_cyl("overhead_mirror", (6.08, -0.14, 0.965), 0.028, 0.034, (0, 90, 0),
                         uv=uv_dark, mat=mat_cockpit))

    # --- 6) K-36D-5 Ejection Seat (refcabin2.jpg) ---
    objs.append(make_box("seat_pan", (5.26, 0.0, 0.16), (0.44, 0.44, 0.12), (0, -6, 0),
                         uv=(0.76, 0.98, 0.26, 0.48), mat=mat_cockpit))
    objs.append(make_box("seat_back", (5.00, 0.0, 0.48), (0.14, 0.44, 0.64), (0, -18, 0),
                         uv=(0.76, 0.98, 0.26, 0.48), mat=mat_cockpit))
    objs.append(make_box("seat_headrest", (4.90, 0.0, 0.84), (0.16, 0.28, 0.22), (0, -14, 0),
                         uv=(0.76, 0.98, 0.26, 0.48), mat=mat_cockpit))
    objs.append(make_box("eject_handle", (5.52, 0.0, 0.21), (0.045, 0.13, 0.028), (0, 0, 0),
                         uv=(0.89, 0.99, 0.02, 0.22), mat=mat_cockpit))

    return objs, hud_glass, mfd_screens


def build_animated_stick(mat_cockpit):
    """Sculpted HOTAS flight stick pivoted at base (5.92, 0.0, 0.16)."""
    pivot = Vector((5.92, 0.0, 0.16))
    parts = [
        make_cyl("stick_boot",  (5.92, 0.0, 0.20), 0.052, 0.08, uv=(0.76, 0.98, 0.26, 0.48), mat=mat_cockpit),
        make_cyl("stick_shaft", (5.92, 0.0, 0.30), 0.017, 0.14, (0, 8, 0), uv=(0.52, 0.72, 0.30, 0.46), mat=mat_cockpit),
        make_cyl("stick_grip",  (5.90, 0.0, 0.40), 0.024, 0.12, (0, -10, 0), uv=(0.76, 0.98, 0.26, 0.48), mat=mat_cockpit),
        make_box("stick_head",  (5.91, 0.0, 0.46), (0.052, 0.056, 0.048), (0, -14, 0),
                 uv=(0.52, 0.72, 0.30, 0.46), mat=mat_cockpit),
    ]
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


def build_animated_throttle(mat_cockpit):
    """Dual AL-41F1 thrust levers on left console, pivoted at (5.68, +0.39, 0.26)."""
    pivot = Vector((5.68, 0.39, 0.26))
    parts = [
        make_box("thr_arm_L", (5.68, 0.42, 0.35), (0.022, 0.022, 0.16), (0, -12, 0),
                 uv=(0.52, 0.72, 0.30, 0.46), mat=mat_cockpit),
        make_box("thr_arm_R", (5.68, 0.36, 0.35), (0.022, 0.022, 0.16), (0, -12, 0),
                 uv=(0.52, 0.72, 0.30, 0.46), mat=mat_cockpit),
        make_cyl("thr_grip_L", (5.70, 0.425, 0.43), 0.028, 0.065, (90, 0, 0),
                 uv=(0.76, 0.98, 0.26, 0.48), mat=mat_cockpit),
        make_cyl("thr_grip_R", (5.70, 0.355, 0.43), 0.028, 0.065, (90, 0, 0),
                 uv=(0.76, 0.98, 0.26, 0.48), mat=mat_cockpit),
    ]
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


def main():
    clear_scene()
    alb_path = os.path.join(OUT_DIR, "cockpit_albedo.png")
    emi_path = os.path.join(OUT_DIR, "cockpit_emissive.png")
    generate_cockpit_textures(alb_path, emi_path, size=1024)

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

    print(f"SUCCESS: Exported Iteration 2 Su-57 cockpit GLBs to {OUT_DIR}")


if __name__ == "__main__":
    main()
