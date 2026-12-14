<div align="center">
  <picture>
  <img width="669" src="./logos/full.png">
  </picture>
</div>

<p align="center">
  <img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&amp;logoColor=white">
  <img alt="HLSL Shader Model 1.1 to 5.1" src="https://img.shields.io/badge/HLSL-SM%201.1%20--%205.1-5C2D91">
  <img alt="Direct3D 9, 11, and 12" src="https://img.shields.io/badge/Direct3D-9%20%7C%2011%20%7C%2012-0078D4">
  <img alt="Windows 10 and 11 x64" src="https://img.shields.io/badge/Windows-10%20%7C%2011%20x64-0078D4?logo=windows&amp;logoColor=white">
  <img alt="CMake 3.25+" src="https://img.shields.io/badge/CMake-3.25%2B-064F8C?logo=cmake&amp;logoColor=white">
  <img alt="License: Apache-2.0" src="https://img.shields.io/badge/license-Apache--2.0-blue">
  <img alt="Latest release" src="https://img.shields.io/github/v/release/blueshank-gh/pixshade-labs">
</p>

---

PixShade Labs (PSL) is a Windows Direct3Dx / Shader Model X shader preview, binding, and material tool.\
It compiles hand-written HLSL, binds registers, textures, and render state, builds meshes, and renders a live preview.

> PSL is a standalone tool.\
> It does not depend on a game, shader pack, or content pipeline.

## Requirements

- Windows 10 or 11 x64.
- Microsoft Visual C++ 2015-2022 Redistributable (x64) for the packaged build.
- Direct3D 9, Direct3D 11, Direct3D 12, and D3DCompiler 47.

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
| `09_multi_pass` | Layered passes with scoped bindings |
| `10_multi_object` | Multiple objects, per-object materials, and a post pass |
| `11_multi_object_d3d11` | DirectX 11 multi-object scene and post pass |
| `12_multi_object_d3d12` | DirectX 12 multi-object scene and post pass |
| `13_raymarch_basics` | Orbit-camera raymarch, step budgets, and cost heatmaps |
| `14_volumetric_clouds` | Volumetric clouds, 3D noise, and light marching |

## Command line

```powershell
psl.exe <project>                    # open a project
psl.exe <project> --verify           # validate shaders, graphs, and scenarios
psl.exe <project> --list             # list reflected shader data
psl.exe <project> --capture=out.png  # render a capture
psl.exe <project> --capture=out.png --width 1920 --height 1080
psl.exe <project> --capture=out.png --eye 0,128,256 --yaw -45 --pitch -20 --time 2
psl.exe <project> --export out --export-format vcs  # export compiled shaders
```

`--verify`, `--list`, and `--export` do not create a GPU device.\
`--capture` needs a working Direct3D 9, Direct3D 11, or Direct3D 12 device, depending on the project target.\
`--export-format` accepts `cso` (raw D3D9 bytecode), `vcs` (Valve shader container), or `asm` (disassembly).

## Engine registers in graphs

Garry's Mod `screenspace_general` registers:

| Register | Value |
| --- | --- |
| `c0`-`c3` | `$c0`-`$c3` material parameters |
| `c4` | base texture texel size |
| `c5`-`c7` | texture1-3 texel sizes |
| `c10` | world-space eye position |
| `c11`-`c18` | view-projection, then inverse view-projection |
| `c28`-`c31` | flashlight, fog, HDR, and screen scale |
| `s0`-`s3` | base texture and texture1-3 |
| `s15` | gamma table on `ps_2_b`/`ps_3_0` |

Source vertex shaders use:

| Register | Value |
| --- | --- |
| `c2` | eye position |
| `c4` | model-view-projection |
| `c8` | view-projection |
| `c16` | fog |

## Special Thanks & History

Special thanks to Buildstruct, the main driving force behind PSL's use cases.\
PSL was originally created to help build shaders for Stellarium.\
Stellarium is focused on astronomy, and PSL was used for features such as clouds, covers, and auroras.\
Using the game to test shaders was a hassle, so PSL was created to make that loop faster.