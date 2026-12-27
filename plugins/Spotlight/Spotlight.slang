import GripKernel;

/* FxGripShader
{
    parameters: [
        { id: 1, type: "point", name: "Center", key: "center", x: 0.5, y: 0.5, pixelUnits: true },
        { id: 2, type: "float", name: "Radius", key: "radius", pixelUnits: true, default: 200,
          minimum: 0, maximum: 10000, displayMinimum: 0, displayMaximum: 1000 },
        { id: 3, type: "percent", name: "Shade", key: "shade", default: 0.75, minimum: 0, maximum: 1 },
        { id: 4, type: "rgb", name: "Shade Color", key: "shadeColor", default: { r: 0, g: 0, b: 0 }, visibleWhen: "look == 'custom'" },
        { id: 5, type: "imageref", name: "Badge", key: "badge" },
        { id: 6, type: "percent", name: "Badge Size", key: "badgeSize", default: 1, minimum: 0, maximum: 4 },
    ],
    placements: [ { image: "badge", position: "center", scale: "badgeSize" } ],
}
*/

struct SpotlightValues
{
    float2 center;
    float radius;
    float shade;
    float3 shadeColor;
};

ConstantBuffer<SpotlightValues> values;
ConstantBuffer<GripTile> tile;
Texture2D<float4> source;
Texture2D<float4> badge;
RWTexture2D<float4> destination;
SamplerState bilinear;

/// The color of a texture at a pixel of the output, and nothing beyond the texture's edge.
float4 colorAt(Texture2D<float4> image, uint index, float2 imagePixel)
{
    float2 place = gripTexCoord(tile, index, imagePixel);
    return all(place >= float2(0.0)) && all(place <= float2(1.0)) ? image.SampleLevel(bilinear, place, 0) : float4(0.0);
}

// Mixes a color into the picture outside a circle and lays an image over the circle's center. All
// colors are premultiplied, so the mixed color is multiplied by the picture's alpha.
[shader("compute")]
[numthreads(8, 8, 1)]
void fxGripKernel(uint3 tid : SV_DispatchThreadID)
{
    if (!gripInsideTile(tile, tid.xy))
    {
        return;
    }
    float2 imagePixel = gripImagePixel(tile, tid.xy);
    float4 color = colorAt(source, 0, imagePixel);
    float dark = values.shade * (1.0 - gripCircle(imagePixel, values.center, values.radius));
    color.rgb = lerp(color.rgb, values.shadeColor * color.a, dark);
    float4 over = colorAt(badge, 1, imagePixel);
    destination[tid.xy] = over + color * (1.0 - over.a);
}
