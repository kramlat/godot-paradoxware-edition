# Roadmap

What is planned for the ParadoxWare Edition, roughly in order. None of it has a
date.

## Next

- **Paint**: a built-in image editor for textures and sprites. The first version
  is in the editor now, and it grows as projects need it.
- **UV editor**: unwrap and edit the texture coordinates of meshes, in the manner
  of Blender's.
- **Bone editor**: add bones to a mesh and bind the mesh to them, without leaving
  the editor.
- **Minecraft JSON models**: use block and item models in Minecraft's JSON format
  as meshes.
- **VRM avatars**: open `.vrm` models directly, with their humanoid skeleton,
  expressions and spring bones, without an add-on.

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
