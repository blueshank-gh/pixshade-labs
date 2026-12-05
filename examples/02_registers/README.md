# 02 Registers

Two pixel shader constants: a tint set by the material graph and a pulse driven by the scenario.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\02_registers
```

The sphere is tinted blue and pulses brighter and dimmer.

## Try

- Change the tint in `graphs/material.json` and `scenarios/default.json`.
- Add a Register node for `c1.w` in `graphs/material.json` to override the scenario pulse.
- Change the pulse speed in `scenarios/default.json`.

The register declarations are in `shaders/registers_ps30.hlsl`.
