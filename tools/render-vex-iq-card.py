"""Render the RoboMost VEX IQ card from the supplied BaseBot glTF assembly.

Usage: blender -b --factory-startup -t 8 -P render-vex-iq-card.py -- BaseBot_2.0.glb vex-sprint.png
"""

from pathlib import Path
import sys

import bpy
from mathutils import Vector

model_path, destination = (Path(arg).resolve() for arg in sys.argv[sys.argv.index("--") + 1:])
bpy.ops.object.select_all(action="SELECT")
bpy.ops.object.delete()
bpy.ops.import_scene.gltf(filepath=str(model_path))

pieces = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
corners = [obj.matrix_world @ Vector(corner) for obj in pieces for corner in obj.bound_box]
lo = Vector(tuple(min(corner[i] for corner in corners) for i in range(3)))
hi = Vector(tuple(max(corner[i] for corner in corners) for i in range(3)))
center = (lo + hi) / 2
span = max(hi - lo)

# Treat the imported frame as +X forward and +Z up in Blender.
direction = Vector((5.6, -6.4, 4.7)).normalized()
orientation = (-direction).to_track_quat("-Z", "Y")
projection = [orientation.inverted() @ (corner - center) for corner in corners]
left = min(p.x for p in projection)
right = max(p.x for p in projection)
bottom = min(p.y for p in projection)
top = max(p.y for p in projection)
aim = center + orientation @ Vector(((left + right) / 2, (bottom + top) / 2, 0))

bpy.ops.object.camera_add(location=aim + direction * span * 4)
camera = bpy.context.object
camera.rotation_euler = orientation.to_euler()
camera.data.type = "ORTHO"
# WelcomeArtworkButton clips the reserved 338 px to the left of the robot.
width, height = 888, 468
text_width = 338
camera.data.sensor_fit = "HORIZONTAL"
camera.data.ortho_scale = max((right - left) * width / 512, (top - bottom) * width / 408)
camera.data.shift_x = -text_width / (2 * width)
camera.data.clip_start = 0.005
camera.data.clip_end = span * 12

def softbox(name, offset, energy, size, tint):
    light = bpy.data.lights.new(name, "AREA")
    light.energy = energy
    light.shape = "DISK"
    light.size = size * span
    light.color = tint
    lamp = bpy.data.objects.new(name, light)
    bpy.context.collection.objects.link(lamp)
    lamp.location = center + span * Vector(offset)
    lamp.rotation_euler = (center - lamp.location).to_track_quat("-Z", "Y").to_euler()

softbox("Key", (2.8, -3.1, 4.5), 27, 4.2, (1.0, .97, .91))
softbox("Fill", (.8, 3.2, 2.8), 13, 3.8, (.88, .94, 1.0))
softbox("Rim", (-3.0, -.2, 3.5), 23, 3.3, (.91, .95, 1.0))

scene = bpy.context.scene
scene.camera = camera
scene.render.engine = "CYCLES"
scene.cycles.samples = 128
scene.cycles.use_denoising = False
scene.world.use_nodes = True
background = scene.world.node_tree.nodes.get("Background")
background.inputs["Color"].default_value = (.58, .62, .68, 1.0)
background.inputs["Strength"].default_value = .48
scene.view_settings.view_transform = "AgX"
scene.view_settings.look = "AgX - Medium High Contrast"
scene.view_settings.exposure = -.18
scene.render.resolution_x = width
scene.render.resolution_y = height
scene.render.resolution_percentage = 100
scene.render.film_transparent = True
scene.render.image_settings.file_format = "PNG"
scene.render.image_settings.color_mode = "RGBA"
scene.render.filepath = str(destination)
bpy.ops.render.render(write_still=True)
