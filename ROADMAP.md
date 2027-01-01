# Roadmap

What is planned for the ParadoxWare Edition, roughly in order. None of it has a
date.

## Next

- **UV editor**: unwrap and edit the texture coordinates of meshes, in the manner
  of Blender's.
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
- **Audio editor**: the Audio Stream Importer window grows into an editor in the
  manner of Audacity: record, slice, cut and splice, fade, filters and
  generators, and several tracks alongside each other, as in Pro Tools, mixed
  into a new sound. Set up, test and save loop points on the waveform, for music
  made elsewhere and finished here.
- **Mesh editing**: model in the editor in the manner of 3ds Max: select and
  move vertices, edges and faces, extrude, bevel, cut and the like.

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
