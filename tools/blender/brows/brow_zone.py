"""The brow patch on the MakeHuman base mesh: the faces whose vertices are all anchors of the Mindfront eyebrow items (all 14 styles). blender -b --python brow_zone.py -- <mh_eyebrows eyebrows folder> <out json folder>"""
import sys, os, glob, json
import addon_utils, importlib
import bpy
from mathutils import Vector, kdtree
folder, out = sys.argv[sys.argv.index("--")+1:][:2]
anchors = set()
for f in glob.glob(folder + "/*/*.mhclo"):
    inrows = False
    for line in open(f):
        p = line.split()
        if p and p[0] == "verts": inrows = True; continue
        if inrows and len(p) == 9 and p[0].isdigit():
            anchors.update(int(x) for x in p[:3])
entry = bpy.context.preferences.addons.new(); entry.module = "bl_ext.blender_org.mpfb"
addon_utils.enable("bl_ext.blender_org.mpfb")
svc = importlib.import_module("bl_ext.blender_org.mpfb.services.humanservice").HumanService
for gender, gv in (("male", 1.0), ("female", 0.0)):
    base = svc.create_human(macro_detail_dict={"gender": gv, "age": 0.5, "muscle": 0.5, "weight": 0.5, "proportions": 0.5, "height": 0.5, "cupsize": 0.5, "firmness": 0.5, "race": {"asian": 0.0, "caucasian": 1.0, "african": 0.0}})
    for m in base.modifiers: m.show_viewport = False
    bpy.context.view_layer.update()
    mesh = base.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
    body_n = 13380
    faces = [p for p in mesh.polygons if all(v in anchors for v in p.vertices)]
    pv = sorted({v for p in faces for v in p.vertices})
    uv = mesh.uv_layers.active
    print("ZONE", gender, "anchors", len(anchors), "faces among them", len(faces), "vertices used", len(pv), "max index", max(pv))
    left = [p for p in faces if sum(mesh.vertices[v].co.x for v in p.vertices) / len(p.vertices) > 0]
    print("ZONE  left faces", len(left), "right", len(faces) - len(left))
    xs = [mesh.vertices[v].co.x for v in pv]; zs = [mesh.vertices[v].co.z for v in pv]; ys = [mesh.vertices[v].co.y for v in pv]
    dm = 0.1
    print("ZONE  extents (m, MH decimetre scale x0.1): x %.1f..%.1f z %.1f..%.1f y %.1f..%.1f mm" % (min(xs)*dm*1000, max(xs)*dm*1000, min(zs)*dm*1000, max(zs)*dm*1000, min(ys)*dm*1000, max(ys)*dm*1000))
    us = []
    for p in faces:
        for li in p.loop_indices: us.append(tuple(uv.data[li].uv))
    print("ZONE  uv u %.4f..%.4f v %.4f..%.4f" % (min(u for u, _ in us), max(u for u, _ in us), min(v for _, v in us), max(v for _, v in us)))
    print("ZONE  face sizes", sorted({len(p.vertices) for p in faces}))
    bpy.data.objects.remove(base, do_unlink=True)
