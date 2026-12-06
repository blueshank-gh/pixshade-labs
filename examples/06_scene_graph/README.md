# 06 Scene Graph

Builds a sphere in the scene graph, transforms it, and repeats it.

The scene also owns its sun and ambient light.\
Those nodes feed the Sun and Ambient inputs on Scene Output.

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

The mesh chain is `scene.sphere -> scene.transform -> scene.array -> scene.output`.\
The Sun Light and Ambient Light nodes connect directly to Scene Output.
