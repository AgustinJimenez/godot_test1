"""Prototype: generate brows from eye-relative curves (no stored hairs), roots cast onto the skin, ribbons; render next to the stored brow.
blender -b --python brow_proto.py -- <folder with {gender}_body.glb, landmarks> <gender> <stored brow glb> <out prefix>"""
import sys, json, math, random
import bpy, bmesh
from mathutils import Vector
from mathutils.bvhtree import BVHTree
root, gender, stored, prefix = sys.argv[sys.argv.index("--")+1:][:4]
lm = json.load(open(f"{root}/tools/blender/landmarks/{gender}_landmarks.json"))["basis"]
EYE = {1: Vector(lm["eye_l"]), -1: Vector(lm["eye_r"])}
def imp(path):
    before = set(bpy.data.objects); bpy.ops.import_scene.gltf(filepath=path)
    return [o for o in bpy.data.objects if o not in before]
for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
body_objs = imp(f"{root}/assets/models/humans/{gender}_body.glb")
body = max((o for o in body_objs if o.type == "MESH"), key=lambda o: len(o.data.vertices))
dg = bpy.context.evaluated_depsgraph_get()
bm = bmesh.new(); bm.from_mesh(body.data); bm.transform(body.matrix_world)
tree = BVHTree.FromBMesh(bm)
# --- the style: curves in the face frame, mm from the eye centre (x lateral from the midline, z up), as measured on the stored mf06 (thick, arched)
STYLE = dict(
    x_head=13.0, x_tail=56.0,                       # root extent from the midline (mm)
    z_mid=[(0, 12.9), (.25, 14.3), (.5, 15.0), (.75, 14.6), (1, 12.6)],   # the centre line's height above the eye centre along the brow
    half=[(0, 3.5), (.25, 4.5), (.5, 5.0), (.75, 4.5), (1, 3.0)],        # half the band's height (mm)
    length=[(0, 5.0), (.25, 8.0), (.5, 11.0), (.75, 13.0), (1, 9.0)],      # hair length (mm)
    angle=[(0, 70), (.25, 35), (.5, 15), (.75, -5), (1, -25)],            # direction in the skin plane: degrees from the tail direction, + = up
    density=[(0, 1.0), (.3, 1.1), (.6, 1.0), (1, 0.55)],                  # relative density along the brow
    per_cm2=230.0, width_mm=0.95)
def prof(table, s):
    for (a, va), (b, vb) in zip(table, table[1:]):
        if a <= s <= b: return va + (vb - va) * (s - a) / max(b - a, 1e-9)
    return table[-1][1]
rng = random.Random(7)
mesh = bpy.data.meshes.new("gen_brows"); verts, faces = [], []
count = {1: 0, -1: 0}
for side in (1, -1):
    e = EYE[side]
    # number of hairs: density x area of the band (integrate the band height over x)
    n_steps = 80; area_mm2 = 0.0
    for k in range(n_steps):
        s = (k + .5) / n_steps; area_mm2 += 2 * prof(STYLE["half"], s) * (STYLE["x_tail"] - STYLE["x_head"]) / n_steps * prof(STYLE["density"], s)
    n = int(area_mm2 / 100.0 * STYLE["per_cm2"])
    for i in range(n):
        # sample s with the density profile (rejection)
        while True:
            s = rng.random()
            if rng.random() < prof(STYLE["density"], s) / 1.1: break
        x_mm = STYLE["x_head"] + s * (STYLE["x_tail"] - STYLE["x_head"])
        z_mm = prof(STYLE["z_mid"], s) + (rng.random() * 2 - 1) * prof(STYLE["half"], s)
        p = Vector((side * x_mm * 1e-3, e.y - 0.1, e.z + z_mm * 1e-3))
        hit = tree.ray_cast(p, Vector((0, 1, 0)), 0.3)
        if hit[0] is None: continue
        loc, nrm = hit[0], hit[1]
        # direction in the skin plane: tail direction (lateral, away from the midline) rotated by the angle (up = along the surface 'up')
        tail = Vector((side, 0, 0)); tail = (tail - nrm * tail.dot(nrm)).normalized()
        up = nrm.cross(tail).normalized()
        if up.z < 0: up = -up
        ang = math.radians(prof(STYLE["angle"], s) + rng.uniform(-9, 9))
        d = (tail * math.cos(ang) + up * math.sin(ang)).normalized()
        L = prof(STYLE["length"], s) * 1e-3 * rng.uniform(.7, 1.05)
        pts = []
        for k in range(4):
            t = k / 3.0
            q = loc + nrm * (0.0004 + 0.10 * L * math.sin(t * 1.6)) + d * (L * t)
            # settle onto the skin
            h2 = tree.find_nearest(q)
            if h2[0] is not None and (q - h2[0]).dot(h2[1]) < 0.0003: q = h2[0] + h2[1] * 0.0003
            pts.append(q)
        wid = STYLE["width_mm"] * 1e-3 * rng.uniform(.8, 1.2)
        ring = []
        for k, q in enumerate(pts):
            w = wid * (1.0, .95, .75, .3)[k]
            side_v = d.cross(nrm).normalized()
            ring.append((q - side_v * w * .5, q + side_v * w * .5))
        base = len(verts)
        for a, b in ring: verts += [tuple(a), tuple(b)]
        for k in range(3):
            i0 = base + 2 * k
            faces.append((i0, i0 + 1, i0 + 3, i0 + 2))
        count[side] += 1
mesh.from_pydata(verts, [], faces); mesh.update()
gen = bpy.data.objects.new("gen_brows", mesh); bpy.context.scene.collection.objects.link(gen)
print("PROTO hairs left %d right %d verts %d" % (count[1], count[-1], len(verts)))
st_objs = imp(stored)
# materials: skin tan, hair dark
def solid(name, col):
    m = bpy.data.materials.new(name); m.diffuse_color = col; return m
skin_m, hair_m = solid("skin", (0.78, 0.55, 0.42, 1)), solid("hair", (0.06, 0.04, 0.03, 1))
for o in body_objs + st_objs:
    if o.type == "MESH": o.data.materials.clear(); o.data.materials.append(hair_m if o in st_objs else skin_m)
gen.data.materials.append(hair_m)
scene = bpy.context.scene; scene.render.engine = "BLENDER_WORKBENCH"
scene.display.shading.light = "STUDIO"; scene.display.shading.color_type = "MATERIAL"
scene.render.resolution_x, scene.render.resolution_y = 1400, 700
scene.world = bpy.data.worlds.new("w"); scene.world.color = (0.8, 0.8, 0.8)
cam = bpy.data.objects.new("cam", bpy.data.cameras.new("cam")); scene.collection.objects.link(cam)
cam.data.type = "ORTHO"; cam.data.ortho_scale = 0.17; scene.camera = cam
mid = Vector((0, EYE[1].y, EYE[1].z + 0.004))
cam.location = mid + Vector((0, -0.6, 0)); cam.rotation_euler = (math.radians(90), 0, 0)
def render(name, show_stored, show_gen):
    for o in st_objs: o.hide_render = not show_stored
    gen.hide_render = not show_gen
    scene.render.filepath = f"{prefix}_{name}.png"; bpy.ops.render.render(write_still=True)
render("stored", True, False); render("generated", False, True)
# a three-quarter close view too
cam.location = mid + Vector((-0.35, -0.45, 0.05)); cam.rotation_euler = (math.radians(86), 0, math.radians(-38)); cam.data.ortho_scale = 0.14
render("stored34", True, False); render("generated34", False, True)
print("PROTO done")
