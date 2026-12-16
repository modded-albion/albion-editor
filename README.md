# Albion Editor

A map editor for Masters of Albion (22cans). It reads the start map from the game data, shows it in 3D, lets you
edit it, and writes the result as a mod. It never changes the files of the game.

The editor is written in C++20 with SDL3, bgfx, EnTT and Dear ImGui.

You need a legal copy of Masters of Albion. This repository holds no game data.

## Features

- A 3D view of the land, the sea, the sky and the prefab models of the map, with lighting and shadows.
- Objects: place, move, turn and delete map objects, with undo and redo.
- Land: change the heights of the land with a brush.
- Districts, regions and paths (roads): edit the shapes and the data.
- Quests, hand powers, flow scripts and table statements: edit the data of the map.
- Custom content: make new throwables, weapons and spells from glTF models.
- Export: a changed copy of the game data, a map override, or a mod zip for the mod loader.

`moa_modeltool` is a command-line tool that reads the models of the game and writes glTF or GLB, and reads glTF or
GLB and writes the format of the game.

## Build (Windows)

You need:

- Visual Studio 2022 or newer with the C++ desktop tools (MSVC, CMake and Ninja are part of it).
- Git.

```bat
git clone --recurse-submodules https://github.com/modded-albion/albion-editor.git
cd albion-editor
tools\build.bat x64-release
```

`tools\build.bat <preset> [configure|build|test|all]` finds Visual Studio, then configures, builds and tests the
preset. In a Developer Command Prompt you can also use the presets directly:

```bat
cmake --preset x64-release
cmake --build --preset x64-release
ctest --preset x64-release
```

The presets are `x64-release` (RelWithDebInfo) and `x64-debug`. vcpkg (a submodule in `vcpkg/`) builds the
dependencies during the first configure. This takes some time.

Optional caches:

- vcpkg reads the environment variables `VCPKG_DEFAULT_BINARY_CACHE` and `VCPKG_DOWNLOADS`.
- Set the CMake option `MOA_USE_SCCACHE=ON` to use sccache. It reads `SCCACHE_DIR` and `SCCACHE_SERVER_PORT`.

Put local settings in a `CMakeUserPresets.json` (git ignores it).

## Build and test on Linux

The result is the same Windows program, with the static C runtime. The compiler is clang-cl, and Wine runs the tests.
The README of `common` lists the tools that the build needs.

```
tools/preset.sh linux-release all
```

The shaderc of Linux has no HLSL compiler. For the Direct3D shaders, the vcpkg feature `windows-shaderc` builds the
Windows shaderc, and Wine runs it with `d3dcompiler_47.dll` of the Windows SDK in `MOA_WINSYSROOT`.

## Run

```bat
build\x64-release\apps\moa_editor\moa_editor.exe --game-folder "C:\Program Files (x86)\Steam\steamapps\common\Masters of Albion"
```

| Option | What it does |
|---|---|
| `-g, --game-folder <folder>` | The folder that holds `moa.exe`. Required. |
| `-r, --renderer <name>` | `vulkan` (the default), `d3d12`, `d3d11`, `gles` or `auto`. If the renderer does not start, bgfx picks one. |
| `--no-vsync` | Do not wait for the screen. |
| `-h, --help` | Show the help. |

The editor writes its exports in `exports/` in the working folder. It never writes into a folder of the game.

## Tests

`ctest --preset x64-release` runs the unit tests. The tests need no game data. Some tests also read real game data
when you set these environment variables; without them, these tests skip:

- `MOA_TEST_GAME_FOLDER`: the folder that holds `moa.exe`.
- `MOA_TEST_EXTRACTED`: a folder of TextAssets extracted from the game (for example `seedmoa.bytes`).
- `MOA_TEST_CUSTOM_OBJECTS`: a folder of the extracted tables of the custom objects.

## Browser build

The `wasm-release` preset builds the editor for WebGL 2 with Emscripten (set `EMSDK`). It is not tested at the
moment.
