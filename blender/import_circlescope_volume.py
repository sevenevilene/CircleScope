# Brings a volume saved by CircleScope (the V key: an .nrrd file) into Blender.
#
# Blender opens no NRRD files, only OpenVDB ones, so this reads the NRRD,
# writes the same field beside it as a .vdb with two grids, "density" (how
# solid each voxel is) and "color" (its colour), imports that as a Volume
# object and gives it a material that glows in the field's colours.
#
# In Blender: open this file in the Scripting tab and press Run Script. A
# file dialog opens: choose the .nrrd there. Afterwards the same dialog is
# under File > Import > CircleScope volume (.nrrd) for as long as Blender
# is open. Or from a terminal, which converts the file and adds it:
#
#   blender --python blender/import_circlescope_volume.py -- "CircleScope 2026-12-04 20.45.12.nrrd"
#
# It needs the OpenVDB module that Blender's own Python comes with (called
# openvdb, or pyopenvdb in older versions). Tried with Blender 5.3.
#
# The scene's axes are x to the right, y up and z towards the viewer;
# Blender's are X to the right, Z up and -Y towards the viewer. A plane
# unit of the scene is one Blender unit.

import gzip
import os
import sys


def read_nrrd(path):
    """The header's fields and the voxels' bytes of a CircleScope NRRD."""
    with open(path, "rb") as f:
        data = f.read()

    end = data.index(b"\n\n")
    lines = data[:end].decode("ascii", "replace").split("\n")
    if not lines[0].startswith("NRRD"):
        raise ValueError("not an NRRD file: " + path)

    fields = {}
    for line in lines[1:]:
        if line.startswith("#") or ": " not in line:
            continue
        key, value = line.split(": ", 1)
        fields[key.strip()] = value.strip()

    if fields.get("type") != "uint8" or fields.get("dimension") != "4":
        raise ValueError("not a CircleScope volume (uint8, four axes): " + path)

    body = data[end + 2:]
    encoding = fields.get("encoding", "raw")
    if encoding in ("gzip", "gz"):
        body = gzip.decompress(body)
    elif encoding != "raw":
        raise ValueError("unknown NRRD encoding: " + encoding)

    sizes = [int(s) for s in fields["sizes"].split()]
    if sizes[0] != 4 or len(body) != sizes[0] * sizes[1] * sizes[2] * sizes[3]:
        raise ValueError("the NRRD's size does not fit its data: " + path)

    return fields, sizes, body


def voxel_size(fields):
    """The side of a voxel, from the first of the space directions."""
    for part in fields.get("space directions", "").split():
        if part.startswith("("):
            numbers = [abs(float(n)) for n in part.strip("()").split(",")]
            return max(numbers) or 1.0
    return 1.0


def load_vdb_module():
    try:
        import openvdb
        return openvdb
    except ImportError:
        pass
    try:
        import pyopenvdb
        return pyopenvdb
    except ImportError:
        raise RuntimeError("This Blender's Python has no OpenVDB module (openvdb or pyopenvdb), "
                           "so the volume cannot be converted here.")


def nrrd_to_vdb(nrrd_path, vdb_path=None):
    """Writes the NRRD's field as a .vdb. Returns its path and the side of the block."""
    import numpy as np
    vdb = load_vdb_module()

    fields, sizes, body = read_nrrd(nrrd_path)
    _, nx, ny, nz = sizes
    step = voxel_size(fields)

    # In the file the colour's parts run fastest, then x, y and z.
    voxels = np.frombuffer(body, dtype=np.uint8).reshape(nz, ny, nx, 4).transpose(2, 1, 0, 3)

    # Scene (x, y, z) to Blender (X, Y, Z) = (x, -z, y).
    voxels = voxels.transpose(0, 2, 1, 3)[:, ::-1, :, :]

    density = np.ascontiguousarray(voxels[..., 3], dtype=np.float32) / 255.0
    colour = np.ascontiguousarray(voxels[..., :3], dtype=np.float32) / 255.0
    colour *= (density > 0.0)[..., None]   # nothing where there is no field, so the grid stays sparse

    transform = vdb.createLinearTransform(voxelSize=step)

    density_grid = vdb.FloatGrid()
    density_grid.copyFromArray(density)
    density_grid.name = "density"
    density_grid.transform = transform
    density_grid.gridClass = vdb.GridClass.FOG_VOLUME

    colour_grid = vdb.Vec3SGrid()
    colour_grid.copyFromArray(colour)
    colour_grid.name = "color"
    colour_grid.transform = transform
    colour_grid.gridClass = vdb.GridClass.FOG_VOLUME

    if vdb_path is None:
        vdb_path = os.path.splitext(nrrd_path)[0] + ".vdb"
    vdb.write(vdb_path, grids=[density_grid, colour_grid])
    return vdb_path, (nx * step, nz * step, ny * step)


def field_material():
    """A volume material that shows the field: its colours glowing, as solid as it is."""
    import bpy

    material = bpy.data.materials.new("CircleScope field")
    material.use_nodes = True
    nodes, links = material.node_tree.nodes, material.node_tree.links
    nodes.clear()

    info = nodes.new("ShaderNodeVolumeInfo")
    glow = nodes.new("ShaderNodeVectorMath")
    volume = nodes.new("ShaderNodeVolumePrincipled")
    output = nodes.new("ShaderNodeOutputMaterial")
    info.location, glow.location, volume.location, output.location = (-500, 0), (-250, -150), (0, 0), (300, 0)

    # A voxel glows in its colour as strongly as it is solid; the material's
    # own emission takes no account of the density, so that is done here.
    glow.operation = "SCALE"
    links.new(info.outputs["Color"], glow.inputs[0])
    links.new(info.outputs["Density"], glow.inputs["Scale"])

    volume.inputs["Density"].default_value = 1.0
    volume.inputs["Emission Strength"].default_value = 15.0
    links.new(info.outputs["Color"], volume.inputs["Color"])
    links.new(glow.outputs["Vector"], volume.inputs["Emission Color"])
    links.new(volume.outputs["Volume"], output.inputs["Volume"])
    return material


def import_volume(nrrd_path):
    """Converts the NRRD and adds it to the scene, centred on the origin."""
    import bpy

    vdb_path, (side_x, side_y, side_z) = nrrd_to_vdb(nrrd_path)

    name = os.path.splitext(os.path.basename(vdb_path))[0]
    data = bpy.data.volumes.new(name)
    data.filepath = vdb_path
    obj = bpy.data.objects.new(name, data)
    obj.location = (-0.5 * side_x, -0.5 * side_y, -0.5 * side_z)   # the grid starts at its corner
    bpy.context.collection.objects.link(obj)
    data.materials.append(field_material())
    return obj


def menu_entry(self, context):
    self.layout.operator("import_volume.circlescope_nrrd", text="CircleScope volume (.nrrd)")


def register():
    import bpy
    from bpy_extras.io_utils import ImportHelper

    class IMPORT_OT_circlescope_volume(bpy.types.Operator, ImportHelper):
        """Import a volume saved by CircleScope"""
        bl_idname = "import_volume.circlescope_nrrd"
        bl_label = "Import CircleScope volume"
        filename_ext = ".nrrd"
        filter_glob: bpy.props.StringProperty(default="*.nrrd", options={"HIDDEN"})

        def execute(self, context):
            try:
                import_volume(self.filepath)
            except Exception as error:   # shown in Blender's status bar, not a traceback
                self.report({"ERROR"}, str(error))
                return {"CANCELLED"}
            return {"FINISHED"}

    # Run again, the script replaces what it registered the last time.
    old = getattr(bpy.types, "IMPORT_OT_circlescope_volume", None)
    if old is not None:
        bpy.utils.unregister_class(old)
    for entry in [f for f in bpy.types.TOPBAR_MT_file_import._dyn_ui_initialize() if f.__name__ == "menu_entry"]:
        bpy.types.TOPBAR_MT_file_import.remove(entry)

    bpy.utils.register_class(IMPORT_OT_circlescope_volume)
    bpy.types.TOPBAR_MT_file_import.append(menu_entry)


if __name__ == "__main__":
    import bpy

    arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    if arguments:
        for path in arguments:
            import_volume(os.path.abspath(path))
    else:
        register()
        # Run Script in Blender's window: ask for the file straight away.
        if not bpy.app.background:
            bpy.ops.import_volume.circlescope_nrrd("INVOKE_DEFAULT")
