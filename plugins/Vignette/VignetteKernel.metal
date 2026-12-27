#include <metal_stdlib>
#include <metal_math>
#include <metal_texture>
using namespace metal;

#line 30 "../../kernels/GripKernel.slang"
struct GripTileMap_0
{
    float4 u_0;
    float4 v_0;
};


#line 43
struct GripTile_0
{
    float4 destinationBounds_0;
    float2 pixelScale_0;
    uint textureCount_0;
    uint reserved_0;
    array<GripTileMap_0, int(16)> textures_0;
    float4 imageBounds_0;
};


#line 21 "VignetteKernel.slang"
struct VignetteValues_0
{
    float amount_0;
    float radius_0;
    float softness_0;
};




struct KernelContext_0
{
    GripTile_0 constant* tile_0;
    texture2d<float, access::sample> source_0;
    sampler bilinear_0;
    VignetteValues_0 constant* values_0;
    texture2d<float, access::read_write> destination_0;
};


#line 2839 "core.meta.slang"
uint2 gripTileSize_0(KernelContext_0 thread* kernelContext_0)
{

#line 57 "../../kernels/GripKernel.slang"
    return uint2(uint(kernelContext_0->tile_0->destinationBounds_0.z - kernelContext_0->tile_0->destinationBounds_0.x), uint(kernelContext_0->tile_0->destinationBounds_0.w - kernelContext_0->tile_0->destinationBounds_0.y));
}


#line 57
bool gripInsideTile_0(uint2 _S1, KernelContext_0 thread* kernelContext_1)
{

#line 57
    uint2 _S2 = gripTileSize_0(kernelContext_1);

#line 57
    bool _S3;

#line 65
    if((_S1.x) < (_S2.x))
    {

#line 65
        _S3 = (_S1.y) < (_S2.y);

#line 65
    }
    else
    {

#line 65
        _S3 = false;

#line 65
    }

#line 65
    return _S3;
}


#line 65
float2 gripImagePixel_0(uint2 _S4, KernelContext_0 thread* kernelContext_2)
{

#line 65
    float4 d_0 = kernelContext_2->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_2->tile_0->reserved_0) & 1U) != 0U)
    {
        return float2(d_0.x + float(_S4.x) + 0.5f, d_0.y + float(_S4.y) + 0.5f);
    }
    return float2(d_0.x + float(_S4.x) + 0.5f, d_0.w - float(_S4.y) - 0.5f);
}


#line 484 "core"
float2 gripTexCoord_0(uint _S5, float2 _S6, KernelContext_0 thread* kernelContext_3)
{

#line 92 "../../kernels/GripKernel.slang"
    if(_S5 >= 16U)
    {
        return float2(0.0f) ;
    }

    return float2(dot(kernelContext_3->tile_0->textures_0[_S5].u_0.xy, _S6) + kernelContext_3->tile_0->textures_0[_S5].u_0.z, dot(kernelContext_3->tile_0->textures_0[_S5].v_0.xy, _S6) + kernelContext_3->tile_0->textures_0[_S5].v_0.z);
}


#line 97
float2 gripImageCoord_0(float2 _S7, KernelContext_0 thread* kernelContext_4)
{

#line 85
    float2 _S8 = kernelContext_4->tile_0->imageBounds_0.xy;

#line 85
    return (_S7 - _S8) / max(kernelContext_4->tile_0->imageBounds_0.zw - _S8, float2(1.0f) );
}


#line 36 "VignetteKernel.slang"
[[kernel]] void vignette(uint3 tid_0 [[thread_position_in_grid]], GripTile_0 constant* tile_1 [[buffer(1)]], texture2d<float, access::sample> source_1 [[texture(0)]], sampler bilinear_1 [[sampler(0)]], VignetteValues_0 constant* values_1 [[buffer(0)]], texture2d<float, access::read_write> destination_1 [[texture(1)]])
{

#line 36
    thread KernelContext_0 kernelContext_5;

#line 36
    (&kernelContext_5)->tile_0 = tile_1;

#line 36
    (&kernelContext_5)->source_0 = source_1;

#line 36
    (&kernelContext_5)->bilinear_0 = bilinear_1;

#line 36
    (&kernelContext_5)->values_0 = values_1;

#line 36
    (&kernelContext_5)->destination_0 = destination_1;

    uint2 _S9 = tid_0.xy;

#line 38
    bool _S10 = gripInsideTile_0(_S9, &kernelContext_5);

#line 38
    if(!_S10)
    {
        return;
    }

#line 40
    float2 _S11 = gripImagePixel_0(_S9, &kernelContext_5);

#line 40
    float2 _S12 = gripTexCoord_0(0U, _S11, &kernelContext_5);


    float4 color_0 = (((&kernelContext_5)->source_0).sample(((&kernelContext_5)->bilinear_0), (_S12), level((0.0f))));

#line 43
    float2 _S13 = gripImageCoord_0(_S11, &kernelContext_5);



    (&kernelContext_5)->destination_0.write(float4(color_0.xyz * float3((1.0f - (&kernelContext_5)->values_0->amount_0 * smoothstep((&kernelContext_5)->values_0->radius_0, (&kernelContext_5)->values_0->radius_0 + max((&kernelContext_5)->values_0->softness_0, 0.00009999999747379f), length(_S13 * float2(2.0f)  - float2(1.0f) ) / sqrt(2.0f)))) , color_0.w),_S9);
    return;
}

