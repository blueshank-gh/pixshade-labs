# 06 Scene Graph

Builds a sphere in the scene graph, transforms it, and repeats it.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\06_scene_graph
```

Three identical spheres appear in a row along X.

## Try

- Change `count` or `offset` on the array node in `graphs/scene.json`.
- Scale or rotate the transform node.
- Replace the array with a merge and feed it two spheres.

The scene chain is `scene.sphere -> scene.transform -> scene.array -> scene.output`.
