# 08 OBJ Mesh

Loads a checked-in OBJ file through the scene graph.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\08_obj_mesh
```

A lit cube with a UV grid appears.

## Try

- Change `scale` on the `scene.mesh` node in `graphs/scene.json`.
- Point `path` at another OBJ under `assets/`.
- Add a `scene.transform` between the mesh and output to rotate the cube.

The mesh and material graphs are in `graphs/`.
