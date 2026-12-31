# Roadmap

What is planned for the ParadoxWare Edition, roughly in order. None of it has a
date.

## Next

- **Paint**: a built-in image editor for textures and sprites. The first version
  is in the editor now, and it grows as projects need it. It should feel familiar
  to anyone who knows Photoshop or GIMP: their tool names, shortcuts and habits.
  Coming: pen pressure, tilt and the eraser end for drawing tablets such as
  Wacom, icons on the toolbar, Photoshop brushes (`.abr`), lasso, polygonal
  lasso and magic wand, selecting by region and by colour, gradients, patterns
  and bucket fill with either, smudge, burn, dodge and blur brushes, and more
  filters.
- **UV editor**: unwrap and edit the texture coordinates of meshes, in the manner
  of Blender's.
- **Bone editor**: add bones to a mesh and bind the mesh to them, without leaving
  the editor. It opens from a Skeleton3D node and works in place in the 3D
  viewport, not in a tab of its own.
- **Spring bones and spring IK in the bone editor**: make your own spring bones
  (chains, their settings and their colliders) and spring IKs on any skeleton,
  not only on models that arrive with them. Not only for characters either: a
  slime with a few spring bones turns all jiggly.
- **Convert a bone to a spring bone**: one option on a bone turns it, and the
  chain below it, into a spring bone.
- **Stretchy spring bones**: a setting that lets a spring bone lengthen and
  shorten as it swings, so that soft things squash and stretch.
- **IK posing for animation**: drag a hand or a foot in the viewport, let inverse
  kinematics turn the bones above it, and key the result into the
  AnimationPlayer, instead of editing each bone's rotation and position by hand.
  The IK target has its own handle: selecting it shows red, green and blue arrows
  for the X, Y and Z axes. Dragging an arrow moves the target along that axis,
  and the bones pose live as it moves.
- **Generate IK handles from a skeleton**: one step adds targets for the hands
  and feet, and elbow and knee directions, to a humanoid skeleton. VRM imports
  name their bones in a standard way, so for them it needs no setting up.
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
