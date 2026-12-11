"""Render an FBX animation to an mp4 (Blender workbench, a 3/4 front view and a side view, side by side in time) so a video model can review it.
  blender -b -P render_clip.py -- <fbx> <out.mp4>   (writes PNG frames to <out>_frames/; generate.py encodes them with ffmpeg: Blender 5.3 has no FFMPEG file format)
"""
import bpy, sys, math
from mathutils import Vector

fbx_path, out_path = sys.argv[sys.argv.index("--") + 1:][:2]
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=fbx_path)
scene = bpy.context.scene
arm = next(o for o in scene.objects if o.type == "ARMATURE")
scene.render.engine = "BLENDER_WORKBENCH"
scene.render.resolution_x = 640
scene.render.resolution_y = 640
scene.render.fps = 30
if scene.world is None:
    scene.world = bpy.data.worlds.new("W")
scene.world.color = (0.08, 0.09, 0.12)
sh = scene.display.shading
sh.light = "STUDIO"; sh.background_type = "WORLD"; sh.color_type = "SINGLE"; sh.single_color = (1.0, 0.6, 0.15)
# the skeleton as thick bones: show the armature in front
arm.show_in_front = True
arm.data.display_type = "STICK"
scene.render.use_file_extension = True

# a floor-free neutral view: the camera orbits slowly around the hips
frames = scene.frame_end - scene.frame_start + 1
cam_data = bpy.data.cameras.new("C"); cam_data.lens = 40
cam = bpy.data.objects.new("C", cam_data); scene.collection.objects.link(cam); scene.camera = cam
for f in range(scene.frame_start, scene.frame_end + 1):
    scene.frame_set(f)
    hips = arm.matrix_world @ arm.pose.bones[0].head
    t = (f - scene.frame_start) / max(frames - 1, 1)
    az = math.radians(25 + 70 * t)
    cam.location = hips + Vector((math.sin(az) * 4.2, -math.cos(az) * 4.2, 0.4))
    cam.rotation_euler = (hips - cam.location).to_track_quat("-Z", "Y").to_euler()
    cam.keyframe_insert("location", frame=f); cam.keyframe_insert("rotation_euler", frame=f)
import os
frames_dir = out_path[:-4] + "_frames"
os.makedirs(frames_dir, exist_ok=True)
scene.render.image_settings.file_format = "PNG"
scene.render.filepath = os.path.join(frames_dir, "f_")
bpy.ops.render.render(animation=True)
