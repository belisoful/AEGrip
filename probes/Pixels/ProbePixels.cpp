#include "slang-cpp-prelude.h"

#ifdef SLANG_PRELUDE_NAMESPACE
using namespace SLANG_PRELUDE_NAMESPACE;
#endif


#line 11 "ProbePixels.slang"
struct ProbePixelsValues_0
{
    int32_t mode_0;
};


#line 30 "../../kernels/GripKernel.slang"
struct GripTileMap_0
{
    Vector<float, 4>  u_0;
    Vector<float, 4>  v_0;
};


#line 43
struct GripTile_0
{
    Vector<float, 4>  destinationBounds_0;
    Vector<float, 2>  pixelScale_0;
    uint32_t textureCount_0;
    uint32_t reserved_0;
    FixedArray<GripTileMap_0, 16>  textures_0;
    Vector<float, 4>  imageBounds_0;
};


#line 43
struct GlobalParams_0
{
    ProbePixelsValues_0* values_0;
    GripTile_0* tile_0;
    Texture2D<Vector<float, 4> > source_0;
    Texture2D<Vector<float, 4> > other_0;
    RWTexture2D<Vector<float, 4> > destination_0;
};


#line 43
struct KernelContext_0
{
    GlobalParams_0* globalParams_0;
};


#line 13204 "hlsl.meta.slang"
static Vector<float, 2>  max_0(Vector<float, 2>  x_0, Vector<float, 2>  y_0)
{

#line 7575
    Vector<float, 2>  result_0;

#line 7575
    int32_t i_0 = int(0);

#line 7575
    for(;;)
    {

#line 7575
        if(i_0 < int(2))
        {
        }
        else
        {

#line 7575
            break;
        }

#line 7575
        result_0[i_0] = (F32_max((_slang_vector_get_element(x_0, i_0)), (_slang_vector_get_element(y_0, i_0))));

#line 7575
        i_0 = i_0 + int(1);

#line 7575
    }

#line 7575
    return result_0;
}


#line 8082
static bool any_0(Vector<bool, 2>  x_1)
{

#line 8082
    bool result_1 = false;

#line 8082
    int32_t i_1 = int(0);

#line 8142
    for(;;)
    {

#line 8142
        if(i_1 < int(2))
        {
        }
        else
        {

#line 8142
            break;
        }

#line 8143
        if(result_1)
        {

#line 8143
            result_1 = true;

#line 8143
        }
        else
        {

#line 8143
            result_1 = (bool((_slang_vector_get_element(x_1, i_1))));

#line 8143
        }

#line 8142
        i_1 = i_1 + int(1);

#line 8142
    }

    return result_1;
}


#line 11426
static Vector<float, 2>  floor_0(Vector<float, 2>  x_2)
{

#line 7569
    Vector<float, 2>  result_2;

#line 7569
    int32_t i_2 = int(0);

#line 7569
    for(;;)
    {

#line 7569
        if(i_2 < int(2))
        {
        }
        else
        {

#line 7569
            break;
        }

#line 7569
        result_2[i_2] = (F32_floor((_slang_vector_get_element(x_2, i_2))));

#line 7569
        i_2 = i_2 + int(1);

#line 7569
    }

#line 7569
    return result_2;
}


#line 10374
static float dot_0(Vector<float, 2>  x_3, Vector<float, 2>  y_1)
{

#line 10401
    return x_3.x * y_1.x + x_3.y * y_1.y;
}


#line 4235
static Vector<float, 2>  gripTexCoord_0(uint32_t _S1, Vector<float, 2>  _S2, KernelContext_0 * kernelContext_0)
{

#line 92 "../../kernels/GripKernel.slang"
    if(_S1 >= 16U)
    {
        return (Vector<float, 2> )0.0f;
    }

#line 94
    Vector<float, 4>  _S3 = kernelContext_0->globalParams_0->tile_0->textures_0[_S1].u_0;

#line 94
    Vector<float, 4>  _S4 = kernelContext_0->globalParams_0->tile_0->textures_0[_S1].v_0;


    return Vector<float, 2> (dot_0(Vector<float, 2> {_S3.x, _S3.y}, _S2) + kernelContext_0->globalParams_0->tile_0->textures_0[_S1].u_0.z, dot_0(Vector<float, 2> {_S4.x, _S4.y}, _S2) + kernelContext_0->globalParams_0->tile_0->textures_0[_S1].v_0.z);
}


#line 27 "ProbePixels.slang"
static Vector<float, 4>  texel_0(Texture2D<Vector<float, 4> > image_0, uint32_t index_0, Vector<float, 2>  imagePixel_0, KernelContext_0 * kernelContext_1)
{
    uint32_t width_0;

#line 29
    uint32_t height_0;
    image_0.GetDimensions(&width_0, &height_0);

#line 30
    Vector<float, 2>  _S5 = gripTexCoord_0(index_0, imagePixel_0, kernelContext_1);
    Vector<float, 2>  _S6 = floor_0(_S5 * Vector<float, 2> (float(width_0), float(height_0)));

#line 31
    Vector<int32_t, 2>  _S7 = Vector<int32_t, 2> {(int32_t)_slang_vector_get_element(_S6, 0), (int32_t)_slang_vector_get_element(_S6, 1)};

#line 31
    bool _S8;
    if(any_0(_S7 < ((Vector<int32_t, 2> )int(0))))
    {

#line 32
        _S8 = true;

#line 32
    }
    else
    {

#line 32
        _S8 = (_S7.x) >= int32_t(width_0);

#line 32
    }

#line 32
    if(_S8)
    {

#line 32
        _S8 = true;

#line 32
    }
    else
    {

#line 32
        _S8 = (_S7.y) >= int32_t(height_0);

#line 32
    }

#line 32
    if(_S8)
    {
        return (Vector<float, 4> )0.0f;
    }
    return image_0.Load(Vector<int32_t, 3> (_S7.x, _S7.y, int(0)));
}


#line 36
static Vector<float, 2>  gripImageCoord_0(Vector<float, 2>  _S9, KernelContext_0 * kernelContext_2)
{

#line 36
    Vector<float, 4>  _S10 = kernelContext_2->globalParams_0->tile_0->imageBounds_0;

#line 85 "../../kernels/GripKernel.slang"
    Vector<float, 2>  _S11 = Vector<float, 2> {_S10.x, _S10.y};

#line 85
    Vector<float, 4>  _S12 = kernelContext_2->globalParams_0->tile_0->imageBounds_0;

#line 85
    return (_S9 - _S11) / max_0(Vector<float, 2> {_S12.z, _S12.w} - _S11, (Vector<float, 2> )1.0f);
}


#line 41 "ProbePixels.slang"
static Vector<float, 4>  card_0(Vector<float, 2>  imagePixel_1, KernelContext_0 * kernelContext_3)
{
    Vector<float, 4>  b_0 = kernelContext_3->globalParams_0->tile_0->imageBounds_0;
    float _S13 = imagePixel_1.x;

#line 44
    bool _S14;

#line 44
    if(_S13 < (kernelContext_3->globalParams_0->tile_0->imageBounds_0.x + 1.0f))
    {

#line 44
        _S14 = true;

#line 44
    }
    else
    {

#line 44
        _S14 = (imagePixel_1.y) < (b_0.y + 1.0f);

#line 44
    }

#line 44
    if(_S14)
    {

#line 44
        _S14 = true;

#line 44
    }
    else
    {

#line 44
        _S14 = _S13 > (b_0.z - 1.0f);

#line 44
    }

#line 44
    if(_S14)
    {

#line 44
        _S14 = true;

#line 44
    }
    else
    {

#line 44
        _S14 = (imagePixel_1.y) > (b_0.w - 1.0f);

#line 44
    }

#line 44
    if(_S14)
    {
        return Vector<float, 4> (1.0f, 1.0f, 0.0f, 1.0f);
    }

#line 46
    Vector<float, 2>  _S15 = gripImageCoord_0(imagePixel_1, kernelContext_3);

#line 46
    Vector<float, 4>  _S16;


    if((_S15.y) >= 0.5f)
    {
        if((_S15.x) < 0.5f)
        {

#line 51
            _S16 = Vector<float, 4> (1.0f, 0.0f, 0.0f, 1.0f);

#line 51
        }
        else
        {

#line 51
            _S16 = Vector<float, 4> (0.0f, 1.0f, 0.0f, 1.0f);

#line 51
        }

#line 51
        return _S16;
    }
    if((_S15.x) < 0.5f)
    {

#line 53
        _S16 = Vector<float, 4> (0.0f, 0.0f, 1.0f, 1.0f);

#line 53
    }
    else
    {

#line 53
        _S16 = Vector<float, 4> (1.0f, 1.0f, 1.0f, 0.5f);

#line 53
    }

#line 53
    return _S16;
}


#line 53
static Vector<uint32_t, 2>  gripTileSize_0(KernelContext_0 * kernelContext_4)
{

#line 57 "../../kernels/GripKernel.slang"
    return Vector<uint32_t, 2> (uint32_t(kernelContext_4->globalParams_0->tile_0->destinationBounds_0.z - kernelContext_4->globalParams_0->tile_0->destinationBounds_0.x), uint32_t(kernelContext_4->globalParams_0->tile_0->destinationBounds_0.w - kernelContext_4->globalParams_0->tile_0->destinationBounds_0.y));
}


#line 57
static bool gripInsideTile_0(Vector<uint32_t, 2>  _S17, KernelContext_0 * kernelContext_5)
{

#line 57
    Vector<uint32_t, 2>  _S18 = gripTileSize_0(kernelContext_5);

#line 57
    bool _S19;

#line 65
    if((_S17.x) < (_S18.x))
    {

#line 65
        _S19 = (_S17.y) < (_S18.y);

#line 65
    }
    else
    {

#line 65
        _S19 = false;

#line 65
    }

#line 65
    return _S19;
}


#line 65
static Vector<float, 2>  gripImagePixel_0(Vector<uint32_t, 2>  _S20, KernelContext_0 * kernelContext_6)
{

#line 65
    Vector<float, 4>  d_0 = kernelContext_6->globalParams_0->tile_0->destinationBounds_0;

#line 73
    if(((kernelContext_6->globalParams_0->tile_0->reserved_0) & 1U) != 0U)
    {
        return Vector<float, 2> (d_0.x + float(_S20.x) + 0.5f, d_0.y + float(_S20.y) + 0.5f);
    }
    return Vector<float, 2> (d_0.x + float(_S20.x) + 0.5f, d_0.w - float(_S20.y) - 0.5f);
}


#line 58 "ProbePixels.slang"
void _fxGripKernel(void* _S21, void* entryPointParams_0, void* globalParams_1)
{

#line 58
    ComputeThreadVaryingInput * _S22 = (slang_bit_cast<ComputeThreadVaryingInput *>(_S21));

#line 58
    KernelContext_0 kernelContext_7;

#line 58
    (&kernelContext_7)->globalParams_0 = (slang_bit_cast<GlobalParams_0*>(globalParams_1));

#line 58
    Vector<uint32_t, 3>  _S23 = _S22->groupID * Vector<uint32_t, 3> (8U, 8U, 1U) + _S22->groupThreadID;

    Vector<uint32_t, 2>  _S24 = Vector<uint32_t, 2> {_S23.x, _S23.y};

#line 60
    bool _S25 = gripInsideTile_0(_S24, &kernelContext_7);

#line 60
    if(!_S25)
    {
        return;
    }

#line 62
    Vector<float, 2>  _S26 = gripImagePixel_0(_S24, &kernelContext_7);

#line 62
    Vector<float, 4>  _S27 = texel_0((&kernelContext_7)->globalParams_0->source_0, 0U, _S26, &kernelContext_7);

#line 62
    Vector<float, 4>  color_0;



    if(((&kernelContext_7)->globalParams_0->values_0->mode_0) == int(2))
    {

#line 66
        color_0 = Vector<float, 4> (Vector<float, 3> {_S27.x, _S27.y, _S27.z}.x, Vector<float, 3> {_S27.x, _S27.y, _S27.z}.y, Vector<float, 3> {_S27.x, _S27.y, _S27.z}.z, 1.0f);

#line 66
    }
    else
    {


        if(((&kernelContext_7)->globalParams_0->values_0->mode_0) == int(3))
        {

#line 71
            Vector<float, 4>  _S28 = card_0(_S26, &kernelContext_7);

#line 71
            color_0 = _S28;

#line 71
        }
        else
        {

#line 71
            bool _S29;



            if(((&kernelContext_7)->globalParams_0->values_0->mode_0) == int(4))
            {

#line 75
                _S29 = true;

#line 75
            }
            else
            {

#line 75
                if(((&kernelContext_7)->globalParams_0->values_0->mode_0) == int(5))
                {

#line 75
                    Vector<float, 2>  _S30 = gripImageCoord_0(_S26, &kernelContext_7);

#line 75
                    _S29 = (_S30.x) >= 0.5f;

#line 75
                }
                else
                {

#line 75
                    _S29 = false;

#line 75
                }

#line 75
            }

#line 75
            if(_S29)
            {

#line 75
                Vector<float, 4>  _S31 = texel_0((&kernelContext_7)->globalParams_0->other_0, 1U, _S26, &kernelContext_7);

#line 75
                color_0 = _S31;

#line 75
            }
            else
            {

#line 75
                color_0 = _S27;

#line 75
            }

#line 71
        }

#line 66
    }

#line 79
    (&kernelContext_7)->globalParams_0->destination_0[_S24] = color_0;
    return;
}

// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void fxGripKernel_Thread(ComputeThreadVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
{
    _fxGripKernel(varyingInput, entryPointParams, globalParams);
}
// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void fxGripKernel_Group(ComputeVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
{
    ComputeThreadVaryingInput threadInput = {};
    threadInput.groupID = varyingInput->startGroupID;
    for (uint32_t y = 0; y < 8; ++y)
    {
        threadInput.groupThreadID.y = y;
        for (uint32_t x = 0; x < 8; ++x)
        {
            threadInput.groupThreadID.x = x;
            _fxGripKernel(&threadInput, entryPointParams, globalParams);
        }
    }
}
// [numthreads(8, 8, 1)]
SLANG_PRELUDE_EXPORT
void fxGripKernel(ComputeVaryingInput* varyingInput, void* entryPointParams, void* globalParams)
{
    ComputeVaryingInput vi = *varyingInput;
    ComputeVaryingInput groupVaryingInput = {};
    for (uint32_t z = vi.startGroupID.z; z < vi.endGroupID.z; ++z)
    {
        groupVaryingInput.startGroupID.z = z;
        for (uint32_t y = vi.startGroupID.y; y < vi.endGroupID.y; ++y)
        {
            groupVaryingInput.startGroupID.y = y;
            for (uint32_t x = vi.startGroupID.x; x < vi.endGroupID.x; ++x)
            {
                groupVaryingInput.startGroupID.x = x;
                fxGripKernel_Group(&groupVaryingInput, entryPointParams, globalParams);
            }
        }
    }
}
