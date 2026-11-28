// Outline only light glyph coverage. Expanding the input by one screen pixel
// keeps the backing visible even in the gap between two neighbouring letters.
sampler2D ink : register(s0);
float4 pixelStep : register(c0);

float lightCoverage(float2 uv){
    float4 p=tex2D(ink,uv);
    return saturate((min(min(p.r,p.g),p.b)-.42*p.a)*2.0);
}
float4 main(float2 uv:TEXCOORD0):COLOR0{
    float4 src=tex2D(ink,uv);
    float2 dx=pixelStep.xy,dy=pixelStep.zw;
    float sides=max(max(lightCoverage(uv-dx),lightCoverage(uv+dx)),
                    max(lightCoverage(uv-dy),lightCoverage(uv+dy)));
    float2 a=.75*(dx+dy),b=.75*(dx-dy);
    float corners=max(max(lightCoverage(uv-a),lightCoverage(uv+a)),
                      max(lightCoverage(uv-b),lightCoverage(uv+b)));
    float edge=.72*max(sides,.78*corners)*(1-src.a);
    return src+edge*float4(.048,.077,.106,1);
}
