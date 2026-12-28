import GripKernel;

/* FxGripShader
{
    parameters: [
        { id: 1, type: "int", name: "Mode", key: "mode", default: 1 },
    ],
}
*/

struct ProbePixelsValues
{
    int mode;
};

ConstantBuffer<ProbePixelsValues> values;
ConstantBuffer<GripTile> tile;
Texture2D<float4> source;
Texture2D<float4> other;
RWTexture2D<float4> destination;

static const int kRaw = 2;
static const int kCard = 3;
static const int kOther = 4;
static const int kSplit = 5;

float4 texel(Texture2D<float4> image, uint index, float2 imagePixel)
{
    uint width, height;
    image.GetDimensions(width, height);
    int2 at = int2(floor(gripTexCoord(tile, index, imagePixel) * float2(width, height)));
    if (any(at < int2(0)) || at.x >= int(width) || at.y >= int(height))
    {
        return float4(0.0);
    }
    return image.Load(int3(at, 0));
}

/// Red at the top left, green at the top right, blue at the bottom left, and half transparent white at the
/// bottom right. The outermost pixels are yellow, so a lost row or column shows.
float4 card(float2 imagePixel)
{
    float4 b = tile.imageBounds;
    if (imagePixel.x < b.x + 1.0 || imagePixel.y < b.y + 1.0 || imagePixel.x > b.z - 1.0 || imagePixel.y > b.w - 1.0)
    {
        return float4(1.0, 1.0, 0.0, 1.0);
    }
    float2 place = gripImageCoord(tile, imagePixel);
    if (place.y >= 0.5)
    {
        return place.x < 0.5 ? float4(1.0, 0.0, 0.0, 1.0) : float4(0.0, 1.0, 0.0, 1.0);
    }
    return place.x < 0.5 ? float4(0.0, 0.0, 1.0, 1.0) : float4(1.0, 1.0, 1.0, 0.5);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void fxGripKernel(uint3 tid : SV_DispatchThreadID)
{
    if (!gripInsideTile(tile, tid.xy))
    {
        return;
    }
    float2 imagePixel = gripImagePixel(tile, tid.xy);
    float4 color = texel(source, 0, imagePixel);
    if (values.mode == kRaw)
    {
        // The stored color without its alpha. A straight color keeps its strength where the layer fades.
        color = float4(color.rgb, 1.0);
    }
    else if (values.mode == kCard)
    {
        color = card(imagePixel);
    }
    else if (values.mode == kOther || (values.mode == kSplit && gripImageCoord(tile, imagePixel).x >= 0.5))
    {
        color = texel(other, 1, imagePixel);
    }
    destination[tid.xy] = color;
}
