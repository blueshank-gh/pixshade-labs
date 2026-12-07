<div align="center">
  <picture>
  <img width="669" height="131" src="./logos/full.png">
  </picture>
</div>

PixShade Labs (PSL) is a Windows Direct3D 9 / Shader Model 3 shader preview, binding, and material tool.\
It compiles hand-written HLSL, binds registers, textures, and render state, builds meshes, and renders a live preview.

> PSL is a standalone tool.\
> It does not depend on a game, shader pack, or content pipeline.

## Requirements

- Windows 10 or 11 x64.
- Microsoft Visual C++ 2015-2022 Redistributable (x64) for the packaged build.
- Direct3D 9 and D3DCompiler 47.
- A Shader Model 3 capable Direct3D 9 device for preview and capture.

The release package does not bundle the Visual C++ runtime.

## Quick start

Download the release package, run `psl.exe`, and open an example from `examples\`.\
The start screen opens an existing project or creates a new one.

From a source checkout, open an example with:

```powershell
.\build\bin\Release\psl.exe examples\01_hello_sphere
```

## Build from source

Prerequisites:

- Visual Studio 2022 with the Desktop development with C++ workload.
- CMake 3.25 or newer on `PATH`.

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

The executable is written to `build\bin\Release\psl.exe`.

## Examples

Each example is included in the release package under `examples\` and is self-contained.\
Open the folder from the start screen or pass it on the command line.

| Folder | Focus |
| --- | --- |
| `01_hello_sphere` | Smallest complete material |
| `02_registers` | Vertex and pixel registers |
| `03_textures` | Samplers and UVs |
| `04_time_and_lua` | Register animations and Lua |
| `05_render_states` | Blend, cull, depth, and wireframe |
| `06_scene_graph` | Scene nodes, meshes, and materials |
| `07_includes_and_profiles` | Includes, macros, and shader profiles |
| `08_obj_mesh` | OBJ mesh loading |
| `09_multipass` | Layered passes with scoped bindings |
| `10_multi_object` | Multiple objects, per-object materials, and a post pass |
| `11_raymarch_basics` | Orbit-camera raymarch, step budgets, and cost heatmaps |
| `12_volumetric_clouds` | Volumetric clouds, 3D noise, and light marching |

## Command line

```powershell
psl.exe <project>                    # open a project
psl.exe <project> --verify           # validate shaders, graphs, and scenarios
psl.exe <project> --list             # list reflected shader data
psl.exe <project> --capture=out.png  # render a capture
psl.exe <project> --export out --export-format vcs  # export compiled shaders
```

`--verify`, `--list`, and `--export` do not create a GPU device.\
`--capture` needs a working Direct3D 9 device.\
`--export-format` accepts `cso` (raw D3D9 bytecode), `vcs` (Valve shader container), or `asm` (disassembly).

## Special Thanks & History

Special thanks to Buildstruct, the main driving force behind PSL's use cases.\
PSL was originally created to help build shaders for Stellarium.\
Stellarium is focused on astronomy, and PSL was used for features such as clouds, covers, and auroras.\
Using the game to test shaders was a hassle, so PSL was created to make that loop faster.