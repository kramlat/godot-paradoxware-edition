# Roadmap

What is planned for the ParadoxWare Edition, roughly in order. None of it has a
date.

## Next

- **Paint**: a built-in image editor for textures and sprites. The first version
  is in the editor now, and it grows as projects need it. It should feel familiar
  to anyone who knows Photoshop or GIMP: their tool names, shortcuts and habits.
  Coming: pen pressure, tilt and the eraser end for drawing tablets such as
  Wacom, Photoshop brushes (`.abr`), more filters, and the rest of GIMP's
  toolbox, added a few tools at a time and written in our own code:
  - Selecting: ellipse, lasso, polygonal lasso, magic wand, by region, by
    colour, intelligent scissors and foreground select. (Rectangle is there.)
  - Transforming: crop, rotate, scale, shear, flip, perspective, the unified,
    handle, 3D, warp and cage transforms, and alignment. (Move is there.)
  - Painting: gradient, patterns for brush and bucket, airbrush, ink, a
    natural-media brush, clone, perspective clone, heal, smudge, blur and
    sharpen, dodge and burn. (Pencil, brush, eraser and fill are there.)
  - Others: paths, text, measure and zoom. (Colour picker is there.)
- **UV editor**: unwrap and edit the texture coordinates of meshes, in the manner
  of Blender's.
- **Bone editor**: add bones to a mesh and bind the mesh to them, without leaving
  the editor. It opens from a Skeleton3D node and works in place in the 3D
  viewport, not in a tab of its own.
- **Spring bones and spring IK in the bone editor**: make your own spring bones
  (chains, their settings and their colliders) and spring IKs on any skeleton,
  not only on models that arrive with them. Not only for characters either: a
  slime with a few spring bones turns all jiggly. (Chains, their settings and
  their colliders are there.)
- **Convert a bone to a spring bone**: one option on a bone turns it, and the
  chain below it, into a spring bone.
- **IK posing for animation**: drag a hand or a foot in the viewport, let inverse
  kinematics turn the bones above it, and key the result into the
  AnimationPlayer, instead of editing each bone's rotation and position by hand.
  The IK target has its own handle: selecting it shows red, green and blue arrows
  for the X, Y and Z axes. Dragging an arrow moves the target along that axis,
  and the bones pose live as it moves.
- **Mesh editing**: model in the editor in the manner of 3ds Max: select and
  move vertices, edges and faces, extrude, bevel, cut and the like.
- **Audio editor**: record and edit sounds in the manner of Audacity: trim, cut,
  fade, mix and effects, saved back into the project. Set loop points on the
  waveform and hear the loop, for music made elsewhere and finished here.
- **Minecraft JSON models**: use block and item models in Minecraft's JSON format
  as meshes.
- **MToon shading in any material**: MToon as a choice in a material's shading
  settings, for any mesh, with no VRM model involved.
- **VRM avatars**: full support for both VRM 0.x and VRM 1.0, so that no add-on
  is needed: the humanoid skeleton, expressions, look-at, spring bones and their
  colliders, the MToon toon shader, VRM 1.0's node constraints and the model's
  licence details. What runs in a game also goes into the export templates.
  Start from V-Sekai's godot-vrm and MToon shader (both MIT), which import both
  versions and export 1.0, and finish what they leave out: full look-at, VRM
  animations (`.vrma`) and faster spring bones.

## Also wanted

- Editor builds for Windows (64-bit) and macOS, built by workflow. The Blood
  module (scripts, MCP server and Claude dock) builds into the editor on Linux
  only so far.
- Export templates for macOS and iOS. The build script covers them, but they are
  not working yet, so the workflow leaves them out.
- Web export: the workflow builds templates with GDScript++, but the .NET editor
  refuses to export to the web until it is patched for projects without C#.
- Blood scripts in games exported to macOS and iOS.
- Blood completion, once its language server offers it.
- In the Scintilla editor: the minimap, GDScript hover documentation and parameter
  hints, and the signal and override icons in the margin.
