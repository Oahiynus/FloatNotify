// Substitute only normal glyph coverage. Preserve the colour of other drawing
// operations, including a font colour supplied by a native selection highlight.
sampler2D glyphs : register(s0);
sampler2D ink : register(s1);
float3 key : register(c0);
float4 main(float2 uv:TEXCOORD0):COLOR0{
    float4 src=tex2D(glyphs,uv);
    float3 delta=abs(src.rgb-src.a*key);
    if(max(delta.r,max(delta.g,delta.b))<=1.5/255)
        src.rgb=src.a*tex2D(ink,uv).rgb;
    return src;
}
