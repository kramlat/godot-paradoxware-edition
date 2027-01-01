# Godot, ParadoxWare Edition

`godot-paradoxware`: a build of the Godot 4.9-dev editor, with C#, that adds:

- **Four scripting languages:** GDScript, C#, Blood and GDScript++.
- **Blood scripts.** Write node scripts in [Blood](https://blood-lang.org/).
- **A Scintilla code editor**, with Lexilla syntax colouring, in place of Godot's text widget.
- **C# completion and error marking** inside that editor, and error marking for Blood.
  The editor has a minimap, signal and override icons in its margin, and hover
  documentation and parameter hints for GDScript.
- **Claude Code support.** An MCP server inside the editor, and a chat sidebar.
- **Paint**, an image editor for textures and sprites, in its own tab.
- **VRM models** (0.x and 1.0) import without an add-on, with the **MToon** toon
  shader, which you can also put on any mesh.
- **VRM 1.0 export** and `.vrma` animations, with full look-at.
- **Minecraft JSON models:** right-click a block or item model and make a mesh of
  it, or load one from a script with `MinecraftModel.load_mesh()`.
- **Bone editing in the 3D view:** click a bone and drag it, add, rename and
  delete bones, set up IK and spring bones, and shape what they collide with.
- **Weight painting:** bind a mesh to a skeleton and brush on how strongly each bone holds it.
- **UV editor:** unwrap a mesh and arrange its texture coordinates, with a checker preview.
- **GDScript++**, in `.gdp` files: GDScript with sized and unsigned numbers, `@private` and
  `@protected`, overloading, operator functions, structs and unions. Your `.gd` files need no
  changes. See [docs/gdscript.md](docs/gdscript.md).

Most features live in seven engine modules. Godot's own source gets six patches:

| Patch | What it does |
|---|---|
| [theme](patches/paradoxware-theme.patch) | Colours the editor to match our splash screen. It replaces the "Default" colour preset, so the other presets in Editor Settings still work. |
| [features](patches/paradoxware-features.patch) | GDScript++, the lookup for export templates carried beside the editor, and the longer list of text files. |
| [identity](patches/paradoxware-identity.patch) | Lets the desktop tell this editor's windows from official Godot's. |
| [skeleton](patches/paradoxware-skeleton.patch) | Bone editing, IK, spring bones and their colliders in the 3D view. |
| [mtoon menu](patches/paradoxware-mtoon-menu.patch) | Adds "MToon Material" to the material menu. |
| [tooltips](patches/paradoxware-tooltips.patch) | Lets hover documentation show while a game controller is held or drifting. |

Moving to a newer Godot release means changing the tag in
`tools/prepare-engine.sh` and checking that the patches still apply.

Not affiliated with or endorsed by the Godot Foundation.

## Status

Early. It runs on Linux (x86_64) and has been built and tested on a Steam Deck.

## Requirements

- To build: `git`, `python` with its `zstandard` module, `scons`, a C++20 compiler and the usual Godot
  [build dependencies](https://docs.godotengine.org/en/stable/engine_details/development/compiling/compiling_for_linuxbsd.html).
- For C#: the .NET SDK. The build downloads [csharp-ls](https://github.com/razzmatazz/csharp-language-server)
  0.28.0 from NuGet to provide completion and errors.
- For Blood scripts: the [Blood toolchain](https://blood-lang.org/) in `~/.blood`
  (or point `BLOOD_BIN` at the compiler), and `clang`. Developed against Blood
  0.0.27. Blood is pre-alpha and can break between releases.
- For the sidebar and MCP: [Claude Code](https://claude.com/claude-code), signed in.

## Build

There are recipes for three package formats and an AppImage. Each builds from your
checkout. The packages install beside any Godot you already have, under a name that
follows the git tag, so three editions can sit side by side:

| Built from | Package and command |
|---|---|
| A release tag, such as `v4.8` | `godot-paradoxware` |
| A developer release tag, ending in `-dev`: an unstable preview of the newest additions | `godot-paradoxware-dev` |
| Anything else, meaning new blood: fast-moving nightly snapshots and fresh `git pull`s, with no promises | `godot-blood` |

| Distribution | Build | Package |
|---|---|---|
| Arch and derivatives | `cd packaging/godot-paradoxware && makepkg -si` | installed for you |
| Fedora and other RPM systems | `packaging/rpm/build-rpm.sh` | `packaging/rpm/out/` |
| Debian and Ubuntu | `packaging/deb/build-deb.sh` | `packaging/deb/out/` |
| Any distribution | `packaging/appimage/build-appimage.sh` | `packaging/appimage/out/` |

The build requirements are listed in each recipe. The C# language server needs
.NET 10; Debian takes that from
[Microsoft's repository](https://learn.microsoft.com/dotnet/core/install/linux-debian).

The AppImage is one file: make it executable and run it. The released one is built
on Ubuntu 24.04, so it needs glibc 2.39 or newer. It is the editor only: export
templates are [separate downloads](#export-templates). It does not carry the .NET
SDK, clang or the Blood toolchain; install the ones your project uses. To connect Claude Code in a
terminal, run it with `--claude-setup` in the project folder.

To build without packaging, run `./build.sh`. The editor ends up in `engine/bin/`.
The script clones Godot into `engine/` on first use.

### Releases

The [Packages workflow](.github/workflows/packages.yml) builds the Ubuntu,
Debian and Fedora packages, the AppImage and the export templates. Push a version
tag such as `v4.8.0-4` and it puts them on a release; run it by hand from the
Actions tab to get them as workflow artifacts instead.

## Export templates

Exporting a game needs templates. Godot's own run neither GDScript++ nor Blood, so
releases have ours as separate downloads, one for each platform:
`godot-paradoxware-<version>-templates-<platform>.tpz`.

| Download | Architectures | GDScript++ | Blood |
|---|---|---|---|
| Linux | x86_64, x86_32, arm64, arm32 | yes | x86_64, arm64 |
| Windows | x86_64, x86_32, arm64 | yes | x86_64, arm64 |
| Android | arm32, arm64, x86_32, x86_64 | yes | arm64 |

Install the ones you need with **Editor → Manage Export Templates → Install from
File**. They use the same folder as Godot 4.8's official .NET templates and
replace the files they share with them. As with official .NET Godot, there is no
web export yet.
There is no macOS or iOS download yet.

Blood scripts are compiled when you export, and the library is put next to the
game, so players need no toolchain. Your machine does need the linker and
libraries for the system you are exporting to: nothing extra for your own, and
for Windows the Microsoft C++ libraries, which the Blood compiler requires even
on Linux. A script that does not compile for the target is reported by the export.

Each group has a workflow of its own that can also be run by hand:
[Linux](.github/workflows/templates-linux.yml),
[Windows](.github/workflows/templates-windows.yml),
[Android](.github/workflows/templates-android.yml),
[Apple](.github/workflows/templates-apple.yml) and
[web](.github/workflows/templates-web.yml). Releases include the first three.
`packaging/templates/build-templates.sh` builds one platform on your own machine.

### macOS and iOS: help wanted

If you develop on a Mac, you are welcome to build these templates and share them.
You need what Godot itself needs to build for
[macOS](https://docs.godotengine.org/en/stable/engine_details/development/compiling/compiling_for_macos.html)
or
[iOS](https://docs.godotengine.org/en/stable/engine_details/development/compiling/compiling_for_ios.html).
These steps have not yet produced a finished build, so fixes are welcome too.

```sh
# macOS
packaging/templates/build-templates.sh macos arm64
packaging/templates/build-templates.sh macos x86_64
packaging/templates/build-templates.sh macos universal
# iOS
packaging/templates/build-templates.sh ios arm64
# Pack what was built into .tpz files in packaging/templates/out/packs/
packaging/templates/pack-templates.sh 4.8.0 packaging/templates/out packaging/templates/out/packs
```

Attach the `.tpz` files to a release on your fork, then open an issue here with
the link, the commit you built from and the SHA-256 of each file. Accepted files
are marked as community builds. Exported games cannot run Blood scripts on macOS
or iOS yet.

## Blood scripts

```blood
namespace game.spinner

@derive(Copy)
pub struct State { frames: u64 }

pub fn init() -> State { State { frames: 0 } }

pub fn process(node: godot.Node, mut state: State, delta: f64) needs { godot.Engine } {
    state.frames = state.frames + 1
    let p = node.position()
    node.set_position(godot.Vector3 { x: p.x + 1.0, y: p.y, z: p.z })
}
```

- Callbacks are `init`, `ready`, `process`, `physics_process` and `on_<signal>`.
  The API is in [modules/blood/sdk/godot.blood](modules/blood/sdk/godot.blood).
- Scripts are compiled when the game starts from the editor, and when it is
  exported. They run only in the running game.
- A script that traps reports the file and line, and the game keeps running.

## Code editor

The script editor uses Scintilla for every file it opens: scripts, and also
Markdown, JSON, YAML, TOML, XML, config files, shell, Python, Perl, Lua, SQL, C
and C++ sources and patches, each with colouring. Those files show in the
FileSystem dock. Saving, find and replace, breakpoints, the debugger, error
marking, completion and dragging nodes or files into a script work as before.
Shaders still open in Godot's shader editor. To go back to Godot's own editor, turn off
**Editor Settings → Text Editor → Scintilla → Enabled** and reopen the file.

Not in the Scintilla editor yet:

- the minimap
- hover documentation for GDScript, and debugger values on hover
- parameter hints for GDScript
- the signal connection and override icons in the margin
- on-screen preview of input method (IME) composition

## C# and Blood in the editor

A language server runs behind the editor for each of the two.

| | C# | Blood |
|---|---|---|
| Errors and warnings as you type | yes | yes |
| Hover text | yes | yes |
| Completion | yes (Ctrl+Space, or just type) | no, the Blood server has none yet |
| Parameter hints | yes | no |

C# needs a project file, which Godot creates with your first C# script. Build the
project once so its packages are restored. The first errors take a few seconds
while the server loads the project. Turn the servers off with
**Editor Settings → Text Editor → Scintilla → Language Servers**. Their logs are
`.godot/lsp_csharp.log` and `.godot/blood/lsp.log`.

## Paint

The **Paint** tab draws textures and sprites without leaving the editor. Open a
picture from the FileSystem dock (right-click, **Edit in Paint**), drag it onto
the canvas, or use **File**. Saving updates the project, which imports the
picture again.

- Pencil, brush, eraser, fill, colour picker, line, rectangle, ellipse, select
  and move. The left button paints with the foreground colour, the right with the
  background.
- Layers with opacity and blend modes, undo and redo.
- For game art: a pixel grid, mirrored drawing, a seamless mode for tiling
  textures, and sprite-sheet cells with an animation preview.
- Scaling, canvas size, crop, flip and rotate; invert, greyscale, brightness and
  contrast, hue and saturation, blur and outline.

It saves PNG, JPG, WebP and OpenRaster (`.ora`), which GIMP and Krita also open.
PNG, JPG and WebP cannot hold layers, so a layered picture saved as one of those
keeps its layers in an `.ora` file beside it.

### Texture resources

Image, ImageTexture and PortableCompressedTexture2D resources (`.tres`, `.res`)
open in Paint and are saved in place, so scenes that use them update. Opening
such a resource, or an imported PNG, JPG or WebP, brings up Paint. A texture
unfolded among a node's properties stays in the inspector. Saving keeps the
pixel format and mipmaps when nothing would be lost; a GPU-compressed
ImageTexture or Image is saved uncompressed. Layers go in a file named after the
resource, such as `art.tres.ora`.

### Noise textures

A NoiseTexture2D has two buttons at the top of the inspector. **To Picture**
opens its pixels in Paint as a new picture. **To Shader** writes a `.gdshader`
that works out the same noise on the GPU, and a material that uses it, with the
seed, frequency and other numbers as uniforms. It is a 2D (`canvas_item`)
shader and needs a FastNoiseLite. It matches the texture to within a shade,
except for progressive domain warp with many octaves and a high lacunarity (the
defaults of that mode), where the GPU's rounding shows.

### Vector pictures

SVG files and DPITexture resources open in a vector editor in the same tab:
select, move and resize shapes, drag their points, draw rectangles, ellipses,
lines and Bézier paths, set fill and outline, reorder, rotate and flip, with
undo. Only the tags you edit are rewritten; the rest of the file is kept as it
was. Text can be moved but not typed or edited, and gradients and style sheets
are kept but have no controls.

## VRM models and MToon

Put a `.vrm` file in a project and it imports as a scene. VRM 0.x and 1.0 both
work, and no add-on is needed. You get:

- The humanoid bones renamed to Godot's humanoid profile, so animations can be
  shared between characters.
- MToon materials, and expressions and look directions as animations.
- Spring bones (hair, skirts) that move in the running game, with their
  colliders.
- VRM 1.0 node constraints (roll, aim and rotation).
- The head hidden from the first-person camera. The import options choose how.

If a project has the [godot-vrm](https://github.com/V-Sekai/godot-vrm) add-on
enabled, the add-on keeps doing the import. Note that its 2.0.1 release imports a
`.vrm` as a plain glTF model in Godot 4.8, so disabling it and reimporting is
the way to get the VRM features.

A project that uses these imports, or our spring bones, needs our editor and
[our export templates](#export-templates).

**MToon** also works without a VRM model. In any material slot that takes both
StandardMaterial3D and ShaderMaterial, choose **MToon Material** to make a new
one, or **Convert to MToon Material** to keep a material's colour, textures and
tiling.

## Editing bones

Select a Skeleton3D and work in the 3D view.

- **Click a bone** (the joint or along its length) to select it. The inspector
  shows its name, pose, rest and, for a spring bone, its spring settings.
- **Drag the move, rotate or scale handles.** They change the bone itself and the
  mesh stays where it is. With **Pose** on, or an animation open, they pose the
  bone instead, and with an animation open they also write keys.
- **IK** in the toolbar makes a dragged bone pull the bones above it along. The
  number beside it says how many.
- **Right-click a bone** in the inspector's list to add a child bone, delete it,
  **Convert to Spring Bone**, or **Add IK to This Bone**, which adds a two-bone
  IK with a target and a pole you can drag and animate.
  **Add IK to Hands and Feet** does that for all four limbs at once, finding the
  bones by name (LeftHand, RightFoot and the like, as VRM models have them).
  Elbows and knees get a pole each, and nothing moves until you drag a target.
- **Click a keyframe** of a bone or an IK target in the animation editor to jump
  to its time with that bone or target selected, ready to pose again. Hold
  **Alt** as you click to edit the key's own time and easing instead.

Spring bones are not only for hair: a few of them make a slime jiggle. Raise a
spring bone's **Stretch** to let it lengthen and shorten as it swings, so that
soft things squash and stretch; at 0 it keeps its length.

**Colliders** are the shapes spring bones cannot pass through, such as a head
under hair or legs under a skirt. A selected skeleton shows them as outlines.

- **Add one** by right-clicking a bone and choosing **Add Spring Collider**: a
  sphere, a capsule or a plane, sized to the bone. Every spring bone collides
  with it until you say otherwise.
- **Click its outline** to select it. Drag the arrows to move it, rotate to turn
  a capsule or a plane, and scale, or drag the dot on its surface, to change the
  radius. Each end of a capsule moves on its own. A bone under the pointer is
  picked before an outline, so zoom in where the two crowd each other.
- **The inspector** has its shape and numbers, **Keep Inside** to hold bones
  within it, a box for each spring bone that should collide with it, and
  **Delete Collider**.
- **Show Spring Colliders** in the Skeleton3D menu hides them.

Adding, renaming and deleting bones needs a skeleton that belongs to the scene
you are editing. An imported model's skeleton is rebuilt from the model file, so
right-click the model in the Scene dock and choose **Make Local** first. Renaming a bone
updates skins, spring bones and constraints, but not animation tracks.

## Weight painting

Select a MeshInstance3D and press **Weight Paint** in the 3D view's toolbar.

- **Bind with Automatic Weights** makes the mesh follow the skeleton: each vertex
  goes to the bones nearest it, blended at the joints. The mesh node moves to the
  skeleton's origin and nothing is seen to move. A bone with "root" in its name
  and no parent is left out.
- **The colours** show one bone's hold, from blue (none) to red (all). Pick the
  bone in the list, or Alt+click the mesh.
- **Drag to paint.** Ctrl takes weight away, Shift smooths, and [ and ] size the
  brush. **Set to Weight** paints an exact value, and **Mirror left and right**
  paints both sides at once.
- **It follows the pose**, so you can bend a limb with the bone editor and fix
  what folds badly while it is bent.

Each stroke is one undo step. Blend shapes and materials are kept. The painted
mesh is stored in the scene, so make an imported model local first.

## UV editor

Select a MeshInstance3D and press **UV Editor** in the 3D view's toolbar. The
layout opens in a dock at the bottom, over the surface's texture.

- **Unwrap:** *Smart Unwrap* cuts by angle and needs nothing from you.
  *Unwrap Along Seams* lays each piece between your seams flat, keeping its
  angles. There are also projections from the view, along an axis, and as a box,
  cylinder or sphere. Each works on the selected faces, or all of them.
- **Seams:** set **3D Click** to *Marks Seams* and click edges on the model.
- **Arrange:** pick points, edges, faces or islands, and drag them. As in
  Blender, G moves, R turns and S sizes, with X or Y to hold one axis. A selects
  all, L everything linked and F frames the square. The middle button pans and
  the wheel zooms.
- **Checker on Model** shows where a texture would stretch, and **Save Layout**
  writes the lines to a PNG to paint over, for instance in Paint.

Each change is one undo step. The edited mesh is stored in the scene, so make an
imported model local first.

## Claude

The **Claude** dock on the right asks your own Claude Code about the open
project, using your Claude plan. It can only look unless you tick
**Allow changes**, which lets it edit scenes and files in the project and run
the game.

To use the editor's tools from Claude Code in a terminal instead, open the
project in the editor, then run its `-claude` command (such as
`godot-paradoxware-claude`) in the project folder.

The MCP server listens on `127.0.0.1` only and needs a per-project token, kept
in `.godot/blood/`. Set `BLOOD_MCP=0` to turn it off.

## Known limits

- Games exported with Godot's official templates run neither Blood nor GDScript++
  (`.gdp`) scripts. Use [ours](#export-templates).
- Exported games cannot run Blood scripts on 32-bit systems, for which the Blood
  compiler has no target.
- The export templates for systems other than Linux x86_64 are built by the
  workflow and have not been run on real devices.

## Tests

`tools/test-gdscript.sh` runs the GDScript++ and compatibility tests against the
editor in `engine/bin/`.

## Third-party code

- [Godot Engine](https://godotengine.org), MIT licence.
- The splash screen includes the Godot logo by Andrea Calabró,
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), combined here with
  our own artwork.
- [csharp-ls](https://github.com/razzmatazz/csharp-language-server), MIT licence.
- [Scintilla 5.7.0 and Lexilla 5.6.0](https://www.scintilla.org), by Neil
  Hodgson. Their licence files are in
  [modules/scintilla/thirdparty](modules/scintilla/thirdparty).
- [FastNoiseLite](https://github.com/Auburn/FastNoiseLite) 1.1.0, MIT licence,
  by Jordan Peck: its GLSL version, adapted for the noise-to-shader conversion.
- [godot-vrm](https://github.com/V-Sekai/godot-vrm), MIT licence, by the V-Sekai
  contributors and the VRM Consortium: the VRM importer is a C++ rewrite that
  follows it. See [modules/vrm/LICENSE.godot-vrm](modules/vrm/LICENSE.godot-vrm).
- [Godot MToon Shader](https://github.com/V-Sekai/Godot-MToon-Shader), MIT
  licence, by the V-Sekai contributors and Masataka SUMI. See
  [modules/vrm/mtoon/LICENSE](modules/vrm/mtoon/LICENSE).

## Licence

MIT, the same as Godot. See [LICENSE](LICENSE).
