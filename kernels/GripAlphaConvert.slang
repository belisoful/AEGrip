// GripAlphaConvert.slang
// Copyright © 2026 Belisoful. MIT License.
//
// Multiplies color by alpha, divides it by alpha, or copies it. An effect model that computes on premultiplied
// color runs it around its render in a host whose frames are straight (gpu/AlphaConversion.hpp). The
// source covers the window, so every sample lands on a texel center.
import GripKernel;

/* FxGripShader
{
    parameters: [
        { id: 1, type: "integer", name: "Mode", key: "mode" },
        { id: 2, type: "integer", name: "Swap Red and Blue", key: "swapRedBlue" },
    ],
}
*/

struct GripAlphaUniforms
{
    int mode;
    int swapRedBlue;
};

ConstantBuffer<GripAlphaUniforms> uniforms;
ConstantBuffer<GripTile> tile;
Texture2D<float4> source;
RWTexture2D<float4> destination;
SamplerState bilinear;

[shader("compute")]
[numthreads(8, 8, 1)]
void gripAlphaConvert(uint3 tid : SV_DispatchThreadID)
{
    if (!gripInsideTile(tile, tid.xy))
    {
        return;
    }
    float4 color = source.SampleLevel(bilinear, gripTexCoord(tile, 0, gripImagePixel(tile, tid.xy)), 0);
    float3 rgb = uniforms.swapRedBlue != 0 ? color.bgr : color.rgb;
    // 0 copies, 1 multiplies, and 2 divides. Color under zero alpha adds light to a premultiplied
    // picture, so the division keeps it.
    if (uniforms.mode == 1)
    {
        rgb *= color.a;
    }
    else if (uniforms.mode == 2 && color.a > 0.0)
    {
        // The reciprocal of the smallest alphas is past the range of a float.
        rgb /= color.a;
    }
    destination[tid.xy] = float4(rgb, color.a);
}
