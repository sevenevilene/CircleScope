# Renders a volume saved by CircleScope (.nrrd) as a coloured, lit cloud seen
# through a lens with depth of field, in front of a flat picture of the same
# field that is far out of focus. Run with Blender, no window needed:
#
#   /Applications/Blender.app/Contents/MacOS/Blender -b --factory-startup \
#       -P render_volume.py -- volume.nrrd backdrop.png out.png [scale% samples]
#
# The numbers to play with are in LOOK below. The .vdb and a .blend of the
# scene are written beside the output, so it can be opened and changed in
# Blender afterwards.
import math, os, sys
import bpy
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "blender"))
import import_circlescope_volume as circlescope

LOOK = dict(
    camera=(2.9, -4.4, 1.9),     # Blender axes: X right, -Y towards the viewer, Z up
    aim=(0.0, 0.0, -0.08),
    lens=40.0,                   # mm
    focus=(0.0, 0.0, 0.0),      # the point that is sharp
    fstop=0.38,                  # smaller blurs more
    density=90.0,                # how solid the cloud is
    glow=0.12,                   # its own light, on top of the lamps
    reach=1.5,                   # the distance from the middle at which the colours end
    # from the middle outwards: place 0..1, colour
    colours=[(0.00, "fff0c8"), (0.14, "ffb347"), (0.30, "f0603a"), (0.46, "b02a6b"), (0.62, "4b2a8c"),
             (0.80, "1f6f8f"), (1.00, "49c2a8")],
    backdrop=0.08,               # how bright the flat picture behind is
)


def rgba(code):
    c = [int(code[i:i + 2], 16) / 255 for i in (0, 2, 4)]
    return [x ** 2.2 for x in c] + [1.0]


def look_at(obj, target):
    obj.rotation_euler = (Vector(target) - obj.location).to_track_quat("-Z", "Y").to_euler()


def cloud_material():
    m = bpy.data.materials.new("Chladni cloud")
    m.use_nodes = True
    nodes, links = m.node_tree.nodes, m.node_tree.links
    nodes.clear()
    info = nodes.new("ShaderNodeVolumeInfo")
    place = nodes.new("ShaderNodeNewGeometry")
    length = nodes.new("ShaderNodeVectorMath"); length.operation = "LENGTH"
    scale = nodes.new("ShaderNodeMath"); scale.operation = "DIVIDE"; scale.inputs[1].default_value = LOOK["reach"]
    ramp = nodes.new("ShaderNodeValToRGB")
    solid = nodes.new("ShaderNodeMath"); solid.operation = "MULTIPLY"; solid.inputs[1].default_value = LOOK["density"]
    glow = nodes.new("ShaderNodeVectorMath"); glow.operation = "SCALE"
    volume = nodes.new("ShaderNodeVolumePrincipled")
    out = nodes.new("ShaderNodeOutputMaterial")

    stops = ramp.color_ramp.elements
    for i, (pos, code) in enumerate(LOOK["colours"]):
        e = stops[i] if i < 2 else stops.new(pos)
        e.position, e.color = pos, rgba(code)

    links.new(place.outputs["Position"], length.inputs[0])
    links.new(length.outputs["Value"], scale.inputs[0])
    links.new(scale.outputs[0], ramp.inputs["Fac"])
    links.new(info.outputs["Density"], solid.inputs[0])
    links.new(ramp.outputs["Color"], glow.inputs[0])
    links.new(info.outputs["Density"], glow.inputs["Scale"])
    links.new(ramp.outputs["Color"], volume.inputs["Color"])
    links.new(solid.outputs[0], volume.inputs["Density"])
    links.new(glow.outputs["Vector"], volume.inputs["Emission Color"])
    volume.inputs["Emission Strength"].default_value = LOOK["glow"] * LOOK["density"]
    volume.inputs["Anisotropy"].default_value = 0.35
    links.new(volume.outputs["Volume"], out.inputs["Volume"])
    return m


def backdrop(picture, camera):
    """The flat picture on a wall far behind the cloud, facing the camera, in night colours."""
    away = (Vector(LOOK["aim"]) - camera.location).normalized()
    bpy.ops.mesh.primitive_plane_add(size=1, location=Vector(LOOK["aim"]) + away * 7.0)
    wall = bpy.context.object
    wall.scale = (22, 11, 1)
    wall.rotation_euler = camera.rotation_euler
    m = bpy.data.materials.new("Backdrop")
    m.use_nodes = True
    nodes, links = m.node_tree.nodes, m.node_tree.links
    nodes.clear()
    tex = nodes.new("ShaderNodeTexImage"); tex.image = bpy.data.images.load(picture)
    tint = nodes.new("ShaderNodeMix"); tint.data_type = "RGBA"; tint.blend_type = "MULTIPLY"
    tint.inputs["Factor"].default_value = 1.0
    tint.inputs["B"].default_value = rgba("3550c8")
    glow = nodes.new("ShaderNodeEmission"); glow.inputs["Strength"].default_value = LOOK["backdrop"]
    out = nodes.new("ShaderNodeOutputMaterial")
    links.new(tex.outputs["Color"], tint.inputs["A"])
    links.new(tint.outputs["Result"], glow.inputs["Color"])
    links.new(glow.outputs["Emission"], out.inputs["Surface"])
    wall.data.materials.append(m)
    wall.visible_shadow = False
    return wall


def lamp(name, kind, location, energy, colour, size=2.0):
    data = bpy.data.lights.new(name, kind)
    data.energy, data.color = energy, rgba(colour)[:3]
    if kind == "AREA":
        data.size = size
    obj = bpy.data.objects.new(name, data)
    obj.location = location
    bpy.context.collection.objects.link(obj)
    look_at(obj, (0, 0, 0))
    return obj


def main(nrrd, picture, output, scale=100, samples=160):
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj)
    scene = bpy.context.scene

    stem = os.path.splitext(output)[0]
    vdb, side = circlescope.nrrd_to_vdb(nrrd, stem + ".vdb")
    data = bpy.data.volumes.new("Chladni")
    data.filepath = vdb
    cloud = bpy.data.objects.new("Chladni", data)
    cloud.location = (-0.5 * side[0], -0.5 * side[1], -0.5 * side[2])
    scene.collection.objects.link(cloud)
    data.materials.append(cloud_material())
    # The grid starts at its corner, so the cloud's own origin is there. This
    # is the handle to turn it by: it sits in the middle and the cloud follows.
    handle = bpy.data.objects.new("Chladni handle", None)
    scene.collection.objects.link(handle)
    cloud.parent = handle

    cam_data = bpy.data.cameras.new("Camera")
    cam = bpy.data.objects.new("Camera", cam_data)
    scene.collection.objects.link(cam)
    cam.location = LOOK["camera"]
    look_at(cam, LOOK["aim"])
    cam_data.lens = LOOK["lens"]
    cam_data.dof.use_dof = True
    cam_data.dof.focus_distance = (Vector(LOOK["focus"]) - cam.location).length
    cam_data.dof.aperture_fstop = LOOK["fstop"]
    cam_data.dof.aperture_blades = 0
    scene.camera = cam

    backdrop(picture, cam)
    lamp("Key", "AREA", (-3.0, -2.5, 4.5), 2600, "ffe2b8", size=2.5)      # warm, from above left
    lamp("Rim", "AREA", (3.5, 4.0, 1.0), 1800, "6fa8ff", size=3.0)        # cool, from behind
    scene.world = bpy.data.worlds.new("Night")
    scene.world.use_nodes = True
    scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = rgba("020308")

    scene.render.engine = "CYCLES"
    prefs = bpy.context.preferences.addons["cycles"].preferences
    try:
        prefs.compute_device_type = "METAL"
        prefs.get_devices()
        for d in prefs.devices:
            d.use = True
        scene.cycles.device = "GPU"
    except Exception as error:
        print("no GPU:", error)
    scene.cycles.samples = samples
    scene.cycles.use_denoising = True
    scene.cycles.volume_bounces = 1
    scene.cycles.volume_step_rate = 1.0
    scene.render.resolution_x, scene.render.resolution_y = 2400, 1200
    scene.render.resolution_percentage = scale
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "AgX - Medium High Contrast"
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = output
    bpy.ops.wm.save_as_mainfile(filepath=stem + ".blend")
    bpy.ops.render.render(write_still=True)


if __name__ == "__main__":
    a = sys.argv[sys.argv.index("--") + 1:]
    main(os.path.abspath(a[0]), os.path.abspath(a[1]), os.path.abspath(a[2]),
         int(a[3]) if len(a) > 3 else 100, int(a[4]) if len(a) > 4 else 160)
