// Restore faint coverage left by feathering an isolated stroke intersection.
// The outer WPF opacity mask clips the result to the underlying desktop stroke.
sampler2D intersection : register(s0);
float paper : register(c0);
float4 main(float2 uv:TEXCOORD0):COLOR0{
    float coverage=sqrt(tex2D(intersection,uv).a);
    coverage=lerp(coverage,sqrt(coverage),paper);
    return coverage*float4(lerp(float3(21,40,60),float3(250,249,246),paper)/255,1);
}
