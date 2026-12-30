# Godot, ParadoxWare Edition

`godot-blood`: a build of the Godot 4.8 editor, with C#, that adds:

- **Blood scripts.** Write node scripts in [Blood](https://blood-lang.org/) alongside GDScript and C#.
- **A Scintilla code editor**, with Lexilla syntax colouring, in place of Godot's text widget.
- **C# completion and error marking** inside that editor, and error marking for Blood.
- **Claude Code support.** An MCP server inside the editor, and a chat sidebar.

The features live in two engine modules. The only edit to Godot's own source is
[a small patch](patches/paradoxware-theme.patch) that colours the editor to match
our splash screen: it replaces the "Default" colour preset, so the other presets
in Editor Settings still work. Moving to a newer Godot release means changing one
tag in `build.sh` and checking that the patch still applies.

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

There are recipes for three package formats. Each builds from your checkout and
installs `godot-blood` beside any Godot you already have.

| Distribution | Build | Package |
|---|---|---|
| Arch and derivatives | `cd packaging/godot-blood && makepkg -si` | installed for you |
| Fedora and other RPM systems | `packaging/rpm/build-rpm.sh` | `packaging/rpm/out/` |
| Debian and Ubuntu | `packaging/deb/build-deb.sh` | `packaging/deb/out/` |

The build requirements are listed in each recipe. The C# language server needs
.NET 10; Debian takes that from
[Microsoft's repository](https://learn.microsoft.com/dotnet/core/install/linux-debian).

To build without packaging, run `./build.sh`. The editor ends up in `engine/bin/`.
The script clones Godot into `engine/` on first use.

### Releases

The [Packages workflow](.github/workflows/packages.yml) builds the Ubuntu,
Debian and Fedora packages. Push a version tag such as `v4.8.0-3` and it puts
them on a release; run it by hand from the Actions tab to get them as workflow
artifacts instead.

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
- Scripts are compiled when the game starts, and run only in the running game.
- A script that traps reports the file and line, and the game keeps running.

## Code editor

Scripts and text files open in Scintilla. Saving, find and replace, breakpoints,
the debugger, error marking, completion and dragging nodes or files into a
script work as before. To go back to Godot's own editor, turn off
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

- Exported games cannot run Blood scripts yet. That needs export templates
  built with the module.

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
