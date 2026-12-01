"""
blender_model.py —— 在 Blender 5.3 里从零建「花房 v2 · 柜式」真模型

用法：
    blender.exe --background --factory-startup --python tools/blender_model.py -- [--preview] [--norender]

产出：
    web/assets/pod_concept.blend   （分好集合、可直接打开继续改）
    web/assets/pod_concept.glb     （给 web/ 的 three.js 以后用 GLTFLoader 接）
    web/assets/renders/pod_hero.png、pod_top.png

形态（参照市售柜式种植机 / 爬宠恒温箱）：
    上下两层"实心层" + 中间一圈透明腔
      · 底部 26..80  抽拉水箱（水泵在里面，加水不用开柜门）
      · 台面 80..88  承重板
      · 腔体 88..380 四周 2020 铝型材 + 亚克力 + 双开前门
      · 顶部 380..436 **整层机箱**，与柜体同宽同深、无缝，前面板即控制面，
                     侧面百叶散热；排气扇藏在腔体顶，风从侧百叶出去
    ❗ 电控不是"在顶上加个盒子"，是把机箱做成柜体的一层——这是参考图的核心
    ❗ 朝上不开任何洞，避免落灰和冷凝水倒灌

坐标：Blender 是 Z 朝上。位置一律 (x, y=深度, z=高度)，尺寸一律 (宽X, 深Y, 高Z)。
"""
import bpy
import bmesh
import math
import os
import sys
from mathutils import Vector, Matrix, Euler

MM = 0.001
ROOT = r"D:\MCU\ESP32_code\SmartPlant_Hub"
RENDER_DIR = os.path.join(ROOT, "web", "assets", "renders")
os.makedirs(RENDER_DIR, exist_ok=True)

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
PREVIEW = "--preview" in argv
NO_RENDER = "--norender" in argv
CYBER = "--cyber" in argv              # 赛博朋克皮肤：同一套几何，换材质 + 加霓虹件
SUFFIX = "_cyber" if CYBER else ""

OUT_BLEND = os.path.join(ROOT, "web", "assets", f"pod_concept{SUFFIX}.blend")
OUT_GLB = os.path.join(ROOT, "web", "assets", f"pod_concept{SUFFIX}.glb")

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.scale_length = 1.0


# ============================================================ 材质
def mat(name, color, rough=0.6, metal=0.0, alpha=1.0, emit=None, emit_str=0.0,
        transmission=0.0, ior=1.45):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
    b.inputs["Base Color"].default_value = (*color, 1.0)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    b.inputs["Alpha"].default_value = alpha
    if "Transmission Weight" in b.inputs:
        b.inputs["Transmission Weight"].default_value = transmission
    if "IOR" in b.inputs:
        b.inputs["IOR"].default_value = ior
    if emit is not None:
        b.inputs["Emission Color"].default_value = (*emit, 1.0)
        b.inputs["Emission Strength"].default_value = emit_str
    if alpha < 1.0:
        for attr, val in (("blend_method", 'BLEND'), ("surface_render_method", 'BLENDED')):
            try:
                setattr(m, attr, val)
            except Exception:
                pass
    m.diffuse_color = (*color, alpha)
    return m


def build_materials(cyber):
    """两套配色。几何完全一样，只有材质和几个霓虹附加件不同。"""
    if cyber:
        return {
            "body":    mat("Body_Graphite", (0.030, 0.034, 0.042), rough=0.28, metal=0.55),
            "body2":   mat("Body_Carbon",   (0.060, 0.066, 0.078), rough=0.38, metal=0.45),
            "alu":     mat("Alu_Black",     (0.085, 0.090, 0.105), rough=0.26, metal=0.95),
            "alu_dk":  mat("Alu_Black2",    (0.045, 0.048, 0.058), rough=0.34, metal=0.90),
            "steel":   mat("Steel_Cold",    (0.35, 0.37, 0.42), rough=0.18, metal=0.95),
            "dark":    mat("Plastic_Black", (0.015, 0.017, 0.022), rough=0.30),
            "glass":   mat("Acrylic_Smoke", (0.20, 0.62, 0.72), rough=0.04, alpha=0.11),
            "bottle":  mat("Tank_Dark",     (0.10, 0.55, 0.65), rough=0.10, alpha=0.35),
            "water":   mat("Water_Neon",    (0.05, 0.70, 0.85), rough=0.06, alpha=0.60,
                           emit=(0.0, 0.55, 0.70), emit_str=0.6),
            "terra":   mat("Pot_Black",     (0.10, 0.105, 0.12), rough=0.72),
            "soil":    mat("Soil",          (0.05, 0.04, 0.035), rough=0.97),
            "leaf":    mat("Leaf_Acid",     (0.16, 0.55, 0.22), rough=0.42),
            "stem":    mat("Stem",          (0.10, 0.28, 0.11), rough=0.62),
            "led":     mat("LED_Cyan",      (0.80, 0.97, 1.00), rough=0.40,
                           emit=(0.55, 0.95, 1.0), emit_str=14.0),
            "screen":  mat("Screen_Cyan",   (0.02, 0.05, 0.07), rough=0.12,
                           emit=(0.20, 0.95, 1.0), emit_str=1.3),
            "strip":   mat("Strip_Cyan",    (0.10, 0.60, 0.70), rough=0.30,
                           emit=(0.25, 0.95, 1.0), emit_str=1.8),
            "accent":  mat("Neon_Cyan",     (0.0, 0.60, 0.75), rough=0.30,
                           emit=(0.0, 0.85, 1.0), emit_str=6.0),
            "accent2": mat("Neon_Magenta",  (0.70, 0.03, 0.30), rough=0.30,
                           emit=(1.0, 0.06, 0.45), emit_str=6.0),
            "btn":     mat("Btn_Cyan",      (0.05, 0.50, 0.60), rough=0.32,
                           emit=(0.10, 0.90, 1.00), emit_str=1.6),
        }
    return {
        "body":    mat("Body_White",   (0.93, 0.92, 0.90), rough=0.62),
        "body2":   mat("Body_Cream",   (0.87, 0.85, 0.80), rough=0.70),
        "alu":     mat("Alu_Anodized", (0.66, 0.70, 0.74), rough=0.34, metal=0.85),
        "alu_dk":  mat("Alu_Dark",     (0.40, 0.44, 0.48), rough=0.40, metal=0.80),
        "steel":   mat("Steel",        (0.52, 0.56, 0.60), rough=0.22, metal=0.95),
        "dark":    mat("Plastic_Dark", (0.075, 0.085, 0.10), rough=0.45),
        "glass":   mat("Acrylic_Clear",(0.86, 0.95, 1.00), rough=0.03, alpha=0.055),
        "bottle":  mat("Tank_PET",     (0.78, 0.90, 0.97), rough=0.06, alpha=0.30),
        "water":   mat("Water",        (0.14, 0.58, 0.80), rough=0.05, alpha=0.55),
        "terra":   mat("Terracotta",   (0.52, 0.24, 0.16), rough=0.92),
        "soil":    mat("Soil",         (0.10, 0.075, 0.055), rough=0.97),
        "leaf":    mat("Leaf",         (0.21, 0.52, 0.24), rough=0.48),
        "stem":    mat("Stem",         (0.15, 0.26, 0.11), rough=0.62),
        "led":     mat("LED_Bar",      (1.0, 0.97, 0.90), rough=0.45,
                       emit=(1.0, 0.88, 0.68), emit_str=9.0),
        "screen":  mat("Screen",       (0.06, 0.09, 0.11), rough=0.15,
                       emit=(0.30, 0.80, 1.0), emit_str=1.8),
        "strip":   mat("Status_Strip", (0.85, 0.95, 0.85), rough=0.35,
                       emit=(0.30, 0.85, 0.45), emit_str=1.4),
        "accent":  mat("Accent_Green", (0.055, 0.36, 0.16), rough=0.38),
        "accent2": mat("Accent_Green2",(0.055, 0.36, 0.16), rough=0.38),
        "btn":     mat("Accent_Green", (0.055, 0.36, 0.16), rough=0.38),
    }


M = build_materials(CYBER)

# ============================================================ 集合
COLLS = {}
for cname in ("下箱-水箱", "腔体-框架", "腔体-玻璃", "腔体-门", "腔体-种植",
              "顶箱-机箱", "导轨喷淋", "风扇", "控制与传感", "灯光相机地台"):
    c = bpy.data.collections.new(cname)
    scene.collection.children.link(c)
    COLLS[cname] = c


def link(ob, coll_name):
    COLLS[coll_name].objects.link(ob)
    return ob


# ============================================================ 图元
def finish(name, bm, material, coll_name, loc=(0, 0, 0), rot=(0, 0, 0), smooth=False):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    if smooth:
        for p in me.polygons:
            p.use_smooth = True
    me.materials.append(material)
    ob = bpy.data.objects.new(name, me)
    ob.location = Vector((loc[0] * MM, loc[1] * MM, loc[2] * MM))
    ob.rotation_euler = Euler([math.radians(a) for a in rot], 'XYZ')
    return link(ob, coll_name)


def bevel(bm, offset, segs=2):
    if offset <= 0:
        return
    try:
        bmesh.ops.bevel(bm, geom=list(bm.verts) + list(bm.edges),
                        offset=offset * MM, segments=segs, affect='EDGES',
                        clamp_overlap=True, profile=0.5)
    except Exception:
        pass


def box(name, sx, sy, sz, loc, material, coll, rot=(0, 0, 0), bev=1.2, segs=2):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    for v in bm.verts:
        v.co.x *= sx * MM
        v.co.y *= sy * MM
        v.co.z *= sz * MM
    bevel(bm, bev, segs)
    return finish(name, bm, material, coll, loc, rot)


def cyl(name, r1, r2, h, loc, material, coll, rot=(0, 0, 0), axis='Z',
        segs=32, bev=0.8, smooth=True):
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=segs,
                          radius1=r1 * MM, radius2=r2 * MM, depth=h * MM)
    if axis == 'X':
        bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0),
                         matrix=Matrix.Rotation(math.radians(90), 3, 'Y'))
    elif axis == 'Y':
        bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0),
                         matrix=Matrix.Rotation(math.radians(90), 3, 'X'))
    bevel(bm, bev, 2)
    return finish(name, bm, material, coll, loc, rot, smooth)


def torus(name, R, r, loc, material, coll, rot=(0, 0, 0), major=32, minor=10):
    bm = bmesh.new()
    rings = []
    for i in range(major):
        a = 2 * math.pi * i / major
        ring = []
        for k in range(minor):
            b = 2 * math.pi * k / minor
            ring.append(bm.verts.new((
                (R + r * math.cos(b)) * math.cos(a) * MM,
                (R + r * math.cos(b)) * math.sin(a) * MM,
                r * math.sin(b) * MM)))
        rings.append(ring)
    for i in range(major):
        j = (i + 1) % major
        for k in range(minor):
            l = (k + 1) % minor
            bm.faces.new((rings[i][k], rings[j][k], rings[j][l], rings[i][l]))
    return finish(name, bm, material, coll, loc, rot, True)


def lathe(name, profile, loc, material, coll, rot=(0, 0, 0), segs=48, smooth=True):
    bm = bmesh.new()
    rings = []
    for (r, z) in profile:
        if r <= 1e-4:
            rings.append([bm.verts.new((0, 0, z * MM))])
        else:
            rings.append([bm.verts.new((r * MM * math.cos(2 * math.pi * i / segs),
                                        r * MM * math.sin(2 * math.pi * i / segs),
                                        z * MM)) for i in range(segs)])
    for k in range(len(rings) - 1):
        a, b = rings[k], rings[k + 1]
        if len(a) == 1 and len(b) == 1:
            continue
        if len(a) == 1:
            for i in range(segs):
                bm.faces.new((a[0], b[i], b[(i + 1) % segs]))
        elif len(b) == 1:
            for i in range(segs):
                bm.faces.new((a[i], a[(i + 1) % segs], b[0]))
        else:
            for i in range(segs):
                j = (i + 1) % segs
                bm.faces.new((a[i], a[j], b[j], b[i]))
    return finish(name, bm, material, coll, loc, rot, smooth)


def profile_2020():
    """2020 铝型材真实截面：20×20、四面 T 槽、四角倒角。"""
    a, c, w, d = 10.0, 2.2, 3.4, 3.0
    p = [(a, -a + c), (a - c, -a)]
    p += [(w, -a), (w, -a + d), (-w, -a + d), (-w, -a)]
    p += [(-a + c, -a), (-a, -a + c)]
    p += [(-a, -w), (-a + d, -w), (-a + d, w), (-a, w)]
    p += [(-a, a - c), (-a + c, a)]
    p += [(-w, a), (-w, a - d), (w, a - d), (w, a)]
    p += [(a - c, a), (a, a - c)]
    p += [(a, w), (a - d, w), (a - d, -w), (a, -w)]
    return p


def beam(name, length, loc, material, coll, axis='X'):
    sec = profile_2020()
    bm = bmesh.new()
    verts = [bm.verts.new((x * MM, y * MM, 0)) for (x, y) in sec]
    face = bm.faces.new(verts)
    res = bmesh.ops.extrude_face_region(bm, geom=[face])
    moved = [e for e in res["geom"] if isinstance(e, bmesh.types.BMVert)]
    bmesh.ops.translate(bm, vec=(0, 0, length * MM), verts=moved)
    if axis == 'X':
        bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0),
                         matrix=Matrix.Rotation(math.radians(90), 3, 'Y'))
        bmesh.ops.translate(bm, vec=(-length * MM / 2, 0, 0), verts=bm.verts)
    elif axis == 'Y':
        bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0),
                         matrix=Matrix.Rotation(math.radians(-90), 3, 'X'))
        bmesh.ops.translate(bm, vec=(0, -length * MM / 2, 0), verts=bm.verts)
    else:
        bmesh.ops.translate(bm, vec=(0, 0, -length * MM / 2), verts=bm.verts)
    return finish(name, bm, material, coll, loc)


def curve_tube(name, pts, radius, material, coll):
    cu = bpy.data.curves.new(name, 'CURVE')
    cu.dimensions = '3D'
    sp = cu.splines.new('NURBS')
    sp.points.add(len(pts) - 1)
    for p, co in zip(sp.points, pts):
        p.co = (co[0] * MM, co[1] * MM, co[2] * MM, 1.0)
    sp.use_endpoint_u = True
    sp.order_u = 3
    cu.bevel_depth = radius * MM
    cu.bevel_resolution = 3
    cu.resolution_u = 10
    cu.materials.append(material)
    ob = bpy.data.objects.new(name, cu)
    return link(ob, coll)


# ============================================================ 总尺寸
W, D = 560.0, 380.0
X, Z = W / 2, D / 2
FRAME = 20.0
PLINTH_TOP = 26.0
BASE_TOP = 88.0          # 台面（腔体地板）
TOP_BOT = 380.0          # 腔体顶（顶部机箱底面）
HOUSE_TOP = 436.0        # 整机顶
RAIL_Y = 348.0
print(f"[model] 整机 {W}×{D}×{HOUSE_TOP} mm")

# ------------------------------------------------------------ 下箱：底脚 + 抽拉水箱 + 台面
for fx in (-1, 1):
    for fy in (-1, 1):
        cyl(f"foot_{fx}_{fy}", 18, 16, 16, (fx * 236, fy * 148, 8), M["dark"],
            "下箱-水箱", segs=24)
box("plinth", 540, 360, PLINTH_TOP, (0, 0, PLINTH_TOP / 2), M["body"], "下箱-水箱", bev=3)
box("base_body", 540, 360, BASE_TOP - PLINTH_TOP - 8,
    (0, 0, (PLINTH_TOP + BASE_TOP - 8) / 2), M["body"], "下箱-水箱", bev=3)
box("deck", 548, 368, 8, (0, 0, BASE_TOP - 4), M["body2"], "下箱-水箱", bev=1.6)

# 抽拉水箱：整个下箱就是抽屉，加水直接拉出来（不用开柜门、不用拧瓶子）
DRAWER_Z = 54.0
box("drawer", 500, 320, 46, (0, -12, DRAWER_Z), M["body2"], "下箱-水箱", bev=2.0)
# 抽屉面：后面垫一块深色板，面板收小 4mm，露出的缝就是"可拉开"的读图线索
box("drawer_recess", 516, 6, 50, (0, Z - 17, DRAWER_Z), M["dark"], "下箱-水箱", bev=1.0)
box("drawer_front", 506, 9, 42, (0, Z - 12, DRAWER_Z), M["body"], "下箱-水箱", bev=2.0)
box("drawer_notch", 120, 8, 8, (0, Z - 7, DRAWER_Z + 13), M["dark"], "下箱-水箱", bev=1.2)
# 水位窗：不开盖就能看见还剩多少水（给小朋友看的，也是自己加水的依据）
box("drawer_window_bezel", 26, 4, 40, (198, Z - 9, DRAWER_Z), M["dark"], "下箱-水箱", bev=1.0)
box("drawer_window", 18, 4, 32, (198, Z - 7.5, DRAWER_Z), M["bottle"], "下箱-水箱", bev=0.6)
for k in range(3):
    box(f"level_mark_{k}", 12, 2, 1.6, (198, Z - 5.5, DRAWER_Z - 10 + k * 10),
        M["dark"], "下箱-水箱", bev=0.3)
box("tank", 450, 280, 38, (0, -12, DRAWER_Z + 2), M["bottle"], "下箱-水箱", bev=1.5)
box("water", 440, 270, 26, (0, -12, DRAWER_Z - 4), M["water"], "下箱-水箱", bev=1.0)
cyl("pump", 17, 17, 26, (-180, -30, DRAWER_Z + 2), M["dark"], "下箱-水箱", segs=20)
cyl("pump_out", 5, 5, 14, (-180, -30, DRAWER_Z + 22), M["steel"], "下箱-水箱", segs=14)
# 快插接头：抽屉要能整个拉出来加水，管子必须能拔
cyl("qc_socket", 8, 8, 12, (-180, -30, DRAWER_Z + 30), M["alu_dk"], "下箱-水箱", segs=16)
cyl("qc_plug", 6.5, 6.5, 10, (-180, -30, DRAWER_Z + 40), M["steel"], "下箱-水箱", segs=16)
# 浮子开关：低水位硬件断电，泵干烧一次就废
box("float_post", 6, 6, 26, (196, -70, DRAWER_Z + 16), M["dark"], "下箱-水箱", bev=0.6)
cyl("float_bob", 9, 9, 12, (196, -70, DRAWER_Z + 14), M["body2"], "下箱-水箱", segs=16)

# ------------------------------------------------------------ 腔体：立柱 + 横梁 + 玻璃
for ix, sx in enumerate((-1, 1)):
    for iz, sz in enumerate((-1, 1)):
        beam(f"post_{ix}{iz}", TOP_BOT - BASE_TOP,
             (sx * (X - 10), sz * (Z - 10), (BASE_TOP + TOP_BOT) / 2),
             M["alu"], "腔体-框架", axis='Z')
for tag, y in (("b", BASE_TOP + 6), ("t", TOP_BOT - 6)):
    beam(f"beam_{tag}_f", W - 2 * FRAME + 4, (0, Z - 10, y), M["alu"], "腔体-框架", axis='X')
    beam(f"beam_{tag}_b", W - 2 * FRAME + 4, (0, -(Z - 10), y), M["alu"], "腔体-框架", axis='X')
    beam(f"beam_{tag}_l", D - 2 * FRAME + 4, (-(X - 10), 0, y), M["alu"], "腔体-框架", axis='Y')
    beam(f"beam_{tag}_r", D - 2 * FRAME + 4, (X - 10, 0, y), M["alu"], "腔体-框架", axis='Y')

GH = TOP_BOT - BASE_TOP
GCY = (BASE_TOP + TOP_BOT) / 2
box("panel_l", 4, D - 24, GH, (-(X - 12), 0, GCY), M["glass"], "腔体-玻璃", bev=0.6)
box("panel_r", 4, D - 24, GH, (X - 12, 0, GCY), M["glass"], "腔体-玻璃", bev=0.6)
box("panel_b", W - 24, 4, GH, (0, -(Z - 12), GCY), M["glass"], "腔体-玻璃", bev=0.6)

# ------------------------------------------------------------ 双开前门
DOOR_H = GH - 8
DOOR_CY = BASE_TOP + 4 + DOOR_H / 2
DOOR_W = (W - 2 * FRAME) / 2 - 4
for side in (-1, 1):
    cx = side * (DOOR_W / 2 + 2)
    box(f"door_glass_{side}", DOOR_W - 26, 5, DOOR_H - 26, (cx, Z - 9, DOOR_CY),
        M["glass"], "腔体-门", bev=0.6)
    box(f"door_top_{side}", DOOR_W, 12, 14, (cx, Z - 9, DOOR_CY + DOOR_H / 2 - 7),
        M["alu"], "腔体-门", bev=1.2)
    box(f"door_bot_{side}", DOOR_W, 12, 14, (cx, Z - 9, DOOR_CY - DOOR_H / 2 + 7),
        M["alu"], "腔体-门", bev=1.2)
    box(f"door_out_{side}", 12, 12, DOOR_H, (cx + side * (DOOR_W / 2 - 6), Z - 9, DOOR_CY),
        M["alu"], "腔体-门", bev=1.2)
    box(f"door_in_{side}", 12, 12, DOOR_H, (cx - side * (DOOR_W / 2 - 6), Z - 9, DOOR_CY),
        M["alu"], "腔体-门", bev=1.2)
    hx = cx - side * (DOOR_W / 2 - 28)
    cyl(f"handle_{side}", 5, 5, 62, (hx, Z - 2, DOOR_CY), M["steel"], "腔体-门", segs=20)
    for dz in (-27, 27):
        cyl(f"handle_stud_{side}_{dz}", 3.4, 3.4, 14, (hx, Z - 6, DOOR_CY + dz),
            M["steel"], "腔体-门", axis='Y', segs=14)
    for dz in (-DOOR_H / 2 + 32, 0, DOOR_H / 2 - 32):
        cyl(f"hinge_{side}_{int(dz)}", 6, 6, 32,
            (cx + side * (DOOR_W / 2 + 2), Z - 13, DOOR_CY + dz),
            M["steel"], "腔体-门", segs=16)

# ------------------------------------------------------------ 顶部机箱：整层、无缝、前面即控制面
HZ = (TOP_BOT + HOUSE_TOP) / 2
HH = HOUSE_TOP - TOP_BOT
box("house_body", W, D, HH, (0, 0, HZ), M["body"], "顶箱-机箱", bev=4.0)
box("house_lip", W + 4, D + 4, 5, (0, 0, TOP_BOT + 3), M["body2"], "顶箱-机箱", bev=1.5)

box("fascia", W - 24, 5, HH - 16, (0, Z - 6, HZ + 2), M["body2"], "顶箱-机箱", bev=1.6)
box("fascia_screen_bezel", 168, 4, 40, (10, Z - 1, HZ + 4), M["dark"], "控制与传感", bev=1.4)
box("fascia_screen", 152, 2.5, 30, (10, Z + 1.5, HZ + 4), M["screen"], "控制与传感", bev=0.5)
for i, dx in enumerate((-38, -14, 10)):
    cyl(f"fascia_btn_{i}", 8, 8, 5, (dx, Z + 1, HZ + 4), M["alu_dk"],
        "控制与传感", axis='Y', segs=18)
# 给小朋友的实体大按钮：按一下跑一次浇水演示（要凸出面板，不然只剩一圈银边）
cyl("demo_btn_ring", 25, 25, 7, (-212, Z - 1, HZ + 2),
    M["accent2"] if CYBER else M["alu"], "控制与传感", axis='Y', segs=28)
cyl("demo_btn", 18, 18, 9, (-212, Z + 1, HZ + 2), M["btn"], "控制与传感",
    axis='Y', segs=28, bev=2.0)

# 侧面百叶：排气从这里出。**朝上一个洞都不开**，所以不会有落灰/倒灌问题
LOUVER_ROT = (0, 0, 35) if CYBER else (0, 0, 0)      # 赛博版做成斜切百叶
for sx in (-1, 1):
    for k in range(4):
        box(f"louver_{sx}_{k}", 4, 96, 6, (sx * (X - 1), 96, HZ + 16 - k * 13),
            M["dark"], "顶箱-机箱", bev=0.5, rot=LOUVER_ROT)

# 机箱内部隔板：前半风道 / 后半电控，板子吹不到湿气
box("house_divider", W - 40, 5, HH - 10, (0, -10, HZ), M["body2"], "顶箱-机箱", bev=1.0)
box("house_floor_slot", 130, 34, 5, (0, 110, TOP_BOT + 3), M["dark"], "顶箱-机箱", bev=0.8)

# 防水过线接头：罩顶靠后，线在腔内先绕滴水弯再穿上去
cyl("gland", 12, 12, 24, (170, -70, TOP_BOT + 2), M["dark"], "控制与传感", segs=18)
torus("gland_ring", 13, 2.4, (170, -70, TOP_BOT + 14), M["alu_dk"], "控制与传感")

# 背板下部进气缝 + 可调滑片（低处进、前上方出，斜向穿堂风）
for sx in (-1, 1):
    box(f"vent_{sx}", 96, 3, 12, (sx * 140, -(Z - 12), BASE_TOP + 52), M["dark"],
        "控制与传感", bev=0.8)
    box(f"vent_slide_{sx}", 60, 3, 24, (sx * 158, -(Z - 15), BASE_TOP + 52), M["body"],
        "控制与传感", bev=1.0)

# ------------------------------------------------------------ 种植区：托盘 + 六盆 + 植物
box("grow_tray", 500, 320, 14, (0, 0, BASE_TOP + 7), M["body2"], "腔体-种植", bev=2.0)
for sx in (-1, 1):
    box(f"grow_tray_wall_{sx}", 6, 320, 22, (sx * 250, 0, BASE_TOP + 11), M["body2"],
        "腔体-种植", bev=0.8)

POT_SITES = [(-165, -66), (0, -66), (165, -66), (-165, 86), (0, 86), (165, 86)]
POT_PROFILE = [(0, 0), (34, 0), (36.5, 3), (41.5, 66), (45, 74), (46, 77),
               (44.5, 78), (42, 76), (40, 71), (37, 66), (0, 66)]


def leaf_mesh(name, L, Wd, curl, loc, rot, material, coll):
    seg = 12
    bm = bmesh.new()
    tip = bm.verts.new((0, 0, 0))
    rows = []
    for i in range(1, seg + 1):
        t = i / seg
        w = max(0.5, (math.sin(math.pi * t) ** 0.62) * Wd * 0.5 * (1 - 0.22 * t))
        rows.append((bm.verts.new((-w * MM, t * L * MM, curl * (t ** 1.7) * MM)),
                     bm.verts.new((w * MM, t * L * MM, curl * (t ** 1.7) * MM))))
    a, b = rows[0]
    bm.faces.new((tip, a, b))
    for i in range(len(rows) - 1):
        a1, b1 = rows[i]
        a2, b2 = rows[i + 1]
        bm.faces.new((a1, a2, b2, b1))
    try:
        bmesh.ops.solidify(bm, geom=list(bm.faces), thickness=0.55 * MM)
    except Exception:
        pass
    return finish(name, bm, material, coll, loc, rot, True)


for i, (px, pz) in enumerate(POT_SITES):
    pot_z = BASE_TOP + 14
    lathe(f"pot_{i}", POT_PROFILE, (px, pz, pot_z), M["terra"], "腔体-种植")
    cyl(f"saucer_{i}", 52, 50, 7, (px, pz, pot_z), M["terra"], "腔体-种植", segs=40)
    lathe(f"soil_{i}", [(0, 0), (39, 0), (39.5, 4), (36, 7), (0, 7.5)],
          (px, pz, pot_z + 66), M["soil"], "腔体-种植")

    base_y = pot_z + 66 + 6
    stems = [((px, pz, base_y), (px + 12, pz + 7, base_y + 84)),
             ((px, pz, base_y), (px - 15, pz - 6, base_y + 68)),
             ((px, pz, base_y), (px + 3, pz - 12, base_y + 96))]
    for k, (p0, p1) in enumerate(stems):
        mid = ((p0[0] + p1[0]) / 2 + (k - 1) * 5, (p0[1] + p1[1]) / 2, (p0[2] + p1[2]) / 2)
        curve_tube(f"stem_{i}_{k}", [p0, mid, p1], 2.0, M["stem"], "腔体-种植")

    spec = [(52, 24, 12, -0.20), (49, 23, 128, -0.14), (46, 22, 250, 0.10),
            (48, 23, 62, -0.18), (44, 21, 198, 0.12), (41, 20, 315, -0.10),
            (39, 19, 88, 0.14), (36, 18, 232, -0.08), (32, 16, 350, 0.10)]
    for k, (L, Wd, az, curl) in enumerate(spec):
        t = k / (len(spec) - 1)
        ly = base_y + 34 + t * 62
        rr = 9 - t * 3
        lx = px + rr * math.sin(math.radians(az))
        lz = pz + rr * math.cos(math.radians(az))
        leaf_mesh(f"leaf_{i}_{k}", L, Wd, curl, (lx, lz, ly),
                  (-(12 + (k % 4) * 7), 0, az), M["leaf"], "腔体-种植")

# ------------------------------------------------------------ 顶部灯条
for iz in (-1, 1):
    box(f"led_{iz}", 460, 26, 10, (0, iz * 92, TOP_BOT - 22), M["led"], "控制与传感", bev=1.0)
    box(f"led_housing_{iz}", 470, 32, 14, (0, iz * 92, TOP_BOT - 18), M["alu"],
        "控制与传感", bev=1.4)

# ------------------------------------------------------------ 导轨 + 滑块 + 喷头
RAIL_Z = 32.0
for sx in (-1, 1):
    box(f"rail_br_{sx}", 20, 26, 70, (sx * 236, 0, RAIL_Y), M["dark"], "导轨喷淋", bev=1.6)
    for a in (-1, 1):
        for b in (-1, 1):
            cyl(f"rail_screw_{sx}_{a}_{b}", 3, 3, 6, (sx * 236, a * 8, RAIL_Y + b * 24),
                M["steel"], "导轨喷淋", axis='Y', segs=12)
for iz in (-1, 1):
    cyl(f"rod_{iz}", 4, 4, 470, (0, iz * RAIL_Z, RAIL_Y), M["steel"], "导轨喷淋",
        axis='X', segs=28)
box("carriage_body", 44, 72, 30, (0, 0, RAIL_Y), M["dark"], "导轨喷淋", bev=2.0)
box("carriage_band", 46, 74, 5, (0, 0, RAIL_Y - 12), M["accent"], "导轨喷淋", bev=1.0)
for iz in (-1, 1):
    box(f"carriage_brg_{iz}", 30, 18, 20, (0, iz * RAIL_Z, RAIL_Y), M["alu_dk"],
        "导轨喷淋", bev=1.2)
box("carriage_cap", 34, 60, 8, (0, 0, RAIL_Y + 20), M["alu"], "导轨喷淋", bev=1.2)
cyl("nozzle_stem", 4, 4, 26, (0, 0, RAIL_Y - 30), M["steel"], "导轨喷淋", segs=20)
cyl("nozzle_nut", 8, 8, 8, (0, 0, RAIL_Y - 43), M["alu_dk"], "导轨喷淋", segs=6, bev=0.6)
cyl("nozzle_cone", 8, 3.4, 16, (0, 0, RAIL_Y - 55), M["dark"], "导轨喷淋", segs=28)
cyl("nozzle_tip", 2.2, 1.6, 6, (0, 0, RAIL_Y - 64), M["steel"], "导轨喷淋", segs=16)

# 水管：水箱 → 背左角上行 → 吊到滑块（全程贴边角，不横穿正面）
hose_pts = [(-180, -30, DRAWER_Z + 26), (-232, -120, 120), (-244, -172, 250),
            (-232, -178, 330), (-160, -178, 350), (-60, -120, 352), (0, -14, RAIL_Y - 6)]
curve_tube("hose", hose_pts, 3.2, M["steel"], "导轨喷淋")

# ------------------------------------------------------------ 风扇
def _fan_blade(name, R, az_deg, material, coll, loc, rot):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    for v in bm.verts:
        v.co.x *= (R * 0.76 - R * 0.20) * MM
        v.co.y *= (R * 0.44) * MM
        v.co.z *= 1.8 * MM
    bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0),
                     matrix=Matrix.Rotation(math.radians(26), 3, 'X'))
    bmesh.ops.translate(bm, vec=((R * 0.48) * MM, 0, 0), verts=bm.verts)
    bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0),
                     matrix=Matrix.Rotation(math.radians(az_deg), 3, 'Z'))
    return finish(name, bm, material, coll, loc, rot, True)


def _fan_spoke(name, R, az_deg, material, coll, loc, rot):
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    for v in bm.verts:
        v.co.x *= (R * 1.85) * MM
        v.co.y *= 2.2 * MM
        v.co.z *= 2.2 * MM
    bmesh.ops.translate(bm, vec=(0, 0, -R * 0.10 * MM), verts=bm.verts)
    bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0),
                     matrix=Matrix.Rotation(math.radians(az_deg), 3, 'Z'))
    return finish(name, bm, material, coll, loc, rot, True)


def make_fan(tag, loc, R, axis, coll):
    rot = (0, 90, 0) if axis == 'X' else (0, 0, 0)
    torus(f"{tag}_ring", R, R * 0.07, loc, M["alu_dk"], coll, rot=rot)
    torus(f"{tag}_ring2", R * 0.86, R * 0.045, loc, M["alu_dk"], coll, rot=rot)
    cyl(f"{tag}_hub", R * 0.19, R * 0.19, R * 0.46, loc, M["dark"], coll, rot=rot, segs=20)
    for k in range(5):
        _fan_blade(f"{tag}_blade_{k}", R, 72 * k, M["body2"], coll, loc, rot)
    for k in range(4):
        _fan_spoke(f"{tag}_spoke_{k}", R, 45 + 90 * k, M["alu_dk"], coll, loc, rot)


make_fan("circ_l", (-(X - 16), -40, 240), 30, 'X', "风扇")
make_fan("circ_r", (X - 16, -40, 240), 30, 'X', "风扇")
# 排气扇藏在腔体顶：抽上去，风从侧百叶出去，朝天不开洞
make_fan("exh", (0, 110, TOP_BOT - 24), 34, 'Z', "风扇")

# ------------------------------------------------------------ 传感器
for sx in (-1, 1):
    box(f"sht30_{sx}", 16, 12, 8, (sx * 214, -(Z - 30), 240), M["body"],
        "控制与传感", bev=1.0)
    box(f"sht30_grill_{sx}", 19, 3, 15, (sx * 214, -(Z - 36), 240), M["dark"],
        "控制与传感", bev=0.6)

# ------------------------------------------------------------ 赛博朋克附加件（只换皮肤，不改结构）
if CYBER:
    # 四根立柱的竖向霓虹光管：给暗色框架勾边，也是整机最认得出的特征
    for sx in (-1, 1):
        for sz in (-1, 1):
            box(f"glow_post_{sx}{sz}", 3.5, 3.5, GH - 56, (sx * (X - 21), sz * (Z - 21), GCY),
                M["accent"], "腔体-框架", bev=1.2)
    # 双开门中缝的品红光：一开门就断，读作"这里能开"
    for sz in (-1, 1):
        box(f"door_glow_{sz}", 3, 3.5, DOOR_H - 44, (sz * 7, Z - 3, DOOR_CY),
            M["accent2"], "腔体-门", bev=0.8)
    # 机箱上沿一道品红横缝，像面罩
    box("visor", W - 90, 3, 7, (0, Z + 1.5, HZ + 21), M["accent2"], "顶箱-机箱", bev=1.2)
    # 底座下方的青色氛围光
    box("underglow", 470, 236, 3, (0, 0, 2.6), M["accent"], "下箱-水箱", bev=0.8)
    # 抽屉正面一道细青线
    box("drawer_glow", 470, 3, 2.5, (0, Z - 6.6, DRAWER_Z - 15), M["accent"],
        "下箱-水箱", bev=0.5)
    # 机箱前面板左右两条竖光带
    for sx in (-1, 1):
        box(f"fascia_glow_{sx}", 3, 3, HH - 22, (sx * (W / 2 - 26), Z + 1, HZ + 2),
            M["accent"], "顶箱-机箱", bev=0.6)

# ============================================================ 曲线转网格
bpy.ops.object.select_all(action='DESELECT')
for c in COLLS.values():
    for ob in c.objects:
        if ob.type == 'CURVE':
            ob.select_set(True)
if bpy.context.selected_objects:
    bpy.context.view_layer.objects.active = bpy.context.selected_objects[0]
    bpy.ops.object.convert(target='MESH')

# ============================================================ 地台 / 世界 / 灯光
bpy.ops.mesh.primitive_plane_add(size=6.0, location=(0, 0, 0))
ground = bpy.context.object
ground.name = "Ground"
gm = mat("Ground", (0.86, 0.855, 0.84), rough=0.92)
ground.data.materials.append(gm)
for c in list(ground.users_collection):
    c.objects.unlink(ground)
COLLS["灯光相机地台"].objects.link(ground)

world = bpy.data.worlds.new("W")
scene.world = world
world.use_nodes = True
bg = world.node_tree.nodes["Background"]
bg.inputs[0].default_value = (0.82, 0.87, 0.86, 1.0)
bg.inputs[1].default_value = 0.30


def area(name, loc, rot, power, size, color=(1, 1, 1)):
    d = bpy.data.lights.new(name, 'AREA')
    d.energy = power
    d.size = size
    d.shape = 'RECTANGLE'
    d.size_y = size * 0.7
    d.color = color
    ob = bpy.data.objects.new(name, d)
    ob.location = Vector(loc)
    ob.rotation_euler = Euler(rot, 'XYZ')
    COLLS["灯光相机地台"].objects.link(ob)
    return ob


# 灯全部放在 +Y（正面）这一侧，相机也在正面，避免逆光
if CYBER:
    # 暗环境 + 冷光 + 品红背光，霓虹才出得来
    bg.inputs[0].default_value = (0.020, 0.024, 0.035, 1.0)
    bg.inputs[1].default_value = 0.08
    area("Key",  (1.6, 1.7, 2.2), (math.radians(-40), math.radians(-14), math.radians(-38)),
         110, 2.2, (0.85, 0.95, 1.0))
    area("Fill", (-2.2, 1.5, 1.1), (math.radians(-68), 0, math.radians(54)),
         45, 2.0, (0.55, 0.80, 1.0))
    area("RimMag", (0.6, -2.3, 1.6), (math.radians(-108), 0, math.radians(-10)),
         130, 1.6, (1.0, 0.20, 0.55))
    area("RimCyan", (-1.9, -1.6, 1.9), (math.radians(-120), 0, math.radians(35)),
         110, 1.6, (0.15, 0.75, 1.0))
else:
    area("Key",  (1.7, 1.9, 2.3), (math.radians(-38), math.radians(-16), math.radians(-40)),
         200, 2.4, (1.0, 0.96, 0.90))
    area("Fill", (-2.3, 1.4, 1.2), (math.radians(-70), 0, math.radians(56)),
         50, 2.0, (0.88, 0.94, 1.0))
    area("Rim",  (0.4, -2.4, 1.7), (math.radians(-112), 0, math.radians(-8)),
         80, 1.8, (1.0, 1.0, 1.0))

# ============================================================ 包围盒 + 相机
mn = Vector((1e9, 1e9, 1e9))
mx = Vector((-1e9, -1e9, -1e9))
for c in COLLS.values():
    if c.name == "灯光相机地台":
        continue
    for ob in c.objects:
        if ob.type != 'MESH':
            continue
        for corner in ob.bound_box:
            w = ob.matrix_world @ Vector(corner)
            for i in range(3):
                mn[i] = min(mn[i], w[i])
                mx[i] = max(mx[i], w[i])
center = (mn + mx) / 2
size = mx - mn
print(f"[model] bbox {[round(v, 3) for v in size]} m")

cam_data = bpy.data.cameras.new("Cam")
cam_data.lens = 62
cam = bpy.data.objects.new("Cam", cam_data)
COLLS["灯光相机地台"].objects.link(cam)
scene.camera = cam


def place_cam(cam_ob, az_deg, el_deg, dist_factor):
    d = max(size) * dist_factor
    az = math.radians(az_deg)
    el = math.radians(el_deg)
    # az=0 时相机在正面（+Y，门这一侧）
    cam_ob.location = Vector((
        center.x + d * math.cos(el) * math.sin(az),
        center.y + d * math.cos(el) * math.cos(az),
        center.z + d * math.sin(el),
    ))
    cam_ob.rotation_euler = (center - cam_ob.location).to_track_quat('-Z', 'Y').to_euler()


place_cam(cam, 30, 20, 2.45)

# ============================================================ 渲染设置
scene.render.engine = 'CYCLES'
scene.cycles.device = 'CPU'
scene.cycles.samples = 24 if PREVIEW else 128
scene.cycles.use_denoising = True
scene.cycles.max_bounces = 10
scene.render.resolution_x = 800 if PREVIEW else 1600
scene.render.resolution_y = 600 if PREVIEW else 1200
scene.render.image_settings.file_format = 'PNG'
scene.view_settings.view_transform = 'AgX'
scene.view_settings.look = 'AgX - Medium High Contrast'
scene.view_settings.exposure = -0.75 if CYBER else -1.05
TAG = "cyber_" if CYBER else ""

bpy.ops.wm.save_as_mainfile(filepath=OUT_BLEND)
print("[model] saved", OUT_BLEND)

bpy.ops.object.select_all(action='DESELECT')
for cname, c in COLLS.items():
    if cname == "灯光相机地台":
        continue
    for ob in c.objects:
        ob.select_set(True)
bpy.ops.export_scene.gltf(filepath=OUT_GLB, export_format='GLB', use_selection=True,
                          export_apply=True, export_yup=True)
print("[model] exported", OUT_GLB)

if not NO_RENDER:
    scene.render.filepath = os.path.join(
        RENDER_DIR, f"pod_{TAG}{'preview' if PREVIEW else 'hero'}.png")
    print("[model] render ->", scene.render.filepath)
    bpy.ops.render.render(write_still=True)

    place_cam(cam, 6, 58, 2.15)
    scene.render.filepath = os.path.join(RENDER_DIR, f"pod_{TAG}top.png")
    bpy.ops.render.render(write_still=True)

    # 第三张：把水箱抽屉拉出来（看得到水、泵、快插、浮子）
    moved = []
    for ob in COLLS["下箱-水箱"].objects:
        if ob.name.startswith(("drawer", "tank", "water", "pump", "qc_", "float", "level_")):
            ob.location.y += 0.215
            moved.append(ob)
    hose = bpy.data.objects.get("hose")
    if hose:
        hose.hide_render = True
    cam.location = Vector((0.80, 1.30, 0.50))
    cam.rotation_euler = (Vector((0.0, 0.14, 0.16)) - cam.location).to_track_quat('-Z', 'Y').to_euler()
    cam.data.lens = 50
    scene.render.filepath = os.path.join(RENDER_DIR, f"pod_{TAG}tank.png")
    print("[model] render ->", scene.render.filepath)
    bpy.ops.render.render(write_still=True)
    for ob in moved:
        ob.location.y -= 0.215
    if hose:
        hose.hide_render = False
    cam.data.lens = 62

    place_cam(cam, 30, 20, 2.45)

print("[model] done")
