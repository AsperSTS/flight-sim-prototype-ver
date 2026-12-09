#!/usr/bin/env python3
"""
Procedural articulated Lockheed Martin F-22 Raptor exterior 3D model generator
for Blender 5.x, calibrated to blueprints/f22/ref_3view.jpg & ref_exterior.jpg:
  - Length:   18.92 m (nose +9.55, 2D nozzle exit -9.37)
  - Wingspan: 13.56 m (y = +/-6.78)
  - Diamond-clipped delta wings (42 deg LE sweep, -17 deg TE sweep)
  - Caret-shaped diamond side intakes, outward-canted (28 deg) twin vertical tails
  - Rectangular 2D thrust-vectoring F119-PW-100 exhaust nozzles
  - Frameless gold-tinted bubble canopy & Have Glass V metallic stealth camo

Outputs 15 articulated .glb parts + f22_albedo.png into raylib/resources/models/f22/.
"""

import math
import os
import bpy
import bmesh
import numpy as np
from mathutils import Vector, Matrix

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, "..", ".."))
OUT_DIR = os.path.join(REPO_ROOT, "raylib", "resources", "models", "f22")
os.makedirs(OUT_DIR, exist_ok=True)


def generate_f22_albedo(path: str, size: int = 2048) -> str:
    """Generate 2048x2048 Have Glass V metallic stealth camo atlas for F-22."""
    H, W = size, size
    img = np.zeros((H, W, 4), dtype=np.float32)
    img[..., 3] = 1.0

    # Have Glass V two-tone metallic grey palette (ref_exterior.jpg)
    c_light  = np.array([0.56, 0.59, 0.62], dtype=np.float32)  # light metallic silver-grey
    c_mid    = np.array([0.41, 0.44, 0.47], dtype=np.float32)  # mid stealth grey
    c_dark   = np.array([0.27, 0.30, 0.33], dtype=np.float32)  # dark Have Glass patch
    c_edge   = np.array([0.66, 0.69, 0.71], dtype=np.float32)  # RAM light grey wing edges
    c_seam   = np.array([0.16, 0.18, 0.20], dtype=np.float32)  # panel line
    c_ti     = np.array([0.24, 0.24, 0.26], dtype=np.float32)  # 2D nozzle dark titanium
    c_ti_hot = np.array([0.40, 0.34, 0.27], dtype=np.float32)  # heat-tinted nozzle lip
    c_dark_i = np.array([0.12, 0.13, 0.15], dtype=np.float32)  # intake throat / tires
    c_usaf   = np.array([0.68, 0.71, 0.74], dtype=np.float32)  # low-vis USAF marking

    img[..., :3] = c_light
    u_1d = np.linspace(0.0, 1.0, W, dtype=np.float32)
    v_1d = np.linspace(0.0, 1.0, H, dtype=np.float32)
    u, v = np.meshgrid(u_1d, v_1d)

    ax = (u - 0.02) / 0.70 * 20.4 - 10.2
    ay = (v - 0.02) / 0.96 * 14.4 - 7.2
    abs_y = np.abs(ay)
    main_mask = (u <= 0.73)

    # Smooth organic Have Glass V stealth camo blobs (smooth sinusoidal waves)
    wave1 = (np.sin(ax * 0.55 + abs_y * 0.42)
             + 0.65 * np.cos(ax * 0.92 - abs_y * 0.85 + 0.8)
             + 0.45 * np.sin(ax * 1.45 + abs_y * 1.15 - 1.1))
    camo_dark = main_mask & (wave1 > 0.42)
    camo_mid  = main_mask & (wave1 > -0.25) & (~camo_dark)
    img[camo_mid, :3]  = c_mid
    img[camo_dark, :3] = c_dark

    # Light RAM leading-edge & wingtip trim strips (signature F-22 feature!)
    le_x = 1.65 - (abs_y - 1.65) * 0.90
    ram_le = main_mask & (abs_y > 1.55) & (abs_y < 6.85) & (np.abs(ax - le_x) < 0.34)
    img[ram_le, :3] = c_edge
    radome = main_mask & (ax > 6.45) & (abs_y < 1.15)
    img[radome, :3] = c_mid * 1.12

    # Sawtooth stealth panel lines
    zig = 0.14 * np.abs(((abs_y * 2.2) % 1.0) - 0.5)
    for sx in (-6.5, -3.8, -1.2, 1.4, 3.8, 6.4):
        seam = main_mask & (np.abs(ax - (sx + zig)) < 0.028)
        img[seam, :3] = c_seam
    for sy in (1.45, 2.85, 4.45):
        seam = main_mask & (np.abs(abs_y - sy) < 0.025) & (ax > -6.5) & (ax < 3.5)
        img[seam, :3] = c_seam

    # Low-vis USAF roundel (bar + circle) on outer wings
    for sy_sign in (1.0, -1.0):
        cx, cy = -2.35, sy_sign * 4.75
        dx, dy = ax - cx, ay - cy
        circ = main_mask & ((dx * dx + dy * dy) < 0.24**2)
        bar  = main_mask & (np.abs(dx) < 0.11) & (np.abs(dy) < 0.58)
        img[bar | circ, :3] = c_usaf

    # Right atlas region u in [0.74, 0.98]:
    #   v in [0.68, 0.98]: Canted vertical tails (dark stealth grey + light RAM edge)
    vt_mask = (u >= 0.735) & (v >= 0.68)
    img[vt_mask, :3] = c_mid
    vt_blob = vt_mask & (np.sin(u * 26.0 + v * 19.0) > 0.15)
    img[vt_blob, :3] = c_dark
    vt_ram = vt_mask & ((u < 0.76) | (v > 0.955))
    img[vt_ram, :3] = c_edge

    #   v in [0.35, 0.67]: Metallic 2D F119 titanium nozzles (triggers metallic in aircraft.fs!)
    ti_mask = (u >= 0.735) & (v >= 0.35) & (v < 0.68)
    img[ti_mask, :3] = c_ti
    ti_hot = ti_mask & (u > 0.88)
    img[ti_hot, :3] = c_ti_hot
    ti_rib = ti_mask & (((v * 48.0) % 1.0) < 0.10)
    img[ti_rib, :3] = c_seam

    #   v in [0.18, 0.35]: Dark intake throats, tires, struts
    dk_mask = (u >= 0.735) & (v >= 0.18) & (v < 0.35)
    img[dk_mask, :3] = c_dark_i

    #   v in [0.02, 0.18]: Bright metallic landing gear struts / white USAF gear bays
    st_mask = (u >= 0.735) & (v < 0.18)
    img[st_mask, :3] = np.array([0.78, 0.80, 0.82], dtype=np.float32)

    bl_img = bpy.data.images.new("f22_albedo", width=W, height=H, alpha=True)
    bl_img.pixels.foreach_set(img.ravel())
    bl_img.filepath_raw = path
    bl_img.file_format = "PNG"
    bl_img.save()
    return path


def make_material(name: str, tex_path: str = None, color=(0.5, 0.5, 0.5, 1.0)):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes.get("Principled BSDF")
    if tex_path:
        tex_node = nt.nodes.new("ShaderNodeTexImage")
        tex_node.image = bpy.data.images.load(tex_path, check_existing=True)
        nt.links.new(tex_node.outputs["Color"], bsdf.inputs["Base Color"])
    else:
        bsdf.inputs["Base Color"].default_value = color
    bsdf.inputs["Roughness"].default_value = 0.38
    return mat


def create_loft(name: str, rings, close_front=True, close_back=True, mat=None):
    bm = bmesh.new()
    n_rings = len(rings)
    n_pts = len(rings[0])
    v_rings = [[bm.verts.new(Vector(p)) for p in r] for r in rings]
    for i in range(n_rings - 1):
        for j in range(n_pts):
            jn = (j + 1) % n_pts
            try:
                bm.faces.new((v_rings[i][j], v_rings[i][jn], v_rings[i+1][jn], v_rings[i+1][j]))
            except ValueError:
                pass
    if close_front:
        try: bm.faces.new(list(reversed(v_rings[0])))
        except ValueError: pass
    if close_back:
        try: bm.faces.new(v_rings[-1])
        except ValueError: pass
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    obj = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(obj)
    if mat:
        obj.data.materials.append(mat)
    return obj


def create_airfoil_wing(name: str, stations, mat=None):
    t_u = [0.0, 0.10, 0.25, 0.45, 0.68, 0.86, 1.0]
    t_l = [0.86, 0.68, 0.45, 0.25, 0.10]
    rings = []
    for le, te, thick, camber in stations:
        le_v, te_v = Vector(le), Vector(te)
        cv = te_v - le_v
        ring = []
        for t in t_u:
            prof = math.sin(math.pi * t) ** 0.85
            p = le_v + cv * t
            p.z += thick * 0.55 * prof + camber * math.sin(math.pi * t)
            ring.append(p)
        for t in t_l:
            prof = math.sin(math.pi * t) ** 0.85
            p = le_v + cv * t
            p.z -= thick * 0.45 * prof - camber * math.sin(math.pi * t)
            ring.append(p)
        rings.append(ring)
    return create_loft(name, rings, True, True, mat)


def assign_planar_uv(obj, u_min=0.02, u_max=0.72, v_min=0.02, v_max=0.98):
    me = obj.data
    if not me.uv_layers:
        me.uv_layers.new(name="UVMap")
    uv_layer = me.uv_layers.active.data
    for poly in me.polygons:
        for li in poly.loop_indices:
            co = me.vertices[me.loops[li].vertex_index].co
            u = u_min + max(0.0, min(1.0, (co.x + 10.2) / 20.4)) * (u_max - u_min)
            v = v_min + max(0.0, min(1.0, (co.y + 7.2) / 14.4)) * (v_max - v_min)
            uv_layer[li].uv = (u, v)


def assign_region_uv(obj, u0, u1, v0, v1):
    me = obj.data
    if not me.uv_layers:
        me.uv_layers.new(name="UVMap")
    uv_layer = me.uv_layers.active.data
    xs = [v.co.x for v in me.vertices] or [0.0]
    zs = [v.co.z for v in me.vertices] or [0.0]
    xmin, xmax = min(xs), max(xs)
    zmin, zmax = min(zs), max(zs)
    dx = max(xmax - xmin, 1e-4)
    dz = max(zmax - zmin, 1e-4)
    for poly in me.polygons:
        for li in poly.loop_indices:
            co = me.vertices[me.loops[li].vertex_index].co
            u = u0 + ((co.x - xmin) / dx) * (u1 - u0)
            v = v0 + ((co.z - zmin) / dz) * (v1 - v0)
            uv_layer[li].uv = (u, v)


def smooth_shade(obj):
    for p in obj.data.polygons:
        p.use_smooth = True


def build_fuselage(mat):
    # F-22 sharp chined diamond nose -> wide twin-engine stealth body -> flat rear deck
    # (x, half_w, z_top, z_bot, z_chine, flat)
    stations = [
        ( 9.55, 0.015,  0.01, -0.01,  0.00, 0.15),
        ( 8.80, 0.28,   0.18, -0.15, -0.02, 0.22),
        ( 7.70, 0.62,   0.40, -0.30, -0.02, 0.28),
        ( 6.45, 0.96,   0.64, -0.45,  0.00, 0.35),
        ( 5.00, 1.24,   0.82, -0.58,  0.04, 0.42),
        ( 3.40, 1.48,   0.92, -0.68,  0.08, 0.50),
        ( 1.60, 1.96,   0.94, -0.76,  0.10, 0.65),
        (-0.80, 2.08,   0.88, -0.76,  0.08, 0.72),
        (-3.60, 2.04,   0.80, -0.70,  0.06, 0.74),
        (-6.20, 1.88,   0.68, -0.58,  0.05, 0.70),
        (-8.20, 1.56,   0.48, -0.42,  0.03, 0.65),
        (-9.15, 0.42,   0.22, -0.18,  0.02, 0.40),
    ]
    rings = []
    for x, hw, zt, zb, zc, fl in stations:
        ring = []
        # 16 points around diamond-chined cross-section
        angles_top = [0.0, 0.16, 0.36, 0.58, 0.80, 1.0]
        # Starboard chine -> top -> port chine
        for t in angles_top:
            y = -hw * (1.0 - t)
            z = zc + (zt - zc) * (math.sin(t * math.pi * 0.5) ** (1.0 - 0.35 * fl))
            ring.append((x, y, z))
        for t in reversed(angles_top[:-1]):
            y = hw * (1.0 - t)
            z = zc + (zt - zc) * (math.sin(t * math.pi * 0.5) ** (1.0 - 0.35 * fl))
            ring.append((x, y, z))
        # Port chine -> flat stealth belly -> starboard chine
        for t in [0.25, 0.60, 1.0, 0.60, 0.25]:
            pass
        ring.append((x,  hw * 0.72, zb * 0.88))
        ring.append((x,  hw * 0.30, zb))
        ring.append((x, -hw * 0.30, zb))
        ring.append((x, -hw * 0.72, zb * 0.88))
        rings.append(ring)
    obj = create_loft("f22_fuselage", rings, True, True, mat)
    assign_planar_uv(obj)
    smooth_shade(obj)
    return obj


def build_caret_intake(side: float, mat):
    """F-22 signature angled diamond caret side intake."""
    s = side  # +1 port, -1 starboard
    rings = [
        # Sharp forward-swept caret lip (x=3.55 top, 3.05 bot)
        [(3.45, s * 1.15, 0.44), (3.60, s * 2.12, 0.26), (3.05, s * 1.92, -0.58), (3.10, s * 1.05, -0.52)],
        [(1.80, s * 1.18, 0.52), (1.80, s * 2.18, 0.22), (1.80, s * 2.02, -0.64), (1.80, s * 1.08, -0.58)],
        [(-1.20, s * 1.12, 0.56), (-1.20, s * 2.08, 0.18), (-1.20, s * 1.92, -0.64), (-1.20, s * 1.05, -0.58)],
        [(-5.80, s * 0.95, 0.48), (-5.80, s * 1.82, 0.14), (-5.80, s * 1.65, -0.50), (-5.80, s * 0.85, -0.46)],
        [(-8.20, s * 0.75, 0.38), (-8.20, s * 1.52, 0.10), (-8.20, s * 1.40, -0.38), (-8.20, s * 0.65, -0.36)],
    ]
    if s < 0:
        rings = [list(reversed(r)) for r in rings]
    obj = create_loft(f"f22_intake_{'L' if s > 0 else 'R'}", rings, True, True, mat)
    assign_planar_uv(obj)
    return obj


def build_wing(side: float, mat):
    """F-22 diamond-clipped delta wing: 42 deg LE sweep, -17 deg forward TE sweep."""
    s = side
    stations = [
        (( 1.85, s * 1.65, 0.08), (-5.20, s * 1.65, 0.06), 0.36, 0.03),
        (( 0.30, s * 3.35, 0.06), (-4.68, s * 3.35, 0.05), 0.26, 0.02),
        ((-1.25, s * 5.05, 0.03), (-4.16, s * 5.05, 0.03), 0.18, 0.01),
        ((-2.85, s * 6.78, 0.00), (-3.72, s * 6.78, 0.00), 0.08, 0.00),
    ]
    if s < 0:
        stations = list(reversed(stations))
    obj = create_airfoil_wing(f"f22_wing_{'L' if s > 0 else 'R'}", stations, mat)
    assign_planar_uv(obj)
    smooth_shade(obj)
    return obj


def build_canopy(mat_glass):
    """Frameless teardrop gold-tinted F-22 bubble canopy."""
    stations = [
        (6.45, 0.04, 0.64, 0.62),
        (5.75, 0.38, 1.18, 0.76),
        (4.80, 0.54, 1.44, 0.84),
        (3.85, 0.56, 1.46, 0.88),
        (2.85, 0.48, 1.28, 0.90),
        (1.85, 0.30, 1.04, 0.90),
        (1.05, 0.06, 0.92, 0.90),
    ]
    rings = []
    for x, hw, zt, zb in stations:
        ring = []
        for k in range(12):
            ang = math.pi * k / 11.0
            y = -hw * math.cos(ang)
            z = zb + (zt - zb) * math.sin(ang)
            ring.append((x, y, z))
        rings.append(ring)
    obj = create_loft("canopy_glass", rings, True, True, mat_glass)
    smooth_shade(obj)
    return obj


def build_vtail(side: float, mat):
    """Outward-canted (28 deg) trapezoidal F-22 twin vertical stabilizer."""
    s = side
    cant = math.radians(28.0)
    stations = []
    for h, le_x, te_x, th in [
        (0.00, -4.35, -7.85, 0.16),
        (1.15, -5.18, -8.02, 0.12),
        (2.45, -6.12, -8.20, 0.07),
    ]:
        y_off = s * (1.28 + h * math.sin(cant))
        z_off = 0.58 + h * math.cos(cant)
        # Rotate thickness slightly for fin profile
        stations.append(((le_x, y_off, z_off), (te_x, y_off, z_off), th, 0.0))
    # Build vertical fin loft with thickness along Y-normal
    t_u = [0.0, 0.15, 0.40, 0.70, 1.0]
    t_l = [0.70, 0.40, 0.15]
    rings = []
    ny = math.cos(cant)
    nz = -s * math.sin(cant)
    for (le, te, th, _) in stations:
        le_v, te_v = Vector(le), Vector(te)
        cv = te_v - le_v
        ring = []
        for t in t_u:
            prof = math.sin(math.pi * t) ** 0.85
            p = le_v + cv * t
            p.y += ny * th * 0.5 * prof
            p.z += nz * th * 0.5 * prof
            ring.append(p)
        for t in t_l:
            prof = math.sin(math.pi * t) ** 0.85
            p = le_v + cv * t
            p.y -= ny * th * 0.5 * prof
            p.z -= nz * th * 0.5 * prof
            ring.append(p)
        rings.append(ring)
    obj = create_loft(f"vtail_{'L' if s > 0 else 'R'}", rings, True, True, mat)
    assign_region_uv(obj, 0.74, 0.97, 0.69, 0.97)
    smooth_shade(obj)
    return obj


def build_stab(side: float, mat):
    """Notched diamond F-22 horizontal stabilator."""
    s = side
    stations = [
        ((-5.65, s * 1.48, 0.04), (-8.85, s * 1.48, 0.02), 0.15, 0.0),
        ((-6.70, s * 2.95, 0.02), (-9.02, s * 2.95, 0.01), 0.11, 0.0),
        ((-7.65, s * 4.25, 0.00), (-8.72, s * 4.25, 0.00), 0.06, 0.0),
    ]
    if s < 0:
        stations = list(reversed(stations))
    obj = create_airfoil_wing(f"stab_{'L' if s > 0 else 'R'}", stations, mat)
    assign_planar_uv(obj)
    smooth_shade(obj)
    return obj


def build_elevon(side: float, mat):
    s = side
    stations = [
        ((-4.85, s * 1.85, 0.04), (-5.28, s * 1.85, 0.04), 0.10, 0.0),
        ((-4.05, s * 5.20, 0.02), (-4.42, s * 5.20, 0.02), 0.07, 0.0),
    ]
    if s < 0:
        stations = list(reversed(stations))
    obj = create_airfoil_wing(f"elevon_{'L' if s > 0 else 'R'}", stations, mat)
    assign_planar_uv(obj)
    return obj


def build_levcon(side: float, mat):
    """Leading-edge flap on F-22 wing (uses levcon slot cleanly)."""
    s = side
    stations = [
        (( 1.65, s * 1.90, 0.06), ( 1.20, s * 1.90, 0.06), 0.10, 0.0),
        ((-2.45, s * 6.35, 0.01), (-2.80, s * 6.35, 0.01), 0.06, 0.0),
    ]
    if s < 0:
        stations = list(reversed(stations))
    obj = create_airfoil_wing(f"levcon_{'L' if s > 0 else 'R'}", stations, mat)
    assign_planar_uv(obj)
    return obj


def build_2d_nozzle(side: float, mat):
    """Signature F-22 rectangular 2D thrust-vectoring F119 exhaust nozzle."""
    s = side
    cy = s * 0.92
    rings = [
        [(-8.05, cy - 0.56,  0.34), (-8.05, cy + 0.56,  0.34),
         (-8.05, cy + 0.56, -0.32), (-8.05, cy - 0.56, -0.32)],
        [(-8.75, cy - 0.52,  0.30), (-8.75, cy + 0.52,  0.30),
         (-8.75, cy + 0.52, -0.28), (-8.75, cy - 0.52, -0.28)],
        [(-9.38, cy - 0.44,  0.22), (-9.38, cy + 0.44,  0.22),
         (-9.38, cy + 0.44, -0.20), (-9.38, cy - 0.44, -0.20)],
    ]
    obj = create_loft(f"nozzle_{'L' if s > 0 else 'R'}", rings, True, True, mat)
    assign_region_uv(obj, 0.74, 0.97, 0.36, 0.66)
    return obj


def build_gear(name: str, x: float, y: float, mat_camo):
    bpy.ops.mesh.primitive_cylinder_add(vertices=10, radius=0.09, depth=1.35,
                                        location=(x, y, -1.25))
    strut = bpy.context.active_object
    assign_region_uv(strut, 0.76, 0.94, 0.04, 0.16)
    bpy.ops.mesh.primitive_cylinder_add(vertices=14, radius=0.34, depth=0.24,
                                        location=(x, y, -1.78),
                                        rotation=(math.radians(90.0), 0.0, 0.0))
    wheel = bpy.context.active_object
    assign_region_uv(wheel, 0.76, 0.94, 0.20, 0.32)
    bpy.ops.object.select_all(action='DESELECT')
    strut.select_set(True)
    wheel.select_set(True)
    bpy.context.view_layer.objects.active = strut
    bpy.ops.object.join()
    strut.name = name
    strut.data.materials.clear()
    strut.data.materials.append(mat_camo)
    return strut


def export_glb(objs, out_path: str):
    if not isinstance(objs, list):
        objs = [objs]
    bpy.ops.object.select_all(action='DESELECT')
    for o in objs:
        o.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    bpy.ops.export_scene.gltf(
        filepath=out_path,
        export_format='GLB',
        use_selection=True,
        export_yup=True,
        export_apply=True,
        export_texcoords=True,
        export_normals=True,
        export_materials='NONE',
    )


def main():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    albedo_path = os.path.join(OUT_DIR, "f22_albedo.png")
    generate_f22_albedo(albedo_path, size=2048)

    mat_camo  = make_material("F22_Camo", albedo_path)
    mat_glass = make_material("F22_Glass", None, (0.76, 0.58, 0.22, 0.45))

    fus     = build_fuselage(mat_camo)
    in_L    = build_caret_intake(+1.0, mat_camo)
    in_R    = build_caret_intake(-1.0, mat_camo)
    wing_L  = build_wing(+1.0, mat_camo)
    wing_R  = build_wing(-1.0, mat_camo)
    canopy  = build_canopy(mat_glass)
    vtail_L = build_vtail(+1.0, mat_camo)
    vtail_R = build_vtail(-1.0, mat_camo)
    stab_L  = build_stab(+1.0, mat_camo)
    stab_R  = build_stab(-1.0, mat_camo)
    elv_L   = build_elevon(+1.0, mat_camo)
    elv_R   = build_elevon(-1.0, mat_camo)
    lvc_L   = build_levcon(+1.0, mat_camo)
    lvc_R   = build_levcon(-1.0, mat_camo)
    noz_L   = build_2d_nozzle(+1.0, mat_camo)
    noz_R   = build_2d_nozzle(-1.0, mat_camo)
    g_nose  = build_gear("gear_nose", 4.6, 0.0, mat_camo)
    g_mL    = build_gear("gear_main_L", -1.4, +2.2, mat_camo)
    g_mR    = build_gear("gear_main_R", -1.4, -2.2, mat_camo)

    # Join static airframe parts
    bpy.ops.object.select_all(action='DESELECT')
    for o in [fus, in_L, in_R, wing_L, wing_R]:
        o.select_set(True)
    bpy.context.view_layer.objects.active = fus
    bpy.ops.object.join()
    fus.name = "airframe"

    exports = {
        "airframe.glb":     fus,
        "canopy_glass.glb": canopy,
        "vtail_L.glb":      vtail_L,
        "vtail_R.glb":      vtail_R,
        "stab_L.glb":       stab_L,
        "stab_R.glb":       stab_R,
        "elevon_L.glb":     elv_L,
        "elevon_R.glb":     elv_R,
        "levcon_L.glb":     lvc_L,
        "levcon_R.glb":     lvc_R,
        "nozzle_L.glb":     noz_L,
        "nozzle_R.glb":     noz_R,
        "gear_nose.glb":    g_nose,
        "gear_main_L.glb":  g_mL,
        "gear_main_R.glb":  g_mR,
    }
    for fname, obj in exports.items():
        export_glb(obj, os.path.join(OUT_DIR, fname))

    print(f"F-22 Raptor exported ({len(exports)} GLBs + f22_albedo.png) -> {OUT_DIR}")


if __name__ == "__main__":
    main()
