"""Baseline of a stored brow .glb: hairs (connected pieces), counts, extents against the eye landmarks. blender -b --python brow_baseline.py -- <glb> <landmarks.json>"""
import sys, json, math
import bpy, bmesh
from mathutils import Vector
glb, lm = sys.argv[sys.argv.index("--")+1:][:2]
eye = json.load(open(lm))["basis"]
el, er = Vector(eye["eye_l"]), Vector(eye["eye_r"])
for o in list(bpy.data.objects): bpy.data.objects.remove(o, do_unlink=True)
bpy.ops.import_scene.gltf(filepath=glb)
ob = max((o for o in bpy.data.objects if o.type == "MESH"), key=lambda o: len(o.data.vertices))
bm = bmesh.new(); bm.from_mesh(ob.data); bm.verts.ensure_lookup_table()
mw = ob.matrix_world
seen, pieces = set(), []
for v in bm.verts:
    if v.index in seen: continue
    stack=[v]; seen.add(v.index); comp=[]
    while stack:
        a=stack.pop(); comp.append(a)
        for e in a.link_edges:
            b=e.other_vert(a)
            if b.index not in seen: seen.add(b.index); stack.append(b)
    pieces.append(comp)
print("BASE verts", len(bm.verts), "pieces", len(pieces))
iod = (el - er).length
print("BASE inter-eye distance (centres) %.1f mm" % (iod*1000))
rows=[]
for comp in pieces:
    pts=[mw@v.co for v in comp]
    c=sum(pts, Vector())/len(pts)
    # principal length: farthest pair along the dominant axis (cheap: two sweeps)
    a=max(pts,key=lambda p:(p-pts[0]).length); b=max(pts,key=lambda p:(p-a).length)
    length=(b-a).length
    w=0.0
    d=(b-a).normalized() if length>0 else Vector((1,0,0))
    for p in pts:
        off=(p-a)-d*((p-a).dot(d)); w=max(w,off.length)
    rows.append((c,length,w,len(comp),a,b))
for side,name in ((1,"left (x>0)"),(-1,"right (x<0)")):
    sel=[r for r in rows if (r[0].x>0)==(side>0)]
    if not sel: continue
    xs=[r[0].x*side for r in sel]; zs=[r[0].z for r in sel]; ys=[r[0].y for r in sel]
    eyec = el if side>0 else er
    print("BASE %s: %d hairs, centroid x %.0f..%.0f mm from the midline, z %.0f..%.0f mm above the eye centre, y %.0f..%.0f mm in front (-) of the eye centre" % (
        name, len(sel), min(xs)*1000, max(xs)*1000, (min(zs)-eyec.z)*1000, (max(zs)-eyec.z)*1000, (min(ys)-eyec.y)*1000, (max(ys)-eyec.y)*1000))
    ls=sorted(r[1] for r in sel); ws=sorted(r[2] for r in sel); vs=sorted(r[3] for r in sel)
    q=lambda a,f:a[int(f*(len(a)-1))]
    print("BASE   hair length mm p10 %.1f median %.1f p90 %.1f max %.1f ; half-width mm median %.2f max %.2f ; verts per hair median %d" % (q(ls,.1)*1000,q(ls,.5)*1000,q(ls,.9)*1000,ls[-1]*1000,q(ws,.5)*1000,ws[-1]*1000,q(vs,.5)))
    # density: hairs per cm2 over the roots' bounding box in x,z
    xmin,xmax=min(xs),max(xs); zmin,zmax=min(zs),max(zs)
    area=(xmax-xmin)*(zmax-zmin)*1e4
    print("BASE   brow box %.0f mm wide x %.0f mm high (root centroids), %.1f hairs per cm2 of that box" % ((xmax-xmin)*1000,(zmax-zmin)*1000,len(sel)/max(area,1e-6)))
    # profile along the brow: 5 bins by x
    n=5
    for k in range(n):
        lo=xmin+(xmax-xmin)*k/n; hi=xmin+(xmax-xmin)*(k+1)/n
        b=[r for r in sel if lo<=r[0].x*side<=hi+1e-9]
        if b:
            mz=sum(r[0].z for r in b)/len(b)-eyec.z
            ml=sum(r[1] for r in b)/len(b)
            print("BASE     x %3.0f-%3.0f mm: %3d hairs, mean z %+5.1f mm over the eye, mean length %.1f mm" % (lo*1000,hi*1000,len(b),mz*1000,ml*1000))
