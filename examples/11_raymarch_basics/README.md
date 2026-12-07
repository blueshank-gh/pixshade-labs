# 11 Raymarch Basics

Sphere-traces a sphere and a ground plane inside a sky-shell box.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\11_raymarch_basics
```

A sphere floats over a checker floor.\
Orbit the preview camera to move around the scene.

## Try

- Change the `c0` values in `graphs/raymarch.json` (max steps, step scale, debug heatmap, shadows).
- Set `c0.z` to `1` to paint the step cost, with red marking the expensive rays.
- Lower max steps to `8` to watch the horizon and floor run out of budget.
- Set `c0.w` to `0` to skip the soft shadow march.
- Add another SDF to `distance_to_scene` in `shaders/raymarch_basics_ps30.hlsl`.

`raymarch_vs30` turns the inside of a box into camera rays.\
`raymarch_basics_ps30` sphere-traces the scene, builds normals from central differences, and adds a soft shadow and ambient occlusion.

The horizon is the expensive part because grazing rays take many steps.\
The heatmap shows exactly where the budget goes.
