# 09 Multi-Pass

Layers a glow pixel shader over a base sphere using two passes in one material.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\09_multi_pass
```

The base pass draws the lit sphere, then the additive glow pass draws a soft outline around it.

## Try

- Change the glow color in the `Color` node in `graphs/material.json`.
- Change the glow blend or depth state in the `Render State` node for the glow pass.
- Add a third `Shader Program` and `Pass Chain` for another layer.

The base pass uses `shaders/base_ps30.hlsl` and `shaders/base_vs30.hlsl`.\
The glow pass uses `shaders/glow_ps30.hlsl` and `shaders/glow_vs30.hlsl`, which scales the sphere slightly and fades a soft band between the sphere edge and the expanded silhouette.\
The `Pass Chain` node merges the glow branch into the base chain.\
The glow `Register` node is scoped to the glow pass, so it does not affect the base pass.
