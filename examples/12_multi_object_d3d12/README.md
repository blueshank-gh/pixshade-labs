# 12 Multi Object D3D12

Multi-object scene, three Shader graphs, and a fog post pass running on the
Direct3D 12 preview backend.

This is the DirectX 12 counterpart to `11_multi_object_d3d11`. The project targets
`d3d12` with Shader Model 5 shaders written to PSL's register convention.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\12_multi_object_d3d12
```

Select `DirectX 12` from `Engine > DirectX Target` if needed. Three spheres
render with different materials, and the fog post pass tints the scene.

## Registers on Direct3D 12

The register file binds to the same constant buffers as Direct3D 11: `b0` holds
the `float4 c[256]` vertex block and `float4 c[224]` pixel block, `b1` holds
integer registers, and `b2` holds boolean registers. Textures bind to
`t0..t15` and samplers to `s0..s15`.

```hlsl
cbuffer Engine : register(b0) { float4 c[256]; };
float4x4 mvp = float4x4(c[4], c[5], c[6], c[7]);
```

## Pixel input linkage

Direct3D 12 links the vertex output and pixel input by hardware register, so a
pixel shader input must account for the vertex shader's `SV_POSITION` at
register 0. When a pixel shader omits `SV_POSITION`, PSL adds it to the entry
input struct before compiling for DirectX 12. Writing it explicitly also works:

```hlsl
struct PS_INPUT
{
    float4 position : SV_POSITION;
    float3 normal : TEXCOORD0;
    float2 uv : TEXCOORD1;
};
```

## Integer and boolean registers

Integer and boolean registers bind to separate constant buffers:

```hlsl
cbuffer PslInt : register(b1) { int4 i[224]; };    // 256 elements in a vertex shader
cbuffer PslBool : register(b2) { uint4 bo[224]; }; // 4 bool registers per element
```

## Try

- Change the fog color or the scene transforms in `graphs/`.
- Add another `scene.object` and wire it into `scene.group`.
- Compare against `11_multi_object_d3d11` to see the Direct3D 11 and Direct3D 12 paths.
