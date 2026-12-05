# 03 Textures

Samples two built-in textures in one pixel shader.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\03_textures
```

The sphere shows a checker pattern blended with a colored UV grid.

## Try

- Swap `checker` and `uv` in the sampler nodes and `scenarios/default.json`.
- Change the blend factor in `shaders/textures_ps30.hlsl`.
- Scale the UVs in the pixel shader for a denser pattern.

The sampler declarations are in `shaders/textures_ps30.hlsl`.
