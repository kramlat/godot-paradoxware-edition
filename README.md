# Godot, ParadoxWare Edition

`godot-blood`: a build of the Godot 4.8 editor, with C#, that adds:

- **Four scripting languages:** GDScript, C#, Blood and GDScript++.
- **Blood scripts.** Write node scripts in [Blood](https://blood-lang.org/).
- **A Scintilla code editor**, with Lexilla syntax colouring, in place of Godot's text widget.
- **C# completion and error marking** inside that editor, and error marking for Blood.
- **Claude Code support.** An MCP server inside the editor, and a chat sidebar.
- **Paint**, an image editor for textures and sprites, in its own tab.
- **GDScript++**, in `.gdp` files: GDScript with sized and unsigned numbers, `@private` and
  `@protected`, overloading, operator functions, structs and unions. Your `.gd` files need no
  changes. See [docs/gdscript.md](docs/gdscript.md).

Most features live in three engine modules. Godot's own source gets three patches:
[one](patches/paradoxware-theme.patch) colours the editor to match our splash
screen (it replaces the "Default" colour preset, so the other presets in Editor
Settings still work), and [one](patches/paradoxware-features.patch) holds
GDScript++, the lookup for export templates carried beside the editor and the
longer list of text files. A third, [small one](patches/paradoxware-identity.patch), lets the desktop tell this
editor's windows from official Godot's. Moving to a newer Godot release means changing the tag in `build.sh` and
checking that the patches still apply.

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
checkout. The packages install `godot-blood` beside any Godot you already have.

| Distribution | Build | Package |
|---|---|---|
| Arch and derivatives | `cd packaging/godot-blood && makepkg -si` | installed for you |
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
`godot-blood-<version>-templates-<platform>.tpz`.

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

## Claude

The **Claude** dock on the right asks your own Claude Code about the open
project, using your Claude plan. It can only look unless you tick
**Allow changes**, which lets it edit scenes and files in the project and run
the game.

To use the editor's tools from Claude Code in a terminal instead, open the
project in godot-blood, then run `godot-blood-claude` in the project folder.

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

## Licence

MIT, the same as Godot. See [LICENSE](LICENSE).
