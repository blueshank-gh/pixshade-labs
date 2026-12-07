# 10 Multi Object

Three spheres, three Shader graphs, and a fog post pass.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\10_multi_object
```

Three spheres appear at different depths, each with its own material, and the background fades into fog.

## Try

- Change the Shader graph, surface, or transform on any `scene.object` node in `graphs/scene.json`.
- Change the fog color, near, far, density, max density, mode, or radial values in `graphs/fogpost.json`.
- Add another `scene.object` and wire it into `scene.group`.
- Swap `fogpost` for another post shader on the `post.stage` node.

Each `scene.object` owns its Shader graph, surface, and transform.\
The transform feeds that object's `cModel`, `cModelViewProj`, and `cViewModel`.\
`scene.group` collects the objects, and `scene.output` runs the `Post` chain.

## Fog registers

`fogpost_ps30` uses Source-style fog controls:

| Register | Meaning |
| --- | --- |
| `c0` | fog color |
| `c1` | `(near, far, density, max density)` |
| `c2` | `(mode, radial strength)`, mode `0` linear, `1` exp, `2` exp2 |

Edit the Color and Float nodes in `fogpost` for defaults.\
A register edited in the Material tab becomes an override and wins over the graph until it is reset.


