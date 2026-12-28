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


#line 11 "ProbePixels.slang"
struct ProbePixelsValues_0
{
    int mode_0;
};


#line 5423 "hlsl.meta.slang"
struct KernelContext_0
{
    GripTile_0 constant* tile_0;
    texture2d<float, access::sample> source_0;
    ProbePixelsValues_0 constant* values_0;
    texture2d<float, access::sample> other_0;
    texture2d<float, access::read_write> destination_0;
};


#line 5423
float2 gripTexCoord_0(uint _S1, float2 _S2, KernelContext_0 thread* kernelContext_0)
{

#line 92 "../../kernels/GripKernel.slang"
    if(_S1 >= 16U)
    {
        return float2(0.0f) ;
    }

    return float2(dot(kernelContext_0->tile_0->textures_0[_S1].u_0.xy, _S2) + kernelContext_0->tile_0->textures_0[_S1].u_0.z, dot(kernelContext_0->tile_0->textures_0[_S1].v_0.xy, _S2) + kernelContext_0->tile_0->textures_0[_S1].v_0.z);
}


#line 27 "ProbePixels.slang"
float4 texel_0(texture2d<float, access::sample> image_0, uint index_0, float2 imagePixel_0, KernelContext_0 thread* kernelContext_1)
{
    thread uint width_0;

#line 29
    thread uint height_0;
    (*((&width_0)) = (image_0).get_width(0)),(*((&height_0)) = (image_0).get_height(0));

#line 30
    float2 _S3 = gripTexCoord_0(index_0, imagePixel_0, kernelContext_1);
    int2 _S4 = int2(floor(_S3 * float2(float(width_0), float(height_0))));

#line 31
    bool _S5;
    if(any(_S4 < (int2(int(0)) )))
    {

#line 32
        _S5 = true;

#line 32
    }
    else
    {

#line 32
        _S5 = (_S4.x) >= int(width_0);

#line 32
    }

#line 32
    if(_S5)
    {

#line 32
        _S5 = true;

#line 32
    }
    else
    {

#line 32
        _S5 = (_S4.y) >= int(height_0);

#line 32
    }

#line 32
    if(_S5)
    {
        return float4(0.0f) ;
    }
    int3 _S6 = int3(_S4, int(0));

#line 36
    return ((image_0).read(vec<uint,2>(((_S6)).xy), uint(((_S6)).z)));
}


#line 36
float2 gripImageCoord_0(float2 _S7, KernelContext_0 thread* kernelContext_2)
{

#line 85 "../../kernels/GripKernel.slang"
    float2 _S8 = kernelContext_2->tile_0->imageBounds_0.xy;

#line 85
    return (_S7 - _S8) / max(kernelContext_2->tile_0->imageBounds_0.zw - _S8, float2(1.0f) );
}


#line 41 "ProbePixels.slang"
float4 card_0(float2 imagePixel_1, KernelContext_0 thread* kernelContext_3)
{
    float4 b_0 = kernelContext_3->tile_0->imageBounds_0;
    float _S9 = imagePixel_1.x;

#line 44
    bool _S10;

#line 44
    if(_S9 < (kernelContext_3->tile_0->imageBounds_0.x + 1.0f))
    {

#line 44
        _S10 = true;

#line 44
    }
    else
    {

#line 44
        _S10 = (imagePixel_1.y) < (b_0.y + 1.0f);

#line 44
    }

#line 44
    if(_S10)
    {

#line 44
        _S10 = true;

#line 44
    }
    else
    {

#line 44
        _S10 = _S9 > (b_0.z - 1.0f);

#line 44
    }

#line 44
    if(_S10)
    {

#line 44
        _S10 = true;

#line 44
    }
    else
    {

#line 44
        _S10 = (imagePixel_1.y) > (b_0.w - 1.0f);

#line 44
    }

#line 44
    if(_S10)
    {
        return float4(1.0f, 1.0f, 0.0f, 1.0f);
    }

#line 46
    float2 _S11 = gripImageCoord_0(imagePixel_1, kernelContext_3);

#line 46
    float4 _S12;


    if((_S11.y) >= 0.5f)
    {
        if((_S11.x) < 0.5f)
        {

#line 51
            _S12 = float4(1.0f, 0.0f, 0.0f, 1.0f);

#line 51
        }
        else
        {

#line 51
            _S12 = float4(0.0f, 1.0f, 0.0f, 1.0f);

#line 51
        }

#line 51
        return _S12;
    }
    if((_S11.x) < 0.5f)
    {

#line 53
        _S12 = float4(0.0f, 0.0f, 1.0f, 1.0f);

#line 53
    }
    else
    {

#line 53
        _S12 = float4(1.0f, 1.0f, 1.0f, 0.5f);

#line 53
    }

#line 53
    return _S12;
}


#line 2839 "core.meta.slang"
uint2 gripTileSize_0(KernelContext_0 thread* kernelContext_4)
{

#line 57 "../../kernels/GripKernel.slang"
    return uint2(uint(kernelContext_4->tile_0->destinationBounds_0.z - kernelContext_4->tile_0->destinationBounds_0.x), uint(kernelContext_4->tile_0->destinationBounds_0.w - kernelContext_4->tile_0->destinationBounds_0.y));
}


#line 57
bool gripInsideTile_0(uint2 _S13, KernelContext_0 thread* kernelContext_5)
{

#line 57
    uint2 _S14 = gripTileSize_0(kernelContext_5);

#line 57
    bool _S15;

#line 65
    if((_S13.x) < (_S14.x))
    {

#line 65
        _S15 = (_S13.y) < (_S14.y);

#line 65
    }
    else
    {

#line 65
        _S15 = false;

#line 65
    }

#line 65
    return _S15;
}


#line 65
float2 gripImagePixel_0(uint2 _S16, KernelContext_0 thread* kernelContext_6)
{

#line 65
    float4 d_0 = kernelContext_6->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_6->tile_0->reserved_0) & 1U) != 0U)
    {
        return float2(d_0.x + float(_S16.x) + 0.5f, d_0.y + float(_S16.y) + 0.5f);
    }
    return float2(d_0.x + float(_S16.x) + 0.5f, d_0.w - float(_S16.y) - 0.5f);
}


#line 58 "ProbePixels.slang"
[[kernel]] void fxGripKernel(uint3 tid_0 [[thread_position_in_grid]], GripTile_0 constant* tile_1 [[buffer(1)]], texture2d<float, access::sample> source_1 [[texture(0)]], ProbePixelsValues_0 constant* values_1 [[buffer(0)]], texture2d<float, access::sample> other_1 [[texture(1)]], texture2d<float, access::read_write> destination_1 [[texture(2)]])
{

#line 58
    thread KernelContext_0 kernelContext_7;

#line 58
    (&kernelContext_7)->tile_0 = tile_1;

#line 58
    (&kernelContext_7)->source_0 = source_1;

#line 58
    (&kernelContext_7)->values_0 = values_1;

#line 58
    (&kernelContext_7)->other_0 = other_1;

#line 58
    (&kernelContext_7)->destination_0 = destination_1;

    uint2 _S17 = tid_0.xy;

#line 60
    bool _S18 = gripInsideTile_0(_S17, &kernelContext_7);

#line 60
    if(!_S18)
    {
        return;
    }

#line 62
    float2 _S19 = gripImagePixel_0(_S17, &kernelContext_7);

#line 62
    float4 _S20 = texel_0((&kernelContext_7)->source_0, 0U, _S19, &kernelContext_7);

#line 62
    float4 color_0;



    if(((&kernelContext_7)->values_0->mode_0) == int(2))
    {

#line 66
        color_0 = float4(_S20.xyz, 1.0f);

#line 66
    }
    else
    {


        if(((&kernelContext_7)->values_0->mode_0) == int(3))
        {

#line 71
            float4 _S21 = card_0(_S19, &kernelContext_7);

#line 71
            color_0 = _S21;

#line 71
        }
        else
        {

#line 71
            bool _S22;



            if(((&kernelContext_7)->values_0->mode_0) == int(4))
            {

#line 75
                _S22 = true;

#line 75
            }
            else
            {

#line 75
                if(((&kernelContext_7)->values_0->mode_0) == int(5))
                {

#line 75
                    float2 _S23 = gripImageCoord_0(_S19, &kernelContext_7);

#line 75
                    _S22 = (_S23.x) >= 0.5f;

#line 75
                }
                else
                {

#line 75
                    _S22 = false;

#line 75
                }

#line 75
            }

#line 75
            if(_S22)
            {

#line 75
                float4 _S24 = texel_0((&kernelContext_7)->other_0, 1U, _S19, &kernelContext_7);

#line 75
                color_0 = _S24;

#line 75
            }
            else
            {

#line 75
                color_0 = _S20;

#line 75
            }

#line 71
        }

#line 66
    }

#line 79
    (&kernelContext_7)->destination_0.write(color_0,_S17);
    return;
}

