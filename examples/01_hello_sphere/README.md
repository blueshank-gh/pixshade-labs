# 01 Hello Sphere

The smallest PSL project: one sphere with a vertex shader and a pixel shader.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\01_hello_sphere
```

Look for a lit sphere with faint diagonal stripes.

## Try

- Change the light direction or base colors in `shaders/hello_sphere_ps30.hlsl`.
- Change the stripe frequency in the same file.
- Change the sphere radius, segments, or rings in `graphs/scene.json`.

The material and scene graphs are in `graphs/`.
