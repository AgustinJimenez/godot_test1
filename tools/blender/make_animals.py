"""Wild animals for the enemy system: a wolf, a boar, a bear and a deer, each a rigged mesh with its animations, written as
assets/models/animals/<species>.glb.   blender -b --factory-startup --python tools/blender/make_animals.py [-- wolf boar]

How: every animal is a stick skeleton (spine, neck, head, jaw, tail, four legs with three joints each, ears and the odd extras like tusks or antlers)
with a radius at each joint. The Skin modifier turns that graph into one smooth organic mesh, an armature with the same joints is added with automatic
weights, the coat colours are painted per vertex (back, belly, legs, muzzle, eyes), and the clips are keyframed on the bones by code:
idle, walk, run, stalk, the species' attacks, hit and death. Every bone's local X axis is the world X (the animal's side), so a leg swings by rotating
about X (positive = the foot goes backwards; the animal faces -Y, which Godot sees as +Z, hence the enemy defs' 180 degree visual yaw).
"""
import bmesh
import bpy
import math
import os
import sys
from mathutils import Euler, Vector

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "models", "animals")
FPS = 30

# Per species. Lengths in metres. Coat colours are linear RGB.
SPECIES = {
    "wolf": {
        "shoulder_h": 0.78, "body_len": 0.78, "front_x": 0.085, "hind_x": 0.09,
        "chest": (0.13, 0.2), "belly": (0.115, 0.17), "pelvis": (0.12, 0.17),
        "neck_len": 0.26, "neck_r": (0.075, 0.09), "head_len": 0.2, "head_r": (0.07, 0.075), "snout_len": 0.13, "snout_r": (0.032, 0.03),
        "tail_len": 0.5, "tail_r": 0.045, "tail_up": -0.2,
        "hind_style": "digitigrade", "front_style": "digitigrade", "ear": (0.09, 0.045), "ear_x": 0.05,
        "limb_r": [0.05, 0.034, 0.026, 0.03], "stance": 0.0,
        "coat": {"back": (0.12, 0.1, 0.085), "belly": (0.36, 0.32, 0.27), "legs": (0.2, 0.17, 0.13), "muzzle": (0.07, 0.06, 0.055), "ear": (0.1, 0.08, 0.07)},
        "tusks": False, "antlers": False, "hump": 0.0, "hoof": False,
        "attacks": ["bite", "pounce"], "walk_amp": 0.42, "run_amp": 0.85, "stride": 1.0,
    },
    "boar": {
        "shoulder_h": 0.72, "body_len": 0.78, "front_x": 0.13, "hind_x": 0.13,
        "chest": (0.2, 0.28), "belly": (0.2, 0.25), "pelvis": (0.18, 0.22),
        "neck_len": 0.16, "neck_r": (0.14, 0.15), "head_len": 0.26, "head_r": (0.1, 0.12), "snout_len": 0.2, "snout_r": (0.05, 0.05),
        "tail_len": 0.22, "tail_r": 0.018, "tail_up": 0.0,
        "hind_style": "short", "front_style": "short", "ear": (0.1, 0.07), "ear_x": 0.08,
        "limb_r": [0.062, 0.042, 0.032, 0.034], "stance": 0.0,
        "coat": {"back": (0.07, 0.055, 0.045), "belly": (0.14, 0.11, 0.085), "legs": (0.05, 0.04, 0.035), "muzzle": (0.1, 0.08, 0.075), "ear": (0.05, 0.04, 0.035)},
        "tusks": True, "antlers": False, "hump": 0.1, "hoof": True,
        "attacks": ["gore", "bite"], "walk_amp": 0.36, "run_amp": 0.8, "stride": 0.9,
    },
    "bear": {
        "shoulder_h": 1.0, "body_len": 1.0, "front_x": 0.17, "hind_x": 0.17,
        "chest": (0.28, 0.36), "belly": (0.28, 0.33), "pelvis": (0.26, 0.32),
        "neck_len": 0.2, "neck_r": (0.17, 0.19), "head_len": 0.3, "head_r": (0.13, 0.14), "snout_len": 0.16, "snout_r": (0.065, 0.06),
        "tail_len": 0.1, "tail_r": 0.04, "tail_up": 0.0,
        "hind_style": "plantigrade", "front_style": "plantigrade", "ear": (0.06, 0.05), "ear_x": 0.1,
        "limb_r": [0.1, 0.075, 0.065, 0.07], "stance": 0.0,
        "coat": {"back": (0.07, 0.045, 0.03), "belly": (0.09, 0.06, 0.04), "legs": (0.05, 0.033, 0.024), "muzzle": (0.16, 0.11, 0.075), "ear": (0.05, 0.034, 0.025)},
        "tusks": False, "antlers": False, "hump": 0.14, "hoof": False,
        "attacks": ["swipe", "bite"], "walk_amp": 0.34, "run_amp": 0.7, "stride": 0.85,
    },
    "deer": {
        "shoulder_h": 1.12, "body_len": 0.82, "front_x": 0.075, "hind_x": 0.085,
        "chest": (0.12, 0.22), "belly": (0.11, 0.17), "pelvis": (0.115, 0.19),
        "neck_len": 0.34, "neck_r": (0.06, 0.08), "head_len": 0.22, "head_r": (0.05, 0.065), "snout_len": 0.14, "snout_r": (0.028, 0.03),
        "tail_len": 0.14, "tail_r": 0.03, "tail_up": 0.1,
        "hind_style": "digitigrade", "front_style": "straight", "ear": (0.13, 0.05), "ear_x": 0.05,
        "limb_r": [0.045, 0.028, 0.02, 0.022], "stance": 0.0,
        "coat": {"back": (0.2, 0.12, 0.065), "belly": (0.42, 0.33, 0.24), "legs": (0.17, 0.1, 0.055), "muzzle": (0.09, 0.07, 0.06), "ear": (0.1, 0.06, 0.04)},
        "tusks": False, "antlers": True, "hump": 0.0, "hoof": True,
        "attacks": ["bite", "gore"], "walk_amp": 0.38, "run_amp": 0.95, "stride": 1.1,
    },
}

X_AXIS = Vector((1.0, 0.0, 0.0))
LIMB_SCALE = 1.45
COAT_LIFT = 2.4   # (the palettes above are as they should look; Godot reads the vertex colours as linear)


# ----------------------------------------------------------------------------------------------------------------------
# the stick skeleton
# ----------------------------------------------------------------------------------------------------------------------

def joints(p: dict) -> dict:
    """name -> (position, (radius x, radius y)) for every joint of the species, standing, facing -Y."""
    h = p["shoulder_h"]
    tz = h * p.get("torso_z", 0.76)           # the height of the torso's centre line: the belly hangs at tz minus its radius
    half = p["body_len"] * 0.5
    ys, yh = -half, half                      # shoulders / hips along Y
    pts = {}

    def add(name, pos, radius):
        pts[name] = (Vector(pos), radius)

    hump = p["hump"]
    add("pelvis", (0, yh, tz * 0.97), p["pelvis"])
    add("mid", (0, 0, tz * (0.99 + hump * 0.3)), p["belly"])
    add("chest", (0, ys, tz * (1.0 + hump * 0.7)), p["chest"])
    top = tz * (1.0 + hump * 0.7) + p["chest"][1] * 0.45     # the top of the shoulders: the neck rises from here
    up_k = 0.62 if p["front_style"] == "straight" else 0.3
    add("neck0", (0, ys - p["neck_len"] * 0.3, top + p["neck_len"] * 0.15), p["neck_r"])
    add("neck1", (0, ys - p["neck_len"] * 0.75, top + p["neck_len"] * up_k), (p["neck_r"][0] * 0.85, p["neck_r"][1] * 0.85))
    head_pos = pts["neck1"][0] + Vector((0, -p["neck_len"] * 0.28, p["neck_len"] * (0.1 if p["front_style"] != "straight" else 0.22)))
    add("head", head_pos, p["head_r"])
    add("snout", head_pos + Vector((0, -p["head_len"] * 0.55, -p["head_len"] * 0.16)), p["snout_r"])
    add("nose", head_pos + Vector((0, -p["head_len"] * 0.55 - p["snout_len"], -p["head_len"] * 0.2)), (p["snout_r"][0] * 0.8, p["snout_r"][1] * 0.8))
    add("jaw", head_pos + Vector((0, -p["head_len"] * 0.45, -p["head_len"] * 0.45)), (p["snout_r"][0] * 0.75, p["snout_r"][1] * 0.6))
    add("chin", head_pos + Vector((0, -p["head_len"] * 0.45 - p["snout_len"] * 0.85, -p["head_len"] * 0.5)), (p["snout_r"][0] * 0.55, p["snout_r"][1] * 0.45))
    # tail
    tail_dir = Vector((0, 1, p["tail_up"])).normalized()
    t0 = pts["pelvis"][0] + Vector((0, 0.08, 0.02))
    for i in range(1, 4):
        add("tail%d" % i, t0 + tail_dir * p["tail_len"] * (i / 3.0), (p["tail_r"] * (1.0 - 0.18 * i),) * 2)
    # legs: three joints each, ending on the ground (z = 0.025)
    limb = [r * LIMB_SCALE for r in p["limb_r"]]   # (thicker than the bone-thin first guess: muscle)
    top_leg = tz * 0.86
    for side, sx in (("L", 1.0), ("R", -1.0)):
        fx, hx = p["front_x"] * sx, p["hind_x"] * sx
        add("F%s_shoulder" % side, (fx, ys + 0.03, top_leg), (limb[0], limb[0]))
        add("F%s_elbow" % side, (fx, ys + 0.06, top_leg * 0.62), (limb[1], limb[1]))
        wrist_y = ys + (0.04 if p["front_style"] != "plantigrade" else 0.02)
        add("F%s_wrist" % side, (fx, wrist_y, top_leg * (0.26 if p["front_style"] != "plantigrade" else 0.16)), (limb[2], limb[2]))
        add("F%s_paw" % side, (fx, wrist_y - (0.0 if p["front_style"] != "plantigrade" else 0.1), 0.025), (limb[3], limb[3] * 1.3))
        add("H%s_hip" % side, (hx, yh - 0.02, top_leg), (limb[0] * 1.15, limb[0] * 1.15))
        knee_fwd = 0.1 if p["hind_style"] in ("digitigrade", "short") else 0.05
        add("H%s_knee" % side, (hx, yh - knee_fwd, top_leg * 0.6), (limb[1] * 1.05, limb[1] * 1.05))
        if p["hind_style"] == "digitigrade":
            add("H%s_hock" % side, (hx, yh + 0.07, top_leg * 0.34), (limb[2], limb[2]))
            add("H%s_paw" % side, (hx, yh + 0.0, 0.025), (limb[3], limb[3] * 1.3))
        elif p["hind_style"] == "plantigrade":
            add("H%s_hock" % side, (hx, yh + 0.04, top_leg * 0.17), (limb[2], limb[2]))
            add("H%s_paw" % side, (hx, yh - 0.06, 0.025), (limb[3], limb[3] * 1.3))
        else:
            add("H%s_hock" % side, (hx, yh + 0.03, top_leg * 0.26), (limb[2], limb[2]))
            add("H%s_paw" % side, (hx, yh + 0.0, 0.025), (limb[3], limb[3] * 1.2))
        ex = p["ear_x"] * sx
        add("ear%s_base" % side, head_pos + Vector((ex, 0.04, p["head_r"][1] * 0.85)), (p["ear"][1] * 0.5, p["ear"][1] * 0.25))
        add("ear%s_tip" % side, head_pos + Vector((ex * 1.7, 0.07, p["head_r"][1] * 0.85 + p["ear"][0])), (p["ear"][1] * 0.2, p["ear"][1] * 0.1))
        if p["tusks"]:
            add("tusk%s_base" % side, head_pos + Vector((p["snout_r"][0] * 0.9 * sx, -p["head_len"] * 0.55 - p["snout_len"] * 0.55, -p["head_len"] * 0.45)), (0.014, 0.014))
            add("tusk%s_tip" % side, head_pos + Vector((p["snout_r"][0] * 1.25 * sx, -p["head_len"] * 0.55 - p["snout_len"] * 0.7, -p["head_len"] * 0.1)), (0.007, 0.007))
        if p["antlers"]:
            base = head_pos + Vector((0.035 * sx, 0.03, p["head_r"][1] * 0.9))
            add("antler%s_0" % side, base, (0.014, 0.014))
            add("antler%s_1" % side, base + Vector((0.07 * sx, 0.08, 0.22)), (0.011, 0.011))
            add("antler%s_2" % side, base + Vector((0.14 * sx, 0.0, 0.42)), (0.008, 0.008))
            add("antler%s_t1" % side, base + Vector((0.09 * sx, -0.1, 0.34)), (0.006, 0.006))
            add("antler%s_t2" % side, base + Vector((0.1 * sx, 0.14, 0.4)), (0.006, 0.006))
    return pts


EDGES = [("pelvis", "mid"), ("mid", "chest"), ("chest", "neck0"), ("neck0", "neck1"), ("neck1", "head"), ("head", "snout"), ("snout", "nose"),
         ("head", "jaw"), ("jaw", "chin"), ("pelvis", "tail1"), ("tail1", "tail2"), ("tail2", "tail3")]
LEG_EDGES = [("chest", "F%s_shoulder"), ("F%s_shoulder", "F%s_elbow"), ("F%s_elbow", "F%s_wrist"), ("F%s_wrist", "F%s_paw"),
             ("pelvis", "H%s_hip"), ("H%s_hip", "H%s_knee"), ("H%s_knee", "H%s_hock"), ("H%s_hock", "H%s_paw"),
             ("head", "ear%s_base"), ("ear%s_base", "ear%s_tip")]
TUSK_EDGES = [("snout", "tusk%s_base"), ("tusk%s_base", "tusk%s_tip")]
ANTLER_EDGES = [("head", "antler%s_0"), ("antler%s_0", "antler%s_1"), ("antler%s_1", "antler%s_2"), ("antler%s_1", "antler%s_t1"), ("antler%s_1", "antler%s_t2")]


def edge_list(p: dict) -> list:
    edges = list(EDGES)
    for side in ("L", "R"):
        for a, b in LEG_EDGES:
            edges.append((a % side if "%s" in a else a, b % side if "%s" in b else b))
        if p["tusks"]:
            for a, b in TUSK_EDGES:
                edges.append((a % side if "%s" in a else a, b % side if "%s" in b else b))
        if p["antlers"]:
            for a, b in ANTLER_EDGES:
                edges.append((a % side if "%s" in a else a, b % side if "%s" in b else b))
    return edges


# ----------------------------------------------------------------------------------------------------------------------
# the mesh
# ----------------------------------------------------------------------------------------------------------------------

def build_body(name: str, p: dict, pts: dict):
    names = list(pts.keys())
    index = {n: i for i, n in enumerate(names)}
    me = bpy.data.meshes.new(name + "_mesh")
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    bm = bmesh.new()
    layer = bm.verts.layers.skin.verify()   # (before any vertex: adding a layer invalidates the vertices made earlier)
    verts = [bm.verts.new(pts[n][0]) for n in names]
    for a, b in edge_list(p):
        if a in index and b in index:
            bm.edges.new((verts[index[a]], verts[index[b]]))
    for n in names:
        rx, ry = pts[n][1]
        verts[index[n]][layer].radius = (rx, ry)
    verts[index["pelvis"]][layer].use_root = True
    bm.to_mesh(me)
    bm.free()
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    skin = ob.modifiers.new("Skin", "SKIN")
    skin.use_smooth_shade = True
    skin.branch_smoothing = 0.8
    bpy.ops.object.modifier_apply(modifier="Skin")
    sub = ob.modifiers.new("Sub", "SUBSURF")
    sub.levels = 2
    sub.render_levels = 2
    bpy.ops.object.modifier_apply(modifier="Sub")
    bpy.ops.object.shade_smooth()
    return ob


def paint_coat(ob, p: dict, pts: dict) -> None:
    """Vertex colour 'Col': the coat by place on the body (back dark, belly light, legs, muzzle, ears) and the eyes."""
    coat = {k: tuple(min(1.0, c * COAT_LIFT) for c in v) for k, v in p["coat"].items()}
    me = ob.data
    attr = me.color_attributes.new("Col", "FLOAT_COLOR", "POINT")
    h = p["shoulder_h"]
    head = pts["head"][0]
    ear_zone = [pts["earL_base"][0], pts["earR_base"][0], pts["earL_tip"][0], pts["earR_tip"][0]]
    eye_pos = [head + Vector((0.5 * p["head_r"][0] * s, -p["head_len"] * 0.3, p["head_r"][1] * 0.25)) for s in (1, -1)]
    bm = bmesh.new()
    bm.from_mesh(me)
    bm.normal_update()
    for v in bm.verts:
        pos, nrm = v.co, v.normal
        c = Vector(coat["back"])
        belly = max(0.0, -nrm.z * 1.2 - 0.1) * (1.0 if pos.z < h * 1.05 else 0.0)
        c = c.lerp(Vector(coat["belly"]), min(belly, 1.0))
        if pos.z < h * 0.55:
            c = c.lerp(Vector(coat["legs"]), min(1.0, (h * 0.55 - pos.z) / (h * 0.25)))
        if (pos - head).length < p["head_len"] * 1.3 and pos.y < head.y - p["head_len"] * 0.45:
            c = c.lerp(Vector(coat["muzzle"]), 0.85)
        if any((pos - e).length < p["ear"][0] * 0.9 for e in ear_zone):
            c = c.lerp(Vector(coat["ear"]), 0.7)
        for e in eye_pos:
            if (pos - e).length < 0.022:
                c = Vector((0.01, 0.008, 0.006))
        # a little variation along the back (a saddle, no flat paint)
        c *= 0.9 + 0.2 * (math.sin(pos.y * 17.0 + pos.x * 5.0) * 0.5 + 0.5) * (0.4 + 0.6 * max(nrm.z, 0.0))
        for loop in v.link_loops:
            pass
        attr.data[v.index].color = (c.x, c.y, c.z, 1.0)
    bm.free()
    me.color_attributes.active_color = attr


# ----------------------------------------------------------------------------------------------------------------------
# the armature
# ----------------------------------------------------------------------------------------------------------------------

def bone_defs(pts: dict, p: dict) -> list:
    """(name, head point, tail point, parent) for every bone."""
    g = lambda n: pts[n][0]
    ground = Vector((0, g("pelvis").y, 0))
    defs = [("root", ground, ground + Vector((0, -0.2, 0)), None),
            ("pelvis", g("pelvis"), g("mid"), "root"),
            ("spine", g("mid"), g("chest"), "pelvis"),
            ("chest", g("chest"), g("neck0"), "spine"),
            ("neck1", g("neck0"), g("neck1"), "chest"),
            ("neck2", g("neck1"), g("head"), "neck1"),
            ("head", g("head"), g("snout"), "neck2"),
            ("jaw", g("jaw"), g("chin"), "head"),
            ("tail1", g("pelvis") + Vector((0, 0.08, 0.02)), g("tail1"), "pelvis"),
            ("tail2", g("tail1"), g("tail2"), "tail1"),
            ("tail3", g("tail2"), g("tail3"), "tail2")]
    for side in ("L", "R"):
        defs += [("F%s_upper" % side, g("F%s_shoulder" % side), g("F%s_elbow" % side), "chest"),
                 ("F%s_lower" % side, g("F%s_elbow" % side), g("F%s_wrist" % side), "F%s_upper" % side),
                 ("F%s_paw" % side, g("F%s_wrist" % side), g("F%s_paw" % side), "F%s_lower" % side),
                 ("H%s_upper" % side, g("H%s_hip" % side), g("H%s_knee" % side), "pelvis"),
                 ("H%s_lower" % side, g("H%s_knee" % side), g("H%s_hock" % side), "H%s_upper" % side),
                 ("H%s_paw" % side, g("H%s_hock" % side), g("H%s_paw" % side), "H%s_lower" % side),
                 ("ear%s" % side, g("ear%s_base" % side), g("ear%s_tip" % side), "head")]
    return defs


def build_armature(name: str, pts: dict, p: dict):
    arm = bpy.data.armatures.new(name + "_armature")
    ob = bpy.data.objects.new(name + "_rig", arm)
    bpy.context.scene.collection.objects.link(ob)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.object.mode_set(mode="EDIT")
    made = {}
    for bone_name, head, tail, parent in bone_defs(pts, p):
        eb = arm.edit_bones.new(bone_name)
        eb.head, eb.tail = head, tail
        direction = (tail - head).normalized()
        z_ref = X_AXIS.cross(direction)
        if z_ref.length > 1e-4:
            eb.align_roll(z_ref)
        made[bone_name] = eb
    for bone_name, head, tail, parent in bone_defs(pts, p):
        if parent:
            made[bone_name].parent = made[parent]
            made[bone_name].use_connect = False
    bpy.ops.object.mode_set(mode="OBJECT")
    return ob


def skin_to(body, rig) -> None:
    bpy.ops.object.select_all(action="DESELECT")
    body.select_set(True)
    rig.select_set(True)
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.parent_set(type="ARMATURE_AUTO")


# ----------------------------------------------------------------------------------------------------------------------
# the clips
# ----------------------------------------------------------------------------------------------------------------------

def start_action(rig, name: str, frames: int, loop: bool):
    action = bpy.data.actions.new(name)
    action.use_fake_user = True
    rig.animation_data_create()
    rig.animation_data.action = action
    for pb in rig.pose.bones:
        pb.rotation_mode = "XYZ"
        pb.rotation_euler = (0, 0, 0)
        pb.location = (0, 0, 0)
    return action


def key(rig, bone: str, frame: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, loc=None) -> None:
    pb = rig.pose.bones[bone]
    pb.rotation_euler = Euler((rx, ry, rz), "XYZ")
    pb.keyframe_insert("rotation_euler", frame=frame)
    if loc is not None:
        if bone == "root":   # (the root bone points along -Y with its X on the world's X: its local Y and Z are the world's -Y and -Z; offsets are written in world terms)
            loc = (loc[0], -loc[1], -loc[2])
        pb.location = loc
        pb.keyframe_insert("location", frame=frame)


def finish(rig, action, frames: int, loop: bool) -> None:
    action.frame_range = (1, frames + (1 if loop else 0))
    if loop:
        for fc in action.fcurves if hasattr(action, "fcurves") else []:
            mod = fc.modifiers.new("CYCLES")


LEGS = [("FL", 0.0), ("HR", 0.25), ("FR", 0.5), ("HL", 0.75)]   # a walk's footfalls: diagonal pairs


def leg_angles(style: str, front: bool, amp: float, swing: float, lift: float):
    """(upper, lower, paw) rotations about X for one leg at a point of its cycle: `swing` -1..1 (back..forward), `lift` 0..1 (foot off the ground)."""
    forward = -swing                         # negative = forward
    if front:
        return forward * amp, lift * amp * 1.3, -lift * amp * 0.5 + (-forward * amp * 0.2)
    if style == "digitigrade":
        return forward * amp, -lift * amp * 1.2, lift * amp * 1.0 + forward * amp * 0.3
    return forward * amp * 0.9, -lift * amp * 0.9, lift * amp * 0.6


def clip_gait(rig, p: dict, name: str, frames: int, amp: float, phases: dict, bob: float, spine: float, head_low: float = 0.0, tail_up: float = 0.0, crouch: float = 0.0) -> None:
    action = start_action(rig, name, frames, True)
    for f in range(frames + 1):
        t = f / frames
        for leg, phase in phases.items():
            front = leg[0] == "F"
            theta = 2 * math.pi * (t + phase)
            swing = math.sin(theta)
            lift = max(0.0, math.cos(theta))
            up, lo, paw = leg_angles(p["hind_style"] if not front else p["front_style"], front, amp, swing, lift)
            key(rig, leg + "_upper", f + 1, up)
            key(rig, leg + "_lower", f + 1, lo)
            key(rig, leg + "_paw", f + 1, paw)
        s = math.sin(2 * math.pi * t * (2 if name != "run" else 1))
        key(rig, "root", f + 1, 0, 0, 0, loc=(0, 0, bob * abs(math.sin(2 * math.pi * t * (2 if name != "run" else 1))) - crouch))
        key(rig, "pelvis", f + 1, spine * s * 0.6, 0, s * 0.04)
        key(rig, "spine", f + 1, -spine * s * 0.5, 0, -s * 0.05)
        key(rig, "chest", f + 1, -spine * s * 0.3 + head_low * 0.3)
        key(rig, "neck1", f + 1, head_low * 0.7 + 0.05 * math.sin(theta_head(t)), 0, 0.04 * s)
        key(rig, "neck2", f + 1, head_low * 0.3 - 0.03 * math.sin(theta_head(t)))
        key(rig, "head", f + 1, head_low * 0.2)
        key(rig, "tail1", f + 1, -tail_up + 0.05 * s, 0, 0.18 * math.sin(2 * math.pi * t))
        key(rig, "tail2", f + 1, 0.04 * s, 0, 0.22 * math.sin(2 * math.pi * t - 0.7))
        key(rig, "tail3", f + 1, 0.0, 0, 0.26 * math.sin(2 * math.pi * t - 1.4))
        key(rig, "jaw", f + 1, 0.0)
        key(rig, "earL", f + 1, 0.0)
        key(rig, "earR", f + 1, 0.0)
    finish(rig, action, frames, True)


def theta_head(t: float) -> float:
    return 4 * math.pi * t


def clip_idle(rig, p: dict, frames: int = 90) -> None:
    action = start_action(rig, "idle", frames, True)
    for f in range(frames + 1):
        t = f / frames
        b = math.sin(2 * math.pi * t)
        look = math.sin(2 * math.pi * t * 2 + 0.5)
        for leg, _ in LEGS:
            key(rig, leg + "_upper", f + 1, 0)
            key(rig, leg + "_lower", f + 1, 0)
            key(rig, leg + "_paw", f + 1, 0)
        key(rig, "root", f + 1, 0, 0, 0, loc=(0, 0, 0.004 * b))
        key(rig, "pelvis", f + 1, 0.01 * b)
        key(rig, "spine", f + 1, -0.015 * b)
        key(rig, "chest", f + 1, 0.012 * b)
        key(rig, "neck1", f + 1, 0.04 * look, 0, 0.12 * math.sin(2 * math.pi * t * 1))
        key(rig, "neck2", f + 1, -0.03 * look, 0, 0.1 * math.sin(2 * math.pi * t * 1 + 0.4))
        key(rig, "head", f + 1, 0.02 * look, 0, 0.08 * math.sin(2 * math.pi * t + 0.8))
        key(rig, "jaw", f + 1, 0.02 + 0.02 * b)
        key(rig, "tail1", f + 1, 0.0, 0, 0.1 * math.sin(2 * math.pi * t))
        key(rig, "tail2", f + 1, 0.0, 0, 0.14 * math.sin(2 * math.pi * t - 0.6))
        key(rig, "tail3", f + 1, 0.0, 0, 0.16 * math.sin(2 * math.pi * t - 1.2))
        flick = max(0.0, math.sin(2 * math.pi * t * 3 + 1.0)) ** 8
        key(rig, "earL", f + 1, -0.3 * flick, 0, 0.08 * flick)
        key(rig, "earR", f + 1, 0.0, 0, 0.0)
    finish(rig, action, frames, True)


def pose_keys(rig, frame: int, **bones) -> None:
    """Key the listed bones at `frame`: name=(rx, ry, rz) or (rx, ry, rz, (x, y, z location)); any bone not listed is keyed at rest."""
    for bone in rig.pose.bones.keys():
        spec = bones.get(bone, (0, 0, 0))
        loc = spec[3] if len(spec) > 3 else (None if bone != "root" else (0, 0, 0))
        key(rig, bone, frame, spec[0], spec[1], spec[2], loc=loc)


def once(rig, name: str, keys: list) -> None:
    """A one-shot clip: keys = [(frame, {bone: spec}), ...] (frame 1-based); the last key's pose is the end."""
    action = start_action(rig, name, keys[-1][0], False)
    for frame, bones in keys:
        pose_keys(rig, frame, **bones)
    action.frame_range = (1, keys[-1][0])


def clip_attacks(rig, p: dict) -> None:
    # bite: the head and neck lunge forward and the jaw snaps shut
    once(rig, "attack_bite", [
        (1, {}),
        (8, {"neck1": (0.25, 0, 0), "neck2": (0.2, 0, 0), "head": (0.25, 0, 0), "jaw": (0.7, 0, 0), "chest": (0.06, 0, 0), "root": (0, 0, 0, (0, 0.02, -0.03)),
             "FL_upper": (0.25, 0, 0), "FR_upper": (0.25, 0, 0)}),
        (13, {"neck1": (-0.5, 0, 0), "neck2": (-0.35, 0, 0), "head": (-0.15, 0, 0), "jaw": (0.0, 0, 0), "chest": (-0.1, 0, 0), "root": (0, 0, 0, (0, -0.2, 0.0)),
              "FL_upper": (-0.5, 0, 0), "FR_upper": (-0.5, 0, 0), "HL_upper": (0.1, 0, 0), "HR_upper": (0.1, 0, 0)}),
        (20, {"neck1": (-0.15, 0, 0), "jaw": (0.2, 0, 0), "root": (0, 0, 0, (0, -0.08, 0.0))}),
        (28, {}),
    ])
    # pounce: coil, leap, land
    once(rig, "attack_pounce", [
        (1, {}),
        (9, {"root": (0, 0, 0, (0, 0.06, -0.14)), "pelvis": (-0.25, 0, 0), "chest": (0.3, 0, 0), "neck1": (0.35, 0, 0), "head": (0.1, 0, 0),
             "HL_upper": (0.7, 0, 0), "HR_upper": (0.7, 0, 0), "HL_lower": (-0.9, 0, 0), "HR_lower": (-0.9, 0, 0),
             "FL_upper": (0.6, 0, 0), "FR_upper": (0.6, 0, 0), "FL_lower": (0.5, 0, 0), "FR_lower": (0.5, 0, 0), "jaw": (0.2, 0, 0)}),
        (15, {"root": (0, 0, 0, (0, -0.5, 0.28)), "pelvis": (0.25, 0, 0), "chest": (-0.2, 0, 0), "neck1": (-0.3, 0, 0), "jaw": (0.8, 0, 0),
              "HL_upper": (-0.2, 0, 0), "HR_upper": (-0.2, 0, 0), "HL_lower": (0.3, 0, 0), "HR_lower": (0.3, 0, 0),
              "FL_upper": (-1.1, 0, 0), "FR_upper": (-1.1, 0, 0)}),
        (20, {"root": (0, 0, 0, (0, -0.6, 0.0)), "jaw": (0.0, 0, 0), "neck1": (-0.3, 0, 0), "chest": (0.1, 0, 0),
              "FL_upper": (-0.4, 0, 0), "FR_upper": (-0.4, 0, 0), "HL_upper": (0.2, 0, 0), "HR_upper": (0.2, 0, 0)}),
        (30, {"root": (0, 0, 0, (0, -0.3, 0.0))}),
    ])
    # gore: the head goes down and thrusts up (a boar's tusks, a stag's antlers)
    once(rig, "attack_gore", [
        (1, {}),
        (8, {"neck1": (0.7, 0, 0), "neck2": (0.5, 0, 0), "head": (0.5, 0, 0), "chest": (0.1, 0, 0), "root": (0, 0, 0, (0, 0.04, -0.02)),
             "HL_upper": (0.2, 0, 0), "HR_upper": (0.2, 0, 0)}),
        (13, {"neck1": (-0.7, 0, 0), "neck2": (-0.5, 0, 0), "head": (-0.45, 0, 0), "chest": (-0.12, 0, 0), "root": (0, 0, 0, (0, -0.22, 0.03)),
              "FL_upper": (-0.5, 0, 0), "FR_upper": (-0.5, 0, 0), "HL_upper": (0.25, 0, 0), "HR_upper": (0.25, 0, 0)}),
        (24, {"neck1": (-0.1, 0, 0), "root": (0, 0, 0, (0, -0.1, 0.0))}),
        (30, {}),
    ])
    # swipe: rear up a little and strike down with a front paw
    once(rig, "attack_swipe", [
        (1, {}),
        (10, {"root": (0, 0, 0, (0, 0.05, 0.05)), "pelvis": (-0.15, 0, 0), "chest": (-0.4, 0, 0), "neck1": (0.2, 0, 0), "head": (0.1, 0, 0), "jaw": (0.5, 0, 0),
              "FL_upper": (-1.7, 0, 0), "FL_lower": (0.9, 0, 0), "FR_upper": (-0.3, 0, 0), "HL_upper": (0.2, 0, 0), "HR_upper": (0.2, 0, 0)}),
        (15, {"root": (0, 0, 0, (0, -0.12, 0.0)), "chest": (0.25, 0, 0), "neck1": (0.25, 0, 0), "jaw": (0.2, 0, 0),
              "FL_upper": (0.4, 0, 0), "FL_lower": (0.1, 0, 0), "FR_upper": (-0.2, 0, 0)}),
        (30, {"root": (0, 0, 0, (0, -0.04, 0.0))}),
        (36, {}),
    ])
    once(rig, "hit", [
        (1, {}),
        (4, {"root": (0, 0, 0, (0, 0.07, -0.03)), "chest": (0.12, 0, 0.06), "neck1": (-0.35, 0, 0.1), "neck2": (-0.2, 0, 0), "head": (-0.15, 0, 0), "jaw": (0.3, 0, 0),
             "tail1": (-0.3, 0, 0), "FL_upper": (0.15, 0, 0), "FR_upper": (0.15, 0, 0)}),
        (9, {"root": (0, 0, 0, (0, 0.03, -0.01)), "neck1": (-0.1, 0, 0.04)}),
        (14, {}),
    ])
    once(rig, "death", [
        (1, {}),
        (6, {"root": (0, 0, 0, (0, 0.08, -0.04)), "neck1": (-0.4, 0, 0), "head": (-0.2, 0, 0), "jaw": (0.5, 0, 0), "chest": (0.1, 0, 0),
             "FL_upper": (0.3, 0, 0), "FR_upper": (0.3, 0, 0), "HL_upper": (0.2, 0, 0), "HR_upper": (0.2, 0, 0)}),
        (16, {"root": (0, 1.0, 0, (0, 0.1, p["chest"][1] * 0.3)), "neck1": (0.3, 0, 0.3), "head": (0.2, 0, 0.1), "jaw": (0.4, 0, 0),
              "FL_upper": (-0.6, 0, 0), "FL_lower": (0.9, 0, 0), "FR_upper": (-0.8, 0, 0), "FR_lower": (0.7, 0, 0),
              "HL_upper": (0.5, 0, 0), "HL_lower": (-0.9, 0, 0), "HR_upper": (0.3, 0, 0), "HR_lower": (-0.8, 0, 0), "tail1": (0, 0, 0.3)}),
        (28, {"root": (0, 1.5707, 0, (0, 0.12, p["chest"][1] * 0.85)), "neck1": (0.2, 0, 0.4), "head": (0.1, 0, 0.1), "jaw": (0.3, 0, 0),
              "FL_upper": (-0.5, 0, 0), "FL_lower": (0.9, 0, 0), "FR_upper": (-0.9, 0, 0), "FR_lower": (0.4, 0, 0),
              "HL_upper": (0.7, 0, 0), "HL_lower": (-1.0, 0, 0), "HR_upper": (0.2, 0, 0), "HR_lower": (-0.4, 0, 0), "tail1": (0, 0, 0.4)}),
        (36, {"root": (0, 1.5707, 0, (0, 0.12, p["chest"][1] * 0.85)), "neck1": (0.2, 0, 0.4), "head": (0.1, 0, 0.1), "jaw": (0.35, 0, 0),
              "FL_upper": (-0.5, 0, 0), "FL_lower": (1.0, 0, 0), "FR_upper": (-0.9, 0, 0), "FR_lower": (0.4, 0, 0),
              "HL_upper": (0.7, 0, 0), "HL_lower": (-1.0, 0, 0), "HR_upper": (0.2, 0, 0), "HR_lower": (-0.4, 0, 0), "tail1": (0, 0, 0.4)}),
    ])


def gait_speeds(p: dict) -> dict:
    """The ground speed (m/s) each gait clip covers: a foot sweeps back 2 L sin(A) (L the leg's length, A the upper leg's swing; the lower leg and paw add a
    little) during the part of the cycle it is on the ground (the duty factor), so the body goes that far in that time. The AI plays the clip faster or slower in
    the ratio of the real speed to this, so the feet do not slide (much)."""
    leg = p["shoulder_h"] * p.get("torso_z", 0.76) * 0.86
    def speed(amp, frames, duty):
        return 1.15 * 2.0 * leg * math.sin(amp) / (duty * frames / FPS)
    return {"walk": round(speed(p["walk_amp"], int(32 / p["stride"]), 0.62), 3),
            "stalk": round(speed(p["walk_amp"] * 0.7, 48, 0.65), 3),
            "run": round(speed(p["run_amp"], int(20 / p["stride"]), 0.32), 3)}


def make_clips(rig, p: dict) -> None:
    clip_idle(rig, p)
    walk_phases = {"FL": 0.0, "HR": 0.25, "FR": 0.5, "HL": 0.75}
    clip_gait(rig, p, "walk", int(32 / p["stride"]), p["walk_amp"], walk_phases, 0.012, 0.03, head_low=0.0)
    clip_gait(rig, p, "stalk", 48, p["walk_amp"] * 0.7, walk_phases, 0.006, 0.05, head_low=0.45, tail_up=-0.1, crouch=0.09)
    # a bounding gallop: the front pair then the hind pair
    clip_gait(rig, p, "run", int(20 / p["stride"]), p["run_amp"], {"FL": 0.0, "FR": 0.06, "HL": 0.45, "HR": 0.5}, 0.05, 0.16, head_low=0.1, tail_up=0.2)
    clip_attacks(rig, p)


# ----------------------------------------------------------------------------------------------------------------------

def build_species(name: str) -> None:
    p = SPECIES[name]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    pts = joints(p)
    body = build_body(name, p, pts)
    paint_coat(body, p, pts)
    rig = build_armature(name, pts, p)
    skin_to(body, rig)
    make_clips(rig, p)
    rig.animation_data.action = None
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, name + ".glb")
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.export_scene.gltf(filepath=path, export_format="GLB", export_yup=True, export_apply=False, export_animations=True,
                              export_animation_mode="ACTIONS", export_skins=True, export_vertex_color="ACTIVE", use_selection=True,
                              export_force_sampling=True)
    import json
    with open(os.path.join(OUT, name + ".gait.json"), "w") as handle:
        json.dump(gait_speeds(p), handle)
    print("WROTE", path, os.path.getsize(path), "bytes", "bones", len(rig.data.bones), "verts", len(body.data.vertices), "gait m/s", gait_speeds(p))


if __name__ == "__main__":
    wanted = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else list(SPECIES)
    for species in wanted:
        build_species(species)
