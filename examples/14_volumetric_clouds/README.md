# 14 Volumetric Clouds

Raymarches a 3D cloud volume over terrain, with a light march for self-shadowing.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\14_volumetric_clouds
```

Warm cloud undersides drift over a dark terrain silhouette.

## Try

- Change the `c0` values in `graphs/clouds.json` (volume steps, light steps, coverage, density).
- Set light steps to `0` to flatten the clouds, or volume steps to `16` to see banding.
- Set `c1.w` to `1` for the cost heatmap.
- Change the sun in `graphs/scene.json`, then update the matching sun vector in `graphs/clouds.json` and `graphs/terrain.json`.
- Change `CLOUD_BASE`, `CLOUD_TOP`, or the noise scale in `shaders/clouds_ps30.hlsl`.

The terrain writes depth first.\
A sky-shell box uses `cull front`, and `clouds_vs30` passes the eye position and ray direction.\
The pixel shader marches a slab from `z = 240` to `760`, samples 3D value noise, and runs a light march for each dense sample.

The light march is the expensive part.\
Empty air still pays for the full volume loop, so the heatmap shows where the budget goes.\
`c1` holds wind, time, and debug.\
`c2` is the sun.\
`c3` is the tint.

See `archive/13_cheap_clouds` for the Stellarium-style 2D alternative.
