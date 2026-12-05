# 05 Render States

Draws an additive glow and shows how render state changes the final image.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\05_render_states
```

Look for a soft blue glow that fades to black at the edges.

## Try

- Change the glow color or falloff in `shaders/glow_ps30.hlsl`.
- Change `blend`, `cull`, or the depth settings in `graphs/material.json` and `scenarios/default.json`.
- Try `alpha` blending with a brighter clear color.

The glow is designed for a plane, so it looks different on the fallback box.
