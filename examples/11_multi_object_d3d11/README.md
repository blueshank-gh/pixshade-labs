# 11 Multi Object D3D11

Multi-object scene, three Shader graphs, and a fog post pass running on the
Direct3D 11 preview backend.

This is the DirectX 11 counterpart to `10_multi_object`. The project targets
`d3d11` with Shader Model 5 shaders written to PSL's register convention.

## Run

From the repository root:

```powershell
.\build\bin\Release\psl.exe examples\11_multi_object_d3d11
```

If the project is not already on DirectX 11, select it from `Engine > DirectX
Target`. Three spheres render with different materials, and the fog post pass
tints the scene.

## Registers on Direct3D 11

The register file is bound to the constant buffer at `b0`: the vertex block is a
`float4 c[256]` array and the pixel block a `float4 c[224]` array. Textures bind
to `t0..t15` and samplers to `s0..s15`. A Shader Model 5 shader reads the same
`c#` slots the Direct3D 9 path uses, for example:

```hlsl
cbuffer Engine : register(b0) { float4 c[256]; };
float4x4 mvp = float4x4(c[4], c[5], c[6], c[7]);
```

## Integer and boolean registers

Integer and boolean registers bind to separate constant buffers:

```hlsl
cbuffer PslInt : register(b1) { int4 i[224]; };    // 256 elements in a vertex shader
cbuffer PslBool : register(b2) { uint4 bo[224]; }; // 4 bool registers per element
```

`i[5]` is integer register `i5`, and `bo[2].x` is the first bool in group `b2`.
A sampler marked sRGB samples through an sRGB view, so the texture is decoded
before the shader runs.

## Post shaders

Post pixel shaders can use either a struct input or a bare parameter:

```hlsl
struct PS_INPUT
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

float4 main(PS_INPUT input) : SV_TARGET
```

```hlsl
float4 main(float2 uv : TEXCOORD0) : SV_TARGET
```

PSL builds the screen vertex shader from the pixel shader's input signature, so
the interpolants line up either way.

## Try

- Change the fog color or the scene transforms in `graphs/`.
- Add another `scene.object` and wire it into `scene.group`.
- Compare against `10_multi_object` to see the Direct3D 9 and Direct3D 11 paths.
